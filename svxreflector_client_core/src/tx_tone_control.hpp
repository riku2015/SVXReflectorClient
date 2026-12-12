#pragma once

#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>

class TxToneControl final {
 public:
  void setControls(int bass_percent, int treble_percent) noexcept {
    controls_.store(packControls(bass_percent, treble_percent),
                    std::memory_order_release);
  }

  void reset() noexcept {
    bass_shelf_.reset();
    treble_shelf_.reset();
    configured_bass_percent_ = 50;
    configured_treble_percent_ = 50;
  }

  void process(int16_t* samples, size_t sample_count) noexcept {
    if (samples == nullptr || sample_count == 0) {
      return;
    }

    configureFilters();
    if (configured_bass_percent_ == 50 &&
        configured_treble_percent_ == 50) {
      resetFilterStates();
      return;
    }

    for (size_t index = 0; index < sample_count; ++index) {
      samples[index] = saturateToPcm(processConfiguredSample(samples[index]));
    }
  }

  double processSample(double sample) noexcept {
    configureFilters();
    return processConfiguredSample(sample);
  }

 private:
  static constexpr int clampPercent(int percent) noexcept {
    return percent < 0 ? 0 : (percent > 100 ? 100 : percent);
  }

  static constexpr uint32_t packControls(int bass_percent,
                                         int treble_percent) noexcept {
    const uint32_t bass = static_cast<uint32_t>(clampPercent(bass_percent));
    const uint32_t treble =
        static_cast<uint32_t>(clampPercent(treble_percent));
    return bass | (treble << 8U);
  }

  static int bassPercent(uint32_t packed) noexcept {
    return static_cast<int>(packed & 0xffU);
  }

  static int treblePercent(uint32_t packed) noexcept {
    return static_cast<int>((packed >> 8U) & 0xffU);
  }

  static int16_t saturateToPcm(double sample) noexcept {
    if (!std::isfinite(sample)) {
      return 0;
    }
    if (sample >= 32767.0) {
      return 32767;
    }
    if (sample <= -32768.0) {
      return -32768;
    }
    return static_cast<int16_t>(std::round(sample));
  }

  class Biquad final {
   public:
    void setLowShelf(int percent) noexcept {
      setShelf(percent, true);
    }

    void setHighShelf(int percent) noexcept {
      setShelf(percent, false);
    }

    void reset() noexcept {
      state_1_ = 0.0;
      state_2_ = 0.0;
    }

    double process(double input) noexcept {
      const double output = b0_ * input + state_1_;
      const double next_state_1 = b1_ * input - a1_ * output + state_2_;
      const double next_state_2 = b2_ * input - a2_ * output;
      if (!std::isfinite(output) || !std::isfinite(next_state_1) ||
          !std::isfinite(next_state_2)) {
        reset();
        return 0.0;
      }
      state_1_ = next_state_1;
      state_2_ = next_state_2;
      return output;
    }

   private:
    void setShelf(int percent, bool low_shelf) noexcept {
      constexpr double kSampleRate = 48000.0;
      constexpr double kPi = 3.14159265358979323846;
      const double frequency = low_shelf ? 200.0 : 3000.0;
      const double gain_db = static_cast<double>(percent - 50) * 0.24;
      const double amplitude = std::pow(10.0, gain_db / 40.0);
      const double omega = 2.0 * kPi * frequency / kSampleRate;
      const double cosine = std::cos(omega);
      const double alpha = std::sin(omega) / std::sqrt(2.0);
      const double beta = 2.0 * std::sqrt(amplitude) * alpha;
      const double amplitude_plus_one = amplitude + 1.0;
      const double amplitude_minus_one = amplitude - 1.0;

      double b0 = 0.0;
      double b1 = 0.0;
      double b2 = 0.0;
      double a0 = 0.0;
      double a1 = 0.0;
      double a2 = 0.0;
      if (low_shelf) {
        b0 = amplitude * (amplitude_plus_one -
                          amplitude_minus_one * cosine + beta);
        b1 = 2.0 * amplitude *
             (amplitude_minus_one - amplitude_plus_one * cosine);
        b2 = amplitude * (amplitude_plus_one -
                          amplitude_minus_one * cosine - beta);
        a0 = amplitude_plus_one + amplitude_minus_one * cosine + beta;
        a1 = -2.0 * (amplitude_minus_one + amplitude_plus_one * cosine);
        a2 = amplitude_plus_one + amplitude_minus_one * cosine - beta;
      } else {
        b0 = amplitude * (amplitude_plus_one +
                          amplitude_minus_one * cosine + beta);
        b1 = -2.0 * amplitude *
             (amplitude_minus_one + amplitude_plus_one * cosine);
        b2 = amplitude * (amplitude_plus_one +
                          amplitude_minus_one * cosine - beta);
        a0 = amplitude_plus_one - amplitude_minus_one * cosine + beta;
        a1 = 2.0 * (amplitude_minus_one - amplitude_plus_one * cosine);
        a2 = amplitude_plus_one - amplitude_minus_one * cosine - beta;
      }

      if (!std::isfinite(a0) || a0 == 0.0) {
        setIdentity();
        return;
      }
      b0_ = b0 / a0;
      b1_ = b1 / a0;
      b2_ = b2 / a0;
      a1_ = a1 / a0;
      a2_ = a2 / a0;
      if (!std::isfinite(b0_) || !std::isfinite(b1_) ||
          !std::isfinite(b2_) || !std::isfinite(a1_) ||
          !std::isfinite(a2_)) {
        setIdentity();
        return;
      }
      reset();
    }

    void setIdentity() noexcept {
      b0_ = 1.0;
      b1_ = 0.0;
      b2_ = 0.0;
      a1_ = 0.0;
      a2_ = 0.0;
      reset();
    }

    double b0_ = 1.0;
    double b1_ = 0.0;
    double b2_ = 0.0;
    double a1_ = 0.0;
    double a2_ = 0.0;
    double state_1_ = 0.0;
    double state_2_ = 0.0;
  };

  void configureFilters() noexcept {
    const uint32_t packed = controls_.load(std::memory_order_acquire);
    const int bass_percent = bassPercent(packed);
    const int treble_percent = treblePercent(packed);

    if (bass_percent != configured_bass_percent_) {
      bass_shelf_.reset();
      if (bass_percent != 50) {
        bass_shelf_.setLowShelf(bass_percent);
      }
      configured_bass_percent_ = bass_percent;
    }
    if (treble_percent != configured_treble_percent_) {
      treble_shelf_.reset();
      if (treble_percent != 50) {
        treble_shelf_.setHighShelf(treble_percent);
      }
      configured_treble_percent_ = treble_percent;
    }
  }

  double processConfiguredSample(double sample) noexcept {
    if (!std::isfinite(sample)) {
      resetFilterStates();
      return 0.0;
    }
    if (configured_bass_percent_ == 50 &&
        configured_treble_percent_ == 50) {
      return sample;
    }

    double output = sample;
    if (configured_bass_percent_ != 50) {
      output = bass_shelf_.process(output);
    }
    if (configured_treble_percent_ != 50) {
      output = treble_shelf_.process(output);
    }
    if (!std::isfinite(output)) {
      resetFilterStates();
      return 0.0;
    }
    return output;
  }

  void resetFilterStates() noexcept {
    bass_shelf_.reset();
    treble_shelf_.reset();
  }

  std::atomic<uint32_t> controls_{packControls(50, 50)};
  Biquad bass_shelf_;
  Biquad treble_shelf_;
  int configured_bass_percent_ = 50;
  int configured_treble_percent_ = 50;
};
