#pragma once

#include <cstdint>

namespace svx::ios {

inline uint64_t updatedAudioMeterSnapshot(uint64_t current,
                                          bool encoded,
                                          uint64_t packed_snapshot) noexcept {
  return encoded ? packed_snapshot : current;
}

}  // namespace svx::ios
