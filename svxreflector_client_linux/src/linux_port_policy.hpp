#pragma once

#include <algorithm>
#include <cstdlib>
#include <filesystem>

namespace svx::linux_port {

struct Bounds {
  int x = 0;
  int y = 0;
  int width = 0;
  int height = 0;
};

struct Point {
  int x = 0;
  int y = 0;
};

struct Size {
  int width = 0;
  int height = 0;
};

// Usable monitor bounds can be negative on multi-monitor desktops; do not
// assume a zero origin when checking whether a saved titlebar is visible.
inline bool pointInBounds(int x, int y, const Bounds& bounds) noexcept {
  if (bounds.width <= 0 || bounds.height <= 0) {
    return false;
  }
  return x >= bounds.x && x < bounds.x + bounds.width &&
         y >= bounds.y && y < bounds.y + bounds.height;
}

inline Point settingsPosition(Point main_position, Size main_size,
                              Size settings_size, const Bounds& display) noexcept {
  const int gap = 12;
  int x = main_position.x + main_size.width + gap;
  int y = main_position.y;
  if (display.width > 0 && display.height > 0 && settings_size.width > 0 &&
      settings_size.height > 0) {
    const int max_x = display.x + display.width - settings_size.width;
    const int max_y = display.y + display.height - settings_size.height;
    x = max_x >= display.x ? std::clamp(x, display.x, max_x) : display.x;
    y = max_y >= display.y ? std::clamp(y, display.y, max_y) : display.y;
  }
  return {x, y};
}

// Follow the XDG base directory convention: a relative XDG_CONFIG_HOME is
// ignored, as it is not a valid absolute config root.
inline std::filesystem::path configHome(const char* xdg_config_home,
                                        const char* home) {
  if (xdg_config_home != nullptr && xdg_config_home[0] != '\0') {
    const std::filesystem::path configured(xdg_config_home);
    if (configured.is_absolute()) {
      return configured;
    }
  }
  if (home != nullptr && home[0] != '\0') {
    return std::filesystem::path(home) / ".config";
  }
  return {};
}

inline std::filesystem::path windowGeometryPath(const char* xdg_config_home,
                                                const char* home) {
  const std::filesystem::path root = configHome(xdg_config_home, home);
  if (root.empty()) {
    return {};
  }
  return root / "svxreflector-client" / "window-geometry";
}

inline std::filesystem::path nativeWindowGeometryPath() {
  return windowGeometryPath(std::getenv("XDG_CONFIG_HOME"), std::getenv("HOME"));
}

}  // namespace svx::linux_port
