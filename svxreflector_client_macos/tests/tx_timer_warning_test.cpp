#include "tx_timer_warning.hpp"

#include <cassert>
#include <chrono>
#include <cstdlib>
#include <iostream>

int main() {
  using namespace std::chrono;
  using Warning = TxTimerWarning;
  const Warning::TimePoint start{};

  static_assert(Warning::kWindowSeconds == 10);
  static_assert(Warning::kIntervalSeconds == 2);
  static_assert(Warning::kCueSeconds.size() == 5);
  static_assert(Warning::kCueSeconds[0] == 10);
  static_assert(Warning::kCueSeconds[1] == 8);
  static_assert(Warning::kCueSeconds[2] == 6);
  static_assert(Warning::kCueSeconds[3] == 4);
  static_assert(Warning::kCueSeconds[4] == 2);

  Warning warning;
  assert(!warning.active());
  assert(warning.poll(start) == 0);
  warning.updateDeadline(start, start + seconds(10));
  assert(!warning.active());
  assert(warning.poll(start + seconds(9)) == 0);
  warning.reset();
  assert(warning.poll(start) == 0);

  // The 61 s hold limit cues at 10, 8, 6, 4 and 2 seconds before the exact
  // monotonic deadline.
  warning.start(start, start + seconds(61));
  assert(warning.active());
  assert(warning.poll(start) == 0);
  assert(warning.poll(start + seconds(50)) == 0);
  assert(warning.poll(start + milliseconds(50999)) == 0);
  assert(warning.poll(start + seconds(51)) == 10);
  assert(warning.poll(start + milliseconds(51001)) == 0);
  assert(warning.poll(start + seconds(53)) == 8);
  assert(warning.poll(start + seconds(55)) == 6);
  assert(warning.poll(start + seconds(57)) == 4);
  assert(warning.poll(start + seconds(59)) == 2);
  assert(warning.poll(start + seconds(60)) == 0);
  assert(warning.poll(start + seconds(61)) == 0);

  // A delayed loop reports one cue only, even when several positions have
  // already been crossed.
  warning.reset();
  warning.start(start, start + seconds(61));
  assert(warning.poll(start + seconds(60)) == 2);
  assert(warning.poll(start + seconds(60)) == 0);
  assert(warning.poll(start + seconds(60) + milliseconds(500)) == 0);

  // Reset on interruption/end prevents a stale cue from a later poll.
  warning.reset();
  warning.start(start, start + seconds(61));
  assert(warning.poll(start + seconds(51)) == 10);
  warning.reset();
  assert(!warning.active());
  assert(warning.poll(start + seconds(59)) == 0);

  // A 10 s limit does not cue at its start; the remaining positions still
  // follow the two-second spacing.
  warning.reset();
  warning.start(start, start + seconds(10));
  assert(warning.poll(start) == 0);
  assert(warning.poll(start + seconds(2)) == 8);
  assert(warning.poll(start + seconds(4)) == 6);
  assert(warning.poll(start + seconds(6)) == 4);
  assert(warning.poll(start + seconds(8)) == 2);

  // Shorter limits only cue for positions strictly inside the limit.
  warning.reset();
  warning.start(start, start + seconds(6));
  assert(warning.poll(start) == 0);
  assert(warning.poll(start + seconds(1)) == 0);
  assert(warning.poll(start + seconds(2)) == 4);
  assert(warning.poll(start + seconds(4)) == 2);

  warning.reset();
  warning.start(start, start + seconds(2));
  assert(warning.poll(start) == 0);
  assert(warning.poll(start + seconds(1)) == 0);
  assert(warning.poll(start + seconds(2)) == 0);

  warning.reset();
  warning.start(start, start + seconds(1));
  assert(warning.poll(start) == 0);
  assert(warning.poll(start + seconds(1)) == 0);

  // An 11 s limit cues at 10 seconds before the deadline, i.e. one second
  // after the start.
  warning.reset();
  warning.start(start, start + seconds(11));
  assert(warning.poll(start) == 0);
  assert(warning.poll(start + seconds(1)) == 10);
  assert(warning.poll(start + seconds(3)) == 8);

  // Shortening the deadline mid-cycle keeps emitted positions suppressed and
  // skips over cue positions that were crossed by the change.
  warning.reset();
  warning.start(start, start + seconds(61));
  assert(warning.poll(start + seconds(51)) == 10);
  warning.updateDeadline(start, start + seconds(58));
  assert(warning.poll(start + seconds(52)) == 6);
  assert(warning.poll(start + seconds(53)) == 0);
  assert(warning.poll(start + seconds(55)) == 4);
  assert(warning.poll(start + seconds(57)) == 2);

  // Re-arming for a 10 s limit excludes the 10 s position even when the new
  // deadline is still in the future.
  warning.reset();
  warning.start(start, start + seconds(61));
  assert(warning.poll(start + seconds(1)) == 0);
  warning.updateDeadline(start, start + seconds(10));
  assert(warning.poll(start + seconds(1)) == 0);
  assert(warning.poll(start + seconds(2)) == 8);

  std::cout << "tx_timer_warning_test: OK\n";
  return EXIT_SUCCESS;
}