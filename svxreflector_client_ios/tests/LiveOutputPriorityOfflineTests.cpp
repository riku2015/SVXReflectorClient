#include "../src/LiveOutputPriorityPolicy.hpp"

#include <cassert>

int main() {
  using svx::ios::liveOutputSuppressed;

  assert(!liveOutputSuppressed(false, false, false));
  assert(liveOutputSuppressed(false, true, false));
  assert(liveOutputSuppressed(false, true, false));  // Paused playback or queued Stop retains ownership until confirmed.
  assert(!liveOutputSuppressed(false, false, false));  // Worker-observed Stopped releases live RX.
  assert(liveOutputSuppressed(false, false, true));
  assert(liveOutputSuppressed(true, false, false));  // User mute gates live RX only.
  assert(liveOutputSuppressed(true, true, false));  // History ownership remains a separate live-RX gate.
  assert(liveOutputSuppressed(true, false, true));  // TX remains an independent gate.
}
