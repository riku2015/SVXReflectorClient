#include "window_geometry.hpp"

#include <algorithm>
#include <iostream>
#include <stdexcept>

namespace {

void require(bool condition, const char* message) {
  if (!condition) {
    throw std::runtime_error(message);
  }
}

void requireVisible(const window_geometry::Rect& frame,
                    const window_geometry::Rect& work, const char* message) {
  require(window_geometry::titlebarWithinWorkArea(frame, work, 28.0), message);
}

}  // namespace

int main() {
  using window_geometry::Rect;

  const Rect negative_origin_display{-1440, -200, 1440, 1100};
  const Rect visible_secondary{-1320, -100, 400, 680};
  const Rect unchanged = window_geometry::keepTitlebarReachable(
      visible_secondary, negative_origin_display);
  require(unchanged.x == visible_secondary.x &&
              unchanged.y == visible_secondary.y,
          "already-visible negative-origin window moved");
  requireVisible(unchanged, negative_origin_display,
                 "negative-origin titlebar is not actually within work area");

  const Rect work{0, 0, 1440, 900};
  const Rect outside_top{-300, 500, 400, 680};
  const Rect top_fixed = window_geometry::keepTitlebarReachable(outside_top, work);
  requireVisible(top_fixed, work, "top-offscreen titlebar was not restored");
  require(top_fixed.y == 220, "top-offscreen window was not clamped to top edge");

  const Rect outside_bottom{300, -1000, 400, 680};
  const Rect bottom_fixed =
      window_geometry::keepTitlebarReachable(outside_bottom, work);
  requireVisible(bottom_fixed, work,
                 "bottom-offscreen titlebar was not restored");
  require(bottom_fixed.y == 0,
          "bottom-offscreen window was not moved fully into fitting work area");

  const Rect outside_left{-2000, 200, 400, 680};
  const Rect left_fixed = window_geometry::keepTitlebarReachable(outside_left, work);
  requireVisible(left_fixed, work, "left-offscreen titlebar was not restored");
  require(left_fixed.x == -320,
          "left-offscreen titlebar did not retain the reachable-width margin");

  const Rect outside_right{2000, 200, 400, 680};
  const Rect right_fixed =
      window_geometry::keepTitlebarReachable(outside_right, work);
  requireVisible(right_fixed, work, "right-offscreen titlebar was not restored");
  require(right_fixed.x == 1360,
          "right-offscreen titlebar did not retain the reachable-width margin");

  const Rect disconnected_monitor_frame{2400, 1200, 400, 680};
  const Rect monitor_detached =
      window_geometry::keepTitlebarReachable(disconnected_monitor_frame, work);
  requireVisible(monitor_detached, work,
                 "detached-monitor titlebar is still outside work area");
  require(monitor_detached.x == 1360 && monitor_detached.y == 220,
          "detached-monitor frame was not restored to primary work area");

  const Rect main_window{700, 350, 400, 680};
  const Rect settings_candidate{main_window.x + main_window.width + 12,
                                main_window.y + main_window.height - 660,
                                440, 660};
  const Rect settings_near_main =
      window_geometry::keepTitlebarReachable(settings_candidate, work);
  requireVisible(settings_near_main, work,
                 "settings titlebar is not visible after near-main placement");

  return 0;
}
