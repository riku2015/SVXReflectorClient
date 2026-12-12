#pragma once

#include <algorithm>
#include <cstdint>

inline int clampMicGainPercent(int percent) noexcept {
  return std::clamp(percent, 0, 200);
}

inline int clampRxVolumePercent(int percent) noexcept {
  return std::clamp(percent, 0, 100);
}

inline int16_t scalePcmSample(int16_t sample, int percent) noexcept {
  const int bounded_percent = clampMicGainPercent(percent);
  const int32_t product = static_cast<int32_t>(sample) * bounded_percent;
  const int32_t scaled = product >= 0 ? (product + 50) / 100
                                      : (product - 50) / 100;
  const int32_t saturated = std::clamp<int32_t>(scaled, -32768, 32767);
  return static_cast<int16_t>(saturated);
}
