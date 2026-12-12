#include "auto_reconnect.hpp"

#include <cassert>
#include <chrono>

int main() {
  using Clock = AutoReconnectBackoff::Clock;
  using namespace std::chrono_literals;

  AutoReconnectBackoff backoff;
  const Clock::time_point start{};
  const auto first_due = backoff.scheduleAfterFailure(start);
  assert(first_due == start + 2500ms);
  assert(backoff.secondsRemaining(start) == 3);
  assert(backoff.secondsRemaining(start + 500ms) == 2);
  assert(backoff.secondsRemaining(start + 1500ms) == 1);
  assert(backoff.secondsRemaining(first_due - 1ms) == 1);
  assert(backoff.secondsRemaining(first_due) == -1);
  assert(!backoff.consumeIfDue(first_due - 1ms));
  assert(backoff.consumeIfDue(first_due));
  assert(!backoff.scheduled());
  assert(backoff.secondsRemaining(first_due) == -1);

  const auto second_due = backoff.scheduleAfterFailure(first_due);
  assert(second_due == first_due + 2500ms);
  assert(backoff.consumeIfDue(second_due));

  const auto third_due = backoff.scheduleAfterFailure(second_due);
  assert(third_due == second_due + 10s);
  assert(backoff.consumeIfDue(third_due));

  const auto later_due = backoff.scheduleAfterFailure(third_due);
  assert(later_due == third_due + 10s);
  assert(backoff.consumeIfDue(later_due));

  backoff.resetAfterConnection();
  assert(backoff.scheduleAfterFailure(later_due) == later_due + 2500ms);
  backoff.cancel();
  assert(!backoff.scheduled());
  assert(backoff.secondsRemaining(later_due) == -1);
  assert(!backoff.consumeIfDue(Clock::time_point::max()));
  assert(backoff.scheduleAfterFailure(later_due) == later_due + 2500ms);
  return 0;
}
