#include "audio_rx.hpp"
#include "pcm_scaler.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

int main() {
  int encoder_error = OPUS_OK;
  OpusEncoder* encoder = opus_encoder_create(
      static_cast<opus_int32>(AudioRx::kSampleRate), 1, OPUS_APPLICATION_AUDIO,
      &encoder_error);
  if (encoder == nullptr || encoder_error != OPUS_OK) {
    throw std::runtime_error("Could not create source Opus encoder");
  }

  std::array<int16_t, AudioRx::kOutputBufferSamples> source{};
  for (size_t index = 0; index < source.size(); ++index) {
    const double phase = 2.0 * 3.14159265358979323846 * 440.0 *
                         static_cast<double>(index) /
                         static_cast<double>(AudioRx::kSampleRate);
    source[index] = static_cast<int16_t>(12000.0 * std::sin(phase));
  }

  std::array<uint8_t, AudioRx::kMaxEncodedPacketBytes> encoded{};
  const opus_int32 encoded_size = opus_encode(
      encoder, source.data(), static_cast<int>(source.size()), encoded.data(),
      static_cast<opus_int32>(encoded.size()));
  opus_encoder_destroy(encoder);
  if (encoded_size <= 0) {
    throw std::runtime_error("Could not encode source OPUS packet");
  }

  AudioRx receiver;
  receiver.setVolumePercent(0);
  uint32_t decoded_samples = 0;
  const auto result = receiver.decodeAndQueue(
      encoded.data(), static_cast<size_t>(encoded_size), decoded_samples);
  if (result != AudioRx::Result::Queued ||
      decoded_samples != AudioRx::kOutputBufferSamples) {
    throw std::runtime_error("RX core did not queue a decoded 20 ms frame");
  }

  std::array<int16_t, AudioRx::kOutputBufferSamples> output{};
  output.fill(123);
  receiver.renderPcm(output.data(), output.size());
  for (const int16_t sample : output) {
    if (sample != 0) {
      throw std::runtime_error("RX core did not apply zero volume to PCM");
    }
  }
  const AudioMeter::Snapshot muted_meter = receiver.meterSnapshot();
  if (muted_meter.rms_power_q31 == 0 || muted_meter.peak_magnitude == 0) {
    throw std::runtime_error("RX meter did not measure pre-volume PCM at mute");
  }

  AudioRx half_volume_receiver;
  half_volume_receiver.setVolumePercent(50);
  uint32_t half_volume_samples = 0;
  if (half_volume_receiver.decodeAndQueue(
          encoded.data(), static_cast<size_t>(encoded_size),
          half_volume_samples) != AudioRx::Result::Queued ||
      half_volume_samples != AudioRx::kOutputBufferSamples) {
    throw std::runtime_error("RX core did not queue the half-volume frame");
  }
  std::array<int16_t, AudioRx::kOutputBufferSamples> half_volume_output{};
  half_volume_receiver.renderPcm(half_volume_output.data(),
                                half_volume_output.size());
  std::array<int16_t, AudioRx::kOutputBufferSamples> full_volume_output{};
  AudioRx full_volume_receiver;
  uint32_t full_volume_samples = 0;
  if (full_volume_receiver.decodeAndQueue(
          encoded.data(), static_cast<size_t>(encoded_size),
          full_volume_samples) != AudioRx::Result::Queued ||
      full_volume_samples != AudioRx::kOutputBufferSamples) {
    throw std::runtime_error("RX core did not queue the full-volume frame");
  }
  full_volume_receiver.renderPcm(full_volume_output.data(),
                                 full_volume_output.size());
  for (size_t index = 0; index < half_volume_output.size(); ++index) {
    if (half_volume_output[index] != scalePcmSample(full_volume_output[index], 50)) {
      throw std::runtime_error("RX 50% playback PCM was not scaled from 100%");
    }
  }
  const AudioMeter::Snapshot actual_half_volume_meter =
      half_volume_receiver.meterSnapshot();
  if (actual_half_volume_meter.rms_power_q31 != muted_meter.rms_power_q31 ||
      actual_half_volume_meter.peak_magnitude != muted_meter.peak_magnitude) {
    throw std::runtime_error("RX meter changed with output volume");
  }
  for (const int16_t sample : half_volume_output) {
    if (sample < -16384 || sample > 16384) {
      throw std::runtime_error("RX volume scaling changed its PCM range");
    }
  }

  const auto full_volume_meter = full_volume_receiver.meterSnapshot();
  if (full_volume_meter.rms_power_q31 != muted_meter.rms_power_q31 ||
      full_volume_meter.peak_magnitude != muted_meter.peak_magnitude) {
    throw std::runtime_error("RX pre-volume meter changed at 100% volume");
  }
  receiver.renderPcm(output.data(), output.size());
  const AudioMeter::Snapshot empty_render_meter = receiver.meterSnapshot();
  if (empty_render_meter.rms_power_q31 != 0 ||
      empty_render_meter.peak_magnitude != 0) {
    throw std::runtime_error("RX meter did not clear on an empty render");
  }
  AudioRx saturated_receiver;
  std::vector<std::vector<uint8_t>> stored_valid_packets;
  size_t full_results = 0;
  for (size_t packet_index = 0; packet_index < 100; ++packet_index) {
    uint32_t packet_samples = 0;
    const auto packet_result = saturated_receiver.decodeAndQueue(
        encoded.data(), static_cast<size_t>(encoded_size), packet_samples);
    if (AudioRx::wasDecoded(packet_result)) {
      stored_valid_packets.emplace_back(encoded.begin(), encoded.begin() + encoded_size);
      if (packet_result == AudioRx::Result::OutputBufferFull) {
        ++full_results;
      }
    }
    if (packet_result == AudioRx::Result::OutputBufferFull &&
        packet_samples != AudioRx::kOutputBufferSamples) {
      throw std::runtime_error("RX did not report decoded samples when output was full");
    }
  }
  if (full_results == 0 || stored_valid_packets.size() != 100) {
    throw std::runtime_error("History policy dropped a valid packet with a full output ring");
  }
  std::array<uint8_t, AudioRx::kMaxEncodedPacketBytes + 1> invalid_packet{};
  uint32_t invalid_samples = 0;
  const auto invalid_result = saturated_receiver.decodeAndQueue(
      invalid_packet.data(), invalid_packet.size(), invalid_samples);
  if (AudioRx::wasDecoded(invalid_result) || invalid_result != AudioRx::Result::InvalidPacket) {
    throw std::runtime_error("History policy accepted an invalid Opus packet");
  }
  if (AudioRx::wasDecoded(invalid_result)) {
    stored_valid_packets.emplace_back(invalid_packet.begin(), invalid_packet.end());
  }
  if (stored_valid_packets.size() != 100) {
    throw std::runtime_error("Invalid Opus packet changed the recorded packet count");
  }
  std::cout << "RX audio core test passed: decode, output saturation, and history eligibility.\n";
  return 0;
}
