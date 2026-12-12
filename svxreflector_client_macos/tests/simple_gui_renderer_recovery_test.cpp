#include "simple_gui.hpp"
#include "../../svxreflector_client_windows/src/windows_power_signal.hpp"
#include "../src/simple_gui_renderer_policy.hpp"

#include <SDL.h>

#include <stdexcept>
#include <string>

namespace {

void require(bool condition, const char* message) {
  if (!condition) throw std::runtime_error(message);
}

void push(SDL_Event event) {
  require(SDL_PushEvent(&event) == 1, SDL_GetError());
}

SimpleGuiEvents keyEvent(SimpleGui& gui, Uint32 window_id, Uint32 type,
                         Uint8 repeat = 0) {
  SDL_Event event{};
  event.type = type;
  event.key.windowID = window_id;
  event.key.keysym.sym = SDLK_SPACE;
  event.key.repeat = repeat;
  push(event);
  return gui.pollEvents(true, false);
}

bool hasAction(const SimpleGuiEvents& events, SimpleGuiPttAction action) {
  for (const auto value : events.ptt_actions) {
    if (value == action) return true;
  }
  return false;
}

Uint32 mainWindowId() {
  for (Uint32 id = 1; id < 128; ++id) {
    if (SDL_GetWindowFromID(id) != nullptr) return id;
  }
  throw std::runtime_error("SDL main window was not created");
}

void pushWindowEvent(Uint32 id, Uint8 window_event) {
  SDL_Event event{};
  event.type = SDL_WINDOWEVENT;
  event.window.windowID = id;
  event.window.event = window_event;
  push(event);
}

}  // namespace

int main() {
  try {
    require(simple_gui_renderer_policy::rendererFlags(true, true) ==
                SDL_RENDERER_SOFTWARE &&
                simple_gui_renderer_policy::rendererFlags(true, false) ==
                    SDL_RENDERER_SOFTWARE,
            "Windows policy did not select software rendering with or without vsync");
    require(simple_gui_renderer_policy::rendererFlags(false, true) ==
                (SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC) &&
                simple_gui_renderer_policy::rendererFlags(false, false) ==
                    SDL_RENDERER_ACCELERATED,
            "non-Windows renderer policy changed from accelerated-first");
    require(SDL_SetHintWithPriority(SDL_HINT_RENDER_DRIVER, "direct3d11",
                                    SDL_HINT_OVERRIDE) == SDL_TRUE &&
                SDL_SetHintWithPriority(SDL_HINT_FRAMEBUFFER_ACCELERATION, "1",
                                        SDL_HINT_OVERRIDE) == SDL_TRUE,
            "could not seed conflicting SDL renderer hints for the regression");

    SimpleGui gui;
    const char* renderer_hint = SDL_GetHint(SDL_HINT_RENDER_DRIVER);
    const char* framebuffer_hint =
        SDL_GetHint(SDL_HINT_FRAMEBUFFER_ACCELERATION);
    require(renderer_hint != nullptr && std::string(renderer_hint) == "software",
            "GUI initialization did not override SDL render-driver hint");
    require(framebuffer_hint != nullptr && std::string(framebuffer_hint) == "0",
            "GUI initialization did not override SDL framebuffer-acceleration hint");
    const auto requireSoftwareRenderers = [&gui]() {
      require((gui.mainRendererFlagsForTesting() & SDL_RENDERER_SOFTWARE) != 0,
              "main window renderer is not software");
      if (gui.settingsWindowOpenForTesting()) {
        require((gui.settingsRendererFlagsForTesting() &
                 SDL_RENDERER_SOFTWARE) != 0,
                "Settings renderer is not software");
      }
      if (gui.historyWindowOpenForTesting()) {
        require((gui.historyRendererFlagsForTesting() &
                 SDL_RENDERER_SOFTWARE) != 0,
                "History renderer is not software");
      }
    };
    requireSoftwareRenderers();
    const Uint32 window_id = mainWindowId();
    SimpleGuiState state;
    state.endpoint = "retained.example:5300";
    state.connected = true;
    state.status = "status.online";
    gui.render(state);

    const auto pressed = keyEvent(gui, window_id, SDL_KEYDOWN);
    require(hasAction(pressed, SimpleGuiPttAction::Press),
            "initial deliberate PTT press was not accepted");

    gui.injectWindowsPowerSignalForTesting(
        windows_power_signal::Bridge::suspend_signal);
    const auto suspended = gui.pollEvents(true, false);
    require(hasAction(suspended, SimpleGuiPttAction::Release),
            "suspend did not release held PTT in pollEvents");
    (void)keyEvent(gui, window_id, SDL_KEYUP);

    SDL_Event toggle_down{};
    toggle_down.type = SDL_KEYDOWN;
    toggle_down.key.windowID = window_id;
    toggle_down.key.keysym.sym = SDLK_SPACE;
    push(toggle_down);
    const auto toggled_on = gui.pollEvents(true, true);
    require(hasAction(toggled_on, SimpleGuiPttAction::Toggle),
            "toggle-mode PTT did not activate before suspend");
    gui.injectWindowsPowerSignalForTesting(
        windows_power_signal::Bridge::suspend_signal);
    const auto toggle_suspended = gui.pollEvents(true, true);
    require(hasAction(toggle_suspended, SimpleGuiPttAction::Release),
            "suspend did not unconditionally release toggle-mode TX");
    gui.setPowerTestWindowsOpen(true, true);
    requireSoftwareRenderers();
    gui.injectWindowsPowerSignalForTesting(
        windows_power_signal::Bridge::resume_automatic_signal);
    gui.injectWindowsPowerSignalForTesting(
        windows_power_signal::Bridge::resume_suspend_signal);
    gui.injectWindowsPowerSignalForTesting(
        windows_power_signal::Bridge::resume_critical_signal);
    const auto power_resumed = gui.pollEvents(true, true);
    require(hasAction(power_resumed, SimpleGuiPttAction::Release),
            "resume did not deliver PTT release through pollEvents");
    require(gui.powerRecoveryCountForTesting() == 1,
            "coalesced resumes did not perform exactly one GUI recovery");
    gui.render(state);
    require(gui.powerRecoveryCountForTesting() == 1,
            "render repeated a recovery already consumed by pollEvents");
    require(gui.settingsWindowOpenForTesting() &&
                gui.historyWindowOpenForTesting(),
            "power recovery closed an open Settings or History window");
    requireSoftwareRenderers();
    gui.setPowerTestWindowsOpen(false, true);
    gui.injectWindowsPowerSignalForTesting(
        windows_power_signal::Bridge::suspend_signal);
    gui.injectWindowsPowerSignalForTesting(
        windows_power_signal::Bridge::resume_suspend_signal);
    const auto second_resume = gui.pollEvents(true, true);
    require(hasAction(second_resume, SimpleGuiPttAction::Release) &&
                !gui.settingsWindowOpenForTesting() &&
                gui.historyWindowOpenForTesting(),
            "power recovery did not preserve the closed/open window state");
    requireSoftwareRenderers();
    gui.render(state);
    gui.setPowerTestWindowsOpen(false, false);
    gui.injectWindowsPowerSignalForTesting(
        windows_power_signal::Bridge::suspend_signal);
    gui.injectWindowsPowerSignalForTesting(
        windows_power_signal::Bridge::resume_critical_signal);
    (void)gui.pollEvents(true, true);
    require(!gui.settingsWindowOpenForTesting() &&
                !gui.historyWindowOpenForTesting(),
            "power recovery reopened closed auxiliary windows");
    requireSoftwareRenderers();
    gui.render(state);

    SDL_Event held_repeat{};
    held_repeat.type = SDL_KEYDOWN;
    held_repeat.key.windowID = window_id;
    held_repeat.key.keysym.sym = SDLK_SPACE;
    held_repeat.key.repeat = 1;
    push(held_repeat);
    const auto inhibited_repeat = gui.pollEvents(true, true);
    require(!hasAction(inhibited_repeat, SimpleGuiPttAction::Toggle),
            "held repeat rearmed toggle-mode PTT after power resume");
    (void)keyEvent(gui, window_id, SDL_KEYUP);
    SDL_Event new_toggle_down = toggle_down;
    push(new_toggle_down);
    const auto rearmed_toggle = gui.pollEvents(true, true);
    require(hasAction(rearmed_toggle, SimpleGuiPttAction::Toggle),
            "toggle-mode PTT did not rearm after keyup and a new press");
    (void)keyEvent(gui, window_id, SDL_KEYUP);
    const auto rearmed_hold = keyEvent(gui, window_id, SDL_KEYDOWN);
    require(hasAction(rearmed_hold, SimpleGuiPttAction::Press),
            "hold-mode PTT did not rearm after power recovery");

    SDL_Event reset{};
    reset.type = SDL_RENDER_DEVICE_RESET;
    push(reset);
    const auto released = gui.pollEvents(true, false);
    require(hasAction(released, SimpleGuiPttAction::Release),
            "device reset did not release active PTT");
    require(!released.quit_requested, "device reset closed the GUI");

    SDL_Event repeated_down{};
    repeated_down.type = SDL_KEYDOWN;
    repeated_down.key.windowID = window_id;
    repeated_down.key.keysym.sym = SDLK_SPACE;
    repeated_down.key.repeat = 1;
    push(repeated_down);
    const auto repeat_result = gui.pollEvents(true, false);
    require(!hasAction(repeat_result, SimpleGuiPttAction::Press) &&
                !hasAction(repeat_result, SimpleGuiPttAction::Toggle),
            "held-key repeat reactivated PTT after reset");

    (void)keyEvent(gui, window_id, SDL_KEYUP);
    const auto deliberate_press = keyEvent(gui, window_id, SDL_KEYDOWN);
    require(hasAction(deliberate_press, SimpleGuiPttAction::Press),
            "PTT did not re-arm after physical release and a new press");

    reset.type = SDL_RENDER_TARGETS_RESET;
    push(reset);
    const auto targets_reset = gui.pollEvents(true, false);
    require(!hasAction(targets_reset, SimpleGuiPttAction::Press) &&
                !targets_reset.quit_requested,
            "target reset produced an invalid PTT or quit action");
    gui.render(state);

    (void)keyEvent(gui, window_id, SDL_KEYUP);
    (void)keyEvent(gui, window_id, SDL_KEYDOWN);
    pushWindowEvent(window_id, SDL_WINDOWEVENT_RESTORED);
    const auto restored = gui.pollEvents(true, false);
    require(hasAction(restored, SimpleGuiPttAction::Release),
            "window restore did not release active PTT");
    gui.render(state);

    (void)keyEvent(gui, window_id, SDL_KEYUP);
    (void)keyEvent(gui, window_id, SDL_KEYDOWN);
    SDL_Event foreground{};
    foreground.type = SDL_APP_DIDENTERFOREGROUND;
    push(foreground);
    const auto resumed = gui.pollEvents(true, false);
    require(hasAction(resumed, SimpleGuiPttAction::Release) &&
                !resumed.quit_requested,
            "foreground restore did not safely release active PTT");
    gui.render(state);

    SDL_Event failing_reset{};
    failing_reset.type = SDL_RENDER_DEVICE_RESET;
    push(failing_reset);
    SimpleGui::failNextRendererRecoveryForTesting();
    bool typed_failure = false;
    try {
      (void)gui.pollEvents(true, false);
    } catch (const GuiRendererRecoveryError& error) {
      typed_failure = std::string(error.what()).find("injected renderer recovery failure") !=
                      std::string::npos;
    }
    require(typed_failure,
            "renderer recovery failure was not reported as the typed fatal error");
    return 0;
  } catch (const std::exception& error) {
    SDL_Quit();
    SDL_Log("simple_gui_renderer_recovery_test: %s", error.what());
    return 1;
  }
}
