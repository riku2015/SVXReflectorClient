#pragma once

#include <algorithm>

namespace window_geometry {

struct Rect {
  double x;
  double y;
  double width;
  double height;
};

inline bool titlebarWithinWorkArea(const Rect& frame, const Rect& work_area,
                                   double titlebar_height = 28.0,
                                   double minimum_visible_width = 80.0) {
  const double titlebar_bottom = frame.y + frame.height - titlebar_height;
  const double titlebar_top = frame.y + frame.height;
  const double horizontal_overlap =
      std::min(frame.x + frame.width, work_area.x + work_area.width) -
      std::max(frame.x, work_area.x);
  return titlebar_bottom >= work_area.y &&
         titlebar_top <= work_area.y + work_area.height &&
         horizontal_overlap >= minimum_visible_width;
}

inline Rect keepTitlebarReachable(Rect frame, Rect work_area,
                                  double titlebar_height = 28.0,
                                  double minimum_visible_width = 80.0) {
  if (titlebarWithinWorkArea(frame, work_area, titlebar_height,
                             minimum_visible_width)) {
    return frame;
  }
  const double min_x = work_area.x - frame.width + minimum_visible_width;
  const double max_x = work_area.x + work_area.width - minimum_visible_width;
  const double min_y = work_area.y - frame.height + titlebar_height;
  const double max_y = work_area.y + work_area.height - frame.height;
  frame.x = std::clamp(frame.x, min_x, max_x);
  if (frame.height <= work_area.height) {
    frame.y = std::clamp(frame.y, work_area.y, max_y);
  } else {
    frame.y = std::clamp(frame.y, min_y, max_y);
  }
  return frame;
}

}  // namespace window_geometry
