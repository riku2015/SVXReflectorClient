#pragma once

#include <algorithm>

inline constexpr int kHistoryScrollTrackX = 606;
inline constexpr int kHistoryScrollTrackY = 92;
inline constexpr int kHistoryScrollTrackHeight = 384;
inline constexpr int kHistoryScrollTrackWidth = 8;
inline constexpr int kHistoryVisibleRows = 8;

struct HistoryScrollbarGeometry {
  int track_y = 0;
  int track_height = 0;
  int thumb_y = 0;
  int thumb_height = 0;
};

inline HistoryScrollbarGeometry historyScrollbarGeometry(int track_y, int track_height,
                                                          int row_count, int visible_rows,
                                                          int scroll) noexcept {
  HistoryScrollbarGeometry result{track_y, track_height, track_y, track_height};
  if (track_height <= 0 || row_count <= visible_rows || visible_rows <= 0) return result;
  result.thumb_height = std::clamp(track_height * visible_rows / row_count, 20, track_height);
  const int max_scroll = row_count - visible_rows;
  const int travel = track_height - result.thumb_height;
  result.thumb_y = track_y + travel * std::clamp(scroll, 0, max_scroll) / max_scroll;
  return result;
}

inline int historyScrollbarScrollFromThumb(int thumb_y, int track_y, int track_height,
                                            int thumb_height, int row_count,
                                            int visible_rows) noexcept {
  const int max_scroll = std::max(0, row_count - visible_rows);
  const int travel = std::max(0, track_height - thumb_height);
  if (max_scroll == 0 || travel == 0) return 0;
  return std::clamp((thumb_y - track_y) * max_scroll / travel, 0, max_scroll);
}
