#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace svx {
namespace macos {

inline std::vector<std::int16_t> makePttTonePcm(unsigned sample_rate = 48000) {
  constexpr double frequency = 300.0;
  constexpr double duration_seconds = 0.050;
  constexpr double amplitude = 0.23;
  constexpr double fade_seconds = 0.005;
  const std::size_t count = static_cast<std::size_t>(sample_rate * duration_seconds);
  const std::size_t fade = static_cast<std::size_t>(sample_rate * fade_seconds);
  std::vector<std::int16_t> samples(count);
  for (std::size_t i = 0; i < count; ++i) {
    const double t = static_cast<double>(i) / sample_rate;
    const double ramp_in = fade == 0 ? 1.0 : std::min(1.0, static_cast<double>(i) / fade);
    const double ramp_out = fade == 0 ? 1.0 : std::min(1.0, static_cast<double>(count - 1 - i) / fade);
    const double envelope = std::min(ramp_in, ramp_out);
    samples[i] = static_cast<std::int16_t>(std::sin(2.0 * 3.14159265358979323846 * frequency * t) * amplitude * envelope * 32767.0);
  }
  return samples;
}

void playPttTone();

}  // namespace macos
}  // namespace svx
