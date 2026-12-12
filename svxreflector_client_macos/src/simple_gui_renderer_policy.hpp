#pragma once

#include <SDL.h>

namespace simple_gui_renderer_policy {

constexpr bool windowsSoftwarePolicy() {
#if defined(_WIN32) || defined(SVX_GUI_RECOVERY_TESTING)
  return true;
#else
  return false;
#endif
}

constexpr Uint32 rendererFlags(bool windows_software, bool present_vsync) {
  if (windows_software) return SDL_RENDERER_SOFTWARE;
  return SDL_RENDERER_ACCELERATED |
         (present_vsync ? SDL_RENDERER_PRESENTVSYNC : 0u);
}

inline bool applyWindowsRendererHints(bool windows_software) {
  return !windows_software ||
         (SDL_SetHintWithPriority(SDL_HINT_RENDER_DRIVER, "software",
                                  SDL_HINT_OVERRIDE) == SDL_TRUE &&
          SDL_SetHintWithPriority(SDL_HINT_FRAMEBUFFER_ACCELERATION, "0",
                                  SDL_HINT_OVERRIDE) == SDL_TRUE);
}

}  // namespace simple_gui_renderer_policy
