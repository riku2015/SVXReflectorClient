#include "ui_texts.hpp"
#include "ui_texts_generated.hpp"

#include <array>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

void require(bool condition, const char* message) {
  if (!condition) {
    throw std::runtime_error(message);
  }
}

}  // namespace

int main() {
  constexpr std::array<std::string_view, 20> required_status_keys{{
      "status.connecting",
      "status.authenticated",
      "status.registering_udp",
      "status.busy",
      "status.transmitting",
      "status.online",
      "status.mic_error",
      "status.rx_active",
      "status.settings_error",
      "status.connecting_v3",
      "status.setting_up_udp",
      "status.connected",
      "status.connection_failed",
      "status.error_dns",
      "status.error_tcp",
      "status.error_timeout",
      "status.error_auth_denied",
      "status.error_callsign",
      "status.error_server",
      "status.error_closed",
  }};

  for (const svxreflector_client_ui::generated::TextEntry& entry :
       svxreflector_client_ui::generated::kTexts) {
    require(svxreflector_client_ui::contains(entry.key),
            "Generated catalog key was not available through the UI API");
    const char* english = svxreflector_client_ui::text("en", entry.key);
    const char* finnish = svxreflector_client_ui::text("fi", entry.key);
    require(english != nullptr && english[0] != '\0',
            "A generated key has no English translation");
    require(finnish != nullptr && finnish[0] != '\0',
            "A generated key has no Finnish translation");
  }

  for (const std::string_view key : required_status_keys) {
    require(svxreflector_client_ui::contains(key),
            "A required status text key is missing");
    const char* english = svxreflector_client_ui::text("en", key);
    const char* finnish = svxreflector_client_ui::text("fi", key);
    require(english != nullptr && english[0] != '\0',
            "A required English status translation is empty");
    require(finnish != nullptr && finnish[0] != '\0',
            "A required Finnish status translation is empty");
  }

  require(svxreflector_client_ui::normalizeLanguageCode("en") == "en",
          "English language code was not retained");
  require(svxreflector_client_ui::normalizeLanguageCode("fi") == "fi",
          "Finnish language code was not retained");
  require(svxreflector_client_ui::normalizeLanguageCode("invalid") == "en",
          "Invalid language code did not fall back to English");
  require(std::string(svxreflector_client_ui::text("invalid", "main.audio_levels")) ==
              "AUDIO LEVELS",
          "Unknown language did not use the English catalog");
  require(std::string(svxreflector_client_ui::text("fi", "main.audio_levels")) ==
              "ÄÄNITASOT",
          "Finnish diacritics were not retained in the catalog");
  require(std::string(svxreflector_client_ui::text("fi", "history.latest")) ==
              "KUUNTELE VIIMEISIN" &&
              std::string(svxreflector_client_ui::text("fi", "history.play_latest_short")) ==
                  "KUUNT.VIIM." &&
              std::string(svxreflector_client_ui::text("en", "history.latest")) ==
                  "LISTEN TO LATEST" &&
              std::string(svxreflector_client_ui::text("en", "history.play_latest_short")) ==
                  "LIST.LAST." &&
              std::string(svxreflector_client_ui::text("fi", "main.toggle_mode")) ==
                  "PTT-LUKKO" &&
              std::string(svxreflector_client_ui::text("en", "main.toggle_mode")) ==
                  "PTT LOCK" &&
              std::string(svxreflector_client_ui::text("fi", "main.hold_to_talk")) ==
                  "PTT (pidä pohjassa)" &&
              std::string(svxreflector_client_ui::text("fi", "main.tap_to_transmit")) ==
                  "PTT(kertapainallus)" &&
              std::string(svxreflector_client_ui::text("en", "main.hold_to_talk")) ==
                  "PTT (hold)" &&
              std::string(svxreflector_client_ui::text("en", "main.tap_to_transmit")) ==
                  "PTT (press once)" &&

              std::string(svxreflector_client_ui::text("fi", "main.ptt_lock_on")) == "ON" &&
              std::string(svxreflector_client_ui::text("en", "main.ptt_lock_off")) == "OFF",
          "History and PTT lock labels do not match the cross-platform contract");
  require(std::string(svxreflector_client_ui::text("en", "status.reconnect_wait_short")) ==
              "RETRY" &&
              std::string(svxreflector_client_ui::text("fi", "status.reconnect_wait_short")) ==
                  "YRITYS" &&
              std::string(svxreflector_client_ui::text("en", "ios.main.toggle_accessibility")) ==
                  "PTT lock" &&
              std::string(svxreflector_client_ui::text("fi", "ios.main.toggle_accessibility")) ==
                  "PTT-lukko" &&
              std::string(svxreflector_client_ui::text("en", "audio.mute")) ==
                  "Mute live audio" &&
              std::string(svxreflector_client_ui::text("en", "audio.unmute")) ==
                  "Unmute live audio" &&
              std::string(svxreflector_client_ui::text("en", "audio.muted")) ==
                  "Live audio muted" &&
              std::string(svxreflector_client_ui::text("fi", "audio.mute")) ==
                  "Mykistä livevastaanotto" &&
              std::string(svxreflector_client_ui::text("fi", "audio.unmute")) ==
                  "Poista livevastaanoton mykistys" &&
              std::string(svxreflector_client_ui::text("fi", "audio.muted")) ==
                  "Livevastaanotto mykistetty" &&
              std::string(svxreflector_client_ui::text("en", "live_activity.audio_enabled")) ==
                  "Live audio enabled" &&
              std::string(svxreflector_client_ui::text("fi", "live_activity.audio_enabled")) ==
                  "Liveääni käytössä",
          "Audio accessibility or short retry labels do not match the live-audio contract");
  require(std::string(svxreflector_client_ui::text("en", "settings.info_title")) ==
              "Info" &&
              std::string(svxreflector_client_ui::text("fi", "settings.info_title")) ==
                  "Tiedot",
          "Info page title translations are incorrect");
  require(std::string(svxreflector_client_ui::text("en", "app.build")) ==
              "Build" &&
              std::string(svxreflector_client_ui::text("fi", "app.build")) ==
                  "Koontinumero" &&
              std::string(svxreflector_client_ui::text("en", "app.author")) ==
              "Author" &&
              std::string(svxreflector_client_ui::text("fi", "app.author")) ==
                  "Tekijä" &&
              std::string(svxreflector_client_ui::text("en", "app.author_name")) ==
                  "Open Source Community" &&
              std::string(svxreflector_client_ui::text("fi", "app.author_name")) ==
                  "Avoimen lähdekoodin yhteisö",
          "Author translations are incorrect");
  require(svxreflector_client_ui::text("en", "history.play_latest") == nullptr &&
              svxreflector_client_ui::text("en", "ios.main.connect") == nullptr &&
              svxreflector_client_ui::text("en", "android.main.connect") == nullptr &&
              svxreflector_client_ui::text("en", "android.notification.stop") == nullptr,
          "A consolidated duplicate catalog key remains available");
  require(std::string(svxreflector_client_ui::text("en", "main.connect")) == "Connect" &&
              std::string(svxreflector_client_ui::text("fi", "main.connect")) == "Yhdistä" &&
              std::string(svxreflector_client_ui::text("en", "main.disconnect")) == "Disconnect" &&
              std::string(svxreflector_client_ui::text("fi", "main.disconnect")) == "Katkaise yhteys",
          "Shared connection labels are incorrect");
  require(svxreflector_client_ui::text("en", "missing.key") == nullptr,
          "An unknown catalog key unexpectedly resolved");
  return 0;
}
