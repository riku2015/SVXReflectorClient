#include "audio_rx.hpp"
#include "pcm_scaler.hpp"

#include <algorithm>
#include <climits>
#include <cstring>
#include <stdexcept>
#include <string>

namespace {

constexpr uint32_t kChannels = 1;

}  // namespace

AudioRx::AudioRx() {
  int opus_error = OPUS_OK;
  decoder_ = opus_decoder_create(kSampleRate, kChannels, &opus_error);
  if (decoder_ == nullptr || opus_error != OPUS_OK) {
    throw std::runtime_error("Could not create mono 48 kHz Opus decoder (error " +
                             std::to_string(opus_error) + ")");
  }
}

AudioRx::~AudioRx() {
  if (decoder_ != nullptr) {
    opus_decoder_destroy(decoder_);
  }
}

AudioRx::Result AudioRx::decodeAndQueue(const uint8_t* packet,
                                        size_t packet_size,
                                        uint32_t& decoded_samples) {
  decoded_samples = 0;
  if (packet == nullptr || packet_size == 0 ||
      packet_size > kMaxEncodedPacketBytes ||
      packet_size > static_cast<size_t>(INT32_MAX)) {
    return Result::InvalidPacket;
  }

  const opus_int32 packet_samples = opus_packet_get_nb_samples(
      packet, static_cast<opus_int32>(packet_size), kSampleRate);
  if (packet_samples <= 0 ||
      static_cast<size_t>(packet_samples) > kMaxFrameSamples) {
    return Result::InvalidPacket;
  }

  std::array<int16_t, kMaxFrameSamples> decoded{};
  const int frame_count = opus_decode(
      decoder_, packet, static_cast<opus_int32>(packet_size), decoded.data(),
      static_cast<int>(decoded.size()), 0);
  if (frame_count <= 0 || static_cast<size_t>(frame_count) > decoded.size()) {
    return Result::DecodeFailed;
  }

  decoded_samples = static_cast<uint32_t>(frame_count);
  if (!queuePcm(decoded.data(), static_cast<size_t>(frame_count))) {
    return Result::OutputBufferFull;
  }

  return Result::Queued;
}

void AudioRx::renderPcm(int16_t* output, size_t output_count) noexcept {
  if (output == nullptr || output_count == 0) {
    return;
  }

  const uint64_t read_index = pcm_read_index_.load(std::memory_order_relaxed);
  const uint64_t write_index = pcm_write_index_.load(std::memory_order_acquire);
  const size_t available = static_cast<size_t>(write_index - read_index);
  const size_t copied = std::min(available, output_count);

  const size_t ring_offset = static_cast<size_t>(read_index) & kPcmRingMask;
  const size_t first_count =
      std::min(copied, kPcmRingCapacity - ring_offset);
  if (first_count > 0) {
    std::memcpy(output, pcm_ring_.data() + ring_offset,
                first_count * sizeof(int16_t));
  }
  if (copied > first_count) {
    std::memcpy(output + first_count, pcm_ring_.data(),
                (copied - first_count) * sizeof(int16_t));
  }
  if (copied < output_count) {
    std::memset(output + copied, 0,
                (output_count - copied) * sizeof(int16_t));
  }
  meter_.publish(output, output_count);

  const int volume_percent = volume_percent_.load(std::memory_order_acquire);
  if (volume_percent == 0) {
    std::fill(output, output + copied, 0);
  } else if (volume_percent != 100) {
    for (size_t index = 0; index < copied; ++index) {
      output[index] = scalePcmSample(output[index], volume_percent);
    }
  }

  pcm_read_index_.store(read_index + copied, std::memory_order_release);
}

void AudioRx::setVolumePercent(int percent) noexcept {
  volume_percent_.store(clampRxVolumePercent(percent), std::memory_order_release);
}

bool AudioRx::queuePcm(const int16_t* samples, size_t sample_count) noexcept {
  if (sample_count > kPcmRingCapacity) {
    return false;
  }

  const uint64_t write_index = pcm_write_index_.load(std::memory_order_relaxed);
  const uint64_t read_index = pcm_read_index_.load(std::memory_order_acquire);
  const uint64_t queued = write_index - read_index;
  if (queued > kPcmRingCapacity ||
      sample_count > kPcmRingCapacity - static_cast<size_t>(queued)) {
    return false;
  }

  const size_t ring_offset = static_cast<size_t>(write_index) & kPcmRingMask;
  const size_t first_count =
      std::min(sample_count, kPcmRingCapacity - ring_offset);
  if (first_count > 0) {
    std::memcpy(pcm_ring_.data() + ring_offset, samples,
                first_count * sizeof(int16_t));
  }
  if (sample_count > first_count) {
    std::memcpy(pcm_ring_.data(), samples + first_count,
                (sample_count - first_count) * sizeof(int16_t));
  }

  pcm_write_index_.store(write_index + sample_count, std::memory_order_release);
  return true;
}
