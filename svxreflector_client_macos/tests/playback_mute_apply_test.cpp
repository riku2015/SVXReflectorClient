#include "../src/playback_mute_apply.hpp"

#include <cassert>

struct FakeHistory {
  bool muted = false;
  int setter_calls = 0;
  void setOutputMuted(bool value) { muted = value; ++setter_calls; }
};

struct FakeOutput {
  bool muted = false;
  bool started = false;
  int setter_calls = 0;
  bool muted_at_start = false;
  void setOutputMuted(bool value) { muted = value; ++setter_calls; }
  void start() { muted_at_start = muted; started = true; }
};

int main() {
  FakeHistory history;
  FakeOutput output;
  playback_mute_detail::apply(true, &history, &output);
  assert(!history.muted && output.muted);
  output.start();
  assert(output.started && output.muted_at_start);

  output.started = false;
  playback_mute_detail::apply(false, &history, &output);
  assert(!history.muted && !output.muted);
  output.start();
  assert(output.started && !output.muted_at_start);
  assert(history.setter_calls == 0 && output.setter_calls == 2);
}
