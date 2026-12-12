#include "audio_tx.hpp"
#include "pcm_scaler.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

void testPcmMeterSilenceAndKnownLevel() {
  AudioMeter meter;
  std::array<int16_t, 32> silence{};
  meter.publish(silence.data(), silence.size());
  const AudioMeter::Snapshot silent = meter.snapshot();
  if (silent.rms_power_q31 != 0 || silent.peak_magnitude != 0 ||
      !std::isinf(AudioMeter::rmsDbfs(silent)) ||
      AudioMeter::rmsDbfs(silent) > 0.0f ||
      !std::isinf(AudioMeter::peakDbfs(silent)) ||
      AudioMeter::peakDbfs(silent) > 0.0f) {
    throw std::runtime_error("PCM meter did not report silence as -infinity");
  }

  std::array<int16_t, 32> known_level{};
  known_level.fill(16384);
  const auto original = known_level;
  meter.publish(known_level.data(), known_level.size());
  const AudioMeter::Snapshot known = meter.snapshot();
  if (known_level != original || known.rms_power_q31 != (uint32_t{1} << 29U) ||
      known.peak_magnitude != 16384 ||
      std::abs(AudioMeter::rmsDbfs(known) + 6.0206f) > 0.001f ||
      std::abs(AudioMeter::peakDbfs(known) + 6.0206f) > 0.001f) {
    throw std::runtime_error(
        "PCM meter changed samples or misreported a known -6.02 dBFS level");
  }
}

void testPostGainToneMeterDoesNotChangeEncodedPcm() {
  std::array<int16_t, AudioTx::kFrameSamples> source{};
  source.fill(32000);

  AudioTx measured_transmitter;
  measured_transmitter.setGainPercent(100);
  measured_transmitter.setToneControls(100, 50);
  measured_transmitter.prepareForCapture();
  measured_transmitter.pushCapturedPcm(source.data(), source.size());

  std::array<uint8_t, AudioTx::kMaxEncodedPacketBytes> measured_encoded{};
  size_t measured_size = 0;
  if (!measured_transmitter.encodeNextFrame(measured_encoded.data(),
                                             measured_encoded.size(),
                                             measured_size)) {
    throw std::runtime_error("Measured TX frame was not encoded");
  }

  std::array<int16_t, AudioTx::kFrameSamples> expected_pcm = source;
  for (int16_t& sample : expected_pcm) {
    sample = scalePcmSample(sample, 100);
  }
  TxToneControl expected_tone;
  expected_tone.setControls(100, 50);
  expected_tone.process(expected_pcm.data(), expected_pcm.size());
  AudioMeter expected_meter;
  expected_meter.publish(expected_pcm.data(), expected_pcm.size());
  const AudioMeter::Snapshot measured = measured_transmitter.meterSnapshot();
  const AudioMeter::Snapshot expected = expected_meter.snapshot();
  if (measured.rms_power_q31 != expected.rms_power_q31 ||
      measured.peak_magnitude != expected.peak_magnitude ||
      measured.peak_magnitude != 32767) {
    throw std::runtime_error(
        "TX meter did not report the clipped post-gain/EQ PCM");
  }

  AudioTx reference_transmitter;
  std::array<uint8_t, AudioTx::kMaxEncodedPacketBytes> expected_encoded{};
  const size_t expected_size = reference_transmitter.encodePcmFrame(
      expected_pcm.data(), expected_encoded.data(), expected_encoded.size());
  if (measured_size != expected_size ||
      !std::equal(measured_encoded.begin(), measured_encoded.begin() + measured_size,
                  expected_encoded.begin())) {
    throw std::runtime_error(
        "TX metering changed the PCM presented to the Opus encoder");
  }
}

void testGainMeterLevel() {
  AudioTx transmitter;
  transmitter.setGainPercent(200);
  transmitter.prepareForCapture();
  std::array<int16_t, AudioTx::kFrameSamples> source{};
  source.fill(10000);
  transmitter.pushCapturedPcm(source.data(), source.size());
  std::array<uint8_t, AudioTx::kMaxEncodedPacketBytes> encoded{};
  size_t encoded_size = 0;
  if (!transmitter.encodeNextFrame(encoded.data(), encoded.size(), encoded_size)) {
    throw std::runtime_error("Gain-meter TX frame was not encoded");
  }
  const AudioMeter::Snapshot measured = transmitter.meterSnapshot();
  const float expected_dbfs = 20.0f * std::log10(20000.0f / 32768.0f);
  if (measured.peak_magnitude != 20000 ||
      std::abs(AudioMeter::rmsDbfs(measured) - expected_dbfs) > 0.001f) {
    throw std::runtime_error("TX meter did not report the post-gain level");
  }
}

void testMutedMicGainDoesNotLeakToneState() {
  AudioTx muted_transmitter;
  AudioTx zero_reference;
  muted_transmitter.setToneControls(100, 100);
  zero_reference.setToneControls(100, 100);
  muted_transmitter.prepareForCapture();
  zero_reference.prepareForCapture();

  std::array<int16_t, AudioTx::kFrameSamples> warmup_pcm{};
  warmup_pcm.fill(10000);
  std::array<uint8_t, AudioTx::kMaxEncodedPacketBytes> muted_encoded{};
  std::array<uint8_t, AudioTx::kMaxEncodedPacketBytes> reference_encoded{};
  const size_t warmup_size = muted_transmitter.encodePcmFrame(
      warmup_pcm.data(), muted_encoded.data(), muted_encoded.size());
  const size_t reference_warmup_size = zero_reference.encodePcmFrame(
      warmup_pcm.data(), reference_encoded.data(), reference_encoded.size());
  if (warmup_size != reference_warmup_size ||
      !std::equal(muted_encoded.begin(), muted_encoded.begin() + warmup_size,
                  reference_encoded.begin())) {
    throw std::runtime_error("TX reference encoders did not start identically");
  }

  muted_transmitter.setGainPercent(0);
  muted_transmitter.pushCapturedPcm(warmup_pcm.data(), warmup_pcm.size());
  size_t muted_size = 0;
  if (!muted_transmitter.encodeNextFrame(muted_encoded.data(),
                                         muted_encoded.size(), muted_size)) {
    throw std::runtime_error("Muted TX frame was not encoded");
  }

  zero_reference.setToneControls(50, 50);
  std::array<int16_t, AudioTx::kFrameSamples> silence{};
  const size_t reference_size = zero_reference.encodePcmFrame(
      silence.data(), reference_encoded.data(), reference_encoded.size());
  if (muted_size != reference_size ||
      !std::equal(muted_encoded.begin(), muted_encoded.begin() + muted_size,
                  reference_encoded.begin())) {
    throw std::runtime_error(
        "MIC GAIN 0 leaked tone-filter state into a silent TX frame");
  }
}

}  // namespace

int main() {
  testPcmMeterSilenceAndKnownLevel();
  testPostGainToneMeterDoesNotChangeEncodedPcm();
  testGainMeterLevel();
  testMutedMicGainDoesNotLeakToneState();

  AudioTx transmitter;
  std::array<int16_t, AudioTx::kFrameSamples> pcm{};
  for (size_t index = 0; index < pcm.size(); ++index) {
    const double phase = 2.0 * 3.14159265358979323846 * 440.0 *
                         static_cast<double>(index) /
                         static_cast<double>(AudioTx::kSampleRate);
    pcm[index] = static_cast<int16_t>(12000.0 * std::sin(phase));
  }

  std::array<uint8_t, AudioTx::kMaxEncodedPacketBytes> encoded{};
  const size_t encoded_size =
      transmitter.encodePcmFrame(pcm.data(), encoded.data(), encoded.size());
  if (encoded_size == 0 || encoded_size > encoded.size()) {
    throw std::runtime_error("Opus encoder returned an invalid packet size");
  }

  int decoder_error = OPUS_OK;
  OpusDecoder* decoder = opus_decoder_create(
      static_cast<opus_int32>(AudioTx::kSampleRate), 1, &decoder_error);
  if (decoder == nullptr || decoder_error != OPUS_OK) {
    throw std::runtime_error("Could not create Opus decoder for TX test");
  }

  std::array<int16_t, 5760> decoded{};
  const int decoded_samples = opus_decode(
      decoder, encoded.data(), static_cast<opus_int32>(encoded_size),
      decoded.data(), static_cast<int>(decoded.size()), 0);
  opus_decoder_destroy(decoder);
  if (decoded_samples != static_cast<int>(AudioTx::kFrameSamples)) {
    throw std::runtime_error("Encoded TX frame did not decode to 20 ms of PCM");
  }

  std::cout << "TX Opus codec test passed: " << encoded_size
            << " encoded bytes, " << decoded_samples << " decoded samples.\n";
  return 0;
}
