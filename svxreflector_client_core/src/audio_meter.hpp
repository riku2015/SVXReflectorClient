#pragma once

#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

class AudioMeter final {
 public:
  struct Snapshot {
    uint32_t rms_power_q31 = 0;
    uint32_t peak_magnitude = 0;
  };

  AudioMeter() noexcept = default;
  AudioMeter(const AudioMeter&) = delete;
  AudioMeter& operator=(const AudioMeter&) = delete;

  void publish(const int16_t* samples, size_t sample_count) noexcept {
    if (samples == nullptr || sample_count == 0) {
      reset();
      return;
    }

    uint64_t square_sum = 0;
    uint32_t peak_magnitude = 0;
    for (size_t index = 0; index < sample_count; ++index) {
      const int32_t sample = static_cast<int32_t>(samples[index]);
      const uint32_t magnitude = static_cast<uint32_t>(
          sample < 0 ? -sample : sample);
      const uint64_t square = static_cast<uint64_t>(magnitude) * magnitude;
      if (square_sum > std::numeric_limits<uint64_t>::max() - square) {
        square_sum = std::numeric_limits<uint64_t>::max();
      } else {
        square_sum += square;
      }
      if (magnitude > peak_magnitude) {
        peak_magnitude = magnitude;
      }
    }

    const uint64_t count = static_cast<uint64_t>(sample_count);
    const uint64_t quotient = square_sum / count;
    const uint64_t remainder = square_sum % count;
    const uint64_t fractional_bit =
        remainder >= count / 2 + count % 2 ? 1U : 0U;
    const uint64_t normalized_power_q31 = quotient * 2U + fractional_bit;
    constexpr uint64_t kFullScalePowerQ31 = uint64_t{1} << 31U;
    rms_power_q31_.store(
        static_cast<uint32_t>(normalized_power_q31 > kFullScalePowerQ31
                                  ? kFullScalePowerQ31
                                  : normalized_power_q31),
        std::memory_order_release);
    peak_magnitude_.store(peak_magnitude, std::memory_order_release);
  }

  void reset() noexcept {
    rms_power_q31_.store(0, std::memory_order_release);
    peak_magnitude_.store(0, std::memory_order_release);
  }

  Snapshot snapshot() const noexcept {
    return {rms_power_q31_.load(std::memory_order_acquire),
            peak_magnitude_.load(std::memory_order_acquire)};
  }

  static float rmsDbfs(Snapshot value) noexcept {
    if (value.rms_power_q31 == 0) {
      return -std::numeric_limits<float>::infinity();
    }
    constexpr double kFullScalePowerQ31 = 2147483648.0;
    const double normalized_power =
        static_cast<double>(value.rms_power_q31) / kFullScalePowerQ31;
    return static_cast<float>(20.0 * std::log10(std::sqrt(normalized_power)));
  }

  static float peakDbfs(Snapshot value) noexcept {
    if (value.peak_magnitude == 0) {
      return -std::numeric_limits<float>::infinity();
    }
    const double normalized_peak =
        static_cast<double>(value.peak_magnitude) / 32768.0;
    return static_cast<float>(20.0 * std::log10(normalized_peak));
  }

 private:
  static_assert(std::atomic<uint32_t>::is_always_lock_free,
                "Audio meter requires lock-free 32-bit atomics");

  std::atomic<uint32_t> rms_power_q31_{0};
  std::atomic<uint32_t> peak_magnitude_{0};
};
