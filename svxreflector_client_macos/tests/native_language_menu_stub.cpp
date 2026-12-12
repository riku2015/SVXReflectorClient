#include "native_language_menu.hpp"

#include <stdexcept>

namespace {
SDL_Window* last_native_window_activation = nullptr;
}

bool activateNativeWindowIfAppActive(SDL_Window* window) {
  last_native_window_activation = window;
  return window != nullptr;
}

void restoreAndTrackMainWindowPosition(SDL_Window*) {}

void positionSettingsWindowNearMain(SDL_Window*, SDL_Window*) {}

SDL_Window* lastNativeWindowActivationForTesting() {
  return last_native_window_activation;
}

std::optional<std::size_t> showNativeLanguageMenu(
    SDL_Window*, const SDL_Rect&, const std::vector<std::string>&,
    std::size_t) {
  throw std::logic_error("The native language menu must not open in GUI tests");
}
