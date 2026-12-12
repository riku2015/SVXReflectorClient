#include "../src/history_scrollbar.hpp"
#include "../src/audio_output_mute.hpp"

#include <cassert>

int main() {
  const auto top = historyScrollbarGeometry(92, 384, 24, 8, 0);
  assert(top.track_y == 92 && top.track_height == 384);
  assert(top.thumb_y == 92 && top.thumb_height == 128);

  const auto middle = historyScrollbarGeometry(92, 384, 24, 8, 8);
  assert(middle.thumb_y == 220 && middle.thumb_height == 128);
  assert(historyScrollbarScrollFromThumb(middle.thumb_y, 92, 384, 128, 24, 8) == 8);

  const auto bottom = historyScrollbarGeometry(92, 384, 24, 8, 16);
  assert(bottom.thumb_y == 348);
  assert(historyScrollbarScrollFromThumb(bottom.thumb_y, 92, 384, 128, 24, 8) == 16);

  const auto grouped_rows = historyScrollbarGeometry(92, 384, 25, 8, 17);
  assert(grouped_rows.thumb_height == 122);
  assert(grouped_rows.thumb_y + grouped_rows.thumb_height == 476);

  const auto no_scroll = historyScrollbarGeometry(92, 384, 8, 8, 0);
  assert(no_scroll.thumb_y == no_scroll.track_y &&
         no_scroll.thumb_height == no_scroll.track_height);
  assert(historyScrollbarScrollFromThumb(100, 92, 384, 384, 8, 8) == 0);

  AudioOutputMute output_mute;
  int16_t samples[]{1200, -800, 300};
  output_mute.muteLivePcm(samples, 3);
  assert(samples[0] == 1200 && samples[1] == -800 && samples[2] == 300);
  output_mute.setHistoryPlaybackOwnsOutput(true);
  output_mute.muteLivePcm(samples, 3);
  assert(samples[0] == 0 && samples[1] == 0 && samples[2] == 0);
  output_mute.setHistoryPlaybackOwnsOutput(false);
  samples[0] = 1200;
  output_mute.muteLivePcm(samples, 1);
  assert(samples[0] == 1200);
  return 0;
}
