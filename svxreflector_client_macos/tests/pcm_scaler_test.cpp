#include "pcm_scaler.hpp"

#include <array>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

void expectEqual(int actual, int expected, const std::string& label) {
  if (actual != expected) {
    throw std::runtime_error(label + ": expected " + std::to_string(expected) +
                             ", got " + std::to_string(actual));
  }
}

}  // namespace

int main() {
  expectEqual(clampMicGainPercent(-1), 0, "mic gain lower clamp");
  expectEqual(clampMicGainPercent(201), 200, "mic gain upper clamp");
  expectEqual(clampRxVolumePercent(-1), 0, "RX volume lower clamp");
  expectEqual(clampRxVolumePercent(101), 100, "RX volume upper clamp");

  expectEqual(scalePcmSample(12345, 0), 0, "zero gain mutes positive sample");
  expectEqual(scalePcmSample(-12345, 0), 0, "zero gain mutes negative sample");
  expectEqual(scalePcmSample(12345, 100), 12345, "100 percent preserves positive sample");
  expectEqual(scalePcmSample(-12345, 100), -12345, "100 percent preserves negative sample");
  expectEqual(scalePcmSample(12000, 50), 6000, "half gain scales positive sample");
  expectEqual(scalePcmSample(-12000, 50), -6000, "half gain scales negative sample");
  expectEqual(scalePcmSample(1, 50), 1, "positive rounding is symmetric");
  expectEqual(scalePcmSample(-1, 50), -1, "negative rounding is symmetric");
  expectEqual(scalePcmSample(20000, 200), 32767, "positive gain saturates");
  expectEqual(scalePcmSample(-20000, 200), -32768, "negative gain saturates");
  expectEqual(scalePcmSample(32767, 200), 32767, "positive full-scale saturates");
  expectEqual(scalePcmSample(-32768, 200), -32768, "negative full-scale saturates");

  std::cout << "PCM scaling tests passed.\n";
  return 0;
}
