#pragma once

#include <cstddef>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <stdexcept>
#include <vector>

#include "server_profile.hpp"
#include "voice_history.hpp"

struct SimpleGuiSettings {
  std::string server;
  std::string port;
  std::string username;
  std::string password;
  std::string active_server_profile_name;
};

enum class SimpleGuiPttAction { Press, Release, Toggle };

class GuiRendererRecoveryError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

struct SimpleGuiEvents {
  bool visual_change = false;
  bool quit_requested = false;
  bool disconnect_requested = false;
  bool connection_toggle_requested = false;
  std::vector<SimpleGuiPttAction> ptt_actions;
  bool toggle_mode_changed = false;
  bool toggle_mode = false;
  bool settings_opened = false;
  bool settings_applied = false;
  bool audio_levels_changed = false;
  int microphone_gain_percent = 100;
  int rx_volume_percent = 100;
  bool ptt_key_changed = false;
  int ptt_key_code = 32;
  bool language_changed = false;
  std::string language = "en";
  bool server_profiles_changed = false;
  std::vector<client_settings::ServerProfile> server_profiles;
  bool tx_tone_changed = false;
  int tx_bass_percent = 50;
  int tx_treble_percent = 50;
  bool ptt_timers_changed = false;
  int ptt_lock_timer_seconds = 60;
  int tx_timer_seconds = 61;
  bool auto_reconnect_changed = false;
  bool auto_reconnect = true;
  bool history_recording_changed = false;
  bool history_recording_enabled = true;
  bool history_limit_changed = false;
  int history_limit_mb = 100;
  bool history_playback_speed_changed = false;
  int history_playback_speed_percent = 100;
  bool history_clear_requested = false;
  bool playback_mute_changed = false;
  bool playback_muted = false;
  SimpleGuiSettings settings;
};

struct SimpleGuiState {
  std::string endpoint;
  std::string identity;
  std::string status = "status.connecting";
  int reconnect_wait_seconds = -1;
  std::string talker = "NONE";
  uint64_t received_audio_packets = 0;
  bool connected = false;
  bool transmitting = false;
  bool ptt_supported = true;
  bool ptt_available = false;
  bool channel_busy = false;
  int talker_elapsed_seconds = -1;
  bool audio_controls_enabled = true;
  int microphone_gain_percent = 100;
  int rx_volume_percent = 100;
  int tx_bass_percent = 50;
  int tx_treble_percent = 50;
  int ptt_lock_timer_seconds = 60;
  int tx_timer_seconds = 61;
  int tx_remaining_seconds = -1;
  bool tx_timeout = false;
  bool auto_reconnect = true;
  bool history_recording_enabled = true;
  bool playback_muted = false;
  std::string app_version;
  std::string app_build_number;
  bool audio_meter_active = false;
  float audio_rms_dbfs = -120.0f;
  float audio_peak_dbfs = -120.0f;
  bool toggle_mode = false;
  bool settings_enabled = true;
  bool history_available = false;
  int history_limit_mb = 100;
  voice_history::Snapshot history;
};

class SimpleGui {
 public:
  using LanguageMenuSelector = std::function<std::optional<std::size_t>(
      const std::vector<std::string>&, std::size_t)>;

  explicit SimpleGui(LanguageMenuSelector language_menu_selector = {});
  ~SimpleGui();

  SimpleGui(const SimpleGui&) = delete;
  SimpleGui& operator=(const SimpleGui&) = delete;

  SimpleGuiEvents pollEvents(bool accept_ptt, bool toggle_mode);
  void setSettings(const SimpleGuiSettings& settings);
  void openServerSettings();
  void setServerProfiles(
      const std::vector<client_settings::ServerProfile>& profiles);
  void inhibitPttUntilReleased();
  void setLanguage(const std::string& code);
  void setPttKey(int key_code);
  void setHistoryService(voice_history::Service* service);
  void render(const SimpleGuiState& state);
#ifdef SVX_GUI_RECOVERY_TESTING
  static void failNextRendererRecoveryForTesting();
  void injectWindowsPowerSignalForTesting(std::uint64_t signal,
                                          bool main_window = true);
  std::size_t powerRecoveryCountForTesting() const;
  void setPowerTestWindowsOpen(bool settings, bool history);
  bool settingsWindowOpenForTesting() const;
  bool historyWindowOpenForTesting() const;
  std::uint32_t mainRendererFlagsForTesting() const;
  std::uint32_t settingsRendererFlagsForTesting() const;
  std::uint32_t historyRendererFlagsForTesting() const;
#endif

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};
