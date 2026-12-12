#include "desktop_preferences.hpp"
#include "username.hpp"
#include "voice_history_turn_policy.hpp"

#include <cassert>
#include <cstddef>
#include <string>
#include <utility>

int main() {
  {
    voice_history::TurnPolicy policy;
    const auto start_a = policy.onTalkerStart("ALPHA");
    assert(!start_a.begin_next && !start_a.end_current);
    const auto first_audio = policy.onAudioPacket("ALPHA", 0);
    assert(first_audio.begin_next && first_audio.callsign == "ALPHA");
    (void)policy.onTalkerStop("ALPHA", 100);
    const auto late_tail = policy.onAudioPacket("ALPHA", 200);
    assert(!late_tail.begin_next && !late_tail.end_current);
    assert(!policy.pollIdle(449).end_current);
    assert(policy.pollIdle(450).end_current);

    (void)policy.onTalkerStart("BRAVO");
    assert(policy.onAudioPacket("BRAVO", 460).begin_next);
    const auto quick_handoff = policy.onTalkerStart("CHARLIE");
    assert(quick_handoff.end_current && !quick_handoff.begin_next);
    const auto charlie_audio = policy.onAudioPacket("CHARLIE", 465);
    assert(charlie_audio.begin_next && charlie_audio.callsign == "CHARLIE");

    const auto tx_one = policy.beginOutgoing("N0CALL");
    assert(tx_one.end_current && tx_one.begin_next && tx_one.outgoing);
    assert(policy.endOutgoing(false).end_current);
    const auto tx_two = policy.beginOutgoing("N0CALL");
    assert(!tx_two.end_current && tx_two.begin_next && tx_two.callsign == "N0CALL");
    assert(policy.endOutgoing(false).end_current);

    const auto unknown = policy.onAudioPacket("", 500);
    assert(unknown.begin_next && unknown.callsign == "(unknown)");
    assert(!policy.pollIdle(1499).end_current);
    assert(policy.pollIdle(1500).end_current);

    voice_history::TurnPolicy idle_boundary;
    assert(idle_boundary.onAudioPacket("IDLE", 0).begin_next);
    assert(!idle_boundary.pollIdle(900).end_current);
    assert(idle_boundary.pollIdle(1000).end_current);

    voice_history::TurnPolicy late_start;
    assert(late_start.onAudioPacket("", 0).begin_next);
    const auto learned_start = late_start.onTalkerStart("LATECALL");
    assert(learned_start.update_callsign && learned_start.callsign == "LATECALL");
    const auto wrong_stop = late_start.onTalkerStop("OTHER", 100);
    assert(!wrong_stop.update_callsign);
    const auto learned_stop = late_start.onTalkerStop("LATECALL", 120);
    assert(!learned_stop.update_callsign);

    voice_history::TurnPolicy stop_only;
    assert(stop_only.onAudioPacket("", 0).begin_next);
    const auto learned_stop_only = stop_only.onTalkerStop("STOPCALL", 100);
    assert(learned_stop_only.update_callsign &&
           learned_stop_only.callsign == "STOPCALL");
    const auto unchanged = stop_only.onTalkerStop("OTHER", 110);
    assert(!unchanged.update_callsign);
  }

  using client_settings::DesktopPreferences;
  using client_settings::ServerProfile;
  using client_settings::normalizeLanguageCode;
  using client_settings::parseDesktopPreferences;
  using client_settings::serializeDesktopPreferences;
  using client_settings::uppercaseUsername;

  assert(uppercaseUsername("n0call") == "N0CALL");
  assert(uppercaseUsername("n0cAlL-2") == "N0CALL-2");
  assert(uppercaseUsername("user_1.!-9") == "USER_1.!-9");
  assert(uppercaseUsername(u8"äöå") == u8"ÄÖÅ");
  assert(uppercaseUsername(u8"N0CALL-ÄÖÅ") == u8"N0CALL-ÄÖÅ");
  assert(uppercaseUsername(u8"n0call-äöå") == u8"N0CALL-ÄÖÅ");
  assert(uppercaseUsername(u8"éñ中🚀") == u8"éñ中🚀");

  assert(normalizeLanguageCode("") == "en");
  assert(normalizeLanguageCode("en") == "en");
  assert(normalizeLanguageCode("fi") == "fi");
  assert(normalizeLanguageCode("EN") == "en");
  assert(normalizeLanguageCode("unknown") == "en");

  const DesktopPreferences defaults = parseDesktopPreferences("");
  assert(defaults.language == "en");
  assert(defaults.tx_bass_percent == 50);
  assert(defaults.tx_treble_percent == 50);
  assert(defaults.ptt_lock_timer_seconds == 60);
  assert(defaults.tx_timer_seconds == 61);
  assert(defaults.auto_reconnect);
  assert(defaults.history_limit_mb == 100);
  assert(defaults.history_recording_enabled);
  assert(parseDesktopPreferences("history_recording_enabled=0\n").history_recording_enabled == false);
  assert(parseDesktopPreferences("history_recording_enabled=1\n").history_recording_enabled == true);
  assert(parseDesktopPreferences("history_recording_enabled=invalid\n").history_recording_enabled == true);
  assert(defaults.history_playback_speed_percent == 100);
  assert(parseDesktopPreferences("history_playback_speed_percent=invalid\n").history_playback_speed_percent == 100);
  assert(parseDesktopPreferences("history_playback_speed_percent=125\n").history_playback_speed_percent == 100);
  for (int speed : {75, 100, 150, 200}) {
    DesktopPreferences speed_preferences;
    speed_preferences.history_playback_speed_percent = speed;
    const auto speed_round_trip = parseDesktopPreferences(serializeDesktopPreferences(speed_preferences));
    assert(speed_round_trip.history_playback_speed_percent == speed);
  }
  assert(serializeDesktopPreferences(defaults).find("auto_reconnect=true\n") !=
         std::string::npos);
  assert(serializeDesktopPreferences(defaults).find("history_limit_mb=100\n") !=
         std::string::npos);
  assert(serializeDesktopPreferences(defaults).find("history_recording_enabled=1\n") !=
         std::string::npos);
  DesktopPreferences recording_disabled;
  recording_disabled.history_recording_enabled = false;
  const auto recording_round_trip = parseDesktopPreferences(
      serializeDesktopPreferences(recording_disabled));
  assert(!recording_round_trip.history_recording_enabled);
  assert(parseDesktopPreferences("history_limit_mb=9\n").history_limit_mb == 10);
  assert(parseDesktopPreferences("history_limit_mb=2001\n").history_limit_mb == 2000);
  assert(parseDesktopPreferences("history_limit_mb=invalid\n").history_limit_mb == 100);
  assert(defaults.server_profiles.empty());
  assert(parseDesktopPreferences("language=fi\n").language == "fi");
  assert(parseDesktopPreferences("language=en\n").language == "en");
  assert(parseDesktopPreferences("language=invalid\n").language == "en");

  const DesktopPreferences legacy = parseDesktopPreferences(
      "server=MiXeD.reflector.example\n"
      "port=5300\n"
      "username=n0cAll-2\n"
      "microphone_gain_percent=125\n"
      "rx_volume_percent=80\n"
      "ptt_key_code=65\n"
      "language=fi\n"
      "auto_reconnect=false\n"
      "password=must-not-be-saved\n");
  assert(legacy.server == "MiXeD.reflector.example");
  assert(legacy.port == "5300");
  assert(legacy.username == "N0CALL-2");
  assert(legacy.microphone_gain_percent == 125);
  assert(legacy.rx_volume_percent == 80);
  assert(legacy.ptt_key_code == 65);
  assert(legacy.language == "fi");
  assert(!legacy.auto_reconnect);
  assert(parseDesktopPreferences("language=fi\n").auto_reconnect);
  assert(legacy.server_profiles.empty());

  DesktopPreferences preferences = legacy;
  preferences.server = "reflector.example=cluster\nline-two";
  preferences.port = "5301";
  preferences.username = "n0cAll=ä";
  preferences.tx_bass_percent = 0;
  preferences.tx_treble_percent = 100;
  preferences.ptt_lock_timer_seconds = 1;
  preferences.tx_timer_seconds = 300;
  preferences.history_limit_mb = 1234;
  preferences.playback_muted = true;
  ServerProfile profile;
  profile.name = u8"Paikallinen = testi\nλ";
  profile.server = "[fe80::1%en0]=test\nsecond-line";
  profile.port = "05300";
  profile.username = "n0call=ä";
  profile.password = "secret=with\nnewlines\r\nand UTF-8 äöå";
  preferences.server_profiles.push_back(profile);
  preferences.active_server_profile_name = profile.name;
  ServerProfile empty_password_profile;
  empty_password_profile.name = "Empty password";
  empty_password_profile.server = "localhost";
  empty_password_profile.port = "5300";
  empty_password_profile.username = "DEMO2";
  preferences.server_profiles.push_back(empty_password_profile);

  DesktopPreferences lowercase_username = preferences;
  lowercase_username.username = "n0cAll=ä";
  const std::string serialized = serializeDesktopPreferences(preferences);
  assert(serialized.find("username=N0CALL=Ä") != std::string::npos);
  assert(serialized.find("password=") == std::string::npos);
  assert(serialized.find(profile.password) == std::string::npos);
  assert(serialized.find("server_profiles_version=1\n") != std::string::npos);
  assert(serialized.find("active_server_profile_name_base64=") !=
         std::string::npos);
  assert(serialized.find("auto_reconnect=false\n") != std::string::npos);
  assert(serialized.find("playback_muted=true\n") != std::string::npos);
  assert(serialized.find("profile_0_password_base64=") != std::string::npos);
  assert(serializeDesktopPreferences(lowercase_username).find(
             "username=N0CALL=Ä\n") != std::string::npos);

  const DesktopPreferences round_trip = parseDesktopPreferences(serialized);
  assert(round_trip.server == preferences.server);
  assert(round_trip.port == preferences.port);
  assert(round_trip.username == "N0CALL=Ä");
  assert(round_trip.microphone_gain_percent == legacy.microphone_gain_percent);
  assert(round_trip.rx_volume_percent == legacy.rx_volume_percent);
  assert(round_trip.playback_muted);
  assert(round_trip.ptt_key_code == legacy.ptt_key_code);
  assert(round_trip.language == legacy.language);
  assert(!round_trip.auto_reconnect);
  assert(round_trip.tx_bass_percent == 0);
  assert(round_trip.tx_treble_percent == 100);
  assert(round_trip.ptt_lock_timer_seconds == 1);
  assert(round_trip.tx_timer_seconds == 300);
  assert(round_trip.history_limit_mb == 1234);
  assert(round_trip.server_profiles.size() == 2);
  assert(round_trip.server_profiles[0].name == profile.name);
  assert(round_trip.server_profiles[0].server == profile.server);
  assert(round_trip.server_profiles[0].port == "5300");
  assert(round_trip.server_profiles[0].username == "N0CALL=Ä");
  assert(round_trip.server_profiles[0].password == profile.password);
  assert(round_trip.server_profiles[1].password.empty());
  assert(round_trip.active_server_profile_name == profile.name);

  const DesktopPreferences clamped = parseDesktopPreferences(
      "tx_bass_percent=-5\n"
      "tx_treble_percent=120\n"
      "ptt_lock_timer_seconds=0\n"
      "tx_timer_seconds=301\n");
  assert(clamped.tx_bass_percent == 0);
  assert(clamped.tx_treble_percent == 100);
  assert(clamped.ptt_lock_timer_seconds == 1);
  assert(clamped.tx_timer_seconds == 300);
  assert(clamped.auto_reconnect);

  DesktopPreferences invalid_values = preferences;
  invalid_values.language = "sv";
  invalid_values.tx_bass_percent = 110;
  invalid_values.tx_treble_percent = -5;
  invalid_values.ptt_lock_timer_seconds = 61;
  invalid_values.tx_timer_seconds = 0;
  invalid_values.history_limit_mb = 5000;
  const std::string clamped_serialized =
      serializeDesktopPreferences(invalid_values);
  assert(clamped_serialized.find("language=en\n") != std::string::npos);
  assert(clamped_serialized.find("tx_bass_percent=100\n") != std::string::npos);
  assert(clamped_serialized.find("tx_treble_percent=0\n") != std::string::npos);
  assert(clamped_serialized.find("ptt_lock_timer_seconds=60\n") !=
         std::string::npos);
  assert(clamped_serialized.find("tx_timer_seconds=1\n") != std::string::npos);
  assert(clamped_serialized.find("history_limit_mb=2000\n") != std::string::npos);

  const DesktopPreferences malformed_profile = parseDesktopPreferences(
      "server_profiles_version=1\n"
      "server_profile_count=1\n"
      "profile_0_name_base64=%%%\n"
      "profile_0_server_base64=bG9jYWxob3N0\n"
      "profile_0_port_base64=NTMwMA==\n"
      "profile_0_username_base64=VVNFUjE=\n"
      "profile_0_password_base64=\n");
  assert(malformed_profile.server_profiles.empty());
  assert(parseDesktopPreferences("server_profile_count=1\n"
                                 "profile_0_password_base64=\n")
             .server_profiles.empty());

  ServerProfile invalid_utf8_profile;
  invalid_utf8_profile.name = "Invalid UTF-8";
  invalid_utf8_profile.server = "localhost";
  invalid_utf8_profile.port = "5300";
  invalid_utf8_profile.username = "DEMO3";
  invalid_utf8_profile.password = std::string("\xc3(", 2);
  DesktopPreferences invalid_utf8_preferences;
  invalid_utf8_preferences.server_profiles.push_back(invalid_utf8_profile);
  assert(serializeDesktopPreferences(invalid_utf8_preferences).find(
             "server_profile_count=0\n") != std::string::npos);

  ServerProfile oversized_password_profile;
  oversized_password_profile.name = "Oversized synthetic password";
  oversized_password_profile.server = "localhost";
  oversized_password_profile.port = "5300";
  oversized_password_profile.username = "USER4";
  oversized_password_profile.password.assign(
      client_settings::kMaxProfilePasswordBytes + 1, 'x');
  DesktopPreferences oversized_preferences;
  oversized_preferences.server_profiles.push_back(oversized_password_profile);
  assert(serializeDesktopPreferences(oversized_preferences).find(
             "server_profile_count=0\n") != std::string::npos);

  DesktopPreferences maximum_profiles;
  for (std::size_t i = 0; i <= client_settings::kMaxServerProfiles; ++i) {
    ServerProfile bounded_profile;
    bounded_profile.name = "Synthetic profile " + std::to_string(i);
    bounded_profile.server = "localhost";
    bounded_profile.port = "5300";
    bounded_profile.username = "USER" + std::to_string(i);
    maximum_profiles.server_profiles.push_back(std::move(bounded_profile));
  }
  const std::string bounded_serialized =
      serializeDesktopPreferences(maximum_profiles);
  assert(bounded_serialized.find("server_profile_count=64\n") !=
         std::string::npos);
  assert(parseDesktopPreferences(bounded_serialized).server_profiles.size() ==
         client_settings::kMaxServerProfiles);

  assert(parseDesktopPreferences(std::string(
             client_settings::kMaxDesktopPreferencesBytes + 1, 'x'))
             .server_profiles.empty());

  DesktopPreferences duplicate_credentials;
  ServerProfile first_profile;
  first_profile.name = "First reflector profile";
  first_profile.server = "reflector.example";
  first_profile.port = "5300";
  first_profile.username = "n0call";
  first_profile.password = "first-synthetic-password";
  ServerProfile second_profile = first_profile;
  second_profile.name = "Second reflector profile";
  second_profile.port = "05300";
  second_profile.password = "second-synthetic-password";
  duplicate_credentials.server_profiles = {first_profile, second_profile};

  const std::string no_password = "fallback-synthetic-password";
  assert(client_settings::resolveServerProfilePassword(
             duplicate_credentials, "reflector.example", "5300", "N0CALL",
             "Second reflector profile", no_password, false) ==
         second_profile.password);
  assert(client_settings::resolveServerProfilePassword(
             duplicate_credentials, "reflector.example", "5300", "N0CALL",
             "", no_password, false) == no_password);
  assert(client_settings::resolveServerProfilePassword(
             duplicate_credentials, "reflector.example", "5300", "N0CALL",
             "Second reflector profile", "cli-synthetic-password", true) ==
         "cli-synthetic-password");
  assert(client_settings::resolveServerProfilePassword(
             duplicate_credentials, "reflector.example", "5300", "N0CALL",
             "", second_profile.password, true) == second_profile.password);
  assert(client_settings::resolveServerProfilePassword(
             duplicate_credentials, "other.example", "5300", "N0CALL",
             "Second reflector profile", no_password, false) == no_password);
  assert(client_settings::resolveServerProfilePassword(
             duplicate_credentials, "reflector.example", "5300", "OTHER",
             "Second reflector profile", no_password, false) == no_password);
  duplicate_credentials.active_server_profile_name =
      client_settings::serverProfileNameForCredentials(
          duplicate_credentials, "reflector.example", "5300", "N0CALL",
          second_profile.password);
  assert(duplicate_credentials.active_server_profile_name == second_profile.name);
  const DesktopPreferences duplicate_credentials_round_trip =
      parseDesktopPreferences(
          serializeDesktopPreferences(duplicate_credentials));
  assert(duplicate_credentials_round_trip.active_server_profile_name ==
         second_profile.name);
  assert(client_settings::resolveServerProfilePassword(
             duplicate_credentials_round_trip, "reflector.example", "5300",
             "N0CALL",
             duplicate_credentials_round_trip.active_server_profile_name,
             no_password, false) == second_profile.password);

  DesktopPreferences restart_preferences;
  ServerProfile persisted_profile;
  persisted_profile.name = "Synthetic restart profile";
  persisted_profile.server = "synthetic.invalid";
  persisted_profile.port = "5300";
  persisted_profile.username = "TESTUSER";
  persisted_profile.password = "synthetic-persisted-password";
  ServerProfile persisted_empty_profile = persisted_profile;
  persisted_empty_profile.name = "Synthetic empty-password profile";
  persisted_empty_profile.username = "EMPTYUSER";
  persisted_empty_profile.password.clear();
  restart_preferences.server_profiles = {persisted_profile,
                                         persisted_empty_profile};
  restart_preferences.active_server_profile_name = persisted_profile.name;
  const DesktopPreferences restarted_preferences = parseDesktopPreferences(
      serializeDesktopPreferences(restart_preferences));
  assert(restarted_preferences.server_profiles.size() == 2);
  assert(restarted_preferences.server_profiles[0].password ==
         persisted_profile.password);
  assert(restarted_preferences.server_profiles[1].password.empty());
  assert(client_settings::resolveServerProfilePassword(
             restarted_preferences, "synthetic.invalid", "5300", "TESTUSER",
             restarted_preferences.active_server_profile_name,
             "synthetic-fallback-password", false) ==
         persisted_profile.password);
  assert(client_settings::resolveServerProfilePassword(
             restarted_preferences, "synthetic.invalid", "5300", "EMPTYUSER",
             persisted_empty_profile.name, "synthetic-fallback-password",
             false)
             .empty());
  assert(client_settings::resolveServerProfilePassword(
             restarted_preferences, "synthetic.invalid", "5300", "TESTUSER",
             restarted_preferences.active_server_profile_name,
             "synthetic-cli-override", true) == "synthetic-cli-override");
}
