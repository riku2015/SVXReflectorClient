#pragma once

#include <opus.h>

#include "audio_meter.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

class AudioRx final {
 public:
  static constexpr uint32_t kSampleRate = 48000;
  static constexpr size_t kOutputBufferSamples = 960;
  static constexpr size_t kMaxEncodedPacketBytes = 4000;

  enum class Result {
    Queued = 0,
    InvalidPacket = 1,
    DecodeFailed = 2,
    OutputBufferFull = 3,
  };

  static constexpr bool wasDecoded(Result result) noexcept {
    return result == Result::Queued || result == Result::OutputBufferFull;
  }

  AudioRx();
  ~AudioRx();

  AudioRx(const AudioRx&) = delete;
  AudioRx& operator=(const AudioRx&) = delete;

  Result decodeAndQueue(const uint8_t* packet, size_t packet_size,
                        uint32_t& decoded_samples);
  void renderPcm(int16_t* output, size_t output_count) noexcept;

  void setVolumePercent(int percent) noexcept;
  AudioMeter::Snapshot meterSnapshot() const noexcept { return meter_.snapshot(); }

 private:
  static constexpr size_t kMaxFrameSamples = 5760;
  static constexpr size_t kPcmRingCapacity = 65536;
  static constexpr size_t kPcmRingMask = kPcmRingCapacity - 1;

  bool queuePcm(const int16_t* samples, size_t sample_count) noexcept;

  OpusDecoder* decoder_ = nullptr;
  std::array<int16_t, kPcmRingCapacity> pcm_ring_{};
  std::atomic<uint64_t> pcm_write_index_{0};
  std::atomic<uint64_t> pcm_read_index_{0};
  std::atomic<int> volume_percent_{100};
  AudioMeter meter_;
};
