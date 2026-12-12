#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "native_language_menu.hpp"
#include "ptt_tone.hpp"
#include <SDL.h>
#include <mmsystem.h>

#include <SDL_syswm.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>


namespace {


constexpr UINT kFirstMenuCommand = 1;
UINT g_main_window_id = 0;
HWND g_main_hwnd = nullptr;
bool g_position_watch_installed = false;

void clampTitlebar(HWND hwnd, int& x, int& y, const MONITORINFO& monitor) {
  RECT r{};
  if (!GetWindowRect(hwnd, &r)) return;
  const int width = r.right - r.left, height = r.bottom - r.top;
  const int visible_title = std::min(32, height);
  if (width > monitor.rcWork.right - monitor.rcWork.left) x = monitor.rcWork.left;
  else x = std::clamp(x, static_cast<int>(monitor.rcWork.left) - width + visible_title,
                      static_cast<int>(monitor.rcWork.right) - visible_title);
  if (height > monitor.rcWork.bottom - monitor.rcWork.top) y = monitor.rcWork.top;
  else y = std::clamp(y, static_cast<int>(monitor.rcWork.top),
                      static_cast<int>(monitor.rcWork.bottom) - visible_title);
}

int CALLBACK trackMainWindow(void*, SDL_Event* event) {
  if (event->type != SDL_WINDOWEVENT || event->window.event != SDL_WINDOWEVENT_MOVED ||
      event->window.windowID != g_main_window_id || !g_main_hwnd || !IsWindow(g_main_hwnd)) return 1;
  RECT rect{};
  if (GetWindowRect(g_main_hwnd, &rect))
    RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\SvxReflector", L"MainWindowRect",
                    REG_BINARY, &rect, sizeof(rect));
  return 1;
}

std::optional<std::wstring> utf8ToUtf16(const std::string& text) {
  if (text.empty() ||
      text.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
    return std::nullopt;
  }

  const int input_size = static_cast<int>(text.size());
  const int output_size = MultiByteToWideChar(
      CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), input_size, nullptr, 0);
  if (output_size <= 0) {
    return std::nullopt;
  }

  std::wstring result(static_cast<std::size_t>(output_size), L'\0');
  if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), input_size,
                          result.data(), output_size) != output_size) {
    return std::nullopt;
  }
  return result;
}

}  // namespace

void restoreAndTrackMainWindowPosition(SDL_Window* window) {
  if (window == nullptr) return;
  SDL_SysWMinfo info{};
  SDL_VERSION(&info.version);
  if (SDL_GetWindowWMInfo(window, &info) != SDL_TRUE ||
      info.subsystem != SDL_SYSWM_WINDOWS) return;
  HWND hwnd = info.info.win.window;
  RECT rect{};
  DWORD byte_count = sizeof(rect);
  const LSTATUS read_result = RegGetValueW(
      HKEY_CURRENT_USER, L"Software\\SvxReflector", L"MainWindowRect",
      RRF_RT_REG_BINARY, nullptr, &rect, &byte_count);
  if (read_result == ERROR_SUCCESS && byte_count == sizeof(rect) &&
      rect.right > rect.left && rect.bottom > rect.top) {
    HMONITOR monitor = MonitorFromRect(&rect, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{}; mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(monitor, &mi)) {
      int x = rect.left, y = rect.top;
      clampTitlebar(hwnd, x, y, mi);
      SetWindowPos(hwnd, nullptr, x, y, 0, 0,
                   SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
  }
  g_main_window_id = SDL_GetWindowID(window);
  g_main_hwnd = hwnd;
  if (!g_position_watch_installed) {
    SDL_AddEventWatch(trackMainWindow, nullptr);
    g_position_watch_installed = true;
  }
}

void positionSettingsWindowNearMain(SDL_Window* settings_window, SDL_Window* main_window) {
  if (!settings_window || !main_window) return;
  SDL_SysWMinfo settings_info{}, main_info{};
  SDL_VERSION(&settings_info.version); SDL_VERSION(&main_info.version);
  if (SDL_GetWindowWMInfo(settings_window, &settings_info) != SDL_TRUE ||
      SDL_GetWindowWMInfo(main_window, &main_info) != SDL_TRUE) return;
  HWND settings = settings_info.info.win.window;
  HWND main = main_info.info.win.window;
  SetWindowLongPtrW(settings, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(main));
  RECT m{}, s{};
  GetWindowRect(main, &m); GetWindowRect(settings, &s);
  int x = m.right + 12, y = m.top;
  HMONITOR monitor = MonitorFromWindow(main, MONITOR_DEFAULTTONEAREST);
  MONITORINFO mi{}; mi.cbSize = sizeof(mi);
  if (!GetMonitorInfoW(monitor, &mi)) return;
  if (x + s.right - s.left > mi.rcWork.right) x = m.left - (s.right - s.left) - 12;
  clampTitlebar(settings, x, y, mi);
  SetWindowPos(settings, main, x, y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
}

bool activateNativeWindowIfAppActive(SDL_Window* window) {
  if (!window || GetForegroundWindow() == nullptr) return false;
  DWORD foreground_process = 0;
  GetWindowThreadProcessId(GetForegroundWindow(), &foreground_process);
  if (foreground_process != GetCurrentProcessId()) return false;
  SDL_SysWMinfo info{}; SDL_VERSION(&info.version);
  if (SDL_GetWindowWMInfo(window, &info) != SDL_TRUE) return false;
  HWND target = info.info.win.window;
  if (!IsWindow(target)) return false;
  SetForegroundWindow(target);
  return true;
}

void svx::macos::playPttTone() {
  struct ToneWave {
    WAVEFORMATEX format{};
    std::vector<std::int16_t> pcm;
    std::vector<unsigned char> bytes;
    ToneWave() : pcm(svx::macos::makePttTonePcm()) {
      constexpr std::size_t padding_samples = 480;  // 10 ms at 48 kHz
      std::vector<std::int16_t> padded(pcm.size() + 2 * padding_samples, 0);
      std::copy(pcm.begin(), pcm.end(), padded.begin() + padding_samples);
      format = {WAVE_FORMAT_PCM, 1, 48000, 96000, 2, 16, 0};
      bytes.resize(44 + padded.size() * sizeof(std::int16_t));
      auto put16 = [this](size_t p, uint16_t v) { bytes[p] = v & 255; bytes[p+1] = v >> 8; };
      auto put32 = [this, &put16](size_t p, uint32_t v) { put16(p, v & 0xffff); put16(p+2, v >> 16); };
      std::memcpy(bytes.data(), "RIFF", 4); put32(4, static_cast<uint32_t>(bytes.size()-8));
      std::memcpy(bytes.data()+8, "WAVEfmt ", 8); put32(16, 16); put16(20, 1);
      put16(22, 1); put32(24, 48000); put32(28, 96000); put16(32, 2); put16(34, 16);
      std::memcpy(bytes.data()+36, "data", 4);
      put32(40, static_cast<uint32_t>(padded.size() * sizeof(std::int16_t)));
      std::memcpy(bytes.data()+44, padded.data(), padded.size() * sizeof(std::int16_t));
    }
  };
  static const ToneWave wave;
  PlaySoundW(reinterpret_cast<LPCWSTR>(wave.bytes.data()), nullptr,
             SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}

std::optional<std::size_t> showNativeLanguageMenu(
    SDL_Window* window, const SDL_Rect& anchor,
    const std::vector<std::string>& labels, std::size_t selected_index) {
  if (window == nullptr || labels.empty() || anchor.w <= 0 || anchor.h <= 0 ||
      labels.size() > static_cast<std::size_t>(
                          std::numeric_limits<UINT>::max() - kFirstMenuCommand)) {
    return std::nullopt;
  }

  SDL_SysWMinfo window_info{};
  SDL_VERSION(&window_info.version);
  if (SDL_GetWindowWMInfo(window, &window_info) != SDL_TRUE ||
      window_info.subsystem != SDL_SYSWM_WINDOWS) {
    return std::nullopt;
  }
  HWND owner = window_info.info.win.window;
  if (owner == nullptr || !IsWindow(owner)) {
    return std::nullopt;
  }

  RECT client_rect{};
  if (!GetClientRect(owner, &client_rect)) {
    return std::nullopt;
  }
  const LONG client_width = client_rect.right - client_rect.left;
  const LONG client_height = client_rect.bottom - client_rect.top;
  if (client_width <= 0 || client_height <= 0) {
    return std::nullopt;
  }

  int logical_width = 0;
  int logical_height = 0;
  SDL_Renderer* renderer = SDL_GetRenderer(window);
  if (renderer == nullptr) return std::nullopt;
  SDL_RenderGetLogicalSize(renderer, &logical_width, &logical_height);
  if (logical_width <= 0 || logical_height <= 0) {
    return std::nullopt;
  }
  const double scale = std::min(static_cast<double>(client_width) / logical_width,
                                 static_cast<double>(client_height) / logical_height);
  if (!(scale > 0.0)) {
    return std::nullopt;
  }
  const double horizontal_padding =
      (static_cast<double>(client_width) - logical_width * scale) / 2.0;
  const double vertical_padding =
      (static_cast<double>(client_height) - logical_height * scale) / 2.0;
  POINT popup_point{
      static_cast<LONG>(std::lround(client_rect.left + horizontal_padding +
                                    anchor.x * scale)),
      static_cast<LONG>(std::lround(client_rect.top + vertical_padding +
                                    (anchor.y + anchor.h) * scale)),
  };
  if (!ClientToScreen(owner, &popup_point)) {
    return std::nullopt;
  }

  std::vector<std::wstring> wide_labels;
  wide_labels.reserve(labels.size());
  for (const std::string& label : labels) {
    std::optional<std::wstring> wide_label = utf8ToUtf16(label);
    if (!wide_label) {
      return std::nullopt;
    }
    wide_labels.push_back(std::move(*wide_label));
  }

  HMENU menu = CreatePopupMenu();
  if (menu == nullptr) {
    return std::nullopt;
  }
  for (std::size_t index = 0; index < wide_labels.size(); ++index) {
    const UINT flags = MF_STRING |
                       (index == selected_index ? MF_CHECKED : MF_UNCHECKED);
    const UINT_PTR command = static_cast<UINT_PTR>(kFirstMenuCommand + index);
    if (!AppendMenuW(menu, flags, command, wide_labels[index].c_str())) {
      DestroyMenu(menu);
      return std::nullopt;
    }
  }

  SetForegroundWindow(owner);
  const UINT command = TrackPopupMenuEx(
      menu, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RETURNCMD | TPM_NONOTIFY,
      popup_point.x, popup_point.y, owner, nullptr);
  PostMessageW(owner, WM_NULL, 0, 0);
  DestroyMenu(menu);

  if (command < kFirstMenuCommand ||
      static_cast<std::size_t>(command - kFirstMenuCommand) >= labels.size()) {
    return std::nullopt;
  }
  return static_cast<std::size_t>(command - kFirstMenuCommand);
}
