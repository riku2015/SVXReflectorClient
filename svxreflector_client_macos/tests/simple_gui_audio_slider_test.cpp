#include "simple_gui.hpp"
#include "simple_gui_meter.hpp"

#include <SDL.h>

#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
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

void pushWindowFocusEvent(Uint32 window_id, Uint8 event_type) {
  SDL_Event event{};
  event.type = SDL_WINDOWEVENT;
  event.window.windowID = window_id;
  event.window.event = event_type;
  pushEvent(event);
}

void pushMouseButtonEvent(Uint32 window_id, Uint32 type, int x, int y) {
  SDL_Event event{};
  event.type = type;
  event.button.windowID = window_id;
  event.button.button = SDL_BUTTON_LEFT;
  event.button.state = type == SDL_MOUSEBUTTONDOWN ? SDL_PRESSED : SDL_RELEASED;
  event.button.x = x;
  event.button.y = y;
  pushEvent(event);
}

SimpleGuiEvents clickAndPoll(SimpleGui& gui, Uint32 window_id, int x, int y,
                             bool toggle_mode = false) {
  SDL_Event down{};
  down.type = SDL_MOUSEBUTTONDOWN;
  down.button.windowID = window_id;
  down.button.button = SDL_BUTTON_LEFT;
  down.button.state = SDL_PRESSED;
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
  return gui.pollEvents(true, toggle_mode);
}

SimpleGuiEvents pressKey(SimpleGui& gui, Uint32 window_id, SDL_Keycode key) {
  SDL_Event event{};
  event.type = SDL_KEYDOWN;
  event.key.windowID = window_id;
  event.key.keysym.sym = key;
  pushEvent(event);
  return gui.pollEvents(true, false);
}

Uint32 findSettingsWindowId(Uint32 main_window_id) {
  for (Uint32 id = 1; id < 128; ++id) {
    if (id != main_window_id && SDL_GetWindowFromID(id) != nullptr) {
      return id;
    }
  }
  return 0;
}

}  // namespace

int main() {
  SimpleGui gui([](const std::vector<std::string>&, std::size_t)
                    -> std::optional<std::size_t> { return std::nullopt; });
  const SimpleGuiEvents default_events;
  require(!default_events.connection_toggle_requested,
          "Connection-toggle event did not default to false");
  const float silent = -std::numeric_limits<float>::infinity();
  const float negative_saturation_dbfs = 0.0f;
  const float positive_saturation_dbfs = static_cast<float>(
      20.0 * std::log10(32767.0 / 32768.0));
  const float one_step_below_saturation_dbfs = static_cast<float>(
      20.0 * std::log10(32766.0 / 32768.0));
  require(simple_gui_meter::formatDbfs(silent) == "-INF" &&
              simple_gui_meter::barWidth(silent, 328) == 0 &&
              simple_gui_meter::formatDbfs(negative_saturation_dbfs) == "0.0" &&
              simple_gui_meter::barWidth(negative_saturation_dbfs, 328) == 328 &&
              simple_gui_meter::isClipping(negative_saturation_dbfs) &&
              simple_gui_meter::isClipping(positive_saturation_dbfs) &&
              !simple_gui_meter::isClipping(one_step_below_saturation_dbfs),
          "Audio meter did not safely map silence and both PCM clipping limits");
  SimpleGuiState state;
  require(state.tx_bass_percent == 50 && state.tx_treble_percent == 50 &&
              state.ptt_lock_timer_seconds == 60 && state.tx_timer_seconds == 61 &&
              state.tx_remaining_seconds == -1 && !state.tx_timeout &&
              state.auto_reconnect && !state.audio_meter_active &&
              state.audio_rms_dbfs == -120.0f &&
              state.audio_peak_dbfs == -120.0f,
          "New GUI state defaults do not match the contract");
  state.ptt_available = true;
  state.audio_meter_active = true;
  state.audio_rms_dbfs = silent;
  state.audio_peak_dbfs = silent;
  gui.render(state);
  state.audio_rms_dbfs = negative_saturation_dbfs;
  state.audio_peak_dbfs = negative_saturation_dbfs;
  gui.render(state);

  SDL_Window* window = SDL_GetWindowFromID(1);
  require(window != nullptr, "Could not find the SimpleGui test window");
  const Uint32 window_id = SDL_GetWindowID(window);
  SimpleGuiEvents events;

  gui.setSettings({"offline.example", "5300", "testuser", "", {}});
  events = clickAndPoll(gui, window_id, 360, 49);
  require(events.settings_opened,
          "Could not open Settings for the mouse-up Save regression");
  Uint32 save_settings_id = findSettingsWindowId(window_id);
  require(save_settings_id != 0,
          "Could not find Settings for the mouse-up Save regression");
  (void)clickAndPoll(gui, save_settings_id, 220, 116);
  pushMouseButtonEvent(save_settings_id, SDL_MOUSEBUTTONDOWN, 329, 617);
  events = gui.pollEvents(true, false);
  require(events.settings_applied && events.server_profiles_changed &&
              events.settings.server == "offline.example" &&
              SDL_GetWindowFromID(save_settings_id) != nullptr &&
              events.ptt_actions.empty(),
          "Server Save did not publish its result while deferring window destruction");
  pushMouseButtonEvent(save_settings_id, SDL_MOUSEBUTTONUP, 329, 617);
  (void)gui.pollEvents(true, false);
  require(SDL_GetWindowFromID(save_settings_id) == nullptr,
          "Server Save did not close Settings after the matching mouse-up");
  gui.setSettings({});
  gui.setServerProfiles({});

  pushWindowFocusEvent(window_id, SDL_WINDOWEVENT_FOCUS_LOST);
  pushWindowFocusEvent(window_id, SDL_WINDOWEVENT_FOCUS_GAINED);
  events = clickAndPoll(gui, window_id, 200, 175);
  require(events.settings_opened,
          "Endpoint-card click did not open Server Settings directly");
  require(events.ptt_actions.empty(),
          "Endpoint-card click unexpectedly triggered PTT");
  Uint32 endpoint_settings_id = findSettingsWindowId(window_id);
  require(endpoint_settings_id != 0,
          "Endpoint-card click did not create a Settings window");
  events = pressKey(gui, endpoint_settings_id, SDLK_ESCAPE);
  require(!events.settings_applied && !events.quit_requested,
          "Cancel from direct Server Settings unexpectedly applied settings");
  events = clickAndPoll(gui, endpoint_settings_id, 220, 617);
  require(SDL_GetWindowFromID(endpoint_settings_id) == nullptr,
          "Settings Back did not close the window after endpoint navigation");

  SDL_Event endpoint_touch{};
  endpoint_touch.type = SDL_FINGERDOWN;
  endpoint_touch.tfinger.windowID = window_id;
  endpoint_touch.tfinger.fingerId = 4;
  endpoint_touch.tfinger.x = 0.5f;
  endpoint_touch.tfinger.y = 175.0f / 680.0f;
  pushEvent(endpoint_touch);
  events = gui.pollEvents(true, false);
  require(events.settings_opened,
          "Endpoint-card touch did not open Server Settings directly");
  endpoint_settings_id = findSettingsWindowId(window_id);
  require(endpoint_settings_id != 0,
          "Endpoint-card touch did not create a Settings window");
  (void)pressKey(gui, endpoint_settings_id, SDLK_ESCAPE);
  events = clickAndPoll(gui, endpoint_settings_id, 220, 617);
  require(SDL_GetWindowFromID(endpoint_settings_id) == nullptr,
          "Touch-opened Server Settings did not close after navigation");

  pushWindowFocusEvent(window_id, SDL_WINDOWEVENT_FOCUS_LOST);
  (void)gui.pollEvents(true, false);
  pushWindowFocusEvent(window_id, SDL_WINDOWEVENT_FOCUS_GAINED);
  (void)gui.pollEvents(true, false);
  pushMouseButtonEvent(window_id, SDL_MOUSEBUTTONDOWN, 318, 49);
  events = gui.pollEvents(true, false);
  require(!events.settings_opened && events.ptt_actions.empty() &&
              findSettingsWindowId(window_id) == 0,
          "Audio header opened Settings before the click was released");
  pushMouseButtonEvent(window_id, SDL_MOUSEBUTTONUP, 318, 49);
  events = gui.pollEvents(true, false);
  require(events.settings_opened && events.ptt_actions.empty(),
          "Short audio-header click did not open Settings on release");
  Uint32 settings_window_id = findSettingsWindowId(window_id);
  require(settings_window_id != 0, "Could not find the Settings test window");
  require(lastNativeWindowActivationForTesting() ==
                SDL_GetWindowFromID(settings_window_id),
          "Opening Settings did not request activation of its window");

  pushMouseButtonEvent(settings_window_id, SDL_MOUSEBUTTONUP, 318, 49);
  events = gui.pollEvents(true, false);
  require(events.ptt_actions.empty(),
          "Settings-window mouse-up unexpectedly changed PTT");
  pushWindowFocusEvent(window_id, SDL_WINDOWEVENT_FOCUS_LOST);
  (void)gui.pollEvents(true, false);
  pushWindowFocusEvent(settings_window_id, SDL_WINDOWEVENT_FOCUS_GAINED);
  (void)gui.pollEvents(true, false);
  events = pressKey(gui, settings_window_id, SDLK_ESCAPE);
  require(SDL_GetWindowFromID(settings_window_id) == nullptr &&
              lastNativeWindowActivationForTesting() == window &&
              events.ptt_actions.empty(),
          "Settings Escape did not restore main activation without transmitting");
  pushWindowFocusEvent(settings_window_id, SDL_WINDOWEVENT_FOCUS_LOST);
  (void)gui.pollEvents(true, false);
  pushWindowFocusEvent(window_id, SDL_WINDOWEVENT_FOCUS_GAINED);
  (void)gui.pollEvents(true, false);

  pushWindowFocusEvent(window_id, SDL_WINDOWEVENT_FOCUS_LOST);
  (void)gui.pollEvents(true, false);
  pushWindowFocusEvent(window_id, SDL_WINDOWEVENT_FOCUS_GAINED);
  (void)gui.pollEvents(true, false);
  pushMouseButtonEvent(window_id, SDL_MOUSEBUTTONDOWN, 318, 49);
  events = gui.pollEvents(true, false);
  require(!events.settings_opened && findSettingsWindowId(window_id) == 0,
          "Audio-header down opened Settings before its release");
  pushWindowFocusEvent(window_id, SDL_WINDOWEVENT_FOCUS_LOST);
  events = gui.pollEvents(true, false);
  require(!events.settings_opened && findSettingsWindowId(window_id) == 0,
          "Focus loss did not cancel the pending audio-header click");
  pushWindowFocusEvent(window_id, SDL_WINDOWEVENT_FOCUS_GAINED);
  (void)gui.pollEvents(true, false);
  pushMouseButtonEvent(window_id, SDL_MOUSEBUTTONDOWN, 318, 49);
  (void)gui.pollEvents(true, false);
  pushMouseButtonEvent(window_id, SDL_MOUSEBUTTONUP, 318, 49);
  events = gui.pollEvents(true, false);
  require(events.settings_opened,
          "Settings did not reopen after a complete short audio-header click");
  const Uint32 destroyed_settings_window_id = findSettingsWindowId(window_id);
  require(destroyed_settings_window_id != 0,
          "Could not find Settings in the lost mouse-up regression case");
  events = pressKey(gui, destroyed_settings_window_id, SDLK_ESCAPE);
  require(SDL_GetWindowFromID(destroyed_settings_window_id) == nullptr &&
              lastNativeWindowActivationForTesting() == window &&
              events.ptt_actions.empty(),
          "Settings return did not restore activation without transmitting");
  pushWindowFocusEvent(window_id, SDL_WINDOWEVENT_FOCUS_GAINED);
  (void)gui.pollEvents(true, false);
  pushMouseButtonEvent(window_id, SDL_MOUSEBUTTONDOWN, 200, 500);
  events = gui.pollEvents(true, false);
  require(events.ptt_actions.size() == 1 &&
              events.ptt_actions[0] == SimpleGuiPttAction::Press,
          "First new PTT-down after Settings return was consumed by a stale GUI latch");
  pushMouseButtonEvent(destroyed_settings_window_id, SDL_MOUSEBUTTONUP, 200, 500);
  events = gui.pollEvents(true, false);
  require(events.ptt_actions.size() == 1 &&
              events.ptt_actions[0] == SimpleGuiPttAction::Release,
          "Mouse-up retargeted to the destroyed Settings window did not release PTT");

  pushMouseButtonEvent(window_id, SDL_MOUSEBUTTONDOWN, 318, 49);
  events = gui.pollEvents(true, false);
  require(!events.settings_opened,
          "Audio-header down opened Settings before destroyed-window mouse-up case");
  pushMouseButtonEvent(window_id, SDL_MOUSEBUTTONUP, 318, 49);
  events = gui.pollEvents(true, false);
  require(events.settings_opened,
          "Complete audio-header click did not open Settings in mouse-up case");
  const Uint32 closed_settings_mouse_up_id = findSettingsWindowId(window_id);
  require(closed_settings_mouse_up_id != 0,
          "Could not find Settings before its retargeted mouse-up test");
  events = pressKey(gui, closed_settings_mouse_up_id, SDLK_ESCAPE);
  require(SDL_GetWindowFromID(closed_settings_mouse_up_id) == nullptr &&
              events.ptt_actions.empty(),
          "Settings closed with an unexpected PTT action");
  pushMouseButtonEvent(closed_settings_mouse_up_id, SDL_MOUSEBUTTONUP,
                       318, 49);
  events = gui.pollEvents(true, false);
  require(events.ptt_actions.empty() && !events.quit_requested,
          "Mouse-up retargeted to destroyed Settings changed GUI state");

  events = clickAndPoll(gui, window_id, 112, 393);
  require(!events.audio_levels_changed && events.ptt_actions.empty(),
          "Removed main-window MIC GAIN hitbox still changed audio");
  events = clickAndPoll(gui, window_id, 211, 422);
  require(!events.audio_levels_changed,
          "Former main-window RX VOLUME position changed audio levels");
  require(events.ptt_actions.size() == 2 &&
              events.ptt_actions[0] == SimpleGuiPttAction::Press &&
              events.ptt_actions[1] == SimpleGuiPttAction::Release,
          "Clicking the former RX VOLUME position did not operate the PTT button now there");

  SDL_Event touch_down{};
  touch_down.type = SDL_FINGERDOWN;
  touch_down.tfinger.windowID = window_id;
  touch_down.tfinger.fingerId = 7;
  touch_down.tfinger.x = 112.0f / 400.0f;
  touch_down.tfinger.y = 393.0f / 680.0f;
  pushEvent(touch_down);
  events = gui.pollEvents(true, false);
  require(!events.audio_levels_changed && events.ptt_actions.empty(),
          "Removed main-window audio touch area still changed audio");
  SDL_Event touch_motion{};
  touch_motion.type = SDL_FINGERMOTION;
  touch_motion.tfinger.windowID = window_id;
  touch_motion.tfinger.fingerId = touch_down.tfinger.fingerId;
  touch_motion.tfinger.x = 310.0f / 400.0f;
  touch_motion.tfinger.y = 393.0f / 680.0f;
  pushEvent(touch_motion);
  events = gui.pollEvents(true, false);
  require(!events.audio_levels_changed && events.ptt_actions.empty(),
          "Removed main-window audio touch drag still changed audio");
  SDL_Event touch_up{};
  touch_up.type = SDL_FINGERUP;
  touch_up.tfinger.windowID = window_id;
  touch_up.tfinger.fingerId = touch_down.tfinger.fingerId;
  pushEvent(touch_up);
  (void)gui.pollEvents(true, false);
  touch_down.tfinger.fingerId = 10;
  touch_down.tfinger.x = 211.0f / 400.0f;
  touch_down.tfinger.y = 422.0f / 680.0f;
  pushEvent(touch_down);
  events = gui.pollEvents(true, false);
  require(!events.audio_levels_changed && events.ptt_actions.size() == 1 &&
              events.ptt_actions[0] == SimpleGuiPttAction::Press,
          "Touch at the former RX VOLUME position did not operate the PTT button now there");
  touch_up.tfinger.fingerId = touch_down.tfinger.fingerId;
  pushEvent(touch_up);
  events = gui.pollEvents(true, false);
  require(events.ptt_actions.size() == 1 &&
              events.ptt_actions[0] == SimpleGuiPttAction::Release,
          "Touch release at the former RX VOLUME position did not release PTT");

  events = clickAndPoll(gui, window_id, 200, 601);
  require(!events.toggle_mode_changed && events.ptt_actions.empty() &&
              !events.audio_levels_changed,
          "Former toggle-switch position was still treated as the toggle control");
  events = clickAndPoll(gui, window_id, 200, 566);
  require(events.toggle_mode_changed && events.toggle_mode &&
              events.ptt_actions.empty(),
          "Current toggle-switch position did not enable toggle mode");
  events = clickAndPoll(gui, window_id, 200, 566, true);
  require(events.toggle_mode_changed && !events.toggle_mode &&
              events.ptt_actions.empty(),
          "Current toggle-switch position did not disable toggle mode");

  events = clickAndPoll(gui, window_id, 324, 175);
  require(events.connection_toggle_requested && !events.quit_requested &&
              !events.disconnect_requested && events.ptt_actions.empty(),
          "Online/offline status button did not publish a non-quit toggle event");
  SDL_Event connection_touch{};
  connection_touch.type = SDL_FINGERDOWN;
  connection_touch.tfinger.windowID = window_id;
  connection_touch.tfinger.fingerId = 8;
  connection_touch.tfinger.x = 324.0f / 400.0f;
  connection_touch.tfinger.y = 175.0f / 680.0f;
  pushEvent(connection_touch);
  events = gui.pollEvents(true, false);
  require(events.connection_toggle_requested && !events.quit_requested &&
              events.ptt_actions.empty(),
          "Touch on the status button did not publish the connection-toggle event");
  SDL_Event connection_touch_up{};
  connection_touch_up.type = SDL_FINGERUP;
  connection_touch_up.tfinger.windowID = window_id;
  connection_touch_up.tfinger.fingerId = connection_touch.tfinger.fingerId;
  pushEvent(connection_touch_up);
  (void)gui.pollEvents(true, false);

  events = clickAndPoll(gui, window_id, 318, 49);
  require(events.settings_opened && !events.quit_requested &&
              events.ptt_actions.empty(),
          "Speaker shortcut did not open Audio Settings without quitting or transmitting");
  settings_window_id = findSettingsWindowId(window_id);
  require(settings_window_id != 0 &&
              lastNativeWindowActivationForTesting() ==
                  SDL_GetWindowFromID(settings_window_id),
          "Speaker shortcut did not activate its Settings window");
  events = clickAndPoll(gui, settings_window_id, 211, 120);
  require(events.audio_levels_changed && events.rx_volume_percent == 50,
          "Speaker shortcut did not open the Audio Settings page");
  events = pressKey(gui, settings_window_id, SDLK_ESCAPE);
  require(SDL_GetWindowFromID(settings_window_id) == nullptr &&
              lastNativeWindowActivationForTesting() == window &&
              events.ptt_actions.empty(),
          "Audio shortcut Escape did not return directly to the main window");

  events = clickAndPoll(gui, window_id, 360, 49);
  require(events.settings_opened,
          "Settings could not be opened to verify normal Audio navigation");
  settings_window_id = findSettingsWindowId(window_id);
  require(settings_window_id != 0,
          "Could not find Settings for normal Audio navigation");
  events = clickAndPoll(gui, settings_window_id, 220, 177);
  require(!events.settings_opened && SDL_GetWindowFromID(settings_window_id) != nullptr,
          "Settings home Audio selection did not stay in the Settings window");
  events = clickAndPoll(gui, settings_window_id, 220, 617);
  require(SDL_GetWindowFromID(settings_window_id) != nullptr,
          "Normal Audio Back did not return to Settings home");
  events = clickAndPoll(gui, settings_window_id, 220, 617);
  require(SDL_GetWindowFromID(settings_window_id) == nullptr,
          "Settings Back did not close after normal Audio navigation");

  SDL_Event audio_touch{};
  audio_touch.type = SDL_FINGERDOWN;
  audio_touch.tfinger.windowID = window_id;
  audio_touch.tfinger.fingerId = 9;
  audio_touch.tfinger.x = 318.0f / 400.0f;
  audio_touch.tfinger.y = 49.0f / 680.0f;
  pushEvent(audio_touch);
  events = gui.pollEvents(true, false);
  require(!events.settings_opened && findSettingsWindowId(window_id) == 0,
          "Touch audio-header down opened Settings before release");
  SDL_Event audio_touch_up{};
  audio_touch_up.type = SDL_FINGERUP;
  audio_touch_up.tfinger.windowID = window_id;
  audio_touch_up.tfinger.fingerId = audio_touch.tfinger.fingerId;
  audio_touch_up.tfinger.x = audio_touch.tfinger.x;
  audio_touch_up.tfinger.y = audio_touch.tfinger.y;
  pushEvent(audio_touch_up);
  events = gui.pollEvents(true, false);
  require(events.settings_opened && !events.quit_requested,
          "Touch speaker shortcut did not open Audio Settings on release");
  settings_window_id = findSettingsWindowId(window_id);
  require(settings_window_id != 0 &&
              lastNativeWindowActivationForTesting() ==
                  SDL_GetWindowFromID(settings_window_id),
          "Touch speaker shortcut did not activate its Settings window");
  events = clickAndPoll(gui, settings_window_id, 112, 120);
  require(events.audio_levels_changed && events.rx_volume_percent == 0,
          "Touch speaker shortcut did not open the Audio Settings page");
  (void)pressKey(gui, settings_window_id, SDLK_ESCAPE);
  (void)clickAndPoll(gui, settings_window_id, 220, 617);
  require(SDL_GetWindowFromID(settings_window_id) == nullptr,
          "Touch Audio Settings shortcut could not return to the main window");

  pushWindowFocusEvent(window_id, SDL_WINDOWEVENT_FOCUS_LOST);
  (void)gui.pollEvents(true, false);
  pushWindowFocusEvent(window_id, SDL_WINDOWEVENT_FOCUS_GAINED);
  (void)gui.pollEvents(true, false);
  pushMouseButtonEvent(window_id, SDL_MOUSEBUTTONDOWN, 360, 49);
  events = gui.pollEvents(true, false);
  require(events.settings_opened, "Settings button did not open the settings menu");
  settings_window_id = findSettingsWindowId(window_id);
  require(settings_window_id != 0, "Could not find the Settings test window");
  pushMouseButtonEvent(settings_window_id, SDL_MOUSEBUTTONUP, 318, 49);
  (void)gui.pollEvents(true, false);
  require(lastNativeWindowActivationForTesting() ==
                SDL_GetWindowFromID(settings_window_id),
          "Opening Settings did not request activation of its window");

  events = clickAndPoll(gui, settings_window_id, 211, 120);
  require(!events.audio_levels_changed,
          "Settings overview still exposes an audio slider");
  require(events.ptt_actions.empty(), "Server Settings click unexpectedly triggered PTT");
  pressKey(gui, settings_window_id, SDLK_ESCAPE);

  events = clickAndPoll(gui, settings_window_id, 220, 177);
  require(!events.audio_levels_changed,
          "Opening Audio Settings unexpectedly changed audio levels");
  require(events.ptt_actions.empty(), "Opening Audio Settings unexpectedly triggered PTT");

  events = clickAndPoll(gui, settings_window_id, 211, 120);
  require(events.audio_levels_changed && events.rx_volume_percent == 50,
          "Audio Settings RX slider did not select its midpoint");
  require(events.ptt_actions.empty(), "Audio Settings slider unexpectedly triggered PTT");

  SDL_Event right_key{};
  right_key.type = SDL_KEYDOWN;
  right_key.key.windowID = settings_window_id;
  right_key.key.keysym.sym = SDLK_RIGHT;
  pushEvent(right_key);
  events = gui.pollEvents(true, false);
  require(events.audio_levels_changed && events.rx_volume_percent == 55,
          "Keyboard did not adjust the focused Audio Settings slider");

  events = clickAndPoll(gui, settings_window_id, 112, 173);
  require(events.audio_levels_changed && events.microphone_gain_percent == 0,
          "Audio Settings mic slider did not select its minimum");
  events = pressKey(gui, settings_window_id, SDLK_RIGHT);
  require(events.audio_levels_changed && events.microphone_gain_percent == 5,
          "Keyboard did not adjust the focused Audio Settings mic slider");

  events = clickAndPoll(gui, settings_window_id, 112, 226);
  require(events.tx_tone_changed && events.tx_bass_percent == 0 &&
              events.tx_treble_percent == 50,
          "Audio Settings TX bass slider did not select its minimum");
  events = pressKey(gui, settings_window_id, SDLK_RIGHT);
  require(events.tx_tone_changed && events.tx_bass_percent == 5,
          "Keyboard did not adjust the focused TX bass slider");
  events = clickAndPoll(gui, settings_window_id, 310, 279);
  require(events.tx_tone_changed && events.tx_treble_percent == 100,
          "Audio Settings TX treble slider did not select its maximum");
  require(events.audio_levels_changed == false && events.ptt_actions.empty(),
          "TX tone adjustment unexpectedly changed RX/MIC or triggered PTT");

  pressKey(gui, settings_window_id, SDLK_ESCAPE);
  events = clickAndPoll(gui, settings_window_id, 220, 238);
  require(events.ptt_actions.empty(), "Opening PTT Settings unexpectedly triggered PTT");

  SDL_Event timer_touch_down{};
  timer_touch_down.type = SDL_FINGERDOWN;
  timer_touch_down.tfinger.windowID = settings_window_id;
  timer_touch_down.tfinger.fingerId = 8;
  timer_touch_down.tfinger.x = 112.0f / 440.0f;
  timer_touch_down.tfinger.y = 303.0f / 660.0f;
  pushEvent(timer_touch_down);
  events = gui.pollEvents(true, false);
  require(events.ptt_timers_changed && events.ptt_lock_timer_seconds == 1,
          "PTT lock timer touch did not select its minimum");
  SDL_Event timer_touch_motion{};
  timer_touch_motion.type = SDL_FINGERMOTION;
  timer_touch_motion.tfinger.windowID = settings_window_id;
  timer_touch_motion.tfinger.fingerId = timer_touch_down.tfinger.fingerId;
  timer_touch_motion.tfinger.x = 310.0f / 440.0f;
  timer_touch_motion.tfinger.y = timer_touch_down.tfinger.y;
  pushEvent(timer_touch_motion);
  events = gui.pollEvents(true, false);
  require(events.ptt_timers_changed && events.ptt_lock_timer_seconds == 60,
          "PTT lock timer touch drag did not select its maximum");
  SDL_Event timer_touch_up{};
  timer_touch_up.type = SDL_FINGERUP;
  timer_touch_up.tfinger.windowID = settings_window_id;
  timer_touch_up.tfinger.fingerId = timer_touch_down.tfinger.fingerId;
  pushEvent(timer_touch_up);
  (void)gui.pollEvents(true, false);

  events = clickAndPoll(gui, settings_window_id, 112, 303);
  require(events.ptt_timers_changed &&
              events.ptt_lock_timer_seconds == 1 &&
              events.tx_timer_seconds == 61,
          "PTT lock timer slider did not enforce its minimum or emit values");
  events = clickAndPoll(gui, settings_window_id, 310, 303);
  require(events.ptt_timers_changed && events.ptt_lock_timer_seconds == 60,
          "PTT lock timer slider did not enforce its maximum");
  events = clickAndPoll(gui, settings_window_id, 112, 303);
  require(events.ptt_timers_changed && events.ptt_lock_timer_seconds == 1,
          "PTT lock timer slider could not return to its minimum");
  events = clickAndPoll(gui, settings_window_id, 310, 368);
  require(events.ptt_timers_changed && events.tx_timer_seconds == 300,
          "TX timer slider did not enforce its maximum");
  events = clickAndPoll(gui, settings_window_id, 112, 368);
  require(events.ptt_timers_changed && events.tx_timer_seconds == 1,
          "TX timer slider did not enforce its minimum");
  events = clickAndPoll(gui, settings_window_id, 211, 368);
  require(events.ptt_timers_changed &&
              events.ptt_lock_timer_seconds == 1 &&
              events.tx_timer_seconds == 151,
          "TX timer slider did not select its midpoint");
  events = pressKey(gui, settings_window_id, SDLK_RIGHT);
  require(events.ptt_timers_changed && events.tx_timer_seconds == 152,
          "Keyboard did not adjust the focused TX timer");

  events = clickAndPoll(gui, settings_window_id, 220, 159);
  SDL_Event ptt_key{};
  ptt_key.type = SDL_KEYDOWN;
  ptt_key.key.windowID = settings_window_id;
  ptt_key.key.keysym.sym = SDLK_F5;
  pushEvent(ptt_key);
  events = gui.pollEvents(true, false);
  require(events.ptt_key_changed && events.ptt_key_code == SDLK_F5,
          "PTT Settings did not capture a custom key");
  require(events.ptt_actions.empty(),
          "Capturing a PTT key unexpectedly triggered transmission");

  events = clickAndPoll(gui, settings_window_id, 220, 235);
  require(events.ptt_key_changed && events.ptt_key_code == SDLK_SPACE,
          "PTT Settings did not restore the default Space key");
  require(events.ptt_actions.empty(), "Resetting the PTT key unexpectedly triggered transmission");

  pressKey(gui, settings_window_id, SDLK_ESCAPE);
  events = clickAndPoll(gui, settings_window_id, 220, 299);
  require(!events.auto_reconnect_changed && events.ptt_actions.empty(),
          "Opening General Settings changed a preference or triggered PTT");
  events = pressKey(gui, settings_window_id, SDLK_TAB);
  events = pressKey(gui, settings_window_id, SDLK_LEFT);
  require(events.auto_reconnect_changed && !events.auto_reconnect &&
              events.ptt_actions.empty(),
          "General Settings left key did not turn Auto reconnect off");
  events = pressKey(gui, settings_window_id, SDLK_RIGHT);
  require(events.auto_reconnect_changed && events.auto_reconnect,
          "General Settings right key did not turn Auto reconnect on");
  events = clickAndPoll(gui, settings_window_id, 200, 195);
  require(events.auto_reconnect_changed && !events.auto_reconnect,
          "Auto reconnect switch did not turn off on click");
  events = clickAndPoll(gui, settings_window_id, 200, 195);
  require(events.auto_reconnect_changed && events.auto_reconnect,
          "Auto reconnect switch did not turn on on click");
  (void)clickAndPoll(gui, settings_window_id, 220, 617);
  events = clickAndPoll(gui, settings_window_id, 220, 617);
  require(SDL_GetWindowFromID(settings_window_id) == nullptr,
          "Back from Settings did not close its window");
  require(lastNativeWindowActivationForTesting() == window,
          "Returning from Settings did not request main-window activation");

  state.audio_controls_enabled = false;
  gui.render(state);
  events = clickAndPoll(gui, window_id, 112, 393);
  require(!events.audio_levels_changed,
          "Disabled main-window audio sliders still accepted input");
  require(events.ptt_actions.empty(), "Disabled slider click unexpectedly triggered PTT");

  SDL_Event key_down{};
  key_down.type = SDL_KEYDOWN;
  key_down.key.windowID = window_id;
  key_down.key.keysym.sym = SDLK_SPACE;
  pushEvent(key_down);
  events = gui.pollEvents(true, false);
  require(events.ptt_actions.size() == 1 &&
              events.ptt_actions[0] == SimpleGuiPttAction::Press,
          "Space did not start a hold-mode PTT transmission");
  gui.inhibitPttUntilReleased();

  key_down.key.repeat = 1;
  pushEvent(key_down);
  events = gui.pollEvents(true, false);
  require(events.ptt_actions.empty(),
          "A repeated held key restarted TX after timeout inhibition");
  SDL_Event key_up{};
  key_up.type = SDL_KEYUP;
  key_up.key.windowID = window_id;
  key_up.key.keysym.sym = SDLK_SPACE;
  pushEvent(key_up);
  events = gui.pollEvents(true, false);
  require(events.ptt_actions.size() == 1 &&
              events.ptt_actions[0] == SimpleGuiPttAction::Release,
          "Releasing the inhibited key did not release PTT");
  key_down.key.repeat = 0;
  pushEvent(key_down);
  events = gui.pollEvents(true, false);
  require(events.ptt_actions.size() == 1 &&
              events.ptt_actions[0] == SimpleGuiPttAction::Press,
          "A fresh key press did not re-enable PTT after release");
  pushEvent(key_up);
  (void)gui.pollEvents(true, false);

  key_down.key.repeat = 0;
  pushEvent(key_down);
  events = gui.pollEvents(true, false);
  require(events.ptt_actions.size() == 1 &&
              events.ptt_actions[0] == SimpleGuiPttAction::Press,
          "Fresh key press did not start TX before cross-window release test");
  gui.inhibitPttUntilReleased();
  events = clickAndPoll(gui, window_id, 318, 49);
  require(events.settings_opened,
          "Settings did not open while checking an inhibited key release");
  const Uint32 inhibited_settings_id = findSettingsWindowId(window_id);
  require(inhibited_settings_id != 0,
          "Could not find Settings during the inhibited key release test");
  key_up.key.windowID = inhibited_settings_id;
  pushEvent(key_up);
  events = gui.pollEvents(true, false);
  require(events.ptt_actions.empty(),
          "Cross-window key release emitted an unexpected PTT action");
  events = pressKey(gui, inhibited_settings_id, SDLK_ESCAPE);
  require(!events.settings_applied,
          "Closing Settings after key release unexpectedly applied settings");
  key_up.key.windowID = window_id;
  key_down.key.repeat = 0;
  pushEvent(key_down);
  events = gui.pollEvents(true, false);
  require(events.ptt_actions.size() == 1 &&
              events.ptt_actions[0] == SimpleGuiPttAction::Press,
          "Key release in Settings did not clear timeout inhibition");
  pushEvent(key_up);
  (void)gui.pollEvents(true, false);

  SDL_Event mouse_down{};
  mouse_down.type = SDL_MOUSEBUTTONDOWN;
  mouse_down.button.windowID = window_id;
  mouse_down.button.button = SDL_BUTTON_LEFT;
  mouse_down.button.state = SDL_PRESSED;
  mouse_down.button.x = 200;
  mouse_down.button.y = 500;
  pushEvent(mouse_down);
  events = gui.pollEvents(true, false);
  require(events.ptt_actions.size() == 1 &&
              events.ptt_actions[0] == SimpleGuiPttAction::Press,
          "Mouse PTT did not start transmitting");
  gui.inhibitPttUntilReleased();
  SDL_Event mouse_up{};
  mouse_up.type = SDL_MOUSEBUTTONUP;
  mouse_up.button.windowID = window_id;
  mouse_up.button.button = SDL_BUTTON_LEFT;
  mouse_up.button.state = SDL_RELEASED;
  mouse_up.button.x = mouse_down.button.x;
  mouse_up.button.y = mouse_down.button.y;
  pushEvent(mouse_up);
  events = gui.pollEvents(true, false);
  require(events.ptt_actions.size() == 1 &&
              events.ptt_actions[0] == SimpleGuiPttAction::Release,
          "Releasing the inhibited mouse PTT did not release");
  events = clickAndPoll(gui, window_id, 200, 500);
  require(events.ptt_actions.size() == 2 &&
              events.ptt_actions[0] == SimpleGuiPttAction::Press &&
              events.ptt_actions[1] == SimpleGuiPttAction::Release,
          "A fresh mouse press did not re-enable PTT after release");

  SDL_Event ptt_touch_down{};
  ptt_touch_down.type = SDL_FINGERDOWN;
  ptt_touch_down.tfinger.windowID = window_id;
  ptt_touch_down.tfinger.fingerId = 12;
  ptt_touch_down.tfinger.x = 0.5f;
  ptt_touch_down.tfinger.y = 500.0f / 680.0f;
  pushEvent(ptt_touch_down);
  events = gui.pollEvents(true, false);
  require(events.ptt_actions.size() == 1 &&
              events.ptt_actions[0] == SimpleGuiPttAction::Press,
          "Touch PTT did not start transmitting");
  gui.inhibitPttUntilReleased();
  SDL_Event ptt_touch_up{};
  ptt_touch_up.type = SDL_FINGERUP;
  ptt_touch_up.tfinger.windowID = window_id;
  ptt_touch_up.tfinger.fingerId = ptt_touch_down.tfinger.fingerId;
  ptt_touch_up.tfinger.x = ptt_touch_down.tfinger.x;
  ptt_touch_up.tfinger.y = ptt_touch_down.tfinger.y;
  pushEvent(ptt_touch_up);
  events = gui.pollEvents(true, false);
  require(events.ptt_actions.size() == 1 &&
              events.ptt_actions[0] == SimpleGuiPttAction::Release,
          "Releasing the inhibited touch PTT did not release");
  ptt_touch_down.tfinger.fingerId = 13;
  pushEvent(ptt_touch_down);
  events = gui.pollEvents(true, false);
  require(events.ptt_actions.size() == 1 &&
              events.ptt_actions[0] == SimpleGuiPttAction::Press,
          "A fresh touch press did not re-enable PTT after release");
  ptt_touch_up.tfinger.fingerId = ptt_touch_down.tfinger.fingerId;
  pushEvent(ptt_touch_up);
  (void)gui.pollEvents(true, false);

  return 0;
}
