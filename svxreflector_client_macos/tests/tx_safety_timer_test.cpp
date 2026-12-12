#include "tx_safety_timer.hpp"

#include <cassert>
#include <chrono>

int main() {
  using namespace std::chrono;
  using Timer = TxSafetyTimer;
  const Timer::TimePoint start{};

  assert(Timer::clampPttLockSeconds(0) == 1);
  assert(Timer::clampPttLockSeconds(1) == 1);
  assert(Timer::clampPttLockSeconds(60) == 60);
  assert(Timer::clampPttLockSeconds(61) == 60);
  assert(Timer::clampTxSeconds(0) == 1);
  assert(Timer::clampTxSeconds(1) == 1);
  assert(Timer::clampTxSeconds(61) == 61);
  assert(Timer::clampTxSeconds(300) == 300);
  assert(Timer::clampTxSeconds(301) == 300);

  Timer timer;
  assert(!timer.active());
  assert(timer.remainingSeconds(start) == -1);

  timer.start(start, 60, 61, false);
  assert(timer.active());
  assert(!timer.usesPttLockTimer());
  assert(timer.startedAt() == start);
  assert(timer.pttLockDeadline() == start + seconds(60));
  assert(timer.txLimitDeadline() == start + seconds(61));
  assert(timer.deadline() == start + seconds(61));
  assert(timer.remainingSeconds(start) == 61);
  assert(timer.remainingSeconds(start + seconds(60)) == 1);
  assert(!timer.expired(start + seconds(60)));
  assert(timer.expired(start + seconds(61)));
  assert(timer.remainingSeconds(start + seconds(61)) == 0);

  timer.stop();
  assert(!timer.active());
  assert(timer.remainingSeconds(start + seconds(61)) == -1);

  timer.start(start, 60, 300, false);
  assert(timer.deadline() == start + seconds(300));
  assert(timer.remainingSeconds(start) == 300);
  assert(!timer.expired(start + seconds(299)));
  assert(timer.expired(start + seconds(300)));

  timer.stop();
  timer.start(start, 60, 300, true);
  assert(timer.usesPttLockTimer());
  assert(timer.deadline() == start + seconds(60));
  assert(!timer.expired(start + seconds(59)));
  assert(timer.expired(start + seconds(60)));

  timer.stop();
  timer.start(start, 60, 300, false);
  assert(timer.deadline() == start + seconds(300));
  timer.updateLimits(1, 300, false);
  assert(timer.deadline() == start + seconds(300));
  timer.updateLimits(60, 120, false);
  assert(timer.deadline() == start + seconds(120));
  timer.updateLimits(60, 300, false);
  assert(timer.deadline() == start + seconds(120));

  timer.stop();
  timer.start(start, 60, 300, true);
  timer.updateLimits(60, 1, true);
  assert(timer.deadline() == start + seconds(60));
  timer.updateLimits(30, 300, true);
  assert(timer.deadline() == start + seconds(30));
  timer.updateLimits(60, 1, true);
  assert(timer.deadline() == start + seconds(30));

  timer.stop();
  timer.start(start, 60, 300, false);
  timer.updateLimits(60, 300, true);
  assert(timer.usesPttLockTimer());
  assert(timer.deadline() == start + seconds(60));
  timer.updateLimits(60, 300, false);
  assert(!timer.usesPttLockTimer());
  assert(timer.deadline() == start + seconds(60));
  assert(timer.remainingSeconds(start + seconds(50)) == 10);
  assert(!timer.expired(start + seconds(59)));
  assert(timer.expired(start + seconds(60)));

  timer.stop();
  timer.start(start, 60, 300, true);
  timer.updateLimits(60, 300, false);
  assert(timer.deadline() == start + seconds(60));

  timer.stop();
  timer.start(start, 60, 61, false);
  const Timer::TimePoint original_start = timer.startedAt();
  const Timer::TimePoint original_deadline = timer.deadline();
  timer.start(start + seconds(10), 60, 300, false);
  assert(timer.startedAt() == original_start);
  assert(timer.deadline() == original_deadline);
  timer.start(start + seconds(20), 30, 300, true);
  assert(timer.startedAt() == original_start);
  assert(timer.deadline() == start + seconds(30));
  timer.start(start + seconds(25), 60, 300, false);
  assert(timer.startedAt() == original_start);
  assert(timer.deadline() == start + seconds(30));

  timer.stop();
  const Timer::TimePoint next_start = start + seconds(100);
  timer.start(next_start, 60, 300, false);
  assert(timer.startedAt() == next_start);
  assert(timer.deadline() == next_start + seconds(300));
}
