#include "AudioMeterSnapshotPolicy.h"

#include <cassert>
#include <cstdint>

int main() {
  constexpr uint64_t silent_frame = 0;
  constexpr uint64_t audible_frame = (uint64_t{1} << 32U) | 1200U;
  uint64_t snapshot = 0;

  snapshot = svx::ios::updatedAudioMeterSnapshot(snapshot, true, audible_frame);
  assert(snapshot == audible_frame);
  snapshot = svx::ios::updatedAudioMeterSnapshot(snapshot, false, 0);
  assert(snapshot == audible_frame);

  snapshot = svx::ios::updatedAudioMeterSnapshot(snapshot, true, silent_frame);
  assert(snapshot == silent_frame);
  snapshot = svx::ios::updatedAudioMeterSnapshot(snapshot, false, 0);
  assert(snapshot == silent_frame);

  snapshot = svx::ios::updatedAudioMeterSnapshot(snapshot, true, audible_frame);
  snapshot = 0;
  assert(snapshot == 0);
}
