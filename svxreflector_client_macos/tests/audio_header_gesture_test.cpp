#include "../src/audio_header_gesture.hpp"

#include <cassert>
#include <chrono>

using Gesture = AudioHeaderGesture;
using namespace std::chrono_literals;

int main() {
  const auto start = Gesture::Clock::time_point{};
  for (const bool touch_input : {false, true}) {
    (void)touch_input;
    Gesture click;
    click.begin(start);
    assert(click.update(true, start + 499ms) == Gesture::Action::None);
    assert(click.release(true, start + 499ms) == Gesture::Action::OpenSettings);

    Gesture hold;
    hold.begin(start);
    assert(hold.update(true, start + 500ms) == Gesture::Action::ToggleMute);
    assert(hold.update(true, start + 700ms) == Gesture::Action::None);
    assert(hold.release(true, start + 800ms) == Gesture::Action::None);

    Gesture quick_release_after_threshold;
    quick_release_after_threshold.begin(start);
    assert(quick_release_after_threshold.release(true, start + 510ms) ==
           Gesture::Action::ToggleMute);

    Gesture moved_out;
    moved_out.begin(start);
    assert(moved_out.update(false, start + 100ms) == Gesture::Action::None);
    assert(moved_out.release(true, start + 200ms) == Gesture::Action::None);

    Gesture focus_lost;
    focus_lost.begin(start);
    focus_lost.cancel();
    assert(focus_lost.release(true, start + 600ms) == Gesture::Action::None);
  }
}
