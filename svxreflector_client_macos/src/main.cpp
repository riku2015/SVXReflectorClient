#include "socket_compat.hpp"

#include "audio_backend.hpp"
#include "audio_rx.hpp"
#include "audio_tx.hpp"
#include "auto_reconnect.hpp"
#include "connection_intent.hpp"
#include "connection_error.hpp"
#include "desktop_preferences.hpp"
#include "filesystem_compat.hpp"
#include "playback_mute_apply.hpp"
#include "desktop_output_policy.hpp"
#include "gui_render_scheduler.hpp"
#include "legacy_udp_packet.hpp"
#include "macos_app_icon.hpp"
#include "protocol_core.hpp"
#include "ptt_tone.hpp"
#include "simple_gui.hpp"
#include "simple_gui_meter.hpp"
#include "talker_turn_timer.hpp"
#include "tx_safety_timer.hpp"
#include "tx_timer_warning.hpp"
#include "username.hpp"
#include "voice_history.hpp"
#include "voice_history_turn_policy.hpp"

#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/core_names.h>
#include <openssl/params.h>
#include <openssl/pem.h>
#include <openssl/rand.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>

#include <SDL.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <climits>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <exception>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#ifndef _WIN32
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace {

using namespace svx::protocol;

using SocketHandle = socket_compat::Handle;
using SocketLength = socket_compat::Length;
using SocketIoResult = socket_compat::IoResult;
using SocketPollDescriptor = socket_compat::PollDescriptor;
using SocketPollCount = socket_compat::PollCount;
using SteadyClock = std::chrono::steady_clock;

template <typename Callback>
class ScopeExit {
 public:
  explicit ScopeExit(Callback callback) : callback_(std::move(callback)) {}
  ~ScopeExit() noexcept {
    try { callback_(); } catch (...) {}
  }
  ScopeExit(const ScopeExit&) = delete;
  ScopeExit& operator=(const ScopeExit&) = delete;
 private:
  Callback callback_;
};

template <typename Callback>
ScopeExit<Callback> makeScopeExit(Callback callback) {
  return ScopeExit<Callback>(std::move(callback));
}

constexpr auto kTcpConnectTimeout = std::chrono::seconds(5);
constexpr auto kV1LoginTimeout = std::chrono::seconds(15);

bool setSocketBlocking(SocketHandle fd, bool blocking, std::string& error) {
#ifdef _WIN32
  u_long enabled = blocking ? 0 : 1;
  if (ioctlsocket(fd, FIONBIO, &enabled) == SOCKET_ERROR) {
    error = socket_compat::lastErrorMessage();
    return false;
  }
#else
  const int flags = fcntl(fd, F_GETFL, 0);
  if (flags < 0 ||
      fcntl(fd, F_SETFL, blocking ? (flags & ~O_NONBLOCK)
                                  : (flags | O_NONBLOCK)) < 0) {
    error = socket_compat::lastErrorMessage();
    return false;
  }
#endif
  return true;
}

bool isConnectInProgress(int error) noexcept {
#ifdef _WIN32
  return error == WSAEWOULDBLOCK || error == WSAEINPROGRESS ||
         error == WSAEALREADY || error == WSAEINTR;
#else
  return error == EINPROGRESS || error == EWOULDBLOCK || error == EAGAIN ||
         error == EINTR;
#endif
}

int socketError(SocketHandle fd, int& error) noexcept {
#ifdef _WIN32
  int length = sizeof(error);
  return getsockopt(fd, SOL_SOCKET, SO_ERROR,
                    reinterpret_cast<char*>(&error), &length);
#else
  SocketLength length = static_cast<SocketLength>(sizeof(error));
  return getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &length);
#endif
}

void waitForSocketUntil(SocketHandle fd, short events,
                        SteadyClock::time_point deadline) {
  for (;;) {
    const auto now = SteadyClock::now();
    if (now >= deadline) {
      throw std::runtime_error("V1 login timed out");
    }
    const auto remaining =
        std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now);
    const int timeout_ms = static_cast<int>(std::max<std::int64_t>(
        1, std::min<std::int64_t>(remaining.count(), INT_MAX)));
    SocketPollDescriptor descriptor{};
    descriptor.fd = fd;
    descriptor.events = events;
    const int result = socket_compat::poll(&descriptor, 1, timeout_ms);
    if (result == 0) {
      throw std::runtime_error("V1 login timed out");
    }
    if (result < 0) {
      const int error = socket_compat::lastErrorCode();
      if (socket_compat::isInterrupted(error)) {
        continue;
      }
      throw std::runtime_error("Socket poll failed: " +
                               socket_compat::errorMessage(error));
    }
    if ((descriptor.revents & POLLNVAL) != 0) {
      throw std::runtime_error("Socket poll reported an invalid descriptor");
    }
    if ((descriptor.revents & (events | POLLERR | POLLHUP)) != 0) {
      return;
    }
  }
}

constexpr size_t kUdpKeyLength = 16;
constexpr size_t kUdpIvRandLength = 6;
constexpr size_t kUdpIvLength = 12;
constexpr size_t kUdpAadLength = 4;
constexpr size_t kUdpInitialAadLength = 6;
constexpr size_t kUdpTagLength = 8;

volatile std::sig_atomic_t g_stop = 0;

void handleSignal(int) {
  g_stop = 1;
}

class TerminalInputMode {
 public:
  explicit TerminalInputMode(bool enabled = true) {
#ifdef _WIN32
    active_ = enabled && socket_compat::consoleIsInteractive();
#else
    if (!enabled || !socket_compat::consoleIsInteractive()) {
      return;
    }
    if (tcgetattr(STDIN_FILENO, &original_) != 0) {
      throw std::runtime_error("Could not read terminal settings: " +
                               std::string(std::strerror(errno)));
    }

    termios interactive = original_;
    interactive.c_lflag &= static_cast<tcflag_t>(~(ICANON | ECHO));
    interactive.c_cc[VMIN] = 1;
    interactive.c_cc[VTIME] = 0;
    if (tcsetattr(STDIN_FILENO, TCSANOW, &interactive) != 0) {
      const int error = errno;
      (void)tcsetattr(STDIN_FILENO, TCSANOW, &original_);
      throw std::runtime_error("Could not configure terminal input: " +
                               std::string(std::strerror(error)));
    }
    active_ = true;
#endif
  }

  ~TerminalInputMode() { restore(); }

  TerminalInputMode(const TerminalInputMode&) = delete;
  TerminalInputMode& operator=(const TerminalInputMode&) = delete;

  bool enabled() const { return active_; }

  void restore() noexcept {
    if (!active_) {
      return;
    }
#ifndef _WIN32
    while (tcsetattr(STDIN_FILENO, TCSANOW, &original_) != 0 && errno == EINTR) {
    }
#endif
    active_ = false;
  }

 private:
#ifndef _WIN32
  termios original_{};
#endif
  bool active_ = false;
};

struct Options {
  std::string host;
  std::string port;
  std::string callsign;
  std::string password;
  std::string ca_file;
  std::string client_cert;
  std::string client_key;
  bool verbose = false;
  bool help = false;
  bool v3 = false;
  bool textmode = false;
  bool v1_credentials_overridden = false;
  bool password_overridden = false;
  bool connection_host_overridden = false;
  bool connection_port_overridden = false;
  bool callsign_overridden = false;
};

#ifdef _WIN32
bool validStandardHandle(HANDLE handle) {
  if (handle == nullptr || handle == INVALID_HANDLE_VALUE) return false;
  SetLastError(NO_ERROR);
  return GetFileType(handle) != FILE_TYPE_UNKNOWN || GetLastError() == NO_ERROR;
}

void attachOrAllocateConsole() {
  HANDLE saved_input = GetStdHandle(STD_INPUT_HANDLE);
  HANDLE saved_output = GetStdHandle(STD_OUTPUT_HANDLE);
  HANDLE saved_error = GetStdHandle(STD_ERROR_HANDLE);
  const bool had_input = validStandardHandle(saved_input);
  const bool had_output = validStandardHandle(saved_output);
  const bool had_error = validStandardHandle(saved_error);

  if (GetConsoleWindow() == nullptr &&
      !AttachConsole(ATTACH_PARENT_PROCESS)) {
    if (GetLastError() != ERROR_ACCESS_DENIED && !AllocConsole()) return;
  }

  if (had_input) SetStdHandle(STD_INPUT_HANDLE, saved_input);
  else SetStdHandle(STD_INPUT_HANDLE, CreateFileW(
      L"CONIN$", GENERIC_READ | GENERIC_WRITE,
      FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr));
  if (had_output) SetStdHandle(STD_OUTPUT_HANDLE, saved_output);
  else SetStdHandle(STD_OUTPUT_HANDLE, CreateFileW(
      L"CONOUT$", GENERIC_WRITE, FILE_SHARE_WRITE, nullptr,
      OPEN_EXISTING, 0, nullptr));
  if (had_error) SetStdHandle(STD_ERROR_HANDLE, saved_error);
  else SetStdHandle(STD_ERROR_HANDLE, CreateFileW(
      L"CONOUT$", GENERIC_WRITE, FILE_SHARE_WRITE, nullptr,
      OPEN_EXISTING, 0, nullptr));

  desktop_output_policy::bindMissingCrtStreamToHandle(
      stdin, GetStdHandle(STD_INPUT_HANDLE), "r");
  desktop_output_policy::bindMissingCrtStreamToHandle(
      stdout, GetStdHandle(STD_OUTPUT_HANDLE), "w");
  desktop_output_policy::bindMissingCrtStreamToHandle(
      stderr, GetStdHandle(STD_ERROR_HANDLE), "w");
  if (!had_input) std::freopen("CONIN$", "r", stdin);
  if (!had_output) std::freopen("CONOUT$", "w", stdout);
  if (!had_error) std::freopen("CONOUT$", "w", stderr);
  std::clearerr(stdin);
  std::clearerr(stdout);
  std::clearerr(stderr);
  std::cin.clear();
  std::cout.clear();
  std::cerr.clear();
  std::clog.clear();
}
#endif

void showFatalError(const std::string& message, bool gui_mode) {
#ifdef _WIN32
  if (gui_mode) {
    MessageBoxA(nullptr, message.c_str(), "SVXReflectorClient",
                MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
    return;
  }
#else
  if (gui_mode) {
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "SVXReflectorClient",
                             message.c_str(), nullptr);
    return;
  }
#endif
  std::cerr << message << '\n';
}

using DesktopPreferences = client_settings::DesktopPreferences;

#ifndef SVX_CLIENT_VERSION
#define SVX_CLIENT_VERSION "development"
#endif
#ifndef SVX_CLIENT_BUILD_NUMBER
#define SVX_CLIENT_BUILD_NUMBER "development"
#endif
constexpr const char* kClientApplicationVersion = SVX_CLIENT_VERSION;
constexpr const char* kClientBuildNumber = SVX_CLIENT_BUILD_NUMBER;

svx_filesystem::path desktopPreferencesPath() {
#ifdef _WIN32
  const char* app_data = std::getenv("APPDATA");
  if (app_data != nullptr && app_data[0] != '\0') {
    return svx_filesystem::path(app_data) / "SvxReflector" /
           "client-settings.ini";
  }
  const char* user_profile = std::getenv("USERPROFILE");
  if (user_profile != nullptr && user_profile[0] != '\0') {
    return svx_filesystem::path(user_profile) / "AppData" / "Roaming" /
           "SvxReflector" / "client-settings.ini";
  }
#else
  const char* home = std::getenv("HOME");
  if (home == nullptr || home[0] == '\0') {
    return {};
  }
#ifdef __APPLE__
  return svx_filesystem::path(home) / "Library" / "Application Support" /
         "SvxReflector" / "client-settings.ini";
#else
  const char* config_home = std::getenv("XDG_CONFIG_HOME");
  if (config_home != nullptr && config_home[0] != '\0') {
    return svx_filesystem::path(config_home) / "svxreflector-client" /
           "client-settings.ini";
  }
  return svx_filesystem::path(home) / ".config" / "svxreflector-client" /
         "client-settings.ini";
#endif
#endif
  return {};
}

#ifndef _WIN32
int openSettingsParentDirectory(const svx_filesystem::path& parent,
                                std::string& error) {
  if (!parent.is_absolute()) {
    error = "settings directory path is not absolute";
    return -1;
  }

  int directory = ::open("/", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  if (directory < 0) {
    error = std::strerror(errno);
    return -1;
  }
  for (const auto& component_path : parent) {
    const std::string component = component_path.string();
    if (component.empty() || component == "/" || component == ".") {
      continue;
    }
    if (component == "..") {
      (void)::close(directory);
      error = "settings directory path contains a parent traversal";
      return -1;
    }

    int next = ::openat(directory, component.c_str(),
                        O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (next < 0 && errno == ENOENT) {
      if (::mkdirat(directory, component.c_str(), S_IRWXU) != 0 &&
          errno != EEXIST) {
        const int saved_error = errno;
        (void)::close(directory);
        error = std::strerror(saved_error);
        return -1;
      }
      next = ::openat(directory, component.c_str(),
                      O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    }
    if (next < 0) {
      const int saved_error = errno;
      (void)::close(directory);
      error = std::strerror(saved_error);
      return -1;
    }
    (void)::close(directory);
    directory = next;
  }

  struct stat directory_status {};
  if (::fstat(directory, &directory_status) != 0) {
    const int saved_error = errno;
    (void)::close(directory);
    error = std::strerror(saved_error);
    return -1;
  }
  if (!S_ISDIR(directory_status.st_mode) ||
      directory_status.st_uid != ::geteuid()) {
    (void)::close(directory);
    error = "settings directory is not a directory owned by this user";
    return -1;
  }
  if (::fchmod(directory, S_IRWXU) != 0) {
    const int saved_error = errno;
    (void)::close(directory);
    error = std::strerror(saved_error);
    return -1;
  }
  return directory;
}

bool writeAllToFileDescriptor(int file, const std::string& contents,
                              std::string& error) {
  std::size_t offset = 0;
  while (offset < contents.size()) {
    const ssize_t written = ::write(file, contents.data() + offset,
                                    contents.size() - offset);
    if (written > 0) {
      offset += static_cast<std::size_t>(written);
      continue;
    }
    if (written < 0 && errno == EINTR) {
      continue;
    }
    error = written == 0 ? "settings file write made no progress"
                         : std::strerror(errno);
    return false;
  }
  return true;
}

bool writeDesktopPreferencesPosix(const svx_filesystem::path& path,
                                  const std::string& contents,
                                  std::string& error) {
  const std::string filename = path.filename().string();
  if (filename.empty() || filename == "." || filename == "..") {
    error = "invalid settings filename";
    return false;
  }
  const std::string temporary = filename + ".tmp";
  const int directory = openSettingsParentDirectory(path.parent_path(), error);
  if (directory < 0) {
    return false;
  }
  auto close_directory = [&]() { (void)::close(directory); };

  struct stat target_status {};
  if (::fstatat(directory, filename.c_str(), &target_status,
                AT_SYMLINK_NOFOLLOW) == 0) {
    if (!S_ISREG(target_status.st_mode) ||
        target_status.st_uid != ::geteuid()) {
      close_directory();
      error = "settings path is not a regular file owned by this user";
      return false;
    }
  } else if (errno != ENOENT) {
    const int saved_error = errno;
    close_directory();
    error = std::strerror(saved_error);
    return false;
  }

  struct stat temporary_status {};
  if (::fstatat(directory, temporary.c_str(), &temporary_status,
                AT_SYMLINK_NOFOLLOW) == 0) {
    if (!S_ISREG(temporary_status.st_mode) ||
        temporary_status.st_uid != ::geteuid() ||
        ::unlinkat(directory, temporary.c_str(), 0) != 0) {
      close_directory();
      error = "settings temporary path is not a removable regular file";
      return false;
    }
  } else if (errno != ENOENT) {
    const int saved_error = errno;
    close_directory();
    error = std::strerror(saved_error);
    return false;
  }

  const int file = ::openat(directory, temporary.c_str(),
                            O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC,
                            S_IRUSR | S_IWUSR);
  if (file < 0) {
    const int saved_error = errno;
    close_directory();
    error = std::strerror(saved_error);
    return false;
  }
  if (::fchmod(file, S_IRUSR | S_IWUSR) != 0) {
    const int saved_error = errno;
    (void)::close(file);
    (void)::unlinkat(directory, temporary.c_str(), 0);
    close_directory();
    error = std::strerror(saved_error);
    return false;
  }

  bool success = writeAllToFileDescriptor(file, contents, error);
  if (success && ::fsync(file) != 0) {
    error = std::strerror(errno);
    success = false;
  }
  if (::close(file) != 0 && success) {
    error = std::strerror(errno);
    success = false;
  }
  if (success) {
    struct stat latest_target_status {};
    if (::fstatat(directory, filename.c_str(), &latest_target_status,
                  AT_SYMLINK_NOFOLLOW) == 0) {
      if (!S_ISREG(latest_target_status.st_mode) ||
          latest_target_status.st_uid != ::geteuid()) {
        error = "settings path changed to a non-regular file";
        success = false;
      }
    } else if (errno != ENOENT) {
      error = std::strerror(errno);
      success = false;
    }
  }
  if (success &&
      ::renameat(directory, temporary.c_str(), directory, filename.c_str()) != 0) {
    error = std::strerror(errno);
    success = false;
  }
  if (!success) {
    (void)::unlinkat(directory, temporary.c_str(), 0);
  } else {
    (void)::fsync(directory);
  }
  close_directory();
  return success;
}
#endif

DesktopPreferences loadDesktopPreferences() {
  const svx_filesystem::path path = desktopPreferencesPath();
  if (path.empty()) {
    return {};
  }

#ifndef _WIN32
  const int file = ::open(path.c_str(),
                          O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
  if (file < 0) {
    return {};
  }
  struct stat status {};
  if (::fstat(file, &status) != 0 || !S_ISREG(status.st_mode) ||
      status.st_size < 0 ||
      static_cast<std::uintmax_t>(status.st_size) >
          client_settings::kMaxDesktopPreferencesBytes) {
    (void)::close(file);
    return {};
  }
  std::string contents;
  contents.reserve(static_cast<std::size_t>(status.st_size));
  char buffer[4096];
  for (;;) {
    const ssize_t received = ::read(file, buffer, sizeof(buffer));
    if (received > 0) {
      if (contents.size() + static_cast<std::size_t>(received) >
          client_settings::kMaxDesktopPreferencesBytes) {
        (void)::close(file);
        return {};
      }
      contents.append(buffer, static_cast<std::size_t>(received));
      continue;
    }
    if (received == 0) {
      break;
    }
    if (errno == EINTR) {
      continue;
    }
    (void)::close(file);
    return {};
  }
  (void)::close(file);
#else
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    return {};
  }
  std::string contents(client_settings::kMaxDesktopPreferencesBytes + 1, '\0');
  input.read(contents.data(), static_cast<std::streamsize>(contents.size()));
  if (input.gcount() >
      static_cast<std::streamsize>(client_settings::kMaxDesktopPreferencesBytes)) {
    return {};
  }
  contents.resize(static_cast<std::size_t>(input.gcount()));
#endif
  return client_settings::parseDesktopPreferences(contents);
}

bool saveDesktopPreferences(const DesktopPreferences& preferences,
                            std::string& error) {
  const svx_filesystem::path path = desktopPreferencesPath();
  if (path.empty()) {
    error = "could not determine the user's settings directory";
    return false;
  }
  DesktopPreferences persisted_preferences = preferences;
#if !defined(__APPLE__) && !defined(_WIN32)
  // Muilla alustoilla GUI-salasana säilyy vain istunnossa.
  for (client_settings::ServerProfile& profile :
       persisted_preferences.server_profiles) {
    profile.password.clear();
  }
#endif
  const std::string contents =
      client_settings::serializeDesktopPreferences(persisted_preferences);
  if (contents.size() > client_settings::kMaxDesktopPreferencesBytes) {
    error = "settings exceed the maximum supported size";
    return false;
  }

#ifdef _WIN32
  std::error_code filesystem_error;
  svx_filesystem::create_directories(path.parent_path(), filesystem_error);
  if (filesystem_error) {
    error = filesystem_error.message();
    return false;
  }
  svx_filesystem::path temporary_path = path;
  temporary_path += ".tmp";
  {
    std::ofstream output(temporary_path, std::ios::binary | std::ios::trunc);
    if (!output) {
      error = "could not open the settings file for writing";
      return false;
    }
    output.write(contents.data(), static_cast<std::streamsize>(contents.size()));
    output.flush();
    if (!output) {
      error = "could not write the settings file";
      output.close();
      std::error_code ignored;
      svx_filesystem::remove(temporary_path, ignored);
      return false;
    }
  }
  filesystem_error.clear();
  svx_filesystem::rename(temporary_path, path, filesystem_error);
  if (filesystem_error) {
    std::error_code ignored;
    svx_filesystem::remove(path, ignored);
    filesystem_error.clear();
    svx_filesystem::rename(temporary_path, path, filesystem_error);
  }
  if (filesystem_error) {
    error = filesystem_error.message();
    std::error_code ignored;
    svx_filesystem::remove(temporary_path, ignored);
    return false;
  }
  return true;
#else
  return writeDesktopPreferencesPosix(path, contents, error);
#endif
}

void persistDesktopPreferences(const DesktopPreferences& preferences) {
  std::string error;
  if (!saveDesktopPreferences(preferences, error)) {
    std::cerr << "Could not save desktop settings: " << error << '\n';
  }
}

bool hasImmediateGuiChange(const SimpleGuiEvents& events) {
  return events.visual_change || events.connection_toggle_requested || !events.ptt_actions.empty() ||
         events.settings_opened || events.settings_applied ||
         events.audio_levels_changed || events.ptt_key_changed ||
         events.language_changed || events.server_profiles_changed ||
         events.tx_tone_changed || events.ptt_timers_changed ||
         events.auto_reconnect_changed || events.history_recording_changed ||
         events.history_limit_changed || events.history_playback_speed_changed ||
         events.history_clear_requested || events.playback_mute_changed;
}

void rememberPlaybackMute(const SimpleGuiEvents& events,
                          DesktopPreferences& preferences,
                          voice_history::Service* history_service) {
  if (!events.playback_mute_changed) return;
  preferences.playback_muted = events.playback_muted;
  try { playback_mute_detail::apply(preferences.playback_muted, history_service,
                                    static_cast<AudioOutputBackend*>(nullptr)); }
  catch (...) {}
  persistDesktopPreferences(preferences);
}

void rememberDesktopLanguage(const SimpleGuiEvents& events,
                             DesktopPreferences& preferences) {
  if (!events.language_changed) {
    return;
  }
  preferences.language =
      client_settings::normalizeLanguageCode(events.language);
  persistDesktopPreferences(preferences);
}

struct ClientCredentials {
  std::string callsign;
  std::string certificate_file;
  std::string private_key_file;
};

struct ReconnectRequested {
  SimpleGuiSettings settings;
};

void validateGuiSettings(const SimpleGuiSettings& settings) {
  if (settings.server.find_first_not_of(" \t\r\n") == std::string::npos) {
    throw std::runtime_error("Server address cannot be empty");
  }
  if (settings.username.find_first_not_of(" \t\r\n") == std::string::npos) {
    throw std::runtime_error("Username/callsign cannot be empty");
  }
  if (settings.port.empty() ||
      !std::all_of(settings.port.begin(), settings.port.end(),
                   [](char character) {
                     return character >= '0' && character <= '9';
                   })) {
    throw std::runtime_error("Port must be a number from 1 to 65535");
  }
  errno = 0;
  char* end = nullptr;
  const long port = std::strtol(settings.port.c_str(), &end, 10);
  if (errno != 0 || end == settings.port.c_str() || *end != '\0' ||
      port < 1 || port > 65535) {
    throw std::runtime_error("Port must be a number from 1 to 65535");
  }
}


std::string passwordForIdentity(const Options& options,
                                const DesktopPreferences& preferences,
                                const std::string& username) {
  return client_settings::resolveServerProfilePassword(
      preferences, options.host, options.port, username,
      preferences.active_server_profile_name, options.password,
      options.password_overridden);
}

void rememberServerProfiles(const SimpleGuiEvents& events,
                            DesktopPreferences& preferences,
                            SimpleGui* gui) {
  if (!events.server_profiles_changed) {
    return;
  }
  std::vector<client_settings::ServerProfile> profiles;
  profiles.reserve(std::min(events.server_profiles.size(),
                            client_settings::kMaxServerProfiles));
  for (client_settings::ServerProfile profile : events.server_profiles) {
    if (profiles.size() >= client_settings::kMaxServerProfiles) {
      break;
    }
    if (client_settings::normalizeServerProfile(profile)) {
      profiles.push_back(std::move(profile));
    }
  }
  preferences.server_profiles = std::move(profiles);
  const bool active_profile_still_exists = std::any_of(
      preferences.server_profiles.begin(), preferences.server_profiles.end(),
      [&](const client_settings::ServerProfile& profile) {
        return profile.name == preferences.active_server_profile_name;
      });
  if (!active_profile_still_exists) {
    preferences.active_server_profile_name.clear();
  }
  if (gui != nullptr) {
    gui->setServerProfiles(preferences.server_profiles);
  }
  persistDesktopPreferences(preferences);
}

class Logger {
 public:
  explicit Logger(bool verbose) : verbose_(verbose) {}

  void debug(const std::string& message) const {
    if (verbose_) {
      std::cout << "[debug] " << message << '\n';
      std::cout.flush();
    }
  }

 private:
  bool verbose_;
};

void printTxStatus(bool transmitting, const std::string& message) {
  const char* terminal = std::getenv("TERM");
  const bool color_enabled = socket_compat::consoleOutputIsInteractive() &&
                             std::getenv("NO_COLOR") == nullptr &&
                             (terminal == nullptr || std::string(terminal) != "dumb");
  if (color_enabled) {
    std::cout << (transmitting ? "\033[31m" : "\033[32m");
  }
  std::cout << message;
  if (color_enabled) {
    std::cout << "\033[0m";
  }
  std::cout << '\n' << std::flush;
}

void printUsage(const char* program) {
  const std::string executable = svx_filesystem::path(program).filename().string();
  std::cout << "Usage: " << executable << " [OPTIONS]\n\n"
            << "Connection:\n"
            << "  --connect HOST[:PORT]   Reflector endpoint (required).\n"
            << "  --host HOST[:PORT]      Alias for --connect.\n"
            << "  --port PORT             Port when not included in --connect.\n"
            << "  Do not combine HOST:PORT with --port.\n"
            << "  IPv6 inline form: [ADDRESS]:PORT (e.g. [::1]:5300).\n\n"
            << "V1 identity and authentication:\n"
            << "  --user CALLSIGN         Select one identity.\n"
            << "  --callsign CALLSIGN     Alias for --user.\n"
            << "  CALLSIGNS ARE OFTEN WRITTEN IN UPPERCASE (e.g. N0CALL).\n"
            << "  --password PASSWORD     Password for the identity (required for V1).\n"
            << "  Credential options are V1-only and cannot be used with --v3.\n\n"
            << "Audio and controls:\n"
            << "  Opens the touch-friendly GUI by default; click/tap or Space toggles TX.\n"
            << "  GUI: press q/Q or Escape to disconnect.\n"
            << "  --textmode/--console: terminal mode; Space toggles TX, q/Q exits.\n"
            << "  Space is a toggle, not hold-to-talk.\n\n"
            << "Other options:\n"
            << "  --textmode, --console  Disable the GUI and run in the terminal.\n"
            << "  --verbose, -v           Show protocol and RX/TX audio diagnostics.\n"
            << "  --v3                    Opt in to V3 TLS (requires --ca, --cert and --key).\n"
            << "                          V3 currently has no audio or PTT.\n"
            << "  --help, -h              Show this help.\n";
}

struct ParsedEndpoint {
  std::string host;
  std::string port;
};

ParsedEndpoint parseConnectEndpoint(const std::string& value) {
  const auto validate_port = [](const std::string& port) {
    if (port.empty() ||
        !std::all_of(port.begin(), port.end(),
                     [](char c) { return c >= '0' && c <= '9'; })) {
      throw std::runtime_error("Port in --connect must be numeric");
    }
    unsigned int numeric_port = 0;
    for (const char c : port) {
      numeric_port = numeric_port * 10 + static_cast<unsigned int>(c - '0');
      if (numeric_port > 65535) {
        throw std::runtime_error("Port in --connect must be between 1 and 65535");
      }
    }
    if (numeric_port == 0) {
      throw std::runtime_error("Port in --connect must be between 1 and 65535");
    }
    return port;
  };

  if (value.empty()) {
    throw std::runtime_error("Empty --connect endpoint");
  }
  if (value.front() == '[') {
    const size_t closing_bracket = value.find(']');
    if (closing_bracket == std::string::npos || closing_bracket == 1) {
      throw std::runtime_error("Invalid bracketed address in --connect");
    }
    const std::string host = value.substr(1, closing_bracket - 1);
    const std::string suffix = value.substr(closing_bracket + 1);
    if (suffix.empty()) {
      return {host, {}};
    }
    if (suffix.front() != ':' || suffix.size() == 1) {
      throw std::runtime_error("Expected [IPv6-address]:PORT in --connect");
    }
    return {host, validate_port(suffix.substr(1))};
  }

  const size_t colon = value.find(':');
  if (colon != std::string::npos && value.find(':', colon + 1) == std::string::npos) {
    if (colon == 0 || colon + 1 == value.size()) {
      throw std::runtime_error("Expected HOST:PORT in --connect");
    }
    return {value.substr(0, colon), validate_port(value.substr(colon + 1))};
  }
  return {value, {}};
}

Options parseOptions(int argc, char** argv) {
  Options options;
  std::string connect_value;
  bool connect_overridden = false;
  bool port_overridden = false;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--help" || arg == "-h") {
      options.help = true;
      return options;
    }
    if (arg == "--verbose" || arg == "-v") {
      options.verbose = true;
      continue;
    }
    if (arg == "--v3") {
      options.v3 = true;
      continue;
    }
    if (arg == "--textmode" || arg == "--console") {
      options.textmode = true;
      continue;
    }
    const bool takes_value = arg == "--connect" || arg == "--host" ||
                             arg == "--port" || arg == "--user" ||
                             arg == "--callsign" || arg == "--password" ||
                             arg == "--ca" ||
                             arg == "--cert" || arg == "--key";
    if (!takes_value) {
      throw std::runtime_error("Unknown option: " + arg);
    }
    if (i + 1 >= argc || argv[i + 1][0] == '-') {
      throw std::runtime_error("Missing value for " + arg);
    }
    const std::string value = argv[++i];
    if (value.empty()) {
      throw std::runtime_error("Empty value for " + arg);
    }
    if (arg == "--connect" || arg == "--host") {
      connect_value = value;
      connect_overridden = true;
    } else if (arg == "--port") {
      options.port = value;
      port_overridden = true;
    } else if (arg == "--user" || arg == "--callsign") {
      options.callsign = client_settings::uppercaseUsername(value);
      options.callsign_overridden = true;
      options.v1_credentials_overridden = true;
    } else if (arg == "--password") {
      options.password = value;
      options.password_overridden = true;
      options.v1_credentials_overridden = true;
    } else if (arg == "--ca") {
      options.ca_file = value;
    } else if (arg == "--cert") {
      options.client_cert = value;
    } else if (arg == "--key") {
      options.client_key = value;
    }
  }
  if (connect_overridden) {
    const ParsedEndpoint endpoint = parseConnectEndpoint(connect_value);
    options.connection_host_overridden = true;
    options.host = endpoint.host;
    if (!endpoint.port.empty()) {
      if (port_overridden) {
        throw std::runtime_error(
            "Specify the port either in --connect HOST:PORT or with --port, not both");
      }
      options.port = endpoint.port;
      options.connection_port_overridden = true;
    }
  }
  if (port_overridden) {
    options.connection_port_overridden = true;
  }
  if (options.v3) {
    if (options.v1_credentials_overridden) {
      throw std::runtime_error("--user/--callsign and --password are only available with V1");
    }
    if (options.ca_file.empty() || options.client_cert.empty() ||
        options.client_key.empty()) {
      throw std::runtime_error("--v3 requires --ca, --cert and --key");
    }
  }
  return options;
}

std::string opensslError(const std::string& prefix) {
  const unsigned long code = ERR_get_error();
  if (code == 0) {
    return prefix;
  }
  char buffer[256]{};
  ERR_error_string_n(code, buffer, sizeof(buffer));
  return prefix + ": " + buffer;
}

std::string readFile(const std::string& path) {
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    throw std::runtime_error("Could not open CA bundle file: " + path);
  }
  const std::istreambuf_iterator<char> begin(input);
  const std::istreambuf_iterator<char> end;
  std::string contents(begin, end);
  if (input.bad()) {
    throw std::runtime_error("Could not read CA bundle file: " + path);
  }
  return contents;
}

std::string certificateCommonName(const std::string& certificate_file) {
  BIO* raw_bio = BIO_new_file(certificate_file.c_str(), "r");
  if (raw_bio == nullptr) {
    throw std::runtime_error(opensslError("Could not open client certificate"));
  }
  const auto free_bio = [](BIO* bio) { BIO_free(bio); };
  std::unique_ptr<BIO, decltype(free_bio)> bio(raw_bio, free_bio);

  X509* raw_certificate = PEM_read_bio_X509(bio.get(), nullptr, nullptr, nullptr);
  if (raw_certificate == nullptr) {
    throw std::runtime_error(opensslError("Could not parse client certificate"));
  }
  const auto free_certificate = [](X509* certificate) { X509_free(certificate); };
  std::unique_ptr<X509, decltype(free_certificate)> certificate(raw_certificate,
                                                                  free_certificate);

  std::array<char, 256> common_name{};
  const int length = X509_NAME_get_text_by_NID(
      X509_get_subject_name(certificate.get()), NID_commonName,
      common_name.data(), static_cast<int>(common_name.size()));
  if (length <= 0 || static_cast<size_t>(length) >= common_name.size()) {
    throw std::runtime_error("Client certificate has no usable common name");
  }
  return std::string(common_name.data(), static_cast<size_t>(length));
}

std::string suffixedIdentityPath(const std::string& path,
                                 const std::string& callsign,
                                 const std::string& suffix) {
  const svx_filesystem::path source(path);
  std::string filename = source.filename().string();
  if (filename.compare(0, callsign.size(), callsign) != 0) {
    return {};
  }
  if (filename.size() > callsign.size()) {
    const char separator = filename[callsign.size()];
    if (separator != '.' && separator != '-' && separator != '_') {
      return {};
    }
  }
  filename.insert(callsign.size(), suffix);
  return (source.parent_path() / filename).string();
}

std::string callsignFromCertificatePath(const std::string& certificate_file) {
  const std::string filename =
      svx_filesystem::path(certificate_file).filename().string();
  constexpr char chain_suffix[] = "-chain.pem";
  const size_t chain_suffix_length = sizeof(chain_suffix) - 1;
  if (filename.size() > chain_suffix_length &&
      filename.compare(filename.size() - chain_suffix_length,
                       chain_suffix_length, chain_suffix) == 0) {
    return filename.substr(0, filename.size() - chain_suffix_length);
  }
  if (svx_filesystem::path(filename).extension() == ".pem") {
    return svx_filesystem::path(filename).stem().string();
  }
  return {};
}

std::vector<ClientCredentials> makeCredentialAttempts(const Options& options) {
  std::string callsign;
  try {
    callsign = certificateCommonName(options.client_cert);
  } catch (const std::exception&) {
    callsign = callsignFromCertificatePath(options.client_cert);
    if (callsign.empty()) {
      throw;
    }
  }
  std::vector<ClientCredentials> attempts;
  attempts.push_back({callsign, options.client_cert, options.client_key});
  for (const char* suffix : {"1", "2"}) {
    attempts.push_back({callsign + suffix,
                        suffixedIdentityPath(options.client_cert, callsign, suffix),
                        suffixedIdentityPath(options.client_key, callsign, suffix)});
  }
  return attempts;
}

bool fileExists(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  return file.good();
}

class TcpSocket {
 public:
  explicit TcpSocket(const std::string& host, const std::string& port,
                     const Logger& logger) {
    logger.debug("Preparing reflector endpoint " + host + ":" + port);
    const auto connect_deadline = SteadyClock::now() + kTcpConnectTimeout;
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    in_addr ipv4_address{};
    in6_addr ipv6_address{};
    if (socket_compat::parseNumericAddress(AF_INET, host.c_str(), &ipv4_address) == 1 ||
        socket_compat::parseNumericAddress(AF_INET6, host.c_str(), &ipv6_address) == 1) {
      hints.ai_flags |= AI_NUMERICHOST;
    }
    addrinfo* results = nullptr;
    const int status = getaddrinfo(host.c_str(), port.c_str(), &hints, &results);
    if (status != 0) {
      throw std::runtime_error("Could not resolve host: " +
                               socket_compat::addressResolutionError(status));
    }

    std::string last_error;
    for (addrinfo* result = results; result != nullptr; result = result->ai_next) {
      if (SteadyClock::now() >= connect_deadline) {
        last_error = "TCP connect timed out";
        break;
      }
      logger.debug("Trying a resolved TCP endpoint for " + host + ":" + port);
      const SocketHandle candidate = socket(result->ai_family, result->ai_socktype,
                                             result->ai_protocol);
      if (candidate == socket_compat::kInvalidSocket) {
        last_error = socket_compat::lastErrorMessage();
        logger.debug("Could not create TCP socket: " + last_error);
        continue;
      }

      std::string nonblocking_error;
      if (!socket_compat::setNonBlocking(candidate, nonblocking_error)) {
        last_error = "could not make TCP socket nonblocking: " + nonblocking_error;
        socket_compat::close(candidate);
        continue;
      }

      bool connected = false;
      if (connect(candidate, result->ai_addr,
                  static_cast<SocketLength>(result->ai_addrlen)) == 0) {
        connected = true;
      } else {
        const int connect_error = socket_compat::lastErrorCode();
        if (!isConnectInProgress(connect_error)) {
          last_error = socket_compat::errorMessage(connect_error);
        } else {
          for (;;) {
            const auto now = SteadyClock::now();
            if (now >= connect_deadline) {
              last_error = "TCP connect timed out";
              break;
            }
            const auto remaining =
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    connect_deadline - now);
            const int timeout_ms = static_cast<int>(std::max<std::int64_t>(
                1, std::min<std::int64_t>(remaining.count(), INT_MAX)));
            SocketPollDescriptor descriptor{};
            descriptor.fd = candidate;
            descriptor.events = POLLOUT;
            const int poll_result = socket_compat::poll(&descriptor, 1, timeout_ms);
            if (poll_result == 0) {
              last_error = "TCP connect timed out";
              break;
            }
            if (poll_result < 0) {
              const int poll_error = socket_compat::lastErrorCode();
              if (socket_compat::isInterrupted(poll_error)) {
                continue;
              }
              last_error = "TCP connect poll failed: " +
                           socket_compat::errorMessage(poll_error);
              break;
            }
            if ((descriptor.revents & POLLNVAL) != 0) {
              last_error = "TCP connect poll reported an invalid descriptor";
              break;
            }

            int pending_error = 0;
            if (socketError(candidate, pending_error) < 0) {
              last_error = "could not read TCP connect status: " +
                           socket_compat::lastErrorMessage();
            } else if (pending_error == 0) {
              connected = true;
            } else {
              last_error = socket_compat::errorMessage(pending_error);
            }
            break;
          }
        }
      }

      if (connected) {
        std::string blocking_error;
        if (!setSocketBlocking(candidate, true, blocking_error)) {
          last_error = "could not restore blocking TCP mode: " + blocking_error;
          connected = false;
        }
      }
      if (connected) {
        socket_compat::setTimeout(candidate, SO_RCVTIMEO, 15000);
        socket_compat::setTimeout(candidate, SO_SNDTIMEO, 15000);
        SocketLength peer_length = static_cast<SocketLength>(sizeof(peer_address_));
        if (getpeername(candidate, reinterpret_cast<sockaddr*>(&peer_address_),
                        &peer_length) == 0) {
          fd_ = candidate;
          peer_address_length_ = peer_length;
          break;
        }
        last_error = socket_compat::lastErrorMessage();
        logger.debug("TCP connected but could not read peer address: " + last_error);
      } else {
        logger.debug("TCP connect failed: " + last_error);
      }
      socket_compat::close(candidate);
    }
    freeaddrinfo(results);
    if (fd_ == socket_compat::kInvalidSocket) {
      std::string message = "Could not connect to " + host + ":" + port;
      if (!last_error.empty()) {
        message += ": " + last_error;
      }
      throw std::runtime_error(message);
    }
  }

  ~TcpSocket() {
    if (fd_ != socket_compat::kInvalidSocket) {
      socket_compat::close(fd_);
    }
  }

  SocketHandle fd() const { return fd_; }
  const sockaddr* peerAddress() const {
    return reinterpret_cast<const sockaddr*>(&peer_address_);
  }
  SocketLength peerAddressLength() const { return peer_address_length_; }

 private:
  SocketHandle fd_ = socket_compat::kInvalidSocket;
  sockaddr_storage peer_address_{};
  SocketLength peer_address_length_ = 0;
};

class UdpSocket {
 public:
  explicit UdpSocket(const TcpSocket& tcp_socket, const Logger& logger) {
    const SocketHandle candidate =
        socket(tcp_socket.peerAddress()->sa_family, SOCK_DGRAM, 0);
    if (candidate == socket_compat::kInvalidSocket) {
      throw std::runtime_error("Could not create UDP socket for the TCP peer: " +
                               socket_compat::lastErrorMessage());
    }
    if (connect(candidate, tcp_socket.peerAddress(),
                tcp_socket.peerAddressLength()) != 0) {
      const std::string error = socket_compat::lastErrorMessage();
      socket_compat::close(candidate);
      throw std::runtime_error("Could not connect UDP socket to the TCP peer: " +
                               error);
    }
    fd_ = candidate;
    logger.debug("UDP socket connected to the successful TCP peer address");
  }

  ~UdpSocket() {
    if (fd_ != socket_compat::kInvalidSocket) {
      socket_compat::close(fd_);
    }
  }

  SocketHandle fd() const { return fd_; }

  void send(const std::vector<uint8_t>& datagram) const {
    const SocketIoResult sent =
        socket_compat::send(fd_, datagram.data(), datagram.size());
    if (sent < 0 || static_cast<size_t>(sent) != datagram.size()) {
      throw std::runtime_error("UDP send failed: " +
                               socket_compat::lastErrorMessage());
    }
  }

  std::vector<uint8_t> receive() const {
    std::array<uint8_t, 8192> buffer{};
    const SocketIoResult received =
        socket_compat::receive(fd_, buffer.data(), buffer.size());
    if (received < 0) {
      const int error = socket_compat::lastErrorCode();
      if (socket_compat::isInterrupted(error) ||
          socket_compat::isWouldBlock(error)) {
        return {};
      }
      throw std::runtime_error("UDP receive failed: " +
                               socket_compat::errorMessage(error));
    }
    return std::vector<uint8_t>(buffer.begin(),
                                buffer.begin() + static_cast<size_t>(received));
  }

 private:
  SocketHandle fd_ = socket_compat::kInvalidSocket;
};

void writeAll(SocketHandle fd, SSL* ssl, const uint8_t* data, size_t size,
              const SteadyClock::time_point* deadline = nullptr) {
  size_t offset = 0;
  while (offset < size) {
    int written = 0;
    if (ssl != nullptr) {
      const size_t remaining = size - offset;
      const int amount = static_cast<int>(remaining > 16384 ? 16384 : remaining);
      written = SSL_write(ssl, data + offset, amount);
      if (written <= 0) {
        throw std::runtime_error(opensslError("TLS write failed"));
      }
    } else {
      if (deadline != nullptr) {
        waitForSocketUntil(fd, POLLOUT, *deadline);
      }
      const SocketIoResult result =
          socket_compat::send(fd, data + offset, size - offset);
      if (result <= 0) {
        const int error = socket_compat::lastErrorCode();
        if (deadline != nullptr &&
            (socket_compat::isInterrupted(error) ||
             socket_compat::isWouldBlock(error))) {
          continue;
        }
        throw std::runtime_error("TCP write failed: " +
                                 socket_compat::errorMessage(error));
      }
      written = static_cast<int>(result);
    }
    offset += static_cast<size_t>(written);
  }
}

void readExact(SocketHandle fd, SSL* ssl, uint8_t* data, size_t size,
               const SteadyClock::time_point* deadline = nullptr) {
  size_t offset = 0;
  while (offset < size) {
    int received = 0;
    if (ssl != nullptr) {
      const size_t remaining = size - offset;
      const int amount = static_cast<int>(remaining > 16384 ? 16384 : remaining);
      received = SSL_read(ssl, data + offset, amount);
      if (received <= 0) {
        const int ssl_error = SSL_get_error(ssl, received);
        if (ssl_error == SSL_ERROR_ZERO_RETURN) {
          throw std::runtime_error("Reflector closed the TLS connection");
        }
        throw std::runtime_error(opensslError("TLS read failed"));
      }
    } else {
      if (deadline != nullptr) {
        waitForSocketUntil(fd, POLLIN, *deadline);
      }
      const SocketIoResult result =
          socket_compat::receive(fd, data + offset, size - offset);
      if (result == 0) {
        throw std::runtime_error("Reflector closed the TCP connection");
      }
      if (result < 0) {
        const int error = socket_compat::lastErrorCode();
        if (deadline != nullptr &&
            (socket_compat::isInterrupted(error) ||
             socket_compat::isWouldBlock(error))) {
          continue;
        }
        throw std::runtime_error("TCP read failed: " +
                                 socket_compat::errorMessage(error));
      }
      received = static_cast<int>(result);
    }
    offset += static_cast<size_t>(received);
  }
}


void sendFrame(SocketHandle fd, SSL* ssl, const std::vector<uint8_t>& payload,
               const Logger& logger,
               const SteadyClock::time_point* deadline = nullptr) {
  if (payload.empty() || payload.size() > 65536) {
    throw std::runtime_error("Invalid outgoing frame size");
  }
  logger.debug(std::string("Sending ") + (ssl == nullptr ? "plain TCP " : "TLS ") +
               "frame: " + frameDescription(payload));
  const uint32_t size = static_cast<uint32_t>(payload.size());
  const uint8_t prefix[] = {
      static_cast<uint8_t>((size >> 24) & 0xff),
      static_cast<uint8_t>((size >> 16) & 0xff),
      static_cast<uint8_t>((size >> 8) & 0xff),
      static_cast<uint8_t>(size & 0xff),
  };
  writeAll(fd, ssl, prefix, sizeof(prefix), deadline);
  writeAll(fd, ssl, payload.data(), payload.size(), deadline);
}

std::vector<uint8_t> receiveFrame(
    SocketHandle fd, SSL* ssl, const Logger& logger,
    const SteadyClock::time_point* deadline = nullptr) {
  uint8_t prefix[4]{};
  readExact(fd, ssl, prefix, sizeof(prefix), deadline);
  const uint32_t size = (static_cast<uint32_t>(prefix[0]) << 24) |
                        (static_cast<uint32_t>(prefix[1]) << 16) |
                        (static_cast<uint32_t>(prefix[2]) << 8) |
                        static_cast<uint32_t>(prefix[3]);
  if (size < 2 || size > 65536) {
    throw std::runtime_error("Reflector sent an invalid frame length");
  }
  std::vector<uint8_t> payload(size);
  readExact(fd, ssl, payload.data(), payload.size(), deadline);
  logger.debug(std::string("Received ") + (ssl == nullptr ? "plain TCP " : "TLS ") +
               "frame: " + frameDescription(payload));
  return payload;
}

std::string errorMessage(const std::vector<uint8_t>& payload) {
  if (payload.size() < 4) {
    return "malformed error message";
  }
  const size_t size = (static_cast<size_t>(payload[2]) << 8) | payload[3];
  if (size > payload.size() - 4) {
    return "malformed error message";
  }
  return std::string(payload.begin() + 4, payload.begin() + 4 + size);
}


std::vector<uint8_t> makeV1AuthResponse(
    const std::string& callsign, const std::string& password,
    const std::vector<uint8_t>& challenge) {
  if (challenge.size() != 20) {
    throw std::runtime_error("Reflector sent an invalid V1 authentication challenge");
  }

  EVP_MAC* raw_mac = EVP_MAC_fetch(nullptr, "HMAC", nullptr);
  if (raw_mac == nullptr) {
    throw std::runtime_error(opensslError("Could not create HMAC implementation"));
  }
  const auto free_mac = [](EVP_MAC* mac) { EVP_MAC_free(mac); };
  std::unique_ptr<EVP_MAC, decltype(free_mac)> mac(raw_mac, free_mac);

  EVP_MAC_CTX* raw_context = EVP_MAC_CTX_new(mac.get());
  if (raw_context == nullptr) {
    throw std::runtime_error(opensslError("Could not create HMAC context"));
  }
  const auto free_context = [](EVP_MAC_CTX* context) { EVP_MAC_CTX_free(context); };
  std::unique_ptr<EVP_MAC_CTX, decltype(free_context)> context(raw_context,
                                                               free_context);

  char digest_name[] = "SHA1";
  OSSL_PARAM parameters[] = {
      OSSL_PARAM_construct_utf8_string(OSSL_MAC_PARAM_DIGEST, digest_name, 0),
      OSSL_PARAM_construct_end(),
  };
  const auto* key = reinterpret_cast<const unsigned char*>(password.data());
  if (EVP_MAC_init(context.get(), key, password.size(), parameters) != 1 ||
      EVP_MAC_update(context.get(), challenge.data(), challenge.size()) != 1) {
    throw std::runtime_error(opensslError("Could not calculate V1 authentication response"));
  }

  std::vector<uint8_t> digest(EVP_MAX_MD_SIZE);
  size_t digest_size = 0;
  if (EVP_MAC_final(context.get(), digest.data(), &digest_size, digest.size()) != 1 ||
      digest_size != 20) {
    throw std::runtime_error(opensslError("Could not finalize V1 authentication response"));
  }
  digest.resize(digest_size);

  return svx::protocol::makeV1AuthResponseMessage(callsign, digest);
}

std::vector<uint8_t> makeLegacyUdpHeartbeat(uint16_t client_id,
                                            uint16_t sequence) {
  return svx::protocol::makeV1UdpHeartbeatMessage(client_id, sequence);
}


void verifyCAInfo(const std::vector<uint8_t>& payload,
                  const std::string& ca_bundle, const Logger& logger) {
  MessageReader reader(payload);
  const uint16_t advertised_size = reader.readU16();
  const auto advertised_digest = reader.readByteVector();
  if (reader.remaining() != 0) {
    throw std::runtime_error("Reflector sent unexpected trailing CA information");
  }
  if (advertised_digest.size() != 32) {
    throw std::runtime_error("Reflector sent an invalid CA bundle SHA-256 digest");
  }
  if (advertised_size != ca_bundle.size()) {
    throw std::runtime_error("Local CA bundle size does not match reflector CA information");
  }

  std::vector<uint8_t> local_digest(EVP_MAX_MD_SIZE);
  unsigned int digest_size = 0;
  if (EVP_Digest(ca_bundle.data(), ca_bundle.size(), local_digest.data(),
                 &digest_size, EVP_sha256(), nullptr) != 1) {
    throw std::runtime_error(opensslError("Could not calculate local CA bundle SHA-256"));
  }
  local_digest.resize(digest_size);
  if (local_digest != advertised_digest) {
    throw std::runtime_error("Local CA bundle SHA-256 does not match reflector CA information");
  }
  logger.debug("Reflector CA bundle size and SHA-256 match the supplied CA file");
}


std::vector<uint8_t> makeUdpNonce(const std::vector<uint8_t>& iv_rand,
                                  uint16_t client_id, uint32_t counter) {
  if (iv_rand.size() != kUdpIvRandLength) {
    throw std::runtime_error("Invalid UDP IV random component length");
  }
  std::vector<uint8_t> nonce = iv_rand;
  appendU16(nonce, client_id);
  appendU32(nonce, counter);
  if (nonce.size() != kUdpIvLength) {
    throw std::runtime_error("Invalid UDP nonce length");
  }
  return nonce;
}

std::vector<uint8_t> encryptUdpDatagram(const std::vector<uint8_t>& key,
                                        const std::vector<uint8_t>& iv_rand,
                                        uint16_t client_id, uint32_t counter,
                                        const std::vector<uint8_t>& aad,
                                        const std::vector<uint8_t>& plaintext) {
  if (key.size() != kUdpKeyLength || aad.empty() ||
      aad.size() > static_cast<size_t>(INT_MAX) ||
      plaintext.size() > static_cast<size_t>(INT_MAX)) {
    throw std::runtime_error("Invalid UDP encryption input");
  }
  const auto nonce = makeUdpNonce(iv_rand, client_id, counter);
  EVP_CIPHER_CTX* raw_context = EVP_CIPHER_CTX_new();
  if (raw_context == nullptr) {
    throw std::runtime_error(opensslError("Could not create UDP cipher context"));
  }
  const auto free_context = [](EVP_CIPHER_CTX* context) {
    EVP_CIPHER_CTX_free(context);
  };
  std::unique_ptr<EVP_CIPHER_CTX, decltype(free_context)> context(raw_context,
                                                                 free_context);

  int length = 0;
  if (EVP_EncryptInit_ex(context.get(), EVP_aes_128_gcm(), nullptr, nullptr,
                         nullptr) != 1 ||
      EVP_CIPHER_CTX_ctrl(context.get(), EVP_CTRL_GCM_SET_IVLEN,
                          static_cast<int>(nonce.size()), nullptr) != 1 ||
      EVP_EncryptInit_ex(context.get(), nullptr, nullptr, key.data(),
                         nonce.data()) != 1 ||
      EVP_EncryptUpdate(context.get(), nullptr, &length, aad.data(),
                        static_cast<int>(aad.size())) != 1) {
    throw std::runtime_error(opensslError("Could not initialize UDP encryption"));
  }

  std::vector<uint8_t> ciphertext(plaintext.size() + EVP_MAX_BLOCK_LENGTH);
  int ciphertext_length = 0;
  if (EVP_EncryptUpdate(context.get(), ciphertext.data(), &ciphertext_length,
                        plaintext.data(), static_cast<int>(plaintext.size())) != 1) {
    throw std::runtime_error(opensslError("Could not encrypt UDP heartbeat"));
  }
  int final_length = 0;
  if (EVP_EncryptFinal_ex(context.get(), ciphertext.data() + ciphertext_length,
                          &final_length) != 1) {
    throw std::runtime_error(opensslError("Could not finalize UDP encryption"));
  }
  ciphertext.resize(static_cast<size_t>(ciphertext_length + final_length));

  std::array<uint8_t, kUdpTagLength> tag{};
  if (EVP_CIPHER_CTX_ctrl(context.get(), EVP_CTRL_GCM_GET_TAG,
                          static_cast<int>(tag.size()), tag.data()) != 1) {
    throw std::runtime_error(opensslError("Could not retrieve UDP authentication tag"));
  }

  std::vector<uint8_t> datagram;
  datagram.reserve(aad.size() + tag.size() + ciphertext.size());
  datagram.insert(datagram.end(), aad.begin(), aad.end());
  datagram.insert(datagram.end(), tag.begin(), tag.end());
  datagram.insert(datagram.end(), ciphertext.begin(), ciphertext.end());
  return datagram;
}

bool decryptUdpDatagram(const std::vector<uint8_t>& datagram,
                        const std::vector<uint8_t>& key,
                        const std::vector<uint8_t>& iv_rand,
                        std::vector<uint8_t>& plaintext,
                        uint32_t& counter) {
  if (datagram.size() < kUdpAadLength + kUdpTagLength + 2 ||
      key.size() != kUdpKeyLength) {
    return false;
  }
  counter = (static_cast<uint32_t>(datagram[0]) << 24) |
            (static_cast<uint32_t>(datagram[1]) << 16) |
            (static_cast<uint32_t>(datagram[2]) << 8) |
            static_cast<uint32_t>(datagram[3]);
  const std::vector<uint8_t> aad(datagram.begin(),
                                 datagram.begin() + kUdpAadLength);
  const auto nonce = makeUdpNonce(iv_rand, 0, counter);
  const uint8_t* tag = datagram.data() + kUdpAadLength;
  const uint8_t* encrypted = tag + kUdpTagLength;
  const size_t encrypted_size = datagram.size() - kUdpAadLength - kUdpTagLength;

  EVP_CIPHER_CTX* raw_context = EVP_CIPHER_CTX_new();
  if (raw_context == nullptr) {
    throw std::runtime_error(opensslError("Could not create UDP decipher context"));
  }
  const auto free_context = [](EVP_CIPHER_CTX* context) {
    EVP_CIPHER_CTX_free(context);
  };
  std::unique_ptr<EVP_CIPHER_CTX, decltype(free_context)> context(raw_context,
                                                                 free_context);

  int length = 0;
  if (EVP_DecryptInit_ex(context.get(), EVP_aes_128_gcm(), nullptr, nullptr,
                         nullptr) != 1 ||
      EVP_CIPHER_CTX_ctrl(context.get(), EVP_CTRL_GCM_SET_IVLEN,
                          static_cast<int>(nonce.size()), nullptr) != 1 ||
      EVP_DecryptInit_ex(context.get(), nullptr, nullptr, key.data(),
                         nonce.data()) != 1 ||
      EVP_DecryptUpdate(context.get(), nullptr, &length, aad.data(),
                        static_cast<int>(aad.size())) != 1) {
    throw std::runtime_error(opensslError("Could not initialize UDP decryption"));
  }

  plaintext.resize(encrypted_size + EVP_MAX_BLOCK_LENGTH);
  int plaintext_length = 0;
  if (EVP_DecryptUpdate(context.get(), plaintext.data(), &plaintext_length,
                        encrypted, static_cast<int>(encrypted_size)) != 1 ||
      EVP_CIPHER_CTX_ctrl(context.get(), EVP_CTRL_GCM_SET_TAG,
                          static_cast<int>(kUdpTagLength),
                          const_cast<uint8_t*>(tag)) != 1) {
    plaintext.clear();
    return false;
  }
  int final_length = 0;
  if (EVP_DecryptFinal_ex(context.get(), plaintext.data() + plaintext_length,
                          &final_length) != 1) {
    plaintext.clear();
    ERR_clear_error();
    return false;
  }
  plaintext.resize(static_cast<size_t>(plaintext_length + final_length));
  return true;
}

std::vector<uint8_t> makeUdpHeartbeatPacket(const std::vector<uint8_t>& key,
                                            const std::vector<uint8_t>& iv_rand,
                                            uint16_t client_id,
                                            uint32_t counter,
                                            bool initial_registration) {
  std::vector<uint8_t> aad;
  appendU32(aad, counter);
  if (initial_registration) {
    appendU16(aad, client_id);
  }
  const size_t expected_aad_length = initial_registration
                                         ? kUdpInitialAadLength
                                         : kUdpAadLength;
  if (aad.size() != expected_aad_length) {
    throw std::runtime_error("Invalid UDP heartbeat AAD length");
  }
  std::vector<uint8_t> heartbeat;
  appendU16(heartbeat, kMsgUdpHeartbeat);
  return encryptUdpDatagram(key, iv_rand, client_id, counter, aad, heartbeat);
}

void runV1(const Options& options, const std::string& callsign,
           bool& authenticated, bool& session_established, SimpleGui* gui,
           bool& toggle_mode,
           int& microphone_gain_percent, int& rx_volume_percent,
           int& tx_bass_percent, int& tx_treble_percent,
           int& ptt_lock_timer_seconds, int& tx_timer_seconds,
           DesktopPreferences& preferences, ConnectionIntent& connection_intent,
           AutoReconnectBackoff& reconnect_backoff,
           bool& manual_disconnect_requested,
           voice_history::Service* history_service) {
  authenticated = false;
  session_established = false;
  manual_disconnect_requested = false;
#ifndef _WIN32
  std::signal(SIGPIPE, SIG_IGN);
#endif
  std::signal(SIGINT, handleSignal);
  std::signal(SIGTERM, handleSignal);
  OPENSSL_init_ssl(0, nullptr);
  const Logger logger(options.verbose);
  SimpleGuiState gui_state;
  gui_state.endpoint = options.host + ":" + options.port;
  gui_state.identity = callsign;
  gui_state.ptt_available = false;
  gui_state.audio_controls_enabled = true;
  gui_state.microphone_gain_percent = microphone_gain_percent;
  gui_state.rx_volume_percent = rx_volume_percent;
  gui_state.tx_bass_percent = tx_bass_percent;
  gui_state.tx_treble_percent = tx_treble_percent;
  gui_state.ptt_lock_timer_seconds = ptt_lock_timer_seconds;
  gui_state.tx_timer_seconds = tx_timer_seconds;
  gui_state.auto_reconnect = preferences.auto_reconnect;
  gui_state.playback_muted = preferences.playback_muted;
  gui_state.app_version = kClientApplicationVersion;
  gui_state.app_build_number = kClientBuildNumber;
  if (gui != nullptr) {
    gui->render(gui_state);
  }
  logger.debug("Starting SvxReflector protocol V1 client for " + options.host + ":" +
               options.port + " as " + callsign);

  TcpSocket socket(options.host, options.port, logger);
  std::string nonblocking_error;
  if (!socket_compat::setNonBlocking(socket.fd(), nonblocking_error)) {
    throw std::runtime_error("Could not make TCP socket nonblocking: " +
                             nonblocking_error);
  }
  const auto login_deadline = SteadyClock::now() + kV1LoginTimeout;
  std::cout << "TCP connected to " << options.host << ":" << options.port << '\n';

  const std::vector<uint8_t> protocol_version = makeV1ProtocolVersionMessage();
  sendFrame(socket.fd(), nullptr, protocol_version, logger, &login_deadline);
  std::cout << "Sent SvxReflector protocol version 1.0 for " << callsign << '\n';

  const auto challenge_frame =
      receiveFrame(socket.fd(), nullptr, logger, &login_deadline);
  expectType(challenge_frame, kMsgAuthChallenge, "waiting for V1 authentication challenge");
  MessageReader challenge_reader(challenge_frame);
  const auto challenge = challenge_reader.readByteVector();
  if (challenge_reader.remaining() != 0 || challenge.size() != 20) {
    throw std::runtime_error("Reflector sent a malformed V1 authentication challenge");
  }
  logger.debug("Received 20-byte V1 authentication challenge");

  const auto auth_response = makeV1AuthResponse(callsign, options.password, challenge);
  sendFrame(socket.fd(), nullptr, auth_response, logger, &login_deadline);
  logger.debug("Sent V1 HMAC-SHA1 authentication response for " + callsign +
               " (password omitted)");

  uint16_t client_id = 0;
  std::vector<std::string> nodes;
  std::vector<std::string> codecs;
  bool got_server_info = false;
  while (!got_server_info) {
    const auto message =
        receiveFrame(socket.fd(), nullptr, logger, &login_deadline);
    const uint16_t type = messageType(message);
    if (type == kMsgError) {
      throw std::runtime_error("Reflector rejected " + callsign + ": " +
                               errorMessage(message));
    }
    if (type == kMsgAuthOk) {
      if (message.size() != 2 || authenticated) {
        throw std::runtime_error("Reflector sent a malformed or duplicate AuthOk");
      }
      authenticated = true;
      gui_state.status = "status.authenticated";
      if (gui != nullptr) {
        gui->setSettings({options.host, options.port, callsign, options.password,
                          preferences.active_server_profile_name});
      }
      std::cout << "Reflector authenticated " << callsign << '\n';
    } else if (type == kMsgServerInfo) {
      if (!authenticated) {
        throw std::runtime_error("Received ServerInfo before AuthOk");
      }
      MessageReader reader(message);
      const uint16_t reserved = reader.readU16();
      client_id = reader.readU16();
      nodes = reader.readStringVector();
      codecs = reader.readStringVector();
      if (reader.remaining() != 0 || client_id == 0) {
        throw std::runtime_error("Reflector sent malformed V1 ServerInfo");
      }
      logger.debug("ServerInfo reserved field=" + std::to_string(reserved));
      got_server_info = true;
    } else if (type == kMsgHeartbeat) {
      if (message.size() != 2) {
        throw std::runtime_error("Reflector sent a malformed TCP heartbeat");
      }
      logger.debug("Received TCP heartbeat during V1 login");
    } else {
      logger.debug("Ignoring login-stage " + frameDescription(message));
    }
  }

  gui_state.status = "status.registering_udp";
  std::cout << "Connect accepted; assigned client ID " << client_id
            << ", reflector reports " << nodes.size() << " connected node(s)\n";
  std::cout << "Advertised codecs: ";
  for (size_t i = 0; i < codecs.size(); ++i) {
    std::cout << (i == 0 ? "" : ", ") << codecs[i];
  }
  std::cout << '\n';
  if (codecs.empty() || codecs.front() != "OPUS") {
    const std::string advertised = codecs.empty() ? "none" : codecs.front();
    throw std::runtime_error("RX/TX audio supports OPUS only; reflector selected " +
                             advertised);
  }
  std::cout << "RX/TX audio codec: OPUS (48 kHz mono)\n";

  UdpSocket udp_socket(socket, logger);
  uint16_t next_udp_tx_sequence = 0;
  std::unique_ptr<AudioTx> audio_tx;
  std::unique_ptr<AudioInputBackend> audio_input;
  bool ptt_enabled = false;
  TxSafetyTimer tx_safety_timer;
  TxTimerWarning tx_timer_warning;
  auto uses_ptt_lock_timer = [&]() { return gui == nullptr || toggle_mode; };
  voice_history::TurnPolicy history_turn_policy;
  auto history_now_ms = [] {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        SteadyClock::now().time_since_epoch()).count();
  };
  auto apply_history_transition = [&](const voice_history::TurnTransition& transition) {
    if (history_service == nullptr) return;
    if (transition.update_callsign) {
      try { history_service->updateTurnCallsign(transition.callsign, transition.outgoing); }
      catch (const std::exception& error) { logger.debug(std::string("Voice history callsign update error: ") + error.what()); }
    }
    if (transition.end_current) {
      try { history_service->endTurn(transition.outgoing, transition.interrupted); }
      catch (const std::exception& error) { logger.debug(std::string("Voice history end-turn error: ") + error.what()); }
    }
    if (transition.begin_next) {
      try { history_service->beginTurn(transition.callsign, options.host + ":" + options.port, transition.outgoing); }
      catch (const std::exception& error) { logger.debug(std::string("Voice history begin-turn error: ") + error.what()); }
    }
  };
  auto history_live = [&](bool receiving, bool transmitting) {
    if (history_service == nullptr) return;
    try { history_service->setLiveActivity(receiving, transmitting); }
    catch (const std::exception& error) { logger.debug(std::string("Voice history live-state error: ") + error.what()); }
  };
  auto history_cleanup = makeScopeExit([&] {
    apply_history_transition(history_turn_policy.finish(true));
    history_live(false, false);
  });
  std::string active_talker = "NONE";
  talker_turn::Timer talker_turn_timer;
  auto remote_talker_active = [&]() {
    return active_talker != "NONE" && active_talker != callsign;
  };
  gui_state.channel_busy = remote_talker_active();
  uint64_t sent_audio_packets = 0;
  auto send_udp_heartbeat = [&](bool registration) {
    const uint16_t sequence = next_udp_tx_sequence++;
    const auto packet = makeLegacyUdpHeartbeat(client_id, sequence);
    udp_socket.send(packet);
    logger.debug(std::string("Sent legacy UDP ") +
                 (registration ? "registration " : "") +
                 "heartbeat (client ID=" + std::to_string(client_id) +
                 ", sequence=" + std::to_string(sequence) + ", " +
                 std::to_string(packet.size()) + " bytes)");
    if (registration) {
      std::cout << "Sent legacy UDP heartbeat registration\n";
    }
  };
  bool timeout_inhibit_event_batch = false;
  auto send_udp_flush = [&]() {
    const uint16_t sequence = next_udp_tx_sequence++;
    const auto packet = LegacyUdpPacket::makeControl(
        LegacyUdpPacket::kFlushSamples, client_id, sequence);
    udp_socket.send(packet);
    logger.debug("Sent legacy UDP TX flush (sequence=" +
                 std::to_string(sequence) + ")");
  };
  auto stop_ptt_for_tx_timeout = [&]() {
    if (!ptt_enabled ||
        !tx_safety_timer.expired(TxSafetyTimer::Clock::now())) {
      return false;
    }
    bool drained = true;
    if (audio_input != nullptr) {
      drained = audio_input->stopCapture();
      if (audio_input->errorCode() != 0) {
        std::cerr << "Warning: microphone capture failed while TX timer expired; "
                     "queued audio discarded\n";
      }
    }
    if (audio_tx != nullptr) {
      try {
        audio_tx->prepareForCapture();
      } catch (const std::exception& error) {
        std::cerr << "Warning: could not reset the queued TX audio after timeout ("
                  << error.what() << ")\n";
      }
    }
    ptt_enabled = false;
    apply_history_transition(history_turn_policy.endOutgoing(true));
    history_live(false, false);
    tx_safety_timer.stop();
    tx_timer_warning.reset();
    gui_state.transmitting = false;
    gui_state.tx_remaining_seconds = 0;
    gui_state.tx_timeout = true;
    gui_state.channel_busy = remote_talker_active();
    gui_state.status = gui_state.channel_busy
                           ? "status.busy"
                           : (active_talker == "NONE" ? "status.online"
                                                       : "status.rx_active");
    send_udp_flush();
    if (gui != nullptr) {
      gui->inhibitPttUntilReleased();
      timeout_inhibit_event_batch = true;
    }
    logger.debug("TX safety timer expired; stopped capture, discarded queued PCM, "
                 "and sent one UDP flush");
    if (!drained) {
      std::cerr << "Warning: microphone stop was forced at the TX safety limit; "
                   "queued audio was discarded\n";
    }
    printTxStatus(false, "TX OFF — safety timer expired; queued audio discarded");
    return true;
  };
  auto send_tx_frames = [&](bool pad_partial_frame) {
    if (audio_tx == nullptr) {
      return;
    }
    std::array<uint8_t, AudioTx::kMaxEncodedPacketBytes> encoded{};
    size_t encoded_size = 0;
    for (;;) {
      if (tx_safety_timer.expired(TxSafetyTimer::Clock::now())) {
        (void)stop_ptt_for_tx_timeout();
        return;
      }
      if (!audio_tx->encodeNextFrame(encoded.data(), encoded.size(), encoded_size,
                                     pad_partial_frame)) {
        break;
      }
      if (tx_safety_timer.expired(TxSafetyTimer::Clock::now())) {
        (void)stop_ptt_for_tx_timeout();
        return;
      }
      const uint16_t sequence = next_udp_tx_sequence++;
      const auto packet = LegacyUdpPacket::makeAudio(
          client_id, sequence, encoded.data(), encoded_size);
      if (tx_safety_timer.expired(TxSafetyTimer::Clock::now())) {
        (void)stop_ptt_for_tx_timeout();
        return;
      }
      udp_socket.send(packet);
      if (history_service != nullptr) {
        try { history_service->appendPacket(encoded.data(), encoded_size, true); }
        catch (const std::exception& error) { logger.debug(std::string("Voice history TX write failed: ") + error.what()); }
      }
      ++sent_audio_packets;
      if (sent_audio_packets == 1) {
        std::cout << "Sent first OPUS TX audio packet (" << encoded_size
                  << " bytes)\n";
      } else {
        logger.debug("Sent OPUS TX audio packet #" +
                     std::to_string(sent_audio_packets) +
                     " (UDP sequence=" + std::to_string(sequence) +
                     ", " + std::to_string(encoded_size) + " bytes)");
      }
    }
    const uint64_t dropped_samples = audio_tx->takeDroppedSamples();
    if (dropped_samples > 0) {
      logger.debug("Dropped microphone samples because the TX buffer was full: " +
                   std::to_string(dropped_samples));
    }
  };
  auto set_ptt = [&](bool enabled) {
    if (enabled == ptt_enabled) {
      return;
    }
    if (enabled) {
      if (!gui_state.ptt_available) {
        gui_state.status = "status.connecting";
        std::cout << "PTT unavailable until the UDP heartbeat is verified\n";
        return;
      }
      if (remote_talker_active()) {
        gui_state.channel_busy = true;
        gui_state.status = "status.busy";
        std::cout << "PTT blocked: reflector channel busy (" << active_talker << ")\n";
        return;
      }
      if (audio_tx == nullptr) {
        audio_tx = std::make_unique<AudioTx>();
        audio_tx->setGainPercent(microphone_gain_percent);
        audio_tx->setToneControls(tx_bass_percent, tx_treble_percent);
      }
      if (audio_input == nullptr) {
        audio_input = createAudioInputBackend(*audio_tx);
      }
      apply_history_transition(history_turn_policy.beginOutgoing(callsign));
      history_live(false, true);
      audio_input->startCapture();
      tx_safety_timer.start(TxSafetyTimer::Clock::now(),
                            ptt_lock_timer_seconds, tx_timer_seconds,
                            uses_ptt_lock_timer());
      tx_timer_warning.start(tx_safety_timer.startedAt(),
                             tx_safety_timer.deadline());
      ptt_enabled = true;
      gui_state.transmitting = true;
      gui_state.tx_timeout = false;
      gui_state.tx_remaining_seconds =
          tx_safety_timer.remainingSeconds(TxSafetyTimer::Clock::now());
      gui_state.status = "status.transmitting";
      svx::macos::playPttTone();
      printTxStatus(true, "TX ON — microphone transmitting; release to stop");
    } else {
      if (tx_safety_timer.expired(TxSafetyTimer::Clock::now())) {
        (void)stop_ptt_for_tx_timeout();
        return;
      }
      if (audio_input != nullptr) {
        const bool drained = audio_input->stopCapture();
        if (remote_talker_active()) {
          logger.debug("Discarded queued microphone audio because the reflector channel is busy");
        } else if (audio_input->errorCode() == 0) {
          send_tx_frames(true);
        } else {
          std::cerr << "Warning: microphone could not be stopped safely; buffered TX audio discarded\n";
        }
        if (!ptt_enabled) {
          return;
        }
        if (!drained && audio_input->errorCode() == 0) {
          std::cerr << "Warning: microphone stop was forced; final TX audio may be incomplete\n";
        }
      }
      if (tx_safety_timer.expired(TxSafetyTimer::Clock::now())) {
        (void)stop_ptt_for_tx_timeout();
        return;
      }
      ptt_enabled = false;
      apply_history_transition(history_turn_policy.endOutgoing(false));
      history_live(false, false);
      tx_safety_timer.stop();
      tx_timer_warning.reset();
      gui_state.transmitting = false;
      gui_state.tx_remaining_seconds = -1;
      gui_state.tx_timeout = false;
      gui_state.status = remote_talker_active()
                             ? "status.busy"
                             : (active_talker == "NONE" ? "status.online"
                                                         : "status.rx_active");
      send_udp_flush();
      printTxStatus(false, "TX OFF — sent TX flush");
    }
  };
  auto stop_ptt_for_remote_talker = [&]() {
    if (!ptt_enabled) {
      return;
    }
    bool drained = true;
    if (audio_input != nullptr) {
      drained = audio_input->stopCapture();
    }
    ptt_enabled = false;
    apply_history_transition(history_turn_policy.endOutgoing(true));
    history_live(false, false);
    gui_state.transmitting = false;
    gui_state.tx_remaining_seconds = -1;
    gui_state.tx_timeout = false;
    gui_state.channel_busy = true;
    gui_state.status = "status.busy";
    send_udp_flush();
    logger.debug("Stopped microphone capture and discarded queued PCM because " +
                 active_talker + " started transmitting");
    if (!drained) {
      std::cerr << "Warning: microphone stop was forced while the channel became busy; queued audio was discarded\n";
    }
    printTxStatus(false, "TX OFF — remote station active; queued audio discarded");
  };
  auto toggle_ptt = [&]() {
    if (ptt_enabled) {
      set_ptt(false);
      return;
    }
    if (remote_talker_active()) {
      gui_state.channel_busy = true;
      gui_state.status = "status.busy";
      std::cout << "PTT blocked: reflector channel busy (" << active_talker << ")\n";
      return;
    }
    try {
      set_ptt(true);
    } catch (const std::exception& error) {
      gui_state.status = "status.mic_error";
      std::cerr << "Could not start microphone TX: " << error.what() << '\n';
    }
  };
  auto send_available_tx_audio = [&]() {
    if (!ptt_enabled || audio_tx == nullptr || audio_input == nullptr) {
      return;
    }
    if (tx_safety_timer.expired(TxSafetyTimer::Clock::now())) {
      (void)stop_ptt_for_tx_timeout();
      return;
    }
    const int input_status = audio_input->errorCode();
    if (input_status != 0) {
      const std::string input_error = audio_input->errorMessage();
      set_ptt(false);
      std::cerr << "Microphone capture failed (" << input_error
                << "); TX stopped\n";
      return;
    }
    send_tx_frames(false);
  };
  auto poll_tx_timer_warning = [&]() {
    if (!ptt_enabled || !tx_safety_timer.active()) {
      tx_timer_warning.reset();
      return;
    }
    if (tx_timer_warning.poll(TxTimerWarning::Clock::now()) != 0) {
      svx::macos::playPttTone();
    }
  };
  send_udp_heartbeat(true);

  std::array<uint8_t, 16384> tcp_read_buffer{};
  std::vector<uint8_t> tcp_input;
  std::deque<std::vector<uint8_t>> tcp_output;
  size_t tcp_output_offset = 0;
  auto next_tcp_heartbeat = std::chrono::steady_clock::now() +
                            std::chrono::seconds(10);
  auto next_udp_heartbeat = std::chrono::steady_clock::now() +
                            std::chrono::seconds(15);
  auto last_tcp_rx = std::chrono::steady_clock::now();
  auto last_udp_rx = std::chrono::steady_clock::now();
  bool received_udp_heartbeat = false;
  bool have_udp_rx_sequence = false;
  uint16_t last_udp_rx_sequence = 0;
  std::unique_ptr<AudioRx> audio_rx;
  std::unique_ptr<AudioOutputBackend> audio_output;
  uint64_t received_audio_packets = 0;
  auto next_audio_meter_update = std::chrono::steady_clock::time_point::min();
  simple_gui_meter::PresentationPolicy audio_meter_presentation;
  simple_gui_meter::RxActivity rx_meter_activity;
  auto update_gui_audio_meter = [&](std::chrono::steady_clock::time_point now) {
    if (now < next_audio_meter_update) return;
    next_audio_meter_update = now + std::chrono::milliseconds(
            simple_gui_meter::kRefreshIntervalMs);
    AudioMeter::Snapshot snapshot{};
    const bool transmitting = gui_state.transmitting && audio_tx != nullptr;
    bool source_active = false;
    if (transmitting) {
      snapshot = audio_tx->meterSnapshot();
      source_active = true;
    } else if (audio_rx != nullptr && audio_output != nullptr &&
               audio_output->isStarted() && rx_meter_activity.active()) {
      snapshot = audio_rx->meterSnapshot();
      source_active = true;
    }
    const auto presentation = audio_meter_presentation.update(
        AudioMeter::rmsDbfs(snapshot), AudioMeter::peakDbfs(snapshot),
        source_active, transmitting, now);
    gui_state.audio_meter_active = presentation.active;
    gui_state.audio_rms_dbfs = presentation.rms_dbfs;
    gui_state.audio_peak_dbfs = presentation.peak_dbfs;
  };

  auto queue_tcp_heartbeat = [&]() {
    std::vector<uint8_t> payload;
    appendU16(payload, kMsgHeartbeat);
    logger.debug("Queueing plain TCP frame: " + frameDescription(payload));
    const uint32_t size = static_cast<uint32_t>(payload.size());
    std::vector<uint8_t> frame;
    frame.reserve(4 + payload.size());
    appendU32(frame, size);
    frame.insert(frame.end(), payload.begin(), payload.end());
    tcp_output.push_back(std::move(frame));
    next_tcp_heartbeat = std::chrono::steady_clock::now() +
                         std::chrono::seconds(10);
  };

  auto process_buffered_tcp_frames = [&]() {
    while (tcp_input.size() >= 4) {
      const uint32_t size = (static_cast<uint32_t>(tcp_input[0]) << 24) |
                            (static_cast<uint32_t>(tcp_input[1]) << 16) |
                            (static_cast<uint32_t>(tcp_input[2]) << 8) |
                            static_cast<uint32_t>(tcp_input[3]);
      if (size < 2 || size > 65536) {
        throw std::runtime_error("Reflector sent an invalid frame length");
      }
      const size_t frame_size = 4 + static_cast<size_t>(size);
      if (tcp_input.size() < frame_size) {
        return;
      }
      std::vector<uint8_t> message(tcp_input.begin() + 4,
                                   tcp_input.begin() + frame_size);
      tcp_input.erase(tcp_input.begin(), tcp_input.begin() + frame_size);
      logger.debug("Received plain TCP frame: " + frameDescription(message));
      const uint16_t type = messageType(message);
      last_tcp_rx = std::chrono::steady_clock::now();
      if (type == kMsgError) {
        throw std::runtime_error("Reflector closed the V1 session: " +
                                 errorMessage(message));
      }
      if (type == kMsgHeartbeat) {
        if (message.size() != 2) {
          throw std::runtime_error("Reflector sent a malformed TCP heartbeat");
        }
        logger.debug("Received TCP heartbeat");
      } else if (type == kMsgTalkerStart || type == kMsgTalkerStop) {
        MessageReader reader(message);
        const std::string callsign = reader.readString();
        if (reader.remaining() != 0) {
          throw std::runtime_error("Reflector sent a malformed V1 talker message");
        }
        const std::string display_callsign =
            callsign.empty() ? "(unknown callsign)" : callsign;
        if (type == kMsgTalkerStart) {
          rx_meter_activity.onTalkerStart();
          audio_meter_presentation.onRxStart();
          apply_history_transition(history_turn_policy.onTalkerStart(display_callsign));
          const std::string previous_talker = active_talker;
          active_talker = display_callsign;
          gui_state.talker = display_callsign;
          gui_state.channel_busy = remote_talker_active();
          if (gui_state.channel_busy) {
            gui_state.status = "status.busy";
            talker_turn_timer.onTalkerStart(std::chrono::steady_clock::now(),
                                            previous_talker == display_callsign);
            stop_ptt_for_remote_talker();
          } else {
            talker_turn_timer.onTalkerStop();
            if (!ptt_enabled) {
              gui_state.status = "status.rx_active";
            }
          }
          logger.debug("Reflector talker start for " + display_callsign +
                       (gui_state.channel_busy ? " (remote channel busy)" :
                                                " (local identity)"));
          std::cout << "Reflector talker started: " << display_callsign << '\n';
        } else {
          apply_history_transition(history_turn_policy.onTalkerStop(display_callsign, history_now_ms()));
          const bool matched_active_talker = active_talker == display_callsign;
          rx_meter_activity.onTalkerStop(matched_active_talker);
          if (matched_active_talker) {
          active_talker = "NONE";
          gui_state.talker = "NONE";
          gui_state.channel_busy = false;
          talker_turn_timer.onTalkerStop();
          if (!ptt_enabled) {
            gui_state.status = "status.online";
          }
          logger.debug("Reflector talker stop matched active callsign " +
                       display_callsign);
          std::cout << "Reflector talker stopped: " << display_callsign << '\n';
          } else {
            logger.debug("Ignored stale TalkerStop for " + display_callsign +
                         " while active talker is " + active_talker);
          }
        }
      }
    }
  };

  auto handle_gui_events = [&](const SimpleGuiEvents& events) {
    rememberPlaybackMute(events, preferences, history_service);
    gui_state.playback_muted = preferences.playback_muted;
    if (events.playback_mute_changed)
      playback_mute_detail::apply(preferences.playback_muted, history_service,
                                  audio_output.get());
    bool timeout_this_batch =
        timeout_inhibit_event_batch || stop_ptt_for_tx_timeout();
    timeout_inhibit_event_batch = false;
    rememberDesktopLanguage(events, preferences);
    rememberServerProfiles(events, preferences, gui);
    if (events.history_recording_changed) {
      preferences.history_recording_enabled = events.history_recording_enabled;
      gui_state.history_recording_enabled = preferences.history_recording_enabled;
      if (history_service) { try { history_service->setRecordingEnabled(preferences.history_recording_enabled); } catch (const std::exception& error) { logger.debug(std::string("Voice history recording toggle failed: ") + error.what()); } }
      persistDesktopPreferences(preferences);
    }
    if (events.auto_reconnect_changed) {
      preferences.auto_reconnect = events.auto_reconnect;
      gui_state.auto_reconnect = preferences.auto_reconnect;
      persistDesktopPreferences(preferences);
    }
    if (events.history_limit_changed) {
      preferences.history_limit_mb = std::clamp(events.history_limit_mb, voice_history::kMinLimitMb, voice_history::kMaxLimitMb);
      if (history_service) { try { history_service->setLimitMb(preferences.history_limit_mb); } catch (const std::exception& error) { logger.debug(std::string("Voice history limit update failed: ") + error.what()); } }
      persistDesktopPreferences(preferences);
    }
    if (events.history_playback_speed_changed) {
      preferences.history_playback_speed_percent = events.history_playback_speed_percent;
      if (history_service) {
        try { history_service->setSpeed(preferences.history_playback_speed_percent / 100.0); }
        catch (const std::exception& error) { logger.debug(std::string("Voice history speed update failed: ") + error.what()); }
      }
      persistDesktopPreferences(preferences);
    }
    if (events.history_clear_requested && history_service) {
      try { history_service->clear(); } catch (const std::exception& error) { logger.debug(std::string("Voice history clear failed: ") + error.what()); }
    }
    if (events.audio_levels_changed) {
      microphone_gain_percent = events.microphone_gain_percent;
      rx_volume_percent = events.rx_volume_percent;
      preferences.microphone_gain_percent = microphone_gain_percent;
      preferences.rx_volume_percent = rx_volume_percent;
      persistDesktopPreferences(preferences);
      gui_state.microphone_gain_percent = microphone_gain_percent;
      gui_state.rx_volume_percent = rx_volume_percent;
      if (audio_tx != nullptr) {
        audio_tx->setGainPercent(microphone_gain_percent);
      }
      if (audio_rx != nullptr) {
        audio_rx->setVolumePercent(rx_volume_percent);
      }
      logger.debug("Updated audio levels: microphone gain=" +
                   std::to_string(microphone_gain_percent) + "% RX volume=" +
                   std::to_string(rx_volume_percent) + "%");
    }
    if (events.tx_tone_changed) {
      tx_bass_percent = std::clamp(events.tx_bass_percent, 0, 100);
      tx_treble_percent = std::clamp(events.tx_treble_percent, 0, 100);
      preferences.tx_bass_percent = tx_bass_percent;
      preferences.tx_treble_percent = tx_treble_percent;
      persistDesktopPreferences(preferences);
      gui_state.tx_bass_percent = tx_bass_percent;
      gui_state.tx_treble_percent = tx_treble_percent;
      if (audio_tx != nullptr) {
        audio_tx->setToneControls(tx_bass_percent, tx_treble_percent);
      }
    }
    if (events.ptt_timers_changed) {
      ptt_lock_timer_seconds =
          TxSafetyTimer::clampPttLockSeconds(events.ptt_lock_timer_seconds);
      tx_timer_seconds = TxSafetyTimer::clampTxSeconds(events.tx_timer_seconds);
      preferences.ptt_lock_timer_seconds = ptt_lock_timer_seconds;
      preferences.tx_timer_seconds = tx_timer_seconds;
      persistDesktopPreferences(preferences);
      gui_state.ptt_lock_timer_seconds = ptt_lock_timer_seconds;
      gui_state.tx_timer_seconds = tx_timer_seconds;
    }
    if (events.ptt_key_changed) {
      preferences.ptt_key_code = events.ptt_key_code;
      persistDesktopPreferences(preferences);
    }
    if (events.toggle_mode_changed) {
      toggle_mode = events.toggle_mode;
    }
    if (events.ptt_timers_changed || events.toggle_mode_changed) {
      tx_safety_timer.updateLimits(ptt_lock_timer_seconds, tx_timer_seconds,
                                   uses_ptt_lock_timer());
      tx_timer_warning.updateDeadline(tx_safety_timer.startedAt(),
                                     tx_safety_timer.deadline());
      timeout_this_batch = stop_ptt_for_tx_timeout() || timeout_this_batch;
    }
    for (const SimpleGuiPttAction action : events.ptt_actions) {
      if (events.connection_toggle_requested ||
          (timeout_this_batch && action != SimpleGuiPttAction::Release)) {
        continue;
      }
      switch (action) {
        case SimpleGuiPttAction::Press:
          if (gui_state.ptt_available) {
            try {
              set_ptt(true);
            } catch (const std::exception& error) {
              gui_state.status = "status.mic_error";
              std::cerr << "Could not start microphone TX: " << error.what() << '\n';
            }
          }
          break;
        case SimpleGuiPttAction::Release:
          set_ptt(false);
          break;
        case SimpleGuiPttAction::Toggle:
          if (gui_state.ptt_available) {
            toggle_ptt();
          }
          break;
      }
    }
    if (events.quit_requested || events.disconnect_requested) {
      if (ptt_enabled) {
        set_ptt(false);
      }
      g_stop = 1;
      return;
    }
    if (events.settings_opened && ptt_enabled) {
      set_ptt(false);
    }
    if (events.settings_applied) {
      if (ptt_enabled) {
        set_ptt(false);
      }
      SimpleGuiSettings settings = events.settings;
      settings.username =
          client_settings::uppercaseUsername(std::move(settings.username));
      try {
        validateGuiSettings(settings);
      } catch (const std::exception& error) {
        gui_state.status = "status.settings_error";
        std::cerr << "Invalid GUI connection settings: " << error.what() << '\n';
        return;
      }
      if (gui != nullptr) {
        gui->inhibitPttUntilReleased();
      }
      connection_intent.prepareExplicitConnectionAttempt();
      throw ReconnectRequested{settings};
    }
    if (events.connection_toggle_requested && gui_state.connected) {
      const ConnectionIntent::Action action =
          connection_intent.toggle(true, false, reconnect_backoff);
      if (action == ConnectionIntent::Action::Disconnect) {
        manual_disconnect_requested = true;
        gui_state.connected = false;
        gui_state.ptt_available = false;
        gui_state.transmitting = false;
        if (gui != nullptr) {
          gui->inhibitPttUntilReleased();
        }
        if (ptt_enabled) {
          set_ptt(false);
        }
        gui_state.status = "status.connection_failed";
        std::cout << "Manual disconnect requested; staying offline in the GUI\n";
      }
    }
  };

  TerminalInputMode terminal_input(gui == nullptr);
  if (gui == nullptr) {
    std::cout << "V1 session active; RX audio plays through the default output. "
                 "Space toggles microphone PTT; press q/Q or Ctrl-C to stop.\n";
  }
  if (gui != nullptr) {
    handle_gui_events(gui->pollEvents(false, toggle_mode));
  }
  GuiRenderScheduler render_scheduler;
  std::uint64_t rendered_audio_packets = received_audio_packets;
  std::string rendered_status = gui_state.status;
  std::string rendered_talker = gui_state.talker;
  bool rendered_connected = gui_state.connected;
  while (!g_stop && !manual_disconnect_requested) {
    bool tx_timeout_this_iteration = stop_ptt_for_tx_timeout();
    const auto idle_transition = history_turn_policy.pollIdle(history_now_ms());
    if (idle_transition.end_current) {
      apply_history_transition(idle_transition);
      history_live(false, ptt_enabled);
    }
    if (gui != nullptr) {
      const SimpleGuiEvents events = gui->pollEvents(gui_state.ptt_available, toggle_mode);
      const bool immediate_render = hasImmediateGuiChange(events) ||
                                    gui_state.status != rendered_status ||
                                    gui_state.talker != rendered_talker ||
                                    gui_state.connected != rendered_connected;
      handle_gui_events(events);
      if (g_stop || manual_disconnect_requested) {
        break;
      }
      const auto frame_time = std::chrono::steady_clock::now();
      const bool render_active = ptt_enabled || gui_state.audio_meter_active ||
                                 received_audio_packets != rendered_audio_packets;
      if (render_scheduler.due(frame_time, render_active, immediate_render)) {
        gui_state.transmitting = ptt_enabled;
        gui_state.channel_busy = remote_talker_active();
        gui_state.toggle_mode = toggle_mode;
        gui_state.received_audio_packets = received_audio_packets;
        gui_state.microphone_gain_percent = microphone_gain_percent;
        gui_state.rx_volume_percent = rx_volume_percent;
        gui_state.tx_bass_percent = tx_bass_percent;
        gui_state.tx_treble_percent = tx_treble_percent;
        gui_state.ptt_lock_timer_seconds = ptt_lock_timer_seconds;
        gui_state.tx_timer_seconds = tx_timer_seconds;
        gui_state.tx_remaining_seconds =
            gui_state.tx_timeout ? 0
                                 : tx_safety_timer.remainingSeconds(frame_time);
        gui_state.auto_reconnect = preferences.auto_reconnect;
        gui_state.playback_muted = preferences.playback_muted;
        gui_state.app_version = kClientApplicationVersion;
        gui_state.app_build_number = kClientBuildNumber;
        gui_state.history_recording_enabled = preferences.history_recording_enabled;
        gui_state.history_available = history_service != nullptr;
        gui_state.history_limit_mb = preferences.history_limit_mb;
        update_gui_audio_meter(frame_time);
        gui_state.talker_elapsed_seconds =
            talker_turn_timer.elapsedSeconds(frame_time);
        gui->render(gui_state);
        rendered_audio_packets = received_audio_packets;
        rendered_status = gui_state.status;
        rendered_talker = gui_state.talker;
        rendered_connected = gui_state.connected;
      }
    }
    if (audio_output != nullptr) {
      audio_output->setHistoryPlaybackOwnsOutput(
          history_service != nullptr && history_service->playbackOwnsOutput());
    }
    if (audio_output != nullptr && audio_output->errorCode() != 0) {
      throw std::runtime_error("Audio playback failed (" +
                               audio_output->errorMessage() + ")");
    }
    const auto now = std::chrono::steady_clock::now();
    if (now >= next_tcp_heartbeat) {
      queue_tcp_heartbeat();
    }
    if (now >= next_udp_heartbeat) {
      send_udp_heartbeat(false);
      next_udp_heartbeat = std::chrono::steady_clock::now() +
                           std::chrono::seconds(15);
    }
    if (now - last_tcp_rx > std::chrono::seconds(30)) {
      throw std::runtime_error("TCP heartbeat timeout");
    }
    if (now - last_udp_rx > std::chrono::seconds(125)) {
      throw std::runtime_error("UDP heartbeat timeout");
    }

    SocketPollDescriptor descriptors[3]{};
    descriptors[0].fd = socket.fd();
    descriptors[0].events = POLLIN;
    if (!tcp_output.empty()) {
      descriptors[0].events |= POLLOUT;
    }
    descriptors[1].fd = udp_socket.fd();
    descriptors[1].events = POLLIN;
    SocketPollCount descriptor_count = 2;
#ifndef _WIN32
    if (terminal_input.enabled()) {
      descriptors[2].fd = STDIN_FILENO;
      descriptors[2].events = POLLIN;
      descriptor_count = 3;
    }
#endif

    int poll_result;
    do {
      poll_result = socket_compat::poll(
          descriptors, descriptor_count,
          ptt_enabled ? 5 : (gui != nullptr ? 16 : 250));
    } while (poll_result < 0 &&
             socket_compat::isInterrupted(socket_compat::lastErrorCode()) &&
             !g_stop);
    if (g_stop) {
      break;
    }
    if (poll_result < 0) {
      throw std::runtime_error("poll failed: " +
                               socket_compat::lastErrorMessage());
    }
    if ((descriptors[0].revents & POLLNVAL) != 0 ||
        (descriptors[1].revents & POLLNVAL) != 0) {
      throw std::runtime_error("poll reported an invalid network socket");
    }
    tx_timeout_this_iteration =
        stop_ptt_for_tx_timeout() || tx_timeout_this_iteration;

#ifdef _WIN32
    if (terminal_input.enabled()) {
      const int key = socket_compat::readConsoleKey();
      if (key == 'q' || key == 'Q') {
        g_stop = 1;
        break;
      }
      if (key == ' ' && !tx_timeout_this_iteration) {
        toggle_ptt();
      }
    }
#else
    if (terminal_input.enabled()) {
      const short terminal_revents = descriptors[2].revents;
      if ((terminal_revents & POLLIN) != 0) {
        char key = 0;
        const ssize_t received = ::read(STDIN_FILENO, &key, 1);
        if (received == 1 && (key == 'q' || key == 'Q')) {
          g_stop = 1;
          break;
        }
        if (received == 1 && key == ' ' && !tx_timeout_this_iteration) {
          toggle_ptt();
        }
        if (received < 0 && errno != EINTR && errno != EAGAIN &&
            errno != EWOULDBLOCK) {
          throw std::runtime_error("Terminal input failed: " +
                                   std::string(std::strerror(errno)));
        }
        if (received == 0 || (terminal_revents & (POLLHUP | POLLERR)) != 0) {
          g_stop = 1;
          break;
        }
      } else if ((terminal_revents & (POLLHUP | POLLERR)) != 0) {
        g_stop = 1;
        break;
      }
    }
#endif

    const short tcp_revents = descriptors[0].revents;
    if ((tcp_revents & (POLLIN | POLLHUP | POLLERR)) != 0) {
      for (size_t read_count = 0; read_count < 8; ++read_count) {
        const SocketIoResult received = socket_compat::receive(
            socket.fd(), tcp_read_buffer.data(), tcp_read_buffer.size());
        if (received > 0) {
          tcp_input.insert(tcp_input.end(), tcp_read_buffer.begin(),
                           tcp_read_buffer.begin() + received);
          process_buffered_tcp_frames();
          continue;
        }
        if (received == 0) {
          throw std::runtime_error("Reflector closed the TCP connection");
        }
        const int error = socket_compat::lastErrorCode();
        if (socket_compat::isInterrupted(error)) {
          continue;
        }
        if (socket_compat::isWouldBlock(error)) {
          break;
        }
        throw std::runtime_error("TCP read failed: " +
                                 socket_compat::errorMessage(error));
      }
      if ((tcp_revents & (POLLHUP | POLLERR)) != 0) {
        throw std::runtime_error("Reflector closed or failed the TCP connection");
      }
    }

    send_available_tx_audio();
    poll_tx_timer_warning();

    if ((descriptors[1].revents & (POLLIN | POLLHUP | POLLERR)) != 0) {
      const auto datagram = udp_socket.receive();
      if (datagram.empty()) {
        continue;
      }
      if (datagram.size() < 6) {
        logger.debug("Ignored truncated legacy UDP header (" +
                     std::to_string(datagram.size()) + " bytes)");
      } else {
        const uint16_t type = messageType(datagram);
        const uint16_t received_client_id = static_cast<uint16_t>(
            (static_cast<uint16_t>(datagram[2]) << 8) | datagram[3]);
        const uint16_t sequence = static_cast<uint16_t>(
            (static_cast<uint16_t>(datagram[4]) << 8) | datagram[5]);
        if (received_client_id != client_id) {
          logger.debug("Ignored legacy UDP datagram with unexpected client ID");
        } else if (have_udp_rx_sequence &&
                   !isForwardSequence16(sequence, last_udp_rx_sequence)) {
          logger.debug("Ignored stale or duplicate legacy UDP datagram (sequence=" +
                       std::to_string(sequence) + ", last=" +
                       std::to_string(last_udp_rx_sequence) + ")");
        } else {
          if (have_udp_rx_sequence) {
            const uint16_t distance = static_cast<uint16_t>(
                sequence - last_udp_rx_sequence);
            if (distance > 1) {
              logger.debug("Legacy UDP sequence gap: advanced by " +
                           std::to_string(distance));
            }
          }
          last_udp_rx_sequence = sequence;
          have_udp_rx_sequence = true;
          last_udp_rx = std::chrono::steady_clock::now();

          if (type == kMsgUdpHeartbeat) {
            if (datagram.size() != 6) {
              logger.debug("Ignored malformed legacy UDP heartbeat");
            } else {
              logger.debug("Received legacy UDP heartbeat (sequence=" +
                           std::to_string(sequence) + ")");
              if (!received_udp_heartbeat) {
                received_udp_heartbeat = true;
                connection_intent.markConnected(reconnect_backoff);
                gui_state.connected = true;
                if (gui != nullptr) {
                  gui->inhibitPttUntilReleased();
                }
                gui_state.ptt_available = true;
                session_established = true;
                if (!ptt_enabled) {
                  gui_state.status = remote_talker_active() ? "status.busy"
                                                            : "status.online";
                }
                std::cout << "Bidirectional legacy UDP heartbeat verified\n";
              }
            }
          } else if (type == kMsgUdpAudio) {
            if (datagram.size() < 8) {
              logger.debug("Ignored truncated legacy UDP audio packet");
            } else {
              const uint16_t encoded_size = static_cast<uint16_t>(
                  (static_cast<uint16_t>(datagram[6]) << 8) | datagram[7]);
              if (encoded_size == 0 ||
                  encoded_size > AudioRx::kMaxEncodedPacketBytes ||
                  datagram.size() != 8 + static_cast<size_t>(encoded_size)) {
                logger.debug("Ignored malformed legacy OPUS audio packet");
              } else {
                if (!ptt_enabled && active_talker == callsign) {
                  active_talker = "NONE";
                  gui_state.talker = "NONE";
                  gui_state.channel_busy = remote_talker_active();
                }
                const bool history_rx = !ptt_enabled && active_talker != callsign;
                if (history_service != nullptr && history_rx) history_live(true, false);
                if (audio_rx == nullptr) {
                  audio_rx = std::make_unique<AudioRx>();
                  audio_rx->setVolumePercent(rx_volume_percent);
                  std::cout << "Audio output initialized (48 kHz mono)\n";
                }
                if (audio_output == nullptr) {
                  audio_output = createAudioOutputBackend(*audio_rx);
                }
                playback_mute_detail::apply(preferences.playback_muted,
                                            history_service, audio_output.get());
                audio_output->setHistoryPlaybackOwnsOutput(
                    history_service != nullptr && history_service->playbackOwnsOutput());
                uint32_t decoded_samples = 0;
                const auto result = audio_rx->decodeAndQueue(
                    datagram.data() + 8, encoded_size, decoded_samples);
                if (AudioRx::wasDecoded(result) && history_service != nullptr && history_rx) {
                  const std::string observed_callsign = active_talker == "NONE" ? "" : active_talker;
                  apply_history_transition(history_turn_policy.onAudioPacket(observed_callsign, history_now_ms()));
                  try { history_service->appendPacket(datagram.data() + 8, encoded_size, false); }
                  catch (const std::exception& error) { logger.debug(std::string("Voice history RX write failed: ") + error.what()); }
                }
                bool playback_failed = false;
                if (result == AudioRx::Result::Queued &&
                    !audio_output->isStarted()) {
                  playback_mute_detail::apply(preferences.playback_muted,
                                              history_service, audio_output.get());
                  playback_failed = !audio_output->startPlayback();
                }
                if (playback_failed) {
                  logger.debug("Audio playback could not be started (" +
                               audio_output->errorMessage() + ")");
                } else if (result == AudioRx::Result::Queued) {
                  if (rx_meter_activity.onAudioPacket()) {
                    audio_meter_presentation.onRxStart();
                  }

                  ++received_audio_packets;
                  gui_state.received_audio_packets = received_audio_packets;
                  if (!ptt_enabled) {
                    gui_state.status = remote_talker_active() ? "status.busy"
                                                              : "status.rx_active";
                  }
                  if (received_audio_packets == 1) {
                    std::cout << "Decoded first OPUS RX audio packet ("
                              << decoded_samples << " samples)\n";
                  } else {
                    logger.debug("Decoded OPUS RX audio packet #" +
                                 std::to_string(received_audio_packets) +
                                 " (UDP sequence=" + std::to_string(sequence) +
                                 ", " + std::to_string(decoded_samples) +
                                 " samples)");
                  }
                } else if (result == AudioRx::Result::OutputBufferFull) {
                  logger.debug("Dropped decoded OPUS frame: playback buffer full");
                } else {
                  logger.debug("Ignored invalid OPUS audio packet (decode result=" +
                               std::to_string(static_cast<int>(result)) + ")");
                }
              }
            }
          } else if (type == kMsgUdpFlushSamples ||
                     type == kMsgUdpAllSamplesFlushed) {
            if (datagram.size() != 6) {
              logger.debug("Ignored malformed legacy UDP audio-flush packet");
            } else {
              logger.debug("Received legacy UDP audio flush control (type=" +
                           std::to_string(type) + ")");
              apply_history_transition(history_turn_policy.onUdpFlush(history_now_ms()));
            }
          } else {
            logger.debug("Ignored unsupported legacy UDP message type=" +
                         std::to_string(type));
          }
        }
      }
    }

    if (!tcp_output.empty() && (tcp_revents & POLLOUT) != 0) {
      while (!tcp_output.empty()) {
        const std::vector<uint8_t>& frame = tcp_output.front();
        const SocketIoResult written = socket_compat::send(
            socket.fd(), frame.data() + tcp_output_offset,
            frame.size() - tcp_output_offset);
        if (written > 0) {
          tcp_output_offset += static_cast<size_t>(written);
          if (tcp_output_offset == frame.size()) {
            logger.debug("Sent plain TCP heartbeat frame");
            tcp_output.pop_front();
            tcp_output_offset = 0;
          }
          continue;
        }
        if (written < 0) {
          const int error = socket_compat::lastErrorCode();
          if (socket_compat::isInterrupted(error)) {
            continue;
          }
          if (socket_compat::isWouldBlock(error)) {
            break;
          }
          throw std::runtime_error("TCP heartbeat write failed: " +
                                   socket_compat::errorMessage(error));
        }
      }
    }
  }

  terminal_input.restore();
  talker_turn_timer.onConnectionDropped();
  if (ptt_enabled) {
    set_ptt(false);
  }
  apply_history_transition(history_turn_policy.finish(true));
  history_live(false, false);
  if (g_stop) {
    std::cout << "Disconnecting on request\n";
  }
}

void runV3(const Options& options, const ClientCredentials& credentials,
           bool& authenticated, SimpleGui* gui,
           voice_history::Service* history_service,
           DesktopPreferences& preferences, ConnectionIntent& connection_intent,
           AutoReconnectBackoff& reconnect_backoff,
           bool& manual_disconnect_requested) {
  authenticated = false;
  manual_disconnect_requested = false;
#ifndef _WIN32
  std::signal(SIGPIPE, SIG_IGN);
#endif
  std::signal(SIGINT, handleSignal);
  std::signal(SIGTERM, handleSignal);
  OPENSSL_init_ssl(0, nullptr);
  const Logger logger(options.verbose);
  SimpleGuiState gui_state;
  gui_state.endpoint = options.host + ":" + options.port;
  gui_state.identity = credentials.callsign;
  gui_state.status = "status.connecting_v3";
  gui_state.ptt_supported = false;
  gui_state.ptt_available = false;
  gui_state.audio_controls_enabled = false;
  gui_state.auto_reconnect = preferences.auto_reconnect;
  gui_state.settings_enabled = false;
  gui_state.playback_muted = preferences.playback_muted;
  gui_state.app_version = kClientApplicationVersion;
  gui_state.app_build_number = kClientBuildNumber;
  if (gui != nullptr) {
    gui->render(gui_state);
  }
  const std::string ca_bundle = readFile(options.ca_file);
  logger.debug("Starting SvxReflector protocol client for " + options.host + ":" +
               options.port);

  TcpSocket socket(options.host, options.port, logger);
  std::cout << "TCP connected to " << options.host << ":" << options.port << '\n';

  std::vector<uint8_t> protocol_version;
  appendU16(protocol_version, kMsgProtoVer);
  appendU16(protocol_version, 3);
  appendU16(protocol_version, 0);
  sendFrame(socket.fd(), nullptr, protocol_version, logger);
  std::cout << "Sent SvxReflector protocol version 3.0\n";

  const auto ca_info = receiveFrame(socket.fd(), nullptr, logger);
  expectType(ca_info, kMsgCAInfo, "waiting for CA information");
  verifyCAInfo(ca_info, ca_bundle, logger);
  std::cout << "Received reflector CA information; SHA-256 verified\n";

  std::vector<uint8_t> start_encryption_request;
  appendU16(start_encryption_request, kMsgStartEncryptionRequest);
  sendFrame(socket.fd(), nullptr, start_encryption_request, logger);
  const auto start_encryption = receiveFrame(socket.fd(), nullptr, logger);
  expectType(start_encryption, kMsgStartEncryption, "waiting for TLS upgrade");
  std::cout << "Reflector accepted TLS upgrade\n";

  SSL_CTX* raw_context = SSL_CTX_new(TLS_client_method());
  if (raw_context == nullptr) {
    throw std::runtime_error(opensslError("Could not create TLS context"));
  }
  const auto free_context = [](SSL_CTX* context) { SSL_CTX_free(context); };
  std::unique_ptr<SSL_CTX, decltype(free_context)> context(raw_context, free_context);

  SSL_CTX_set_min_proto_version(context.get(), TLS1_2_VERSION);
  SSL_CTX_set_verify(context.get(), SSL_VERIFY_PEER, nullptr);
  if (SSL_CTX_load_verify_locations(context.get(), options.ca_file.c_str(), nullptr) != 1) {
    throw std::runtime_error(opensslError("Could not load trusted CA file"));
  }
  if (SSL_CTX_use_certificate_chain_file(context.get(),
                                         credentials.certificate_file.c_str()) != 1) {
    throw std::runtime_error(opensslError("Could not load client certificate chain"));
  }
  if (SSL_CTX_use_PrivateKey_file(context.get(), credentials.private_key_file.c_str(),
                                  SSL_FILETYPE_PEM) != 1) {
    throw std::runtime_error(opensslError("Could not load client private key"));
  }
  if (SSL_CTX_check_private_key(context.get()) != 1) {
    throw std::runtime_error(opensslError("Client certificate and private key do not match"));
  }

  SSL* raw_ssl = SSL_new(context.get());
  if (raw_ssl == nullptr) {
    throw std::runtime_error(opensslError("Could not create TLS session"));
  }
  const auto free_ssl = [](SSL* ssl) { SSL_free(ssl); };
  std::unique_ptr<SSL, decltype(free_ssl)> ssl(raw_ssl, free_ssl);
  if (SSL_set_tlsext_host_name(ssl.get(), options.host.c_str()) != 1 ||
      SSL_set1_host(ssl.get(), options.host.c_str()) != 1 ||
      SSL_set_fd(ssl.get(),
                 socket_compat::openSslSocketDescriptor(socket.fd())) != 1) {
    throw std::runtime_error(opensslError("Could not configure TLS session"));
  }
  logger.debug("Starting mutual TLS handshake (client private-key material is never logged)");
  if (SSL_connect(ssl.get()) != 1) {
    throw std::runtime_error(opensslError("TLS handshake failed"));
  }
  if (SSL_get_verify_result(ssl.get()) != X509_V_OK) {
    throw std::runtime_error("Reflector server certificate verification failed");
  }
  std::cout << "TLS established; server certificate verified and client certificate presented\n";
  logger.debug(std::string("Negotiated TLS ") + SSL_get_version(ssl.get()) +
               " with cipher " + SSL_get_cipher_name(ssl.get()));

  std::string nonblocking_error;
  if (!socket_compat::setNonBlocking(socket.fd(), nonblocking_error)) {
    throw std::runtime_error("Could not make TCP socket nonblocking: " +
                             nonblocking_error);
  }

  enum class SessionState {
    AwaitServerInfo,
    AwaitUdpEncryptionStart,
    AwaitUdpHeartbeat,
    Connected,
  };
  SessionState state = SessionState::AwaitServerInfo;
  uint16_t client_id = 0;
  std::vector<uint8_t> udp_key;
  std::vector<uint8_t> udp_iv_rand;
  std::unique_ptr<UdpSocket> udp_socket;
  uint32_t next_udp_tx_counter = 1;
  uint64_t next_udp_rx_counter = 0;
  auto next_tcp_heartbeat = std::chrono::steady_clock::now() +
                            std::chrono::seconds(10);
  auto next_udp_heartbeat = std::chrono::steady_clock::time_point::max();
  auto last_tcp_rx = std::chrono::steady_clock::now();
  auto last_udp_rx = std::chrono::steady_clock::time_point::max();

  auto send_udp_registration = [&]() {
    const auto packet = makeUdpHeartbeatPacket(udp_key, udp_iv_rand, client_id, 0, true);
    udp_socket->send(packet);
    logger.debug("Sent encrypted UDP registration heartbeat (type=1, AAD counter=0, " +
                 std::to_string(packet.size()) + " bytes)");
    std::cout << "Sent encrypted UDP registration heartbeat\n";
    next_udp_heartbeat = std::chrono::steady_clock::now() +
                         std::chrono::seconds(15);
    last_udp_rx = std::chrono::steady_clock::now();
  };

  auto send_udp_heartbeat = [&]() {
    if (next_udp_tx_counter == 0) {
      throw std::runtime_error("UDP heartbeat counter exhausted");
    }
    const uint32_t counter = next_udp_tx_counter++;
    const auto packet = makeUdpHeartbeatPacket(udp_key, udp_iv_rand, client_id,
                                               counter, false);
    udp_socket->send(packet);
    logger.debug("Sent encrypted UDP heartbeat (type=1, counter=" +
                 std::to_string(counter) + ", " + std::to_string(packet.size()) +
                 " bytes)");
    next_udp_heartbeat = std::chrono::steady_clock::now() +
                         std::chrono::seconds(15);
  };

  enum class TlsWait { Read, Write };
  std::array<uint8_t, 16384> tls_read_buffer{};
  std::vector<uint8_t> tcp_input;
  std::deque<std::vector<uint8_t>> tcp_output;
  size_t tcp_output_offset = 0;
  TlsWait tls_read_wait = TlsWait::Read;
  TlsWait tls_write_wait = TlsWait::Write;

  auto queue_tls_frame = [&](const std::vector<uint8_t>& payload) {
    if (payload.empty() || payload.size() > 65536) {
      throw std::runtime_error("Invalid outgoing frame size");
    }
    logger.debug("Queueing TLS frame: " + frameDescription(payload));
    const uint32_t size = static_cast<uint32_t>(payload.size());
    const uint8_t prefix[] = {
        static_cast<uint8_t>((size >> 24) & 0xff),
        static_cast<uint8_t>((size >> 16) & 0xff),
        static_cast<uint8_t>((size >> 8) & 0xff),
        static_cast<uint8_t>(size & 0xff),
    };
    std::vector<uint8_t> frame;
    frame.reserve(sizeof(prefix) + payload.size());
    frame.insert(frame.end(), std::begin(prefix), std::end(prefix));
    frame.insert(frame.end(), payload.begin(), payload.end());
    if (tcp_output.empty()) {
      tls_write_wait = TlsWait::Write;
    }
    tcp_output.push_back(std::move(frame));
    next_tcp_heartbeat = std::chrono::steady_clock::now() +
                         std::chrono::seconds(10);
  };

  auto process_tcp_message = [&](const std::vector<uint8_t>& message) {
    const uint16_t type = messageType(message);
    last_tcp_rx = std::chrono::steady_clock::now();
    if (type == kMsgError) {
      throw std::runtime_error("Reflector rejected client: " + errorMessage(message));
    }
    if (type == kMsgAuthOk) {
      authenticated = true;
      gui_state.status = "status.authenticated";
      std::cout << "Reflector authenticated the client certificate\n";
    } else if (type == kMsgServerInfo) {
      if (!authenticated || state != SessionState::AwaitServerInfo) {
        throw std::runtime_error("Received unexpected server-info message");
      }
      MessageReader reader(message);
      (void)reader.readU16();
      client_id = reader.readU16();
      const auto nodes = reader.readStringVector();
      const auto codecs = reader.readStringVector();
      connection_intent.markConnected(reconnect_backoff);
      gui_state.connected = true;
      gui_state.status = "status.setting_up_udp";
      std::cout << "Connect accepted; assigned client ID " << client_id
                << ", reflector reports " << nodes.size() << " connected node(s)\n";
      std::cout << "Advertised codecs: ";
      for (size_t i = 0; i < codecs.size(); ++i) {
        std::cout << (i == 0 ? "" : ", ") << codecs[i];
      }
      std::cout << '\n';

      udp_key.resize(kUdpKeyLength);
      udp_iv_rand.resize(kUdpIvRandLength);
      if (RAND_bytes(udp_key.data(), static_cast<int>(udp_key.size())) != 1 ||
          RAND_bytes(udp_iv_rand.data(), static_cast<int>(udp_iv_rand.size())) != 1) {
        throw std::runtime_error(opensslError("Could not generate UDP session keys"));
      }
      udp_socket = std::make_unique<UdpSocket>(socket, logger);
      state = SessionState::AwaitUdpEncryptionStart;
      queue_tls_frame(makeNodeInfo(udp_iv_rand, udp_key));
      std::cout << "Sent UDP encryption parameters to reflector\n";
    } else if (type == kMsgStartUdpEncryption) {
      if (state != SessionState::AwaitUdpEncryptionStart) {
        throw std::runtime_error("Received unexpected UDP encryption start message");
      }
      state = SessionState::AwaitUdpHeartbeat;
      send_udp_registration();
    } else if (type == kMsgHeartbeat) {
      logger.debug("Received TCP heartbeat");
    } else if (type == kMsgClientCert) {
      throw std::runtime_error("Reflector requested client certificate renewal; not implemented");
    } else {
      logger.debug("Ignoring control message " + frameDescription(message));
    }
  };

  auto has_complete_tcp_frame = [&]() {
    if (tcp_input.size() < 4) {
      return false;
    }
    const uint32_t size = (static_cast<uint32_t>(tcp_input[0]) << 24) |
                          (static_cast<uint32_t>(tcp_input[1]) << 16) |
                          (static_cast<uint32_t>(tcp_input[2]) << 8) |
                          static_cast<uint32_t>(tcp_input[3]);
    if (size < 2 || size > 65536) {
      throw std::runtime_error("Reflector sent an invalid frame length");
    }
    return tcp_input.size() >= 4 + static_cast<size_t>(size);
  };

  auto process_buffered_tcp_frames = [&](size_t& frame_budget) {
    while (frame_budget > 0 && tcp_input.size() >= 4) {
      const uint32_t size = (static_cast<uint32_t>(tcp_input[0]) << 24) |
                            (static_cast<uint32_t>(tcp_input[1]) << 16) |
                            (static_cast<uint32_t>(tcp_input[2]) << 8) |
                            static_cast<uint32_t>(tcp_input[3]);
      if (size < 2 || size > 65536) {
        throw std::runtime_error("Reflector sent an invalid frame length");
      }
      const size_t frame_size = 4 + static_cast<size_t>(size);
      if (tcp_input.size() < frame_size) {
        return;
      }
      std::vector<uint8_t> message(tcp_input.begin() + 4,
                                   tcp_input.begin() + frame_size);
      tcp_input.erase(tcp_input.begin(), tcp_input.begin() + frame_size);
      logger.debug("Received TLS frame: " + frameDescription(message));
      process_tcp_message(message);
      --frame_budget;
    }
  };

  auto read_tls_frames = [&](size_t& frame_budget) {
    for (size_t read_count = 0; read_count < 8 && frame_budget > 0; ++read_count) {
      const int received = SSL_read(ssl.get(), tls_read_buffer.data(),
                                    static_cast<int>(tls_read_buffer.size()));
      if (received > 0) {
        tls_read_wait = TlsWait::Read;
        tcp_input.insert(tcp_input.end(), tls_read_buffer.begin(),
                         tls_read_buffer.begin() + received);
        process_buffered_tcp_frames(frame_budget);
        continue;
      }
      const int ssl_error = SSL_get_error(ssl.get(), received);
      if (ssl_error == SSL_ERROR_WANT_READ) {
        tls_read_wait = TlsWait::Read;
        return;
      }
      if (ssl_error == SSL_ERROR_WANT_WRITE) {
        tls_read_wait = TlsWait::Write;
        return;
      }
      if (ssl_error == SSL_ERROR_ZERO_RETURN) {
        throw std::runtime_error("Reflector closed the TLS connection");
      }
      throw std::runtime_error(opensslError("TLS read failed"));
    }
  };

  auto write_tls_frames = [&]() {
    while (!tcp_output.empty()) {
      const std::vector<uint8_t>& frame = tcp_output.front();
      const size_t remaining = frame.size() - tcp_output_offset;
      const int amount = static_cast<int>(remaining > 16384 ? 16384 : remaining);
      const int written = SSL_write(ssl.get(), frame.data() + tcp_output_offset,
                                    amount);
      if (written > 0) {
        tcp_output_offset += static_cast<size_t>(written);
        tls_write_wait = TlsWait::Write;
        if (tcp_output_offset == frame.size()) {
          tcp_output.pop_front();
          tcp_output_offset = 0;
        }
        continue;
      }
      const int ssl_error = SSL_get_error(ssl.get(), written);
      if (ssl_error == SSL_ERROR_WANT_READ) {
        tls_write_wait = TlsWait::Read;
        return;
      }
      if (ssl_error == SSL_ERROR_WANT_WRITE) {
        tls_write_wait = TlsWait::Write;
        return;
      }
      if (ssl_error == SSL_ERROR_ZERO_RETURN) {
        throw std::runtime_error("Reflector closed the TLS connection");
      }
      throw std::runtime_error(opensslError("TLS write failed"));
    }
  };

  TerminalInputMode terminal_input(gui == nullptr);
  if (gui == nullptr) {
    std::cout << "Waiting for reflector authentication and UDP setup\n";
  }
  if (gui != nullptr) {
    const SimpleGuiEvents events = gui->pollEvents(false, false);
    rememberPlaybackMute(events, preferences, history_service);
    rememberDesktopLanguage(events, preferences);
    if (events.quit_requested || events.disconnect_requested) {
      g_stop = 1;
    }
  }
  GuiRenderScheduler render_scheduler;
  std::string rendered_status = gui_state.status;
  bool rendered_connected = gui_state.connected;
  while (!g_stop && !manual_disconnect_requested) {
    const auto now = std::chrono::steady_clock::now();
    if (gui != nullptr) {
      const SimpleGuiEvents events = gui->pollEvents(false, false);
      const bool immediate_render = hasImmediateGuiChange(events) ||
                                    gui_state.status != rendered_status ||
                                    gui_state.connected != rendered_connected;
      rememberPlaybackMute(events, preferences, history_service);
      rememberDesktopLanguage(events, preferences);
      if (events.quit_requested || events.disconnect_requested) {
        g_stop = 1;
        break;
      }
      if (events.connection_toggle_requested && gui_state.connected) {
        const ConnectionIntent::Action action =
            connection_intent.toggle(true, false, reconnect_backoff);
        if (action == ConnectionIntent::Action::Disconnect) {
          manual_disconnect_requested = true;
          gui_state.connected = false;
          gui_state.status = "status.connection_failed";
          break;
        }
      }
      const bool render_active = gui_state.audio_meter_active;
      if (render_scheduler.due(now, render_active, immediate_render)) {
        gui_state.playback_muted = preferences.playback_muted;
        gui->render(gui_state);
        rendered_status = gui_state.status;
        rendered_connected = gui_state.connected;
      }
    }
    if (now >= next_tcp_heartbeat) {
      std::vector<uint8_t> heartbeat;
      appendU16(heartbeat, kMsgHeartbeat);
      queue_tls_frame(heartbeat);
    }
    if (udp_socket && now >= next_udp_heartbeat) {
      if (state == SessionState::AwaitUdpHeartbeat) {
        send_udp_registration();
      } else if (state == SessionState::Connected) {
        send_udp_heartbeat();
      }
    }
    if (state == SessionState::Connected &&
        now - last_udp_rx > std::chrono::seconds(60)) {
      throw std::runtime_error("UDP heartbeat timeout");
    }
    if (now - last_tcp_rx > std::chrono::seconds(15)) {
      throw std::runtime_error("TCP heartbeat timeout");
    }

    SocketPollDescriptor descriptors[3]{};
    descriptors[0].fd = socket.fd();
    descriptors[0].events = POLLIN;
    descriptors[1].fd = socket_compat::kInvalidSocket;
    descriptors[2].fd = socket_compat::kInvalidSocket;
    if (tls_read_wait == TlsWait::Write ||
        (!tcp_output.empty() && tls_write_wait == TlsWait::Write)) {
      descriptors[0].events |= POLLOUT;
    }
    SocketPollCount descriptor_count = 1;
    if (udp_socket) {
      descriptors[1].fd = udp_socket->fd();
      descriptors[1].events = POLLIN;
      descriptor_count = 2;
    }
#ifndef _WIN32
    if (terminal_input.enabled()) {
      descriptors[2].fd = STDIN_FILENO;
      descriptors[2].events = POLLIN;
      descriptor_count = 3;
    }
#endif

    int poll_result;
    const int poll_timeout = (SSL_pending(ssl.get()) > 0 ||
                              has_complete_tcp_frame())
                                 ? 0
                                 : (gui != nullptr ? 16 : 250);
    do {
      poll_result = socket_compat::poll(descriptors, descriptor_count, poll_timeout);
    } while (poll_result < 0 &&
             socket_compat::isInterrupted(socket_compat::lastErrorCode()) &&
             !g_stop);
    if (g_stop) {
      break;
    }
    if (poll_result < 0) {
      throw std::runtime_error("poll failed: " +
                               socket_compat::lastErrorMessage());
    }
    if ((descriptors[0].revents & POLLNVAL) != 0) {
      throw std::runtime_error("poll reported an invalid TCP socket");
    }
    if (udp_socket && (descriptors[1].revents & POLLNVAL) != 0) {
      throw std::runtime_error("poll reported an invalid UDP socket");
    }
#ifdef _WIN32
    if (terminal_input.enabled()) {
      const int key = socket_compat::readConsoleKey();
      if (key == 'q' || key == 'Q') {
        g_stop = 1;
        break;
      }
    }
#else
    if (terminal_input.enabled() && (descriptors[2].revents & POLLNVAL) != 0) {
      throw std::runtime_error("poll reported an invalid terminal input descriptor");
    }
    if (terminal_input.enabled()) {
      const short terminal_revents = descriptors[2].revents;
      if ((terminal_revents & POLLIN) != 0) {
        char key = 0;
        const ssize_t received = ::read(STDIN_FILENO, &key, 1);
        if (received == 1 && (key == 'q' || key == 'Q')) {
          g_stop = 1;
          break;
        }
        if (received < 0 && errno != EINTR && errno != EAGAIN &&
            errno != EWOULDBLOCK) {
          throw std::runtime_error("Terminal input failed: " +
                                   std::string(std::strerror(errno)));
        }
        if (received == 0) {
          g_stop = 1;
          break;
        }
      }
      if ((terminal_revents & (POLLHUP | POLLERR)) != 0) {
        g_stop = 1;
        break;
      }
    }
#endif

    size_t tcp_frame_budget = 32;
    process_buffered_tcp_frames(tcp_frame_budget);
    const short tcp_revents = descriptors[0].revents;
    const bool tcp_read_ready =
        (tls_read_wait == TlsWait::Read &&
         (SSL_pending(ssl.get()) > 0 ||
          (tcp_revents & (POLLIN | POLLHUP | POLLERR)) != 0)) ||
        (tls_read_wait == TlsWait::Write && (tcp_revents & POLLOUT) != 0);
    if (tcp_read_ready && tcp_frame_budget > 0) {
      read_tls_frames(tcp_frame_budget);
    }

    if (udp_socket && (descriptors[1].revents & (POLLIN | POLLHUP | POLLERR)) != 0) {
      const auto datagram = udp_socket->receive();
      if (!datagram.empty()) {
        std::vector<uint8_t> plaintext;
        uint32_t counter = 0;
        if (!decryptUdpDatagram(datagram, udp_key, udp_iv_rand, plaintext, counter)) {
          logger.debug("Ignored UDP datagram with invalid AES-GCM authentication tag");
        } else if (plaintext.size() >= 2) {
          if (static_cast<uint64_t>(counter) < next_udp_rx_counter) {
            logger.debug("Ignored replayed UDP datagram (counter=" +
                         std::to_string(counter) + ")");
          } else {
            if (static_cast<uint64_t>(counter) > next_udp_rx_counter) {
              logger.debug("UDP receive counter gap: expected " +
                           std::to_string(next_udp_rx_counter) + ", received " +
                           std::to_string(counter));
            }
            next_udp_rx_counter = static_cast<uint64_t>(counter) + 1;
            const uint16_t type = static_cast<uint16_t>(
                (static_cast<uint16_t>(plaintext[0]) << 8) |
                static_cast<uint16_t>(plaintext[1]));
            last_udp_rx = std::chrono::steady_clock::now();
            if (type == kMsgUdpHeartbeat) {
              logger.debug("Received encrypted UDP heartbeat (type=1, counter=" +
                           std::to_string(counter) + ")");
              if (state == SessionState::AwaitUdpHeartbeat) {
                state = SessionState::Connected;
                gui_state.connected = true;
                gui_state.status = "status.connected";
                std::cout << "Bidirectional encrypted UDP heartbeat verified\n";
                std::cout << "SvxReflector session is connected; no audio or PTT is sent. Press q/Q or Ctrl-C to stop.\n";
              }
            } else {
              logger.debug("Ignored encrypted UDP message type " +
                           std::to_string(type));
            }
          }
        }
      }
    }

    const bool tcp_write_ready =
        (tls_write_wait == TlsWait::Read && (tcp_revents & POLLIN) != 0) ||
        (tls_write_wait == TlsWait::Write && (tcp_revents & POLLOUT) != 0);
    if (!tcp_output.empty() && tcp_write_ready) {
      write_tls_frames();
    }
  }

  terminal_input.restore();
  if (g_stop) {
    std::cout << "Disconnecting on request\n";
  }
  SSL_shutdown(ssl.get());
}

}  // namespace

int runClient(int argc, char** argv) {
#ifdef _WIN32
  if (desktop_output_policy::explicitConsoleRequested(argc, argv)) {
      attachOrAllocateConsole();
    }
#endif
  const bool gui_mode_requested =
        !desktop_output_policy::explicitConsoleRequested(argc, argv);
  Options options;
  try {
    options = parseOptions(argc, argv);
  } catch (const std::exception& error) {
    std::ostringstream message;
    message << "Command-line error: " << error.what() << "\n\n";
    if (!gui_mode_requested) {
      std::cerr << message.str();
      printUsage(argv[0]);
    } else {
      message << "Run with --help for usage.";
      showFatalError(message.str(), true);
    }
    return 2;
  }
  if (options.help) {
    printUsage(argv[0]);
    return 0;
  }

  desktop_output_policy::QuietStreams quiet_gui_output(
      desktop_output_policy::quietGui(options.verbose, options.textmode));
  if (options.verbose || options.textmode) {
    SDL_LogSetAllPriority(SDL_LOG_PRIORITY_INFO);
  } else {
    SDL_LogSetOutputFunction([](void*, int, SDL_LogPriority, const char*) {},
                             nullptr);
  }

  DesktopPreferences preferences = loadDesktopPreferences();
  std::unique_ptr<voice_history::Service> history_service;
#if defined(SVX_ENABLE_VOICE_HISTORY)
  try {
    const auto settings_path = desktopPreferencesPath();
    history_service = voice_history::createService(
        (settings_path.parent_path() / "history").string(),
        preferences.history_limit_mb);
    playback_mute_detail::apply(preferences.playback_muted, history_service.get(),
                                static_cast<AudioOutputBackend*>(nullptr));
    history_service->setSpeed(preferences.history_playback_speed_percent / 100.0);
    history_service->setRecordingEnabled(preferences.history_recording_enabled);
  } catch (const std::exception& error) {
    std::cerr << "Voice history is unavailable: " << error.what() << '\n';
  }
#endif
  if (!options.connection_host_overridden && !preferences.server.empty()) {
    options.host = preferences.server;
  }
  if (!options.connection_port_overridden && !preferences.port.empty()) {
    options.port = preferences.port;
  }
  const bool has_connection_endpoint = !options.host.empty();
  const bool connection_endpoint_available =
      !options.host.empty();
  if (!options.callsign_overridden && !preferences.username.empty()) {
    options.callsign = preferences.username;
  }

  std::unique_ptr<SimpleGui> gui;
  int microphone_gain_percent = preferences.microphone_gain_percent;
  int rx_volume_percent = preferences.rx_volume_percent;
  int tx_bass_percent = std::clamp(preferences.tx_bass_percent, 0, 100);
  int tx_treble_percent = std::clamp(preferences.tx_treble_percent, 0, 100);
  int ptt_lock_timer_seconds =
      TxSafetyTimer::clampPttLockSeconds(preferences.ptt_lock_timer_seconds);
  int tx_timer_seconds = TxSafetyTimer::clampTxSeconds(preferences.tx_timer_seconds);
  preferences.tx_bass_percent = tx_bass_percent;
  preferences.tx_treble_percent = tx_treble_percent;
  preferences.ptt_lock_timer_seconds = ptt_lock_timer_seconds;
  preferences.tx_timer_seconds = tx_timer_seconds;
  auto rememberAudioLevels = [&](const SimpleGuiEvents& events) {
    if (events.audio_levels_changed) {
      microphone_gain_percent = events.microphone_gain_percent;
      rx_volume_percent = events.rx_volume_percent;
      preferences.microphone_gain_percent = microphone_gain_percent;
      preferences.rx_volume_percent = rx_volume_percent;
      persistDesktopPreferences(preferences);
    }
  };
  auto rememberToneControls = [&](const SimpleGuiEvents& events) {
    if (events.tx_tone_changed) {
      tx_bass_percent = std::clamp(events.tx_bass_percent, 0, 100);
      tx_treble_percent = std::clamp(events.tx_treble_percent, 0, 100);
      preferences.tx_bass_percent = tx_bass_percent;
      preferences.tx_treble_percent = tx_treble_percent;
      persistDesktopPreferences(preferences);
    }
  };
  auto rememberPttTimers = [&](const SimpleGuiEvents& events) {
    if (events.ptt_timers_changed) {
      ptt_lock_timer_seconds =
          TxSafetyTimer::clampPttLockSeconds(events.ptt_lock_timer_seconds);
      tx_timer_seconds = TxSafetyTimer::clampTxSeconds(events.tx_timer_seconds);
      preferences.ptt_lock_timer_seconds = ptt_lock_timer_seconds;
      preferences.tx_timer_seconds = tx_timer_seconds;
      persistDesktopPreferences(preferences);
    }
  };
  auto rememberPttKey = [&](const SimpleGuiEvents& events) {
    if (events.ptt_key_changed) {
      preferences.ptt_key_code = events.ptt_key_code;
      persistDesktopPreferences(preferences);
    }
  };
  auto rememberPersistentGuiEvents = [&](const SimpleGuiEvents& events) {
    rememberPlaybackMute(events, preferences, history_service.get());
    rememberAudioLevels(events);
    rememberToneControls(events);
    rememberPttTimers(events);
    rememberPttKey(events);
    if (events.history_recording_changed) {
      preferences.history_recording_enabled = events.history_recording_enabled;
      if (history_service) { try { history_service->setRecordingEnabled(preferences.history_recording_enabled); } catch (...) {} }
      persistDesktopPreferences(preferences);
    }
    if (events.auto_reconnect_changed) {
      preferences.auto_reconnect = events.auto_reconnect;
      persistDesktopPreferences(preferences);
    }
    if (events.history_limit_changed) {
      preferences.history_limit_mb = std::clamp(events.history_limit_mb, voice_history::kMinLimitMb, voice_history::kMaxLimitMb);
      if (history_service) { try { history_service->setLimitMb(preferences.history_limit_mb); } catch (...) {} }
      persistDesktopPreferences(preferences);
    }
    if (events.history_playback_speed_changed) {
      preferences.history_playback_speed_percent = events.history_playback_speed_percent;
      if (history_service) {
        try { history_service->setSpeed(preferences.history_playback_speed_percent / 100.0); }
        catch (...) {}
      }
      persistDesktopPreferences(preferences);
    }
    if (events.history_clear_requested && history_service) { try { history_service->clear(); } catch (...) {} }
    rememberDesktopLanguage(events, preferences);
    rememberServerProfiles(events, preferences, gui.get());
  };
  auto applyConnectionSettings = [&](const SimpleGuiSettings& input) {
    SimpleGuiSettings settings = input;
    settings.username =
        client_settings::uppercaseUsername(std::move(settings.username));
    options.host = settings.server;
    options.port = settings.port;
    options.callsign = settings.username;
    options.password = settings.password;
    options.password_overridden = true;
    options.v1_credentials_overridden = true;
    preferences.server = settings.server;
    preferences.port = settings.port;
    preferences.username = settings.username;
    const auto explicitly_selected_profile = std::find_if(
        preferences.server_profiles.begin(), preferences.server_profiles.end(),
        [&](const client_settings::ServerProfile& profile) {
          return profile.name == settings.active_server_profile_name &&
                 client_settings::serverProfileMatchesIdentity(
                     profile, settings.server, settings.port, settings.username) &&
                 profile.password == settings.password;
        });
    if (explicitly_selected_profile != preferences.server_profiles.end()) {
      preferences.active_server_profile_name =
          explicitly_selected_profile->name;
    } else {
      preferences.active_server_profile_name =
          client_settings::serverProfileNameForCredentials(
              preferences, settings.server, settings.port, settings.username,
              settings.password);
    }
    settings.active_server_profile_name =
        preferences.active_server_profile_name;
    persistDesktopPreferences(preferences);
    return settings;
  };
  AutoReconnectBackoff reconnect_backoff;
  ConnectionIntent connection_intent;

  try {
    [[maybe_unused]] socket_compat::Runtime socket_runtime;
    SimpleGuiState startup_state;
    bool has_startup_state = false;
    if (!options.textmode) {
      gui = std::make_unique<SimpleGui>();
#if defined(__APPLE__)
      svx_macos_apply_bundle_app_icon();
#endif
      gui->setHistoryService(history_service.get());
      gui->setLanguage(preferences.language);
      gui->setServerProfiles(preferences.server_profiles);
      SimpleGuiSettings initial_settings;
      initial_settings.server = options.host;
      initial_settings.port = options.port;
      initial_settings.username = options.callsign.empty()
                                     ? std::string{}
                                     : client_settings::uppercaseUsername(
                                           options.callsign);
      initial_settings.password = initial_settings.username.empty()
                                     ? std::string{}
                                     : passwordForIdentity(
                                           options, preferences,
                                           initial_settings.username);
      initial_settings.active_server_profile_name =
          preferences.active_server_profile_name;
      gui->setSettings(initial_settings);
      gui->setPttKey(preferences.ptt_key_code);

      startup_state.endpoint = options.host.empty()
                                   ? std::string{}
                                   : options.host + ":" + options.port;
      if (!connection_endpoint_available) {
        startup_state.status = "status.disconnected";
      }
      startup_state.identity = options.v3
                                  ? "V3 CERT"
                                  : options.callsign;
      startup_state.ptt_supported = !options.v3;
      startup_state.audio_controls_enabled = !options.v3;
      startup_state.microphone_gain_percent = microphone_gain_percent;
      startup_state.rx_volume_percent = rx_volume_percent;
      startup_state.tx_bass_percent = tx_bass_percent;
      startup_state.tx_treble_percent = tx_treble_percent;
      startup_state.ptt_lock_timer_seconds = ptt_lock_timer_seconds;
      startup_state.tx_timer_seconds = tx_timer_seconds;
      startup_state.auto_reconnect = preferences.auto_reconnect;
      startup_state.playback_muted = preferences.playback_muted;
      startup_state.app_version = kClientApplicationVersion;
      startup_state.app_build_number = kClientBuildNumber;
      startup_state.history_recording_enabled = preferences.history_recording_enabled;
      startup_state.history_available = history_service != nullptr;
      startup_state.history_limit_mb = preferences.history_limit_mb;
      startup_state.settings_enabled = !options.v3;
      has_startup_state = true;
      gui->render(startup_state);
    }

    if (!options.v3 && gui != nullptr && !connection_endpoint_available) {
      // No saved server and no explicit CLI host: stay offline instead of
      // falling back to a built-in server. Settings remain reachable.
      SimpleGuiState offline_state = has_startup_state ? startup_state : SimpleGuiState{};
      offline_state.endpoint = std::string{};
      offline_state.status = "status.disconnected";
      gui->render(offline_state);
      bool connect_requested = false;
      GuiRenderScheduler offline_render_scheduler;
      while (!g_stop && !connect_requested) {
        const SimpleGuiEvents events = gui->pollEvents(false, false);
        const bool immediate_render = hasImmediateGuiChange(events);
        rememberPersistentGuiEvents(events);
        offline_state.microphone_gain_percent = microphone_gain_percent;
        offline_state.rx_volume_percent = rx_volume_percent;
        offline_state.tx_bass_percent = tx_bass_percent;
        offline_state.tx_treble_percent = tx_treble_percent;
        offline_state.ptt_lock_timer_seconds = ptt_lock_timer_seconds;
        offline_state.tx_timer_seconds = tx_timer_seconds;
        offline_state.auto_reconnect = preferences.auto_reconnect;
        offline_state.playback_muted = preferences.playback_muted;
        offline_state.history_recording_enabled = preferences.history_recording_enabled;
        offline_state.history_available = history_service != nullptr;
        offline_state.history_limit_mb = preferences.history_limit_mb;
        if (events.quit_requested || events.disconnect_requested) {
          return 0;
        }
        if (events.settings_applied) {
          SimpleGuiSettings settings = events.settings;
          settings.username =
              client_settings::uppercaseUsername(std::move(settings.username));
          try {
            validateGuiSettings(settings);
          } catch (const std::exception& error) {
            std::cerr << "Invalid GUI connection settings: " << error.what() << '\n';
            continue;
          }
          settings = applyConnectionSettings(settings);
          gui->setSettings(settings);
          connection_intent.prepareExplicitConnectionAttempt();
          reconnect_backoff.cancel();
          connect_requested = true;
          break;
        }
        if (events.connection_toggle_requested && options.host.empty()) {
          gui->openServerSettings();
        } else if (events.connection_toggle_requested && !options.host.empty()) {
          const ConnectionIntent::Action action = connection_intent.toggle(
              false, false, reconnect_backoff);
          if (action == ConnectionIntent::Action::Connect) {
            connect_requested = true;
            break;
          }
        }
        if (offline_render_scheduler.due(SteadyClock::now(), false,
                                         immediate_render))
          gui->render(offline_state);
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
      }
      if (!connect_requested) {
        return 0;
      }
    }

    if (!options.v3) {
      bool gui_toggle_mode = false;
      bool reconnect_eligible = false;
      while (!g_stop) {
        if (options.callsign.empty()) {
          // No explicit V1 identity provided; wait for user to configure
          // via GUI settings instead of falling back to built-in usernames.
          if (gui != nullptr) {
            SimpleGuiState wait_state;
            wait_state.endpoint = options.host.empty()
                                    ? std::string{}
                                    : options.host + ":" + options.port;
            wait_state.identity = std::string{};
            wait_state.status = "status.connection_failed";
            wait_state.settings_enabled = true;
            wait_state.audio_controls_enabled = true;
            wait_state.microphone_gain_percent = microphone_gain_percent;
            wait_state.rx_volume_percent = rx_volume_percent;
            wait_state.tx_bass_percent = tx_bass_percent;
            wait_state.tx_treble_percent = tx_treble_percent;
            wait_state.ptt_lock_timer_seconds = ptt_lock_timer_seconds;
            wait_state.tx_timer_seconds = tx_timer_seconds;
            wait_state.auto_reconnect = preferences.auto_reconnect;
            wait_state.history_recording_enabled = preferences.history_recording_enabled;
            wait_state.history_available = history_service != nullptr;
            wait_state.history_limit_mb = preferences.history_limit_mb;
            gui->render(wait_state);
          }
          std::this_thread::sleep_for(std::chrono::seconds(1));
          continue;
        }
        const std::vector<std::string> callsigns = {options.callsign};
        bool reconnect_requested = false;
        bool retry_scheduled = false;
        bool manual_disconnect_completed = false;
        bool stop_fallback_after_failure = false;
        std::string last_connection_error;
        for (size_t i = 0; i < callsigns.size(); ++i) {
          if (g_stop) {
            return 0;
          }
          const std::string& callsign = callsigns[i];
          std::cout << "Connection attempt " << (i + 1) << "/" << callsigns.size()
                    << " using V1 identity " << callsign << '\n';
          bool authenticated = false;
          bool session_established = false;
          bool manual_disconnect_requested = false;
          Options attempt_options = options;
          try {
            attempt_options.password =
                passwordForIdentity(options, preferences, callsign);
            runV1(attempt_options, callsign, authenticated, session_established,
                  gui.get(), gui_toggle_mode, microphone_gain_percent,
                  rx_volume_percent, tx_bass_percent, tx_treble_percent,
                  ptt_lock_timer_seconds, tx_timer_seconds, preferences,
                  connection_intent, reconnect_backoff,
                  manual_disconnect_requested, history_service.get());
            if (!manual_disconnect_requested) {
              return 0;
            }
            if (authenticated) {
              options.callsign = callsign;
              options.callsign_overridden = true;
              options.v1_credentials_overridden = true;
              options.password = attempt_options.password;
              options.password_overridden = true;
            }
            reconnect_eligible = false;
            manual_disconnect_completed = true;
            break;
          } catch (const ReconnectRequested& request) {
            validateGuiSettings(request.settings);
            const SimpleGuiSettings settings =
                applyConnectionSettings(request.settings);
            if (gui != nullptr) {
              gui->setSettings(settings);
            }
            connection_intent.prepareExplicitConnectionAttempt();
            reconnect_backoff.cancel();
            reconnect_requested = true;
            break;
          } catch (const GuiRendererRecoveryError&) {
            throw;
          } catch (const std::exception& error) {
            if (manual_disconnect_requested) {
              if (authenticated) {
                options.callsign = callsign;
                options.callsign_overridden = true;
                options.v1_credentials_overridden = true;
                options.password = attempt_options.password;
                options.password_overridden = true;
              }
              reconnect_eligible = false;
              manual_disconnect_completed = true;
              std::cerr << "Manual disconnect shutdown reported an error; staying offline: "
                        << error.what() << '\n';
              break;
            }
            last_connection_error = error.what();
            std::cerr << "Connection attempt for " << callsign
                      << " failed: " << last_connection_error << '\n';
            if (session_established) {
              reconnect_eligible = true;
              reconnect_backoff.resetAfterConnection();
            }
            if (gui != nullptr && reconnect_eligible) {
              gui->inhibitPttUntilReleased();
            }
            if (authenticated) {
              options.callsign = callsign;
              options.callsign_overridden = true;
              options.v1_credentials_overridden = true;
              options.password = attempt_options.password;
              options.password_overridden = true;
              stop_fallback_after_failure = true;
            }
            if (reconnect_eligible) {
              stop_fallback_after_failure = true;
            }
            if (gui != nullptr) {
              const SimpleGuiEvents events = gui->pollEvents(false, gui_toggle_mode);
              rememberPersistentGuiEvents(events);
              if (events.quit_requested || events.disconnect_requested) {
                return 0;
              }
              if (events.settings_applied) {
                SimpleGuiSettings settings = events.settings;
                settings.username = client_settings::uppercaseUsername(
                    std::move(settings.username));
                validateGuiSettings(settings);
                settings = applyConnectionSettings(settings);
                gui->setSettings(settings);
                connection_intent.prepareExplicitConnectionAttempt();
                if (reconnect_eligible) {
                  gui->inhibitPttUntilReleased();
                }
                reconnect_backoff.cancel();
                reconnect_requested = true;
                break;
              }
              if (events.connection_toggle_requested) {
                const ConnectionIntent::Action action =
                    connection_intent.toggle(false, false, reconnect_backoff);
                if (action == ConnectionIntent::Action::Connect) {
                  gui->inhibitPttUntilReleased();
                  reconnect_requested = true;
                  break;
                }
              }
            }
            if (gui != nullptr && connection_intent.scheduleRetry(
                                     preferences.auto_reconnect,
                                     reconnect_eligible, SteadyClock::now(),
                                     reconnect_backoff)) {
              retry_scheduled = true;
              break;
            }
            if (stop_fallback_after_failure) {
              std::cerr << "The reflector had already authenticated this identity; "
                           "not trying another callsign.\n";
              break;
            }
          }
        }
        if (manual_disconnect_completed) {
          reconnect_eligible = false;
          retry_scheduled = false;
        }
        if (reconnect_requested) {
          continue;
        }
        if (g_stop) {
          return 0;
        }
        if (!manual_disconnect_completed) {
          if (stop_fallback_after_failure) {
            std::cerr << "Connection failed after authentication: "
                      << last_connection_error << '\n';
          } else if (options.callsign.empty()) {
            std::cerr << "Connection failed: no V1 identity configured "
                      << last_connection_error << '\n';
          } else {
            std::cerr << "Connection failed for " << options.callsign << ": "
                      << last_connection_error << '\n';
          }
        }
        if (gui == nullptr) {
          return 1;
        }

        SimpleGuiState failure_state;
        failure_state.endpoint = options.host + ":" + options.port;
        failure_state.identity = options.callsign;
        failure_state.status = svx::connection_error::failureStatusKey(
            svx::connection_error::classify(last_connection_error),
            retry_scheduled, preferences.auto_reconnect,
            connection_intent.manuallyOffline());
        failure_state.settings_enabled = true;
        failure_state.audio_controls_enabled = true;
        failure_state.microphone_gain_percent = microphone_gain_percent;
        failure_state.rx_volume_percent = rx_volume_percent;
        failure_state.tx_bass_percent = tx_bass_percent;
        failure_state.tx_treble_percent = tx_treble_percent;
        failure_state.ptt_lock_timer_seconds = ptt_lock_timer_seconds;
        failure_state.tx_timer_seconds = tx_timer_seconds;
        failure_state.auto_reconnect = preferences.auto_reconnect;
        failure_state.history_recording_enabled = preferences.history_recording_enabled;
        failure_state.history_available = history_service != nullptr;
        failure_state.history_limit_mb = preferences.history_limit_mb;
        bool retry_wait_armed = retry_scheduled;
        failure_state.reconnect_wait_seconds = retry_wait_armed && preferences.auto_reconnect
            ? reconnect_backoff.secondsRemaining(SteadyClock::now()) : -1;
        gui->render(failure_state);
        bool retry_due_reached = false;
        GuiRenderScheduler failure_render_scheduler;
        while (!g_stop) {
          const SimpleGuiEvents events = gui->pollEvents(false, gui_toggle_mode);
          const bool immediate_render = hasImmediateGuiChange(events);
          rememberPersistentGuiEvents(events);
          failure_state.microphone_gain_percent = microphone_gain_percent;
          failure_state.rx_volume_percent = rx_volume_percent;
          failure_state.tx_bass_percent = tx_bass_percent;
          failure_state.tx_treble_percent = tx_treble_percent;
          failure_state.ptt_lock_timer_seconds = ptt_lock_timer_seconds;
          failure_state.tx_timer_seconds = tx_timer_seconds;
          failure_state.auto_reconnect = preferences.auto_reconnect;
          failure_state.history_recording_enabled = preferences.history_recording_enabled;
          failure_state.history_available = history_service != nullptr;
          failure_state.history_limit_mb = preferences.history_limit_mb;
          if (events.quit_requested || events.disconnect_requested) {
            reconnect_backoff.cancel();
            return 0;
          }
          if (events.auto_reconnect_changed) {
            retry_wait_armed = connection_intent.setAutoReconnect(
                preferences.auto_reconnect, reconnect_eligible,
                SteadyClock::now(), reconnect_backoff);
            if (!retry_wait_armed) {
              retry_scheduled = false;
            }
          }
          if (events.settings_applied) {
            SimpleGuiSettings settings = events.settings;
            settings.username =
                client_settings::uppercaseUsername(std::move(settings.username));
            try {
              validateGuiSettings(settings);
            } catch (const std::exception& error) {
              std::cerr << "Invalid GUI connection settings: " << error.what() << '\n';
              continue;
            }
            settings = applyConnectionSettings(settings);
            gui->setSettings(settings);
            connection_intent.prepareExplicitConnectionAttempt();
            if (reconnect_eligible) {
              gui->inhibitPttUntilReleased();
            }
            reconnect_backoff.cancel();
            reconnect_requested = true;
            break;
          }
          if (events.connection_toggle_requested) {
            const ConnectionIntent::Action action = connection_intent.toggle(
                false, retry_wait_armed && preferences.auto_reconnect,
                reconnect_backoff);
            if (action == ConnectionIntent::Action::CancelRetry) {
              retry_wait_armed = false;
              retry_scheduled = false;
            } else if (action == ConnectionIntent::Action::Connect) {
              gui->inhibitPttUntilReleased();
              reconnect_requested = true;
              break;
            }
          }
          if (retry_wait_armed && preferences.auto_reconnect &&
              reconnect_backoff.consumeIfDue(SteadyClock::now())) {
            retry_due_reached = true;
            break;
          }
          failure_state.status = retry_wait_armed && preferences.auto_reconnect
                                     ? "status.connecting"
                                     : (connection_intent.manuallyOffline()
                                            ? "status.disconnected"
                                            : "status.connection_failed");
          failure_state.reconnect_wait_seconds = retry_wait_armed && preferences.auto_reconnect
              ? reconnect_backoff.secondsRemaining(SteadyClock::now()) : -1;
          const auto render_time = SteadyClock::now();
          if (failure_render_scheduler.due(render_time, false, immediate_render))
            gui->render(failure_state);
          std::this_thread::sleep_for(std::chrono::milliseconds(16));
        }
        if (retry_due_reached && gui != nullptr && reconnect_eligible) {
          gui->inhibitPttUntilReleased();
        }
        if (reconnect_requested || retry_due_reached) {
          continue;
        }
        return 0;
      }
      return 0;
    }

    auto waitForV3ManualConnect = [&]() {
      if (gui == nullptr) {
        return false;
      }
      SimpleGuiState offline_state;
      offline_state.endpoint = options.host.empty()
                                   ? std::string{}
                                   : options.host + ":" + options.port;
      offline_state.identity = "V3 CERT";
      offline_state.status =
          options.host.empty() || connection_intent.manuallyOffline()
              ? "status.disconnected"
              : "status.connection_failed";
      offline_state.ptt_supported = false;
      offline_state.ptt_available = false;
      offline_state.audio_controls_enabled = false;
      offline_state.settings_enabled = false;
      offline_state.auto_reconnect = preferences.auto_reconnect;
      offline_state.playback_muted = preferences.playback_muted;
      GuiRenderScheduler offline_render_scheduler;
      while (!g_stop) {
        const SimpleGuiEvents events = gui->pollEvents(false, false);
        const bool immediate_render = hasImmediateGuiChange(events);
        rememberPlaybackMute(events, preferences, history_service.get());
        rememberDesktopLanguage(events, preferences);
        if (events.quit_requested || events.disconnect_requested) {
          g_stop = 1;
          return false;
        }
        if (events.connection_toggle_requested && !options.host.empty()) {
          const ConnectionIntent::Action action = connection_intent.toggle(
              false, false, reconnect_backoff);
          if (action == ConnectionIntent::Action::Connect) {
            return true;
          }
        }
        offline_state.playback_muted = preferences.playback_muted;
        if (offline_render_scheduler.due(SteadyClock::now(), false,
                                         immediate_render))
          gui->render(offline_state);
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
      }
      return false;
    };

    if (gui != nullptr && !connection_endpoint_available) {
      // V3 GUI without a saved or CLI host stays offline and never attempts
      // a connection; settings stay disabled (connect-only), so the toggle
      // is ignored here and only quit is handled.
      if (!waitForV3ManualConnect()) {
        return 0;
      }
    }

    bool v3_manual_mode = false;
    while (!g_stop) {
      const std::vector<ClientCredentials> attempts =
          makeCredentialAttempts(options);
      bool manually_disconnected = false;
      bool manual_connect_requested = false;
      for (size_t i = 0; i < attempts.size(); ++i) {
        const ClientCredentials& credentials = attempts[i];
        if (credentials.certificate_file.empty() || credentials.private_key_file.empty()) {
          std::cerr << "Skipping callsign " << credentials.callsign
                    << ": the certificate/key filenames must start with the base callsign "
                    << attempts.front().callsign << " to derive suffixed filenames\n";
          continue;
        }
        if (!fileExists(credentials.certificate_file) ||
            !fileExists(credentials.private_key_file)) {
          std::cerr << "Skipping callsign " << credentials.callsign
                    << ": certificate or private key file is missing (expected "
                    << credentials.certificate_file << " and "
                    << credentials.private_key_file << ")\n";
          continue;
        }
        std::string certificate_callsign;
        try {
          certificate_callsign = certificateCommonName(credentials.certificate_file);
        } catch (const std::exception& error) {
          std::cerr << "Skipping callsign " << credentials.callsign
                    << ": could not read certificate identity: " << error.what()
                    << '\n';
          continue;
        }
        if (certificate_callsign != credentials.callsign) {
          std::cerr << "Skipping callsign " << credentials.callsign
                    << ": certificate common name is " << certificate_callsign
                    << " instead\n";
          continue;
        }

        std::cout << "Connection attempt " << (i + 1) << "/" << attempts.size()
                  << " using certificate identity " << credentials.callsign << '\n';
        bool authenticated = false;
        bool manual_disconnect_requested = false;
        try {
          runV3(options, credentials, authenticated, gui.get(),
                history_service.get(), preferences, connection_intent, reconnect_backoff,
                manual_disconnect_requested);
          if (!manual_disconnect_requested) {
            manually_disconnected = true;
            break;
          }
          return 0;
        } catch (const GuiRendererRecoveryError&) {
          throw;
        } catch (const std::exception& error) {
          if (manual_disconnect_requested) {
            manually_disconnected = true;
            break;
          }
          std::cerr << "Connection attempt for " << credentials.callsign
                    << " failed: " << error.what() << '\n';
          if (authenticated) {
            std::cerr << "The reflector had already authenticated this identity; "
                         "not trying another callsign.\n";
            if (!v3_manual_mode) {
              return 1;
            }
            break;
          }
          if (gui != nullptr) {
            const SimpleGuiEvents events = gui->pollEvents(false, false);
            rememberPlaybackMute(events, preferences, history_service.get());
            rememberDesktopLanguage(events, preferences);
            if (events.quit_requested || events.disconnect_requested) {
              return 0;
            }
            if (events.connection_toggle_requested &&
                connection_intent.toggle(false, false, reconnect_backoff) ==
                    ConnectionIntent::Action::Connect) {
              manual_connect_requested = true;
              break;
            }
          }
        }
      }

      if (manually_disconnected) {
        v3_manual_mode = true;
        if (!waitForV3ManualConnect()) {
          return 0;
        }
        continue;
      }
      if (manual_connect_requested) {
        v3_manual_mode = true;
        continue;
      }
      if (v3_manual_mode) {
        if (!waitForV3ManualConnect()) {
          return 0;
        }
        continue;
      }
      std::cerr << "Connection failed: no V3 callsign identity was accepted. "
                   "Tried the base identity, then its 1 and 2 suffixes where "
                   "matching credentials were available.\n";
      return 1;
    }
    return 0;
  } catch (const GuiRendererRecoveryError& error) {
    showFatalError(error.what(), !options.textmode && !options.verbose);
    return 1;
  } catch (const std::exception& error) {
    showFatalError(std::string("Connection failed: ") + error.what(),
                   !options.textmode && !options.verbose);
    return 1;
  }
}

#ifdef _WIN32
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
  return runClient(__argc, __argv);
}
#else
int main(int argc, char** argv) { return runClient(argc, argv); }
#endif
