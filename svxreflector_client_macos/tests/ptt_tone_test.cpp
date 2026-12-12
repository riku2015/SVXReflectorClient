#include "ptt_tone.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>

int main() {
  constexpr unsigned rate = 48000;
  const auto pcm = svx::macos::makePttTonePcm(rate);
  if (pcm.size() != 2400) return EXIT_FAILURE;

  std::size_t crossings = 0;
  for (std::size_t i = 1; i < pcm.size(); ++i) {
    if (pcm[i - 1] <= 0 && pcm[i] > 0) ++crossings;
  }
  const double measured_hz = static_cast<double>(crossings) / 0.050;
  if (std::abs(measured_hz - 300.0) > 20.0) return EXIT_FAILURE;
  if (pcm.front() != 0 || pcm.back() != 0) return EXIT_FAILURE;
  if (std::abs(static_cast<int>(pcm[120])) >= std::abs(static_cast<int>(pcm[600])))
    return EXIT_FAILURE;
  std::int32_t peak = 0;
  for (const auto sample : pcm)
    peak = std::max(peak, std::abs(static_cast<int>(sample)));
  if (peak <= 7400 || peak > 7537) return EXIT_FAILURE;
  std::cout << "ptt_tone_test: OK (" << pcm.size() << " samples, "
            << measured_hz << " Hz)\n";
  return EXIT_SUCCESS;
}
