#include "audio_tx.hpp"
#include "pcm_scaler.hpp"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string>

AudioTx::AudioTx() {
  int opus_error = OPUS_OK;
  encoder_ = opus_encoder_create(static_cast<opus_int32>(kSampleRate), 1,
                                 OPUS_APPLICATION_AUDIO, &opus_error);
  if (encoder_ == nullptr || opus_error != OPUS_OK) {
    throw std::runtime_error("Could not create mono 48 kHz Opus encoder (error " +
                             std::to_string(opus_error) + ")");
  }

  const auto check_option = [](int status, const char* name) {
    if (status != OPUS_OK) {
      throw std::runtime_error(std::string("Could not set Opus ") + name +
                               " (" + opus_strerror(status) + ")");
    }
  };
  try {
    check_option(opus_encoder_ctl(encoder_, OPUS_SET_BITRATE(20000)), "bitrate");
    check_option(opus_encoder_ctl(encoder_, OPUS_SET_VBR(1)), "VBR");
    check_option(opus_encoder_ctl(encoder_, OPUS_SET_VBR_CONSTRAINT(1)),
                 "constrained VBR");
    check_option(opus_encoder_ctl(encoder_, OPUS_SET_COMPLEXITY(9)), "complexity");
    check_option(opus_encoder_ctl(
                     encoder_, OPUS_SET_MAX_BANDWIDTH(OPUS_BANDWIDTH_MEDIUMBAND)),
                 "maximum bandwidth");
    check_option(opus_encoder_ctl(encoder_, OPUS_SET_BANDWIDTH(OPUS_AUTO)),
                 "bandwidth");
    check_option(opus_encoder_ctl(encoder_, OPUS_SET_SIGNAL(OPUS_SIGNAL_VOICE)),
                 "signal type");
    check_option(opus_encoder_ctl(encoder_, OPUS_SET_DTX(0)), "DTX");
    check_option(opus_encoder_ctl(encoder_, OPUS_SET_LSB_DEPTH(16)), "LSB depth");
  } catch (...) {
    opus_encoder_destroy(encoder_);
    encoder_ = nullptr;
    throw;
  }
}

AudioTx::~AudioTx() {
  if (encoder_ != nullptr) {
    opus_encoder_destroy(encoder_);
  }
}

void AudioTx::prepareForCapture() {
  dropped_samples_.store(0, std::memory_order_release);
  meter_.reset();

  const int reset_status = opus_encoder_ctl(encoder_, OPUS_RESET_STATE);
  if (reset_status != OPUS_OK) {
    throw std::runtime_error(std::string("Could not reset Opus encoder: ") +
                             opus_strerror(reset_status));
  }

  std::lock_guard<std::mutex> lock(pcm_mutex_);
  const uint64_t write_index = pcm_write_index_.load(std::memory_order_acquire);
  pcm_read_index_.store(write_index, std::memory_order_release);
  tone_reset_requested_.store(true, std::memory_order_release);
}

void AudioTx::pushCapturedPcm(const int16_t* samples,
                              size_t sample_count) noexcept {
  if (samples == nullptr || sample_count == 0) {
    return;
  }
  std::lock_guard<std::mutex> lock(pcm_mutex_);
  if (sample_count > kPcmRingCapacity) {
    dropped_samples_.fetch_add(sample_count, std::memory_order_relaxed);
    return;
  }

  const uint64_t write_index = pcm_write_index_.load(std::memory_order_relaxed);
  const uint64_t read_index = pcm_read_index_.load(std::memory_order_acquire);
  const uint64_t queued = write_index - read_index;
  if (queued > kPcmRingCapacity ||
      sample_count > kPcmRingCapacity - static_cast<size_t>(queued)) {
    dropped_samples_.fetch_add(sample_count, std::memory_order_relaxed);
    return;
  }

  const size_t ring_offset = static_cast<size_t>(write_index) & kPcmRingMask;
  const size_t first_count =
      std::min(sample_count, kPcmRingCapacity - ring_offset);
  std::memcpy(pcm_ring_.data() + ring_offset, samples,
              first_count * sizeof(int16_t));
  if (sample_count > first_count) {
    std::memcpy(pcm_ring_.data(), samples + first_count,
                (sample_count - first_count) * sizeof(int16_t));
  }
  pcm_write_index_.store(write_index + sample_count, std::memory_order_release);
}

bool AudioTx::encodeNextFrame(uint8_t* output, size_t output_capacity,
                              size_t& output_size, bool pad_partial_frame) {
  output_size = 0;
  std::array<int16_t, kFrameSamples> frame{};
  if (!popFrame(frame, pad_partial_frame)) {
    return false;
  }
  const int gain_percent = gain_percent_.load(std::memory_order_acquire);
  if (gain_percent == 0) {
    frame.fill(0);
    tone_reset_requested_.store(true, std::memory_order_release);
  } else if (gain_percent != 100) {
    for (int16_t& sample : frame) {
      sample = scalePcmSample(sample, gain_percent);
    }
  }
  output_size = encodePreparedPcmFrame(frame, output, output_capacity);
  return true;
}

size_t AudioTx::encodePcmFrame(const int16_t* samples, uint8_t* output,
                               size_t output_capacity) {
  if (samples == nullptr || output == nullptr ||
      output_capacity < kMaxEncodedPacketBytes) {
    throw std::invalid_argument("Invalid Opus TX frame buffer");
  }

  std::array<int16_t, kFrameSamples> frame{};
  std::copy_n(samples, kFrameSamples, frame.begin());
  return encodePreparedPcmFrame(frame, output, output_capacity);
}

size_t AudioTx::encodePreparedPcmFrame(
    std::array<int16_t, kFrameSamples>& frame, uint8_t* output,
    size_t output_capacity) {
  if (output == nullptr || output_capacity < kMaxEncodedPacketBytes) {
    throw std::invalid_argument("Invalid Opus TX frame buffer");
  }

  if (tone_reset_requested_.exchange(false, std::memory_order_acq_rel)) {
    tone_control_.reset();
  }
  tone_control_.process(frame.data(), frame.size());
  meter_.publish(frame.data(), frame.size());

  const opus_int32 encoded_size = opus_encode(
      encoder_, frame.data(), static_cast<int>(kFrameSamples), output,
      static_cast<opus_int32>(std::min(output_capacity, kMaxEncodedPacketBytes)));
  if (encoded_size <= 0) {
    throw std::runtime_error(std::string("Opus encoding failed: ") +
                             opus_strerror(encoded_size));
  }
  return static_cast<size_t>(encoded_size);
}

void AudioTx::setGainPercent(int percent) noexcept {
  gain_percent_.store(clampMicGainPercent(percent), std::memory_order_release);
}

void AudioTx::setToneControls(int bass_percent, int treble_percent) noexcept {
  tone_control_.setControls(bass_percent, treble_percent);
}

uint64_t AudioTx::takeDroppedSamples() noexcept {
  return dropped_samples_.exchange(0, std::memory_order_acq_rel);
}

bool AudioTx::popFrame(std::array<int16_t, kFrameSamples>& frame,
                       bool pad_partial_frame) noexcept {
  std::lock_guard<std::mutex> lock(pcm_mutex_);
  const uint64_t read_index = pcm_read_index_.load(std::memory_order_relaxed);
  const uint64_t write_index = pcm_write_index_.load(std::memory_order_acquire);
  const uint64_t queued_samples = write_index - read_index;
  if (queued_samples == 0 ||
      (queued_samples < kFrameSamples && !pad_partial_frame)) {
    return false;
  }

  const size_t samples_to_copy =
      static_cast<size_t>(std::min<uint64_t>(queued_samples, kFrameSamples));
  const size_t ring_offset = static_cast<size_t>(read_index) & kPcmRingMask;
  const size_t first_count =
      std::min(samples_to_copy, kPcmRingCapacity - ring_offset);
  std::memcpy(frame.data(), pcm_ring_.data() + ring_offset,
              first_count * sizeof(int16_t));
  if (samples_to_copy > first_count) {
    std::memcpy(frame.data() + first_count, pcm_ring_.data(),
                (samples_to_copy - first_count) * sizeof(int16_t));
  }
  if (samples_to_copy < kFrameSamples) {
    std::fill(frame.begin() + samples_to_copy, frame.end(), 0);
  }

  pcm_read_index_.store(read_index + samples_to_copy, std::memory_order_release);
  return true;
}
