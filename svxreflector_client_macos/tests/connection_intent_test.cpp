#include "auto_reconnect.hpp"
#include "connection_intent.hpp"

#include <cassert>
#include <chrono>

int main() {
  using Clock = AutoReconnectBackoff::Clock;
  using namespace std::chrono_literals;

  AutoReconnectBackoff backoff;
  ConnectionIntent intent;
  const Clock::time_point start{};

  assert(intent.scheduleRetry(true, true, start, backoff));
  assert(backoff.scheduled());
  assert(intent.toggle(false, true, backoff) ==
         ConnectionIntent::Action::CancelRetry);
  assert(!backoff.scheduled());
  assert(intent.retrySuppressedUntilConnected());
  assert(intent.manuallyOffline());
  assert(!intent.scheduleRetry(true, true, start + 3s, backoff));
  assert(!backoff.scheduled());

  assert(intent.toggle(false, false, backoff) ==
         ConnectionIntent::Action::Connect);
  assert(intent.retrySuppressedUntilConnected());
  assert(!intent.manuallyOffline());
  intent.markConnected(backoff);
  assert(!intent.retrySuppressedUntilConnected());
  assert(!backoff.scheduled());

  assert(intent.scheduleRetry(true, true, start + 10s, backoff));
  assert(backoff.dueAt() == start + 12'500ms);
  assert(!intent.setAutoReconnect(false, true, start + 11s, backoff));
  assert(!backoff.scheduled());
  assert(intent.setAutoReconnect(true, true, start + 11s, backoff));
  assert(backoff.dueAt() == start + 13'500ms);

  assert(intent.toggle(true, false, backoff) ==
         ConnectionIntent::Action::Disconnect);
  assert(!backoff.scheduled());
  assert(intent.retrySuppressedUntilConnected());
  assert(intent.manuallyOffline());
  assert(!intent.scheduleRetry(true, true, start + 20s, backoff));
  assert(!intent.setAutoReconnect(true, true, start + 20s, backoff));
  assert(!backoff.scheduled());
  intent.prepareExplicitConnectionAttempt();
  assert(!intent.manuallyOffline());
  assert(intent.scheduleRetry(true, true, start + 21s, backoff));
  backoff.cancel();

  assert(intent.toggle(false, false, backoff) ==
         ConnectionIntent::Action::Connect);
  assert(intent.retrySuppressedUntilConnected());
  assert(!intent.manuallyOffline());
  intent.markConnected(backoff);
  assert(intent.scheduleRetry(true, true, start + 30s, backoff));
  assert(backoff.dueAt() == start + 32'500ms);
  return 0;
}
