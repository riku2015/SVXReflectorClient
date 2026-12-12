#include "talker_turn_timer.hpp"

#include <cassert>
#include <chrono>

int main() {
  using namespace std::chrono;
  using Timer = talker_turn::Timer;
  const Timer::TimePoint origin{};

  Timer timer;
  assert(!timer.running());
  assert(timer.elapsedSeconds(origin) == -1);

  // A remote talker starts: the clock begins at zero and advances whole seconds.
  timer.onTalkerStart(origin);
  assert(timer.running());
  assert(timer.elapsedSeconds(origin) == 0);
  assert(timer.elapsedSeconds(origin + seconds(1)) == 1);
  assert(timer.elapsedSeconds(origin + milliseconds(1999)) == 1);
  assert(timer.elapsedSeconds(origin + seconds(42)) == 42);

  // The turn ends: the counter resets to the "not running" sentinel.
  timer.onTalkerStop();
  assert(!timer.running());
  assert(timer.elapsedSeconds(origin + seconds(42)) == -1);

  // A new talker (speaker change) restarts the clock from zero.
  timer.onTalkerStart(origin + seconds(100));
  assert(timer.running());
  assert(timer.elapsedSeconds(origin + seconds(100)) == 0);
  assert(timer.elapsedSeconds(origin + seconds(105)) == 5);

  // A duplicate TalkerStart from the same talker must not reset the counter.
  timer.onTalkerStart(origin + seconds(103), /*same_talker=*/true);
  assert(timer.running());
  assert(timer.elapsedSeconds(origin + seconds(105)) == 5);
  assert(timer.elapsedSeconds(origin + seconds(110)) == 10);

  // A different talker still restarts the clock.
  timer.onTalkerStart(origin + seconds(200), /*same_talker=*/false);
  assert(timer.elapsedSeconds(origin + seconds(200)) == 0);
  assert(timer.elapsedSeconds(origin + seconds(203)) == 3);

  // A connection drop forgets the in-progress turn.
  timer.onConnectionDropped();
  assert(!timer.running());
  assert(timer.elapsedSeconds(origin + seconds(105)) == -1);

  // ensureRunning starts a turn observed mid-flight, but never resets a live one.
  timer.ensureRunning(origin + seconds(200));
  assert(timer.running());
  assert(timer.elapsedSeconds(origin + seconds(200)) == 0);
  timer.ensureRunning(origin + seconds(230));
  assert(timer.elapsedSeconds(origin + seconds(230)) == 30);
  timer.onTalkerStop();
  timer.ensureRunning(origin + seconds(300));
  assert(timer.elapsedSeconds(origin + seconds(303)) == 3);

  return 0;
}