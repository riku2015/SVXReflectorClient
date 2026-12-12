#include "simple_gui.hpp"
#include "simple_gui_format.hpp"
#include "ui_texts.hpp"

#include <SDL.h>

#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

SDL_Window* lastNativeWindowActivationForTesting();

namespace {

void require(bool condition, const std::string& message) {
  if (!condition) {
    throw std::runtime_error(message);
  }
}

void pushEvent(SDL_Event event) {
  require(SDL_PushEvent(&event) == 1,
          std::string("Could not enqueue SDL test event: ") + SDL_GetError());
}

SimpleGuiEvents clickAndPoll(SimpleGui& gui, Uint32 window_id, int x, int y,
                             Uint8 clicks = 1) {
  SDL_Event down{};
  down.type = SDL_MOUSEBUTTONDOWN;
  down.button.windowID = window_id;
  down.button.button = SDL_BUTTON_LEFT;
  down.button.state = SDL_PRESSED;
  down.button.clicks = clicks;
  down.button.x = x;
  down.button.y = y;
  pushEvent(down);

  SDL_Event up{};
  up.type = SDL_MOUSEBUTTONUP;
  up.button.windowID = window_id;
  up.button.button = SDL_BUTTON_LEFT;
  up.button.state = SDL_RELEASED;
  up.button.x = x;
  up.button.y = y;
  pushEvent(up);
  return gui.pollEvents(true, false);
}

SimpleGuiEvents touchAndPoll(SimpleGui& gui, Uint32 window_id, float x, float y) {
  SDL_Event event{};
  event.type = SDL_FINGERDOWN;
  event.tfinger.windowID = window_id;
  event.tfinger.fingerId = 1;
  event.tfinger.x = x / 400.0f;
  event.tfinger.y = y / 680.0f;
  pushEvent(event);
  event.type = SDL_FINGERUP;
  pushEvent(event);
  return gui.pollEvents(true, false);
}

SimpleGuiEvents pressKey(SimpleGui& gui, Uint32 window_id, SDL_Keycode key) {
  SDL_Event event{};
  event.type = SDL_KEYDOWN;
  event.key.windowID = window_id;
  event.key.keysym.sym = key;
  pushEvent(event);
  return gui.pollEvents(true, false);
}

void enterText(SimpleGui& gui, Uint32 window_id, const std::string& value) {
  SDL_Event event{};
  event.type = SDL_TEXTINPUT;
  event.text.windowID = window_id;
  const std::size_t length = value.size() < sizeof(event.text.text) - 1
                                 ? value.size()
                                 : sizeof(event.text.text) - 1;
  value.copy(event.text.text, length);
  event.text.text[length] = '\0';
  pushEvent(event);
  (void)gui.pollEvents(true, false);
}

void pressBackspaces(SimpleGui& gui, Uint32 window_id, std::size_t count) {
  for (std::size_t index = 0; index < count; ++index) {
    (void)pressKey(gui, window_id, SDLK_BACKSPACE);
  }
}

Uint32 findSettingsWindowId(Uint32 main_window_id) {
  for (Uint32 id = 1; id < 128; ++id) {
    if (id != main_window_id && SDL_GetWindowFromID(id) != nullptr) {
      return id;
    }
  }
  return 0;
}

struct FakeHistoryService final : voice_history::Service {
  int latest_calls = 0;
  int play_calls = 0;
  int stop_calls = 0;
  std::string last_played_id;
  voice_history::Snapshot state;
  void beginTurn(const std::string&, const std::string&, bool) override {}
  void appendPacket(const std::uint8_t*, std::size_t, bool) override {}
  void endTurn(bool, bool) override {}
  void setLimitMb(int value) override { state.limit_mb = value; }
  void clear() override { state.entries.clear(); }
  void play(const std::string& id) override {
    ++play_calls;
    last_played_id = id;
    if (!id.empty()) state.current_id = id;
    state.playback = voice_history::PlaybackState::Playing;
  }
  void playLatest() override { ++latest_calls; state.playback = voice_history::PlaybackState::Playing; }
  void pause() override { state.playback = voice_history::PlaybackState::Paused; }
  void stop() override { ++stop_calls; state.playback = voice_history::PlaybackState::Stopped; }
  void setSpeed(double value) override { state.speed = value; }
  void setLiveActivity(bool, bool) override {}
  voice_history::Snapshot snapshot() const override { return state; }
};

struct LanguageMenuProbe {
  int calls = 0;
  std::size_t current_index = 0;
  std::vector<std::string> labels;
  std::optional<std::size_t> next_selection;

  std::optional<std::size_t> select(const std::vector<std::string>& items,
                                    std::size_t current) {
    ++calls;
    current_index = current;
    labels = items;
    const std::optional<std::size_t> selection = next_selection;
    next_selection.reset();
    return selection;
  }
};

void pushWindowClose(Uint32 window_id) {
  SDL_Event event{};
  event.type = SDL_WINDOWEVENT;
  event.window.windowID = window_id;
  event.window.event = SDL_WINDOWEVENT_CLOSE;
  pushEvent(event);
}

}  // namespace

int main() {
  const char* english_seconds =
      svxreflector_client_ui::text("en", "main.seconds_short");
  const char* finnish_seconds =
      svxreflector_client_ui::text("fi", "main.seconds_short");
  require(english_seconds != nullptr && finnish_seconds != nullptr &&
              std::string_view(english_seconds) == "s" &&
              std::string_view(finnish_seconds) == "s" &&
              simple_gui_format::formatSeconds(60, english_seconds) == "60 s" &&
              simple_gui_format::formatSeconds(61, english_seconds) == "61 s" &&
              simple_gui_format::formatSeconds(60, finnish_seconds) == "60 s" &&
              simple_gui_format::formatSeconds(61, finnish_seconds) == "61 s",
          "Second values did not use the localized unit with a display-space");
  require(std::string_view(svxreflector_client_ui::text("en", "settings.history_recording")) == "RECORD HISTORY" &&
              std::string_view(svxreflector_client_ui::text("fi", "settings.history_recording")) == "PUHEHISTORIAN TALLENNUS",
          "History recording toggle is missing an English or Finnish translation");
  require(std::string_view(svxreflector_client_ui::text(
                  "en", "settings.ptt_lock_timer")) ==
                  "PTT LOCK TIMER (1-60 s)" &&
              std::string_view(svxreflector_client_ui::text(
                  "en", "settings.tx_timer")) == "TX TIMER (1-300 s)" &&
              std::string_view(svxreflector_client_ui::text(
                  "fi", "settings.ptt_lock_timer")) ==
                  "PTT-LUKITUS (1-60 s)" &&
              std::string_view(svxreflector_client_ui::text(
                  "fi", "settings.tx_timer")) == "TX-AJASTIN (1-300 s)",
          "PTT/TX timer range labels did not include spaces before seconds");

  LanguageMenuProbe menu;
  SimpleGui gui([&menu](const std::vector<std::string>& labels,
                        std::size_t current) {
    return menu.select(labels, current);
  });
  FakeHistoryService history;
  voice_history::Entry sample_entry;
  sample_entry.id = "sample-turn";
  sample_entry.callsign = "N0CALL";
  sample_entry.started_unix_ms = 1'700'000'000'000;
  sample_entry.duration_ms = 2500;
  for (int index = 0; index < 10; ++index) {
    sample_entry.id = "turn-" + std::to_string(index);
    sample_entry.started_unix_ms += index * 1000;
    history.state.entries.push_back(sample_entry);
  }

  gui.setHistoryService(&history);
  SimpleGuiState state;
  state.status = "status.connecting";
  state.identity = "ÄÖÅÄÖÅÄÖÅÄÖÅQ";
  gui.render(state);

  SDL_Window* main_window = SDL_GetWindowFromID(1);
  require(main_window != nullptr, "Could not find the SimpleGui test window");
  const Uint32 main_window_id = SDL_GetWindowID(main_window);
  gui.setLanguage("en");
  SimpleGuiEvents events = clickAndPoll(gui, main_window_id, 324, 175);
  require(events.connection_toggle_requested && events.ptt_actions.empty(),
          "English connection button hitbox did not match its visible button");
  gui.setLanguage("fi");
  events = clickAndPoll(gui, main_window_id, 324, 175);
  require(events.connection_toggle_requested && events.ptt_actions.empty(),
          "Finnish connection button hitbox did not match its visible button");

  events = touchAndPoll(gui, main_window_id, 324, 175);
  require(events.connection_toggle_requested && events.ptt_actions.empty(),
          "Connection slot touch missed its hitbox or emitted a PTT action");

  gui.setLanguage("en");
  events = clickAndPoll(gui, main_window_id, 276, 49);
  require(!events.quit_requested && events.ptt_actions.empty() && history.latest_calls == 0,
          "History toolbar icon emitted a quit or PTT action");
  SDL_Window* history_window = nullptr;
  for (Uint32 id = 1; id < 128; ++id) {
    SDL_Window* candidate = SDL_GetWindowFromID(id);
    if (candidate != nullptr && candidate != main_window) history_window = candidate;
  }
  require(history_window != nullptr, "History icon did not open its own window");
  const Uint32 history_window_id = SDL_GetWindowID(history_window);
  gui.render(state);
  const int plays_before_speed = history.play_calls;
  events = clickAndPoll(gui, history_window_id, 260, 60);
  require(events.history_playback_speed_changed &&
              events.history_playback_speed_percent == 75 &&
              history.state.speed == 0.75 && history.play_calls == plays_before_speed &&
              events.ptt_actions.empty(),
          "Offline history speed selection did not emit persistence without playback/PTT");
  gui.render(state);
  events = clickAndPoll(gui, history_window_id, 80, 110);
  require(history.play_calls == 0,
          "Clicking a day heading started playback");
  events = clickAndPoll(gui, history_window_id, 80, 110, 2);
  require(history.play_calls == 0,
          "Double-clicking a day heading started playback");
  events = clickAndPoll(gui, history_window_id, 80, 158);
  require(!events.quit_requested && events.ptt_actions.empty() && history.play_calls == 0,
          "Single-clicking a history row started playback");
  events = clickAndPoll(gui, history_window_id, 80, 158, 2);
  require(history.play_calls == 1 && history.last_played_id == "turn-0",
          "Double-click did not play the selected history entry");
  history.state.playback = voice_history::PlaybackState::Paused;
  gui.render(state);
  events = clickAndPoll(gui, history_window_id, 50, 60);
  require(history.play_calls == 2 && history.last_played_id.empty() &&
              history.state.playback == voice_history::PlaybackState::Playing,
          "Toolbar Play did not resume the same paused entry");
  history.state.playback = voice_history::PlaybackState::Stopped;
  gui.render(state);
  events = clickAndPoll(gui, history_window_id, 50, 60);
  require(history.play_calls == 3 && history.last_played_id == "turn-0",
          "Toolbar Play did not restart the selected stopped entry");
  history.state.playback = voice_history::PlaybackState::Playing;
  gui.render(state);
  events = clickAndPoll(gui, history_window_id, 50, 60);
  require(history.play_calls == 3,
          "Toolbar Play restarted the already-playing selected entry");
  SDL_Event history_scroll{};
  history_scroll.type = SDL_MOUSEWHEEL;
  history_scroll.wheel.windowID = history_window_id;
  history_scroll.wheel.y = -2;
  pushEvent(history_scroll);
  (void)gui.pollEvents(true, false);
  events = clickAndPoll(gui, history_window_id, 80, 110);
  require(history.play_calls == 3,
          "Single-clicking another history row changed the playing entry");
  events = clickAndPoll(gui, history_window_id, 80, 110, 2);
  require(history.last_played_id == "turn-1" && history.play_calls == 4,
          "Scrolled double-click did not play the selected row");
  events = clickAndPoll(gui, history_window_id, 125, 60);
  require(history.state.playback == voice_history::PlaybackState::Paused &&
              events.ptt_actions.empty(),
          "History toolbar Pause did not update playback without PTT");
  events = clickAndPoll(gui, history_window_id, 280, 60);
  require(history.state.speed == 0.75 && events.ptt_actions.empty(),
          "History toolbar speed selection did not apply 0.75x");
  events = clickAndPoll(gui, history_window_id, 200, 60);
  require(history.stop_calls == 1 && events.ptt_actions.empty(),
          "History toolbar Stop did not work without a PTT action");
  events = clickAndPoll(gui, main_window_id, 295, 566);
  require(!events.quit_requested && events.ptt_actions.empty() && events.toggle_mode_changed,
          "Toggle Mode control emitted an unintended PTT action");
  events = clickAndPoll(gui, main_window_id, 389, 566);
  require(!events.quit_requested && events.ptt_actions.empty() && !events.toggle_mode_changed,
          "Toggle Mode hitbox extended beyond the right margin");
  events = clickAndPoll(gui, main_window_id, 90, 566);
  require(!events.quit_requested && events.ptt_actions.empty() && history.latest_calls == 1,
          "Play latest button did not safely call history or emitted PTT");
  events = clickAndPoll(gui, main_window_id, 90, 566);
  require(history.stop_calls == 2 && history.latest_calls == 1 && events.ptt_actions.empty(),
          "Main playback button did not stop the active playback");
  events = touchAndPoll(gui, main_window_id, 90, 566);
  require(history.latest_calls == 2 && events.ptt_actions.empty(),
          "Left Play latest touch emitted PTT or missed the control");
  events = touchAndPoll(gui, main_window_id, 295, 566);
  require(events.toggle_mode_changed && events.ptt_actions.empty(),
          "Right Toggle Mode touch emitted PTT or missed the control");
  events = touchAndPoll(gui, main_window_id, 389, 566);
  require(!events.toggle_mode_changed && events.ptt_actions.empty(),
          "Toggle Mode touch hitbox extended beyond the right margin");
  events = clickAndPoll(gui, main_window_id, 90, 577);
  require(history.stop_calls == 3 && history.latest_calls == 2 &&
              events.ptt_actions.empty(),
          "Latest timestamp inside playback button did not share its hitbox");
  events = clickAndPoll(gui, main_window_id, 90, 600);
  require(history.stop_calls == 3 && history.latest_calls == 2 &&
              events.ptt_actions.empty(),
          "Playback button hitbox extended below its outer bounds");
  events = clickAndPoll(gui, main_window_id, 90, 586);
  require(history.stop_calls == 3 && history.latest_calls == 3 &&
              events.ptt_actions.empty(),
          "Bottom edge of the latest-playback button missed its hitbox");

  history.state.playback = voice_history::PlaybackState::Playing;
  SDL_Event history_escape{};
  history_escape.type = SDL_KEYDOWN;
  history_escape.key.windowID = history_window_id;
  history_escape.key.keysym.sym = SDLK_ESCAPE;
  pushEvent(history_escape);
  events = gui.pollEvents(true, false);
  require(!events.quit_requested && events.ptt_actions.empty() &&
              SDL_GetWindowFromID(history_window_id) == nullptr && history.stop_calls == 4,
          "History Escape did not stop playback before returning to the main window");
  events = clickAndPoll(gui, main_window_id, 276, 49);
  require(events.ptt_actions.empty(), "Reopening History emitted a PTT action");
  for (Uint32 id = 1; id < 128; ++id) {
    SDL_Window* candidate = SDL_GetWindowFromID(id);
    if (candidate != nullptr && candidate != main_window) history_window = candidate;
  }
  require(history_window != nullptr, "History did not reopen for titlebar-close test");
  const Uint32 reopened_history_id = SDL_GetWindowID(history_window);
  history.state.playback = voice_history::PlaybackState::Playing;
  pushWindowClose(reopened_history_id);
  events = gui.pollEvents(true, false);
  require(events.ptt_actions.empty() && history.stop_calls == 5 &&
              SDL_GetWindowFromID(reopened_history_id) == nullptr,
          "History titlebar close did not stop playback before closing");
  events = clickAndPoll(gui, main_window_id, 360, 49);
  require(events.settings_opened, "Settings button did not open the settings menu");

  const Uint32 settings_window_id = findSettingsWindowId(main_window_id);
  SDL_Window* settings_window = SDL_GetWindowFromID(settings_window_id);
  require(settings_window != nullptr, "Could not find the Settings test window");

  (void)pressKey(gui, settings_window_id, SDLK_TAB);
  (void)pressKey(gui, settings_window_id, SDLK_TAB);
  (void)pressKey(gui, settings_window_id, SDLK_TAB);
  events = pressKey(gui, settings_window_id, SDLK_RETURN);
  require(!events.language_changed,
          "Opening General Settings unexpectedly changed the language");
  events = clickAndPoll(gui, settings_window_id, 200, 267);
  require(events.history_recording_changed && !events.history_recording_enabled && events.ptt_actions.empty(),
          "History recording toggle did not emit the OFF event safely");
  events = clickAndPoll(gui, settings_window_id, 200, 267);
  require(events.history_recording_changed && events.history_recording_enabled,
          "History recording toggle did not emit the ON event");
  events = clickAndPoll(gui, settings_window_id, 200, 410);
  require(!events.history_clear_requested,
          "History clear bypassed its confirmation step");
  events = clickAndPoll(gui, settings_window_id, 200, 410);
  require(events.history_clear_requested && events.ptt_actions.empty(),
          "Confirmed history clear did not emit a safe clear request");
  (void)pressKey(gui, settings_window_id, SDLK_TAB);
  (void)pressKey(gui, settings_window_id, SDLK_TAB);
  menu.next_selection = 1;
  events = pressKey(gui, settings_window_id, SDLK_RETURN);
  require(events.language_changed && events.language == "fi",
          "General Settings language selector did not emit the Finnish event");
  require(menu.calls == 1 && menu.labels == std::vector<std::string>{"English", "Suomi"} &&
              menu.current_index == 0,
          "General Settings language menu did not receive catalog labels and current selection");
  require(std::string(SDL_GetWindowTitle(settings_window)) == "SVX Asetukset",
          "Settings title did not update immediately after language selection");
  gui.render(state);

  events = pressKey(gui, settings_window_id, SDLK_SPACE);
  require(!events.language_changed && menu.calls == 2 && menu.current_index == 1,
          "Cancelling the keyboard language menu changed the selected language");
  require(std::string(SDL_GetWindowTitle(settings_window)) == "SVX Asetukset",
          "Cancelling the language menu changed the Settings language");

  menu.next_selection = 0;
  events = pressKey(gui, settings_window_id, SDLK_LEFT);
  require(events.language_changed && events.language == "en" &&
              menu.current_index == 1,
          "Left-arrow language-menu navigation did not select English");
  menu.next_selection = 1;
  events = pressKey(gui, settings_window_id, SDLK_RIGHT);
  require(events.language_changed && events.language == "fi" &&
              menu.current_index == 0,
          "Right-arrow language-menu navigation did not select Finnish");

  menu.next_selection = 0;
  events = clickAndPoll(gui, settings_window_id, 320, 113);
  require(events.language_changed && events.language == "en",
          "Mouse language-menu selection did not emit the English event");
  menu.next_selection = 1;
  events = clickAndPoll(gui, settings_window_id, 320, 113);
  require(events.language_changed && events.language == "fi",
          "Mouse language-menu selection did not emit the Finnish event");
  gui.render(state);

  gui.setLanguage("not-a-supported-language");
  gui.render(state);
  require(std::string(SDL_GetWindowTitle(settings_window)) == "SVX Settings",
          "Invalid GUI language code did not fall back to English");
  gui.setLanguage("fi");
  gui.render(state);
  require(std::string(SDL_GetWindowTitle(settings_window)) == "SVX Asetukset",
          "Finnish GUI rendering did not update the Settings title");
  gui.setLanguage("en");
  gui.render(state);

  (void)clickAndPoll(gui, settings_window_id, 220, 617);
  require(SDL_GetWindowFromID(settings_window_id) != nullptr,
          "General Settings Back did not return to the settings home page");
  events = clickAndPoll(gui, settings_window_id, 220, 360);
  require(SDL_GetWindowFromID(settings_window_id) != nullptr &&
              events.ptt_actions.empty(),
          "Info entry closed Settings or emitted an unsafe PTT action");
  gui.render(state);
  (void)pressKey(gui, settings_window_id, SDLK_ESCAPE);
  events = touchAndPoll(gui, settings_window_id, 220, 360);
  require(SDL_GetWindowFromID(settings_window_id) != nullptr &&
              events.ptt_actions.empty(),
          "Touching Info did not safely open the Info page");
  gui.render(state);
  events = touchAndPoll(gui, settings_window_id, 220, 617);
  require(SDL_GetWindowFromID(settings_window_id) != nullptr,
          "Info Back did not return to the settings home page");
  events = clickAndPoll(gui, settings_window_id, 220, 617);
  require(SDL_GetWindowFromID(settings_window_id) == nullptr,
          "Settings Back did not close its window");
  require(lastNativeWindowActivationForTesting() == main_window,
          "Settings Back did not request main-window activation");

  const SimpleGuiSettings original{
      "reflector.example", "5300", "mixedcall", "PaSsWord", {}};
  gui.setSettings(original);
  events = clickAndPoll(gui, main_window_id, 360, 49);
  require(events.settings_opened, "Settings could not be reopened");
  const Uint32 reopened_settings_id = findSettingsWindowId(main_window_id);
  require(reopened_settings_id != 0, "Reopened Settings window was not found");

  events = clickAndPoll(gui, reopened_settings_id, 220, 116);
  require(!events.settings_applied,
          "Opening Server Settings unexpectedly applied settings");
  enterText(gui, reopened_settings_id, ".discarded");
  (void)clickAndPoll(gui, reopened_settings_id, 220, 295);
  pressBackspaces(gui, reopened_settings_id, 1);
  enterText(gui, reopened_settings_id, "1");
  (void)clickAndPoll(gui, reopened_settings_id, 220, 362);
  enterText(gui, reopened_settings_id, "discarded");
  (void)clickAndPoll(gui, reopened_settings_id, 220, 429);
  enterText(gui, reopened_settings_id, "discarded");
  events = clickAndPoll(gui, reopened_settings_id, 110, 617);
  require(!events.settings_applied &&
              SDL_GetWindowFromID(reopened_settings_id) != nullptr,
          "Cancel applied settings or closed the Settings window");

  (void)clickAndPoll(gui, reopened_settings_id, 220, 116);
  events = clickAndPoll(gui, reopened_settings_id, 330, 617);
  require(events.settings_applied,
          "Saving after Cancel did not apply the restored server form");
  require(lastNativeWindowActivationForTesting() == main_window,
          "Saving Server Settings did not request main-window activation");
  require(events.settings.server == "reflector.example" &&
              events.settings.port == "5300" &&
              events.settings.username == "MIXEDCALL" &&
              events.settings.password == "PaSsWord",
          "Cancel/reopen did not restore all four server fields");

  events = clickAndPoll(gui, main_window_id, 360, 49);
  require(events.settings_opened, "Settings could not be reopened for Save");
  const Uint32 save_window_id = findSettingsWindowId(main_window_id);
  (void)clickAndPoll(gui, save_window_id, 220, 116);
  enterText(gui, save_window_id, ".new");
  (void)clickAndPoll(gui, save_window_id, 220, 295);
  pressBackspaces(gui, save_window_id, 1);
  enterText(gui, save_window_id, "1");
  (void)clickAndPoll(gui, save_window_id, 220, 362);
  enterText(gui, save_window_id, "xyz");
  (void)clickAndPoll(gui, save_window_id, 220, 429);
  enterText(gui, save_window_id, "mIxäöåÄÖÅ");
  (void)pressKey(gui, save_window_id, SDLK_BACKSPACE);
  events = clickAndPoll(gui, save_window_id, 330, 617);
  require(events.settings_applied,
          "Valid Server Settings were not applied from Save");
  require(events.settings.server == "reflector.example.new" &&
              events.settings.port == "5301" &&
              events.settings.username == "MIXEDCALLXYZ" &&
              events.settings.password == "PaSsWordmIxäöåÄÖ",
          "Save did not preserve validated values, uppercase username, and password casing");

  events = clickAndPoll(gui, main_window_id, 360, 49);
  const Uint32 invalid_window_id = findSettingsWindowId(main_window_id);
  (void)clickAndPoll(gui, invalid_window_id, 220, 116);
  (void)clickAndPoll(gui, invalid_window_id, 220, 295);
  pressBackspaces(gui, invalid_window_id, 4);
  enterText(gui, invalid_window_id, "0");
  events = clickAndPoll(gui, invalid_window_id, 330, 617);
  require(!events.settings_applied &&
              SDL_GetWindowFromID(invalid_window_id) != nullptr,
          "Invalid port data was saved or closed the Server Settings form");

  events = pressKey(gui, invalid_window_id, SDLK_ESCAPE);
  require(!events.settings_applied && !events.quit_requested,
          "Escape from Server Settings unexpectedly applied data or quit");
  (void)clickAndPoll(gui, invalid_window_id, 220, 116);
  events = clickAndPoll(gui, invalid_window_id, 330, 617);
  require(events.settings_applied && events.settings.server == "reflector.example.new" &&
              events.settings.port == "5301" &&
              events.settings.password == "PaSsWordmIxäöåÄÖ",
          "Escape did not discard the invalid Server Settings edit");

  events = clickAndPoll(gui, main_window_id, 360, 49);
  const Uint32 close_window_id = findSettingsWindowId(main_window_id);
  (void)clickAndPoll(gui, close_window_id, 220, 116);
  enterText(gui, close_window_id, ".window-closed");
  pushWindowClose(close_window_id);
  events = gui.pollEvents(true, false);
  require(!events.settings_applied &&
              SDL_GetWindowFromID(close_window_id) == nullptr,
          "Closing Server Settings unexpectedly applied its changes");
  require(lastNativeWindowActivationForTesting() == main_window,
          "Closing Settings did not request main-window activation");

  (void)clickAndPoll(gui, main_window_id, 360, 49);
  const Uint32 reopened_after_close_id = findSettingsWindowId(main_window_id);
  (void)clickAndPoll(gui, reopened_after_close_id, 220, 116);
  events = clickAndPoll(gui, reopened_after_close_id, 330, 617);
  require(events.settings_applied &&
              events.settings.server == "reflector.example.new" &&
              events.settings.port == "5301" &&
              events.settings.username == "MIXEDCALLXYZ" &&
              events.settings.password == "PaSsWordmIxäöåÄÖ",
          "Window close did not discard its Server Settings edits");
  gui.render(state);

  const std::vector<client_settings::ServerProfile> profiles{
      {"Home", "home.example", "5300", "HOME", "CaseSensitive"},
      {"Mobile", "mobile.example", "5400", "mobile", "PaSs"}};
  gui.setServerProfiles(profiles);
  gui.setSettings({"home.example", "5300", "home", "CaseSensitive", {}});
  events = clickAndPoll(gui, main_window_id, 200, 175);
  require(events.settings_opened && !events.settings_applied &&
              !events.server_profiles_changed && events.ptt_actions.empty(),
          "Endpoint click did not open the non-connecting profile menu safely");
  events = pressKey(gui, main_window_id, SDLK_ESCAPE);
  require(!events.settings_applied && !events.server_profiles_changed &&
              !events.quit_requested,
          "Cancelling the endpoint profile menu changed settings or quit");
  events = clickAndPoll(gui, main_window_id, 200, 175);
  require(events.settings_opened,
          "Endpoint click did not reopen the saved profile menu");
  events = pressKey(gui, main_window_id, SDLK_RETURN);
  require(!events.settings_applied,
          "Selecting the already active profile unexpectedly reconnected");
  events = clickAndPoll(gui, main_window_id, 200, 175);
  require(events.settings_opened,
          "Endpoint profile menu did not reopen after selecting the active profile");
  (void)pressKey(gui, main_window_id, SDLK_DOWN);
  events = pressKey(gui, main_window_id, SDLK_RETURN);
  require(events.settings_applied && !events.server_profiles_changed &&
              events.settings.server == "mobile.example" &&
              events.settings.port == "5400" &&
              events.settings.username == "MOBILE" &&
              events.settings.password == "PaSs" && events.ptt_actions.empty(),
          "Endpoint profile selection did not emit the existing connection settings");
  const std::string long_utf8_profile_name =
      "Käyttäjän pitkä reflektoriprofiilin nimi testissä";
  const std::vector<client_settings::ServerProfile> duplicate_profiles{
      {"First name", "duplicate.example", "5300", "sameuser", "samepass"},
      {long_utf8_profile_name, "duplicate.example", "5300", "sameuser",
       "samepass"}};
  gui.setServerProfiles(duplicate_profiles);
  gui.setSettings({"duplicate.example", "5300", "SAMEUSER", "samepass",
                   "First name"});
  events = clickAndPoll(gui, main_window_id, 200, 175);
  require(events.settings_opened,
          "Duplicate-credential profile menu did not open from the card");
  (void)pressKey(gui, main_window_id, SDLK_DOWN);
  events = pressKey(gui, main_window_id, SDLK_RETURN);
  require(events.settings_applied &&
              events.settings.active_server_profile_name ==
                  long_utf8_profile_name &&
              events.settings.server == "duplicate.example" &&
              events.settings.username == "SAMEUSER" &&
              events.settings.password == "samepass",
          "Selecting a duplicate-credential UTF-8 profile lost its name or config");
  gui.setSettings(events.settings);
  events = clickAndPoll(gui, main_window_id, 200, 175);
  require(events.settings_opened,
          "Duplicate-credential profile menu did not reopen");
  events = pressKey(gui, main_window_id, SDLK_RETURN);
  require(!events.settings_applied,
          "The selected duplicate-credential profile name was not retained");

  gui.setSettings({"duplicate.example", "5300", "SAMEUSER", "samepass",
                   "not a matching profile"});
  events = clickAndPoll(gui, main_window_id, 200, 175);
  (void)pressKey(gui, main_window_id, SDLK_RETURN);
  require(!events.settings_applied,
          "A mismatched preferred profile name displaced the credential fallback");

  gui.setServerProfiles(profiles);
  gui.setSettings({"home.example", "5300", "home", "CaseSensitive", {}});
  events = clickAndPoll(gui, main_window_id, 360, 49);
  require(events.settings_opened,
          "Settings could not be opened for address-book testing");
  const Uint32 profiles_window_id = findSettingsWindowId(main_window_id);
  (void)clickAndPoll(gui, profiles_window_id, 220, 116);
  menu.next_selection = 1;
  events = clickAndPoll(gui, profiles_window_id, 145, 103);
  require(!events.settings_applied && !events.server_profiles_changed,
          "Selecting a saved profile unexpectedly connected or persisted data");
  require(menu.calls == 7 && menu.labels.size() == 2 &&
              menu.labels[0] == "Home - home.example:5300 (HOME)" &&
              menu.labels[1] == "Mobile - mobile.example:5400 (MOBILE)" &&
              menu.current_index == 0,
          "Server profile picker did not reuse the generic native menu bridge");
  events = clickAndPoll(gui, profiles_window_id, 330, 617);
  require(events.settings_applied && events.server_profiles_changed &&
              events.settings.server == "mobile.example" &&
              events.settings.username == "MOBILE" &&
              events.settings.password == "PaSs" &&
              events.server_profiles.size() == 2 &&
              events.server_profiles[1].username == "MOBILE",
          "Saving a selected profile did not upsert it, uppercase its identity, and connect with exact values");

  events = clickAndPoll(gui, main_window_id, 360, 49);
  const Uint32 new_profile_window_id = findSettingsWindowId(main_window_id);
  (void)clickAndPoll(gui, new_profile_window_id, 220, 116);
  (void)clickAndPoll(gui, new_profile_window_id, 309, 103);
  events = clickAndPoll(gui, new_profile_window_id, 330, 617);
  require(!events.settings_applied && !events.server_profiles_changed &&
              SDL_GetWindowFromID(new_profile_window_id) != nullptr,
          "New profile did not clear required endpoint fields before Save");
  (void)clickAndPoll(gui, new_profile_window_id, 220, 161);
  enterText(gui, new_profile_window_id, "Temporary");
  (void)clickAndPoll(gui, new_profile_window_id, 220, 228);
  enterText(gui, new_profile_window_id, "temp.example");
  (void)clickAndPoll(gui, new_profile_window_id, 220, 295);
  pressBackspaces(gui, new_profile_window_id, 4);
  enterText(gui, new_profile_window_id, "6000");
  (void)clickAndPoll(gui, new_profile_window_id, 220, 362);
  enterText(gui, new_profile_window_id, "mixed");
  (void)clickAndPoll(gui, new_profile_window_id, 220, 429);
  enterText(gui, new_profile_window_id, "MiXeD");
  events = clickAndPoll(gui, new_profile_window_id, 330, 617);
  require(events.settings_applied && events.server_profiles_changed &&
              events.settings.username == "MIXED" &&
              events.settings.password == "MiXeD" &&
              events.server_profiles.size() == 3 &&
              events.server_profiles.back().name == "Temporary" &&
              events.server_profiles.back().password == "MiXeD",
          "New profile Save did not preserve the name, uppercase identity, or password case");

  events = clickAndPoll(gui, main_window_id, 360, 49);
  const Uint32 delete_profile_window_id = findSettingsWindowId(main_window_id);
  (void)clickAndPoll(gui, delete_profile_window_id, 220, 116);
  events = clickAndPoll(gui, delete_profile_window_id, 382, 103);
  require(events.server_profiles_changed && !events.settings_applied &&
              events.server_profiles.size() == 2,
          "Delete did not persist immediately without reconnecting");
  events = clickAndPoll(gui, delete_profile_window_id, 330, 617);
  require(!events.settings_applied && !events.server_profiles_changed &&
              SDL_GetWindowFromID(delete_profile_window_id) != nullptr,
          "Deleted profile draft was accidentally restored by Save");

  (void)clickAndPoll(gui, delete_profile_window_id, 309, 103);
  (void)clickAndPoll(gui, delete_profile_window_id, 220, 161);
  enterText(gui, delete_profile_window_id, "Home");
  (void)clickAndPoll(gui, delete_profile_window_id, 220, 228);
  enterText(gui, delete_profile_window_id, "other.example");
  (void)clickAndPoll(gui, delete_profile_window_id, 220, 295);
  pressBackspaces(gui, delete_profile_window_id, 4);
  enterText(gui, delete_profile_window_id, "6001");
  (void)clickAndPoll(gui, delete_profile_window_id, 220, 362);
  enterText(gui, delete_profile_window_id, "OTHER");
  events = clickAndPoll(gui, delete_profile_window_id, 330, 617);
  require(!events.settings_applied && !events.server_profiles_changed &&
              SDL_GetWindowFromID(delete_profile_window_id) != nullptr,
          "Saving a duplicate profile name overwrote an existing entry");
  (void)clickAndPoll(gui, delete_profile_window_id, 110, 617);
  (void)clickAndPoll(gui, delete_profile_window_id, 220, 617);

  return 0;
}
