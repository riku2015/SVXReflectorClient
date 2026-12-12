#include "tx_tone_control.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>

namespace {

void require(bool condition, const char* message) {
  if (!condition) {
    throw std::runtime_error(message);
  }
}

std::vector<int16_t> makeSine(double frequency, double amplitude,
                              size_t sample_count) {
  std::vector<int16_t> samples(sample_count);
  constexpr double kPi = 3.14159265358979323846;
  for (size_t index = 0; index < samples.size(); ++index) {
    const double phase = 2.0 * kPi * frequency * static_cast<double>(index) /
                         48000.0;
    samples[index] = static_cast<int16_t>(std::lround(amplitude *
                                                       std::sin(phase)));
  }
  return samples;
}

double measureRms(double frequency, int bass_percent, int treble_percent) {
  auto samples = makeSine(frequency, 5000.0, 48000);
  TxToneControl control;
  control.setControls(bass_percent, treble_percent);
  control.process(samples.data(), samples.size());

  constexpr size_t kTransientSamples = 4800;
  long double square_sum = 0.0;
  for (size_t index = kTransientSamples; index < samples.size(); ++index) {
    const long double value = samples[index];
    square_sum += value * value;
  }
  const size_t measured_samples = samples.size() - kTransientSamples;
  return std::sqrt(static_cast<double>(square_sum / measured_samples));
}

void testNeutralBypass() {
  std::array<int16_t, 16> samples = {
      -32768, -30000, -1000, -1, 0, 1, 1000, 30000,
      32767, 12345, -23456, 2222, -2222, 32766, -32767, 42};
  const auto original = samples;
  TxToneControl control;
  control.process(samples.data(), samples.size());
  require(samples == original,
          "Default neutral tone controls changed PCM samples");

  control.setControls(50, 50);
  control.process(samples.data(), samples.size());
  require(samples == original,
          "Explicit neutral tone controls changed PCM samples");
}

void testShelfDirectionsAndCutoffs() {
  const double neutral_bass = measureRms(80.0, 50, 50);
  const double boosted_bass = measureRms(80.0, 100, 50);
  const double cut_bass = measureRms(80.0, 0, 50);
  require(boosted_bass > neutral_bass * 1.5,
          "Bass boost did not raise low-frequency level");
  require(cut_bass < neutral_bass * 0.75,
          "Bass cut did not lower low-frequency level");

  const double neutral_high = measureRms(8000.0, 50, 50);
  const double boosted_treble = measureRms(8000.0, 50, 100);
  const double cut_treble = measureRms(8000.0, 50, 0);
  require(boosted_treble > neutral_high * 1.5,
          "Treble boost did not raise high-frequency level");
  require(cut_treble < neutral_high * 0.75,
          "Treble cut did not lower high-frequency level");

  const double neutral_mid = measureRms(200.0, 50, 50);
  const double treble_boost_low = measureRms(200.0, 50, 100);
  const double bass_boost_high = measureRms(8000.0, 100, 50);
  require(treble_boost_low > neutral_mid * 0.9 &&
              treble_boost_low < neutral_mid * 1.1,
          "Treble shelf affected frequencies well below its cutoff");
  require(bass_boost_high > neutral_high * 0.9 &&
              bass_boost_high < neutral_high * 1.1,
          "Bass shelf affected frequencies well above its cutoff");
}

void testControlClampingAndSaturation() {
  std::array<int16_t, 960> out_of_range_a{};
  std::array<int16_t, 960> out_of_range_b{};
  for (size_t index = 0; index < out_of_range_a.size(); ++index) {
    const int value = static_cast<int>((index * 7919U) % 65536U) - 32768;
    out_of_range_a[index] = static_cast<int16_t>(value);
    out_of_range_b[index] = out_of_range_a[index];
  }
  TxToneControl out_of_range;
  TxToneControl clamped;
  out_of_range.setControls(std::numeric_limits<int>::lowest(),
                           std::numeric_limits<int>::max());
  clamped.setControls(0, 100);
  out_of_range.process(out_of_range_a.data(), out_of_range_a.size());
  clamped.process(out_of_range_b.data(), out_of_range_b.size());
  require(out_of_range_a == out_of_range_b,
          "Tone controls were not clamped to the 0..100 range");

  auto saturated = makeSine(80.0, 32000.0, 48000);
  TxToneControl boost;
  boost.setControls(100, 50);
  boost.process(saturated.data(), saturated.size());
  bool hit_positive_limit = false;
  bool hit_negative_limit = false;
  for (int16_t sample : saturated) {
    require(sample >= -32768 && sample <= 32767,
            "Tone boost exceeded the PCM saturation range");
    hit_positive_limit = hit_positive_limit || sample == 32767;
    hit_negative_limit = hit_negative_limit || sample == -32768;
  }
  require(hit_positive_limit && hit_negative_limit,
          "Tone boost did not saturate both PCM polarities");
}

void testReset() {
  TxToneControl reused;
  reused.setControls(85, 20);
  std::array<int16_t, 128> warmup{};
  warmup[0] = 30000;
  reused.process(warmup.data(), warmup.size());

  reused.reset();
  auto reused_samples = makeSine(440.0, 12000.0, 128);
  auto fresh_samples = reused_samples;
  TxToneControl fresh;
  fresh.setControls(85, 20);
  reused.process(reused_samples.data(), reused_samples.size());
  fresh.process(fresh_samples.data(), fresh_samples.size());
  require(reused_samples == fresh_samples,
          "Reset tone filters retained state from the previous TX");
}

void testNonFiniteSafety() {
  TxToneControl control;
  control.setControls(100, 100);
  const std::array<double, 5> exceptional_samples = {
      std::numeric_limits<double>::quiet_NaN(),
      std::numeric_limits<double>::infinity(),
      -std::numeric_limits<double>::infinity(),
      std::numeric_limits<double>::max(),
      -std::numeric_limits<double>::max()};
  for (double sample : exceptional_samples) {
    const double output = control.processSample(sample);
    require(std::isfinite(output),
            "Tone filter produced a NaN or infinite sample");
  }

  for (int percent = 0; percent <= 100; ++percent) {
    control.setControls(percent, 100 - percent);
    const double output = control.processSample(16000.0);
    require(std::isfinite(output),
            "Tone filter produced a non-finite value at a valid control");
  }
}

}  // namespace

int main() {
  testNeutralBypass();
  testShelfDirectionsAndCutoffs();
  testControlClampingAndSaturation();
  testReset();
  testNonFiniteSafety();
  std::cout << "TX tone-control test passed.\n";
  return 0;
}
