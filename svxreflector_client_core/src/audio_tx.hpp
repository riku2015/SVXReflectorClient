#pragma once

#include <opus.h>

#include "audio_meter.hpp"
#include "tx_tone_control.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>

class AudioTx final {
 public:
  static constexpr size_t kSampleRate = 48000;
  static constexpr size_t kFrameSamples = 960;
  static constexpr size_t kMaxEncodedPacketBytes = 1275;

  AudioTx();
  ~AudioTx();

  AudioTx(const AudioTx&) = delete;
  AudioTx& operator=(const AudioTx&) = delete;

  void prepareForCapture();
  void pushCapturedPcm(const int16_t* samples, size_t sample_count) noexcept;
  void setGainPercent(int percent) noexcept;
  void setToneControls(int bass_percent, int treble_percent) noexcept;
  bool encodeNextFrame(uint8_t* output, size_t output_capacity,
                       size_t& output_size, bool pad_partial_frame = false);
  size_t encodePcmFrame(const int16_t* samples, uint8_t* output,
                        size_t output_capacity);
  uint64_t takeDroppedSamples() noexcept;
  AudioMeter::Snapshot meterSnapshot() const noexcept { return meter_.snapshot(); }

 private:
  static constexpr size_t kPcmRingCapacity = 8192;
  static constexpr size_t kPcmRingMask = kPcmRingCapacity - 1;

  bool popFrame(std::array<int16_t, kFrameSamples>& frame,
                bool pad_partial_frame) noexcept;
  size_t encodePreparedPcmFrame(std::array<int16_t, kFrameSamples>& frame,
                                uint8_t* output, size_t output_capacity);

  OpusEncoder* encoder_ = nullptr;
  std::array<int16_t, kPcmRingCapacity> pcm_ring_{};
  std::mutex pcm_mutex_;
  std::atomic<uint64_t> pcm_write_index_{0};
  std::atomic<uint64_t> pcm_read_index_{0};
  std::atomic<uint64_t> dropped_samples_{0};
  std::atomic<int> gain_percent_{100};
  TxToneControl tone_control_;
  std::atomic<bool> tone_reset_requested_{true};
  AudioMeter meter_;
};
