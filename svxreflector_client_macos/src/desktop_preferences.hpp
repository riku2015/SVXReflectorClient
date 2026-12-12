#pragma once

#include "server_profile.hpp"
#include "username.hpp"

#include <algorithm>
#include <cstddef>
#include <exception>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace client_settings {

struct DesktopPreferences {
  std::string server;
  std::string port;
  std::string username;
  int microphone_gain_percent = 100;
  int rx_volume_percent = 100;
  int ptt_key_code = 32;
  std::string language = "en";
  int tx_bass_percent = 50;
  int tx_treble_percent = 50;
  int ptt_lock_timer_seconds = 60;
  int tx_timer_seconds = 61;
  bool auto_reconnect = true;
  int history_limit_mb = 100;
  bool history_recording_enabled = true;
  bool playback_muted = false;
  int history_playback_speed_percent = 100;
  std::vector<ServerProfile> server_profiles;
  std::string active_server_profile_name;
};

inline constexpr std::size_t kMaxDesktopPreferencesBytes = 512 * 1024;
inline constexpr std::size_t kMaxServerProfiles = 64;
inline constexpr std::size_t kMaxProfileNameBytes = 256;
inline constexpr std::size_t kMaxProfileServerBytes = 1024;
inline constexpr std::size_t kMaxProfilePortBytes = 16;
inline constexpr std::size_t kMaxProfileUsernameBytes = 256;
inline constexpr std::size_t kMaxProfilePasswordBytes = 4096;

inline std::string normalizeLanguageCode(const std::string& code) {
  return code == "fi" ? "fi" : "en";
}

inline int clampPttLockTimerSeconds(int seconds) {
  return std::clamp(seconds, 1, 60);
}

inline int clampTxTimerSeconds(int seconds) {
  return std::clamp(seconds, 1, 300);
}

inline bool parsePreferenceInteger(const std::string& text, int& value) {
  try {
    std::size_t consumed = 0;
    const int parsed = std::stoi(text, &consumed);
    if (consumed != text.size()) {
      return false;
    }
    value = parsed;
    return true;
  } catch (const std::exception&) {
    return false;
  }
}

inline bool isValidUtf8(const std::string& text) {
  std::size_t i = 0;
  while (i < text.size()) {
    const unsigned char first = static_cast<unsigned char>(text[i]);
    if (first <= 0x7f) {
      ++i;
      continue;
    }

    std::size_t length = 0;
    unsigned int codepoint = 0;
    if (first >= 0xc2 && first <= 0xdf) {
      length = 2;
      codepoint = first & 0x1f;
    } else if (first >= 0xe0 && first <= 0xef) {
      length = 3;
      codepoint = first & 0x0f;
    } else if (first >= 0xf0 && first <= 0xf4) {
      length = 4;
      codepoint = first & 0x07;
    } else {
      return false;
    }
    if (text.size() - i < length) {
      return false;
    }
    for (std::size_t offset = 1; offset < length; ++offset) {
      const unsigned char continuation =
          static_cast<unsigned char>(text[i + offset]);
      if ((continuation & 0xc0) != 0x80) {
        return false;
      }
      codepoint = (codepoint << 6) | (continuation & 0x3f);
    }
    if ((length == 3 && codepoint < 0x800) ||
        (length == 4 && codepoint < 0x10000) ||
        (codepoint >= 0xd800 && codepoint <= 0xdfff) ||
        codepoint > 0x10ffff) {
      return false;
    }
    i += length;
  }
  return true;
}

inline bool normalizeProfilePort(std::string& port) {
  if (port.empty() || port.size() > kMaxProfilePortBytes) {
    return false;
  }
  unsigned int number = 0;
  for (const char character : port) {
    if (character < '0' || character > '9') {
      return false;
    }
    number = number * 10 + static_cast<unsigned int>(character - '0');
    if (number > 65535) {
      return false;
    }
  }
  if (number == 0) {
    return false;
  }
  port = std::to_string(number);
  return true;
}

inline bool normalizeServerProfile(ServerProfile& profile) {
  if (profile.name.empty() || profile.name.size() > kMaxProfileNameBytes ||
      profile.server.empty() || profile.server.size() > kMaxProfileServerBytes ||
      profile.port.empty() || profile.username.empty() ||
      profile.username.size() > kMaxProfileUsernameBytes ||
      profile.password.size() > kMaxProfilePasswordBytes ||
      !isValidUtf8(profile.name) || !isValidUtf8(profile.server) ||
      !isValidUtf8(profile.port) || !isValidUtf8(profile.username) ||
      !isValidUtf8(profile.password) ||
      profile.name.find_first_not_of(" \t\r\n") == std::string::npos ||
      profile.server.find_first_not_of(" \t\r\n") == std::string::npos ||
      profile.username.find_first_not_of(" \t\r\n") == std::string::npos ||
      !normalizeProfilePort(profile.port)) {
    return false;
  }
  profile.username = uppercaseUsername(profile.username);
  return true;
}

inline bool serverProfileMatchesIdentity(const ServerProfile& profile,
                                         const std::string& server,
                                         const std::string& port,
                                         const std::string& username) {
  std::string profile_port = profile.port;
  std::string connection_port = port;
  return profile.server == server && !username.empty() &&
         normalizeProfilePort(profile_port) &&
         normalizeProfilePort(connection_port) &&
         profile_port == connection_port &&
         uppercaseUsername(profile.username) == uppercaseUsername(username);
}

inline std::string resolveServerProfilePassword(
    const DesktopPreferences& preferences, const std::string& server,
    const std::string& port, const std::string& username,
    const std::string& preferred_profile_name,
    const std::string& fallback_password, bool password_overridden) {
  if (password_overridden) {
    return fallback_password;
  }

  if (!preferred_profile_name.empty()) {
    for (const ServerProfile& profile : preferences.server_profiles) {
      if (profile.name == preferred_profile_name &&
          serverProfileMatchesIdentity(profile, server, port, username)) {
        return profile.password;
      }
    }
  }

  const ServerProfile* matching_profile = nullptr;
  for (const ServerProfile& profile : preferences.server_profiles) {
    if (!serverProfileMatchesIdentity(profile, server, port, username)) {
      continue;
    }
    if (matching_profile != nullptr &&
        matching_profile->password != profile.password) {
      return fallback_password;
    }
    matching_profile = &profile;
  }
  return matching_profile == nullptr ? fallback_password
                                     : matching_profile->password;
}

inline std::string serverProfileNameForCredentials(
    const DesktopPreferences& preferences, const std::string& server,
    const std::string& port, const std::string& username,
    const std::string& password) {
  for (const ServerProfile& profile : preferences.server_profiles) {
    if (serverProfileMatchesIdentity(profile, server, port, username) &&
        profile.password == password) {
      return profile.name;
    }
  }
  return {};
}

inline constexpr char kBase64Alphabet[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

inline std::string encodeBase64(const std::string& input) {
  std::string output;
  output.reserve(((input.size() + 2) / 3) * 4);
  for (std::size_t i = 0; i < input.size(); i += 3) {
    const unsigned int a = static_cast<unsigned char>(input[i]);
    const unsigned int b = i + 1 < input.size()
                               ? static_cast<unsigned char>(input[i + 1])
                               : 0;
    const unsigned int c = i + 2 < input.size()
                               ? static_cast<unsigned char>(input[i + 2])
                               : 0;
    const unsigned int block = (a << 16) | (b << 8) | c;
    output.push_back(kBase64Alphabet[(block >> 18) & 0x3f]);
    output.push_back(kBase64Alphabet[(block >> 12) & 0x3f]);
    output.push_back(i + 1 < input.size() ? kBase64Alphabet[(block >> 6) & 0x3f]
                                          : '=');
    output.push_back(i + 2 < input.size() ? kBase64Alphabet[block & 0x3f] : '=');
  }
  return output;
}

inline int base64Value(char character) {
  if (character >= 'A' && character <= 'Z') {
    return character - 'A';
  }
  if (character >= 'a' && character <= 'z') {
    return character - 'a' + 26;
  }
  if (character >= '0' && character <= '9') {
    return character - '0' + 52;
  }
  if (character == '+') {
    return 62;
  }
  if (character == '/') {
    return 63;
  }
  return -1;
}

inline bool decodeBase64(const std::string& encoded, std::size_t max_output_size,
                         std::string& output) {
  if (encoded.size() % 4 != 0 ||
      encoded.size() > ((max_output_size + 2) / 3) * 4) {
    return false;
  }
  std::string decoded;
  decoded.reserve((encoded.size() / 4) * 3);
  for (std::size_t i = 0; i < encoded.size(); i += 4) {
    const bool last_block = i + 4 == encoded.size();
    const int a = base64Value(encoded[i]);
    const int b = base64Value(encoded[i + 1]);
    const bool third_padding = encoded[i + 2] == '=';
    const bool fourth_padding = encoded[i + 3] == '=';
    if (a < 0 || b < 0 || (third_padding && !fourth_padding) ||
        ((third_padding || fourth_padding) && !last_block)) {
      return false;
    }
    const int c = third_padding ? 0 : base64Value(encoded[i + 2]);
    const int d = fourth_padding ? 0 : base64Value(encoded[i + 3]);
    if ((!third_padding && c < 0) || (!fourth_padding && d < 0) ||
        (third_padding && (b & 0x0f) != 0) ||
        (fourth_padding && !third_padding && (c & 0x03) != 0)) {
      return false;
    }
    const unsigned int block = (static_cast<unsigned int>(a) << 18) |
                               (static_cast<unsigned int>(b) << 12) |
                               (static_cast<unsigned int>(c) << 6) |
                               static_cast<unsigned int>(d);
    decoded.push_back(static_cast<char>((block >> 16) & 0xff));
    if (!third_padding) {
      decoded.push_back(static_cast<char>((block >> 8) & 0xff));
    }
    if (!fourth_padding) {
      decoded.push_back(static_cast<char>(block & 0xff));
    }
    if (decoded.size() > max_output_size) {
      return false;
    }
  }
  if (!isValidUtf8(decoded)) {
    return false;
  }
  output = std::move(decoded);
  return true;
}

struct PendingServerProfile {
  ServerProfile profile;
  bool has_name = false;
  bool has_server = false;
  bool has_port = false;
  bool has_username = false;
  bool has_password = false;
};

inline bool parseIndexedProfileField(const std::string& key, std::size_t& index,
                                     std::string& field) {
  constexpr char prefix[] = "profile_";
  if (key.compare(0, sizeof(prefix) - 1, prefix) != 0) {
    return false;
  }
  const std::size_t separator = key.find('_', sizeof(prefix) - 1);
  if (separator == std::string::npos || separator == sizeof(prefix) - 1) {
    return false;
  }
  std::size_t parsed_index = 0;
  for (std::size_t i = sizeof(prefix) - 1; i < separator; ++i) {
    const char digit = key[i];
    if (digit < '0' || digit > '9') {
      return false;
    }
    const std::size_t value = static_cast<std::size_t>(digit - '0');
    if (parsed_index > (kMaxServerProfiles - 1 - value) / 10) {
      return false;
    }
    parsed_index = parsed_index * 10 + value;
  }
  const std::string suffix = key.substr(separator + 1);
  if (suffix == "name_base64") {
    field = "name";
  } else if (suffix == "server_base64") {
    field = "server";
  } else if (suffix == "port_base64") {
    field = "port";
  } else if (suffix == "username_base64") {
    field = "username";
  } else if (suffix == "password_base64") {
    field = "password";
  } else {
    return false;
  }
  index = parsed_index;
  return true;
}

inline DesktopPreferences parseDesktopPreferences(const std::string& contents) {
  DesktopPreferences preferences;
  if (contents.size() > kMaxDesktopPreferencesBytes) {
    return preferences;
  }

  std::vector<PendingServerProfile> pending_profiles(kMaxServerProfiles);
  bool saw_profile_version = false;
  bool saw_profile_count = false;
  int profile_version = 0;
  int profile_count = 0;
  bool has_server_base64 = false;
  bool has_port_base64 = false;
  bool has_username_base64 = false;
  bool has_active_server_profile_name = false;
  std::string server_base64;
  std::string port_base64;
  std::string username_base64;
  std::string active_server_profile_name;

  std::istringstream input(contents);
  std::string line;
  while (std::getline(input, line)) {
    if (line.size() > 8192) {
      continue;
    }
    if (!line.empty() && line.back() == '\r') {
      line.pop_back();
    }
    const std::size_t separator = line.find('=');
    if (separator == std::string::npos) {
      continue;
    }
    const std::string key = line.substr(0, separator);
    const std::string value = line.substr(separator + 1);
    if (key == "server" &&
        value.find_first_not_of(" \t\r\n") != std::string::npos) {
      preferences.server = value;
    } else if (key == "port") {
      int port = 0;
      if (parsePreferenceInteger(value, port) && port >= 1 && port <= 65535) {
        preferences.port = std::to_string(port);
      }
    } else if (key == "username" &&
               value.find_first_not_of(" \t\r\n") != std::string::npos) {
      preferences.username = uppercaseUsername(value);
    } else if (key == "server_base64") {
      has_server_base64 = decodeBase64(value, kMaxProfileServerBytes,
                                       server_base64);
    } else if (key == "port_base64") {
      has_port_base64 = decodeBase64(value, kMaxProfilePortBytes, port_base64);
    } else if (key == "username_base64") {
      has_username_base64 = decodeBase64(value, kMaxProfileUsernameBytes,
                                         username_base64);
    } else if (key == "active_server_profile_name_base64") {
      has_active_server_profile_name =
          decodeBase64(value, kMaxProfileNameBytes, active_server_profile_name);
    } else if (key == "microphone_gain_percent") {
      int gain = 0;
      if (parsePreferenceInteger(value, gain)) {
        preferences.microphone_gain_percent = std::clamp(gain, 0, 200);
      }
    } else if (key == "rx_volume_percent") {
      int volume = 0;
      if (parsePreferenceInteger(value, volume)) {
        preferences.rx_volume_percent = std::clamp(volume, 0, 100);
      }
    } else if (key == "ptt_key_code") {
      int key_code = 0;
      if (parsePreferenceInteger(value, key_code) && key_code >= 32) {
        preferences.ptt_key_code = key_code;
      }
    } else if (key == "language") {
      preferences.language = normalizeLanguageCode(value);
    } else if (key == "auto_reconnect") {
      if (value == "true") {
        preferences.auto_reconnect = true;
      } else if (value == "false") {
        preferences.auto_reconnect = false;
      }
    } else if (key == "history_recording_enabled") {
      if (value == "1") preferences.history_recording_enabled = true;
      else if (value == "0") preferences.history_recording_enabled = false;
    } else if (key == "playback_muted") {
      if (value == "true" || value == "1") preferences.playback_muted = true;
      else if (value == "false" || value == "0") preferences.playback_muted = false;
    } else if (key == "history_limit_mb") {
      int limit = 0;
      if (parsePreferenceInteger(value, limit)) {
        preferences.history_limit_mb = std::clamp(limit, 10, 2000);
      }
    } else if (key == "history_playback_speed_percent") {
      int speed = 0;
      if (parsePreferenceInteger(value, speed) &&
          (speed == 75 || speed == 100 || speed == 150 || speed == 200)) {
        preferences.history_playback_speed_percent = speed;
      }
    } else if (key == "tx_bass_percent") {
      int percent = 0;
      if (parsePreferenceInteger(value, percent)) {
        preferences.tx_bass_percent = std::clamp(percent, 0, 100);
      }
    } else if (key == "tx_treble_percent") {
      int percent = 0;
      if (parsePreferenceInteger(value, percent)) {
        preferences.tx_treble_percent = std::clamp(percent, 0, 100);
      }
    } else if (key == "ptt_lock_timer_seconds") {
      int seconds = 0;
      if (parsePreferenceInteger(value, seconds)) {
        preferences.ptt_lock_timer_seconds =
            clampPttLockTimerSeconds(seconds);
      }
    } else if (key == "tx_timer_seconds") {
      int seconds = 0;
      if (parsePreferenceInteger(value, seconds)) {
        preferences.tx_timer_seconds = clampTxTimerSeconds(seconds);
      }
    } else if (key == "server_profiles_version") {
      saw_profile_version = parsePreferenceInteger(value, profile_version);
    } else if (key == "server_profile_count") {
      saw_profile_count = parsePreferenceInteger(value, profile_count);
    } else {
      std::size_t profile_index = 0;
      std::string field;
      if (!parseIndexedProfileField(key, profile_index, field)) {
        continue;
      }
      PendingServerProfile& pending = pending_profiles[profile_index];
      std::string* target = nullptr;
      std::size_t maximum = 0;
      bool* present = nullptr;
      if (field == "name") {
        target = &pending.profile.name;
        maximum = kMaxProfileNameBytes;
        present = &pending.has_name;
      } else if (field == "server") {
        target = &pending.profile.server;
        maximum = kMaxProfileServerBytes;
        present = &pending.has_server;
      } else if (field == "port") {
        target = &pending.profile.port;
        maximum = kMaxProfilePortBytes;
        present = &pending.has_port;
      } else if (field == "username") {
        target = &pending.profile.username;
        maximum = kMaxProfileUsernameBytes;
        present = &pending.has_username;
      } else {
        target = &pending.profile.password;
        maximum = kMaxProfilePasswordBytes;
        present = &pending.has_password;
      }
      *present = decodeBase64(value, maximum, *target);
    }
  }

  if (has_server_base64) {
    preferences.server = server_base64;
  }
  if (has_port_base64) {
    std::string normalized_port = port_base64;
    if (normalizeProfilePort(normalized_port)) {
      preferences.port = std::move(normalized_port);
    }
  }
  if (has_username_base64 &&
      username_base64.find_first_not_of(" \t\r\n") != std::string::npos) {
    preferences.username = uppercaseUsername(username_base64);
  }

  if (saw_profile_version && saw_profile_count && profile_version == 1 &&
      profile_count >= 0 &&
      static_cast<std::size_t>(profile_count) <= kMaxServerProfiles) {
    for (int i = 0; i < profile_count; ++i) {
      PendingServerProfile& pending = pending_profiles[static_cast<std::size_t>(i)];
      if (!pending.has_name || !pending.has_server || !pending.has_port ||
          !pending.has_username || !pending.has_password) {
        continue;
      }
      if (normalizeServerProfile(pending.profile)) {
        preferences.server_profiles.push_back(std::move(pending.profile));
      }
    }
  }
  if (has_active_server_profile_name) {
    preferences.active_server_profile_name = active_server_profile_name;
  }
  return preferences;
}

inline std::string serializeDesktopPreferences(
    const DesktopPreferences& preferences) {
  std::ostringstream output;
  const std::string normalized_username = uppercaseUsername(preferences.username);
  const std::string active_profile_name =
      preferences.active_server_profile_name.size() <= kMaxProfileNameBytes &&
              isValidUtf8(preferences.active_server_profile_name)
          ? preferences.active_server_profile_name
          : std::string{};
  output << "server=" << (preferences.server.find_first_of("\r\n") ==
                                  std::string::npos
                              ? preferences.server
                              : std::string{})
         << '\n'
         << "port=" << (preferences.port.find_first_of("\r\n") ==
                                 std::string::npos
                             ? preferences.port
                             : std::string{})
         << '\n'
         << "username=" << (normalized_username.find_first_of("\r\n") ==
                                     std::string::npos
                                 ? normalized_username
                                 : std::string{})
         << '\n'
         << "server_base64=" << encodeBase64(preferences.server) << '\n'
         << "port_base64=" << encodeBase64(preferences.port) << '\n'
         << "username_base64=" << encodeBase64(normalized_username) << '\n'
         << "microphone_gain_percent="
         << std::clamp(preferences.microphone_gain_percent, 0, 200) << '\n'
         << "rx_volume_percent="
         << std::clamp(preferences.rx_volume_percent, 0, 100) << '\n'
         << "ptt_key_code=" << std::max(32, preferences.ptt_key_code) << '\n'
         << "language=" << normalizeLanguageCode(preferences.language) << '\n'
         << "auto_reconnect=" << (preferences.auto_reconnect ? "true" : "false")
         << '\n'
         << "active_server_profile_name_base64="
         << encodeBase64(active_profile_name) << '\n'
         << "tx_bass_percent=" << std::clamp(preferences.tx_bass_percent, 0, 100)
         << '\n'
         << "tx_treble_percent="
         << std::clamp(preferences.tx_treble_percent, 0, 100) << '\n'
         << "ptt_lock_timer_seconds="
         << clampPttLockTimerSeconds(preferences.ptt_lock_timer_seconds) << '\n'
         << "tx_timer_seconds="
         << clampTxTimerSeconds(preferences.tx_timer_seconds) << '\n'
         << "history_recording_enabled="
         << (preferences.history_recording_enabled ? "1" : "0") << '\n'
         << "playback_muted=" << (preferences.playback_muted ? "true" : "false") << '\n'
         << "history_limit_mb=" << std::clamp(preferences.history_limit_mb, 10, 2000)
         << '\n'
         << "history_playback_speed_percent="
         << ((preferences.history_playback_speed_percent == 75 ||
              preferences.history_playback_speed_percent == 100 ||
              preferences.history_playback_speed_percent == 150 ||
              preferences.history_playback_speed_percent == 200)
                 ? preferences.history_playback_speed_percent : 100)
         << '\n';

  std::vector<ServerProfile> profiles;
  profiles.reserve(std::min(preferences.server_profiles.size(), kMaxServerProfiles));
  for (const ServerProfile& stored_profile : preferences.server_profiles) {
    if (profiles.size() >= kMaxServerProfiles) {
      break;
    }
    ServerProfile profile = stored_profile;
    if (normalizeServerProfile(profile)) {
      profiles.push_back(std::move(profile));
    }
  }
  output << "server_profiles_version=1\n"
         << "server_profile_count=" << profiles.size() << '\n';
  for (std::size_t i = 0; i < profiles.size(); ++i) {
    const ServerProfile& profile = profiles[i];
    output << "profile_" << i << "_name_base64=" << encodeBase64(profile.name)
           << '\n'
           << "profile_" << i << "_server_base64="
           << encodeBase64(profile.server) << '\n'
           << "profile_" << i << "_port_base64=" << encodeBase64(profile.port)
           << '\n'
           << "profile_" << i << "_username_base64="
           << encodeBase64(profile.username) << '\n'
           << "profile_" << i << "_password_base64="
           << encodeBase64(profile.password) << '\n';
  }
  return output.str();
}

}  // namespace client_settings
