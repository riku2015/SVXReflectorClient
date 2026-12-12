#import "AudioTxBridge.h"

#include "audio_tx.hpp"
#include "protocol_core.hpp"
#include "AudioMeterSnapshotPolicy.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <thread>
#include <vector>

namespace {

constexpr size_t kCaptureRingCapacity = 32768;
constexpr size_t kCaptureRingMask = kCaptureRingCapacity - 1;
constexpr size_t kDrainChunkSamples = 1024;

std::unique_ptr<AudioTx> g_audio_tx;
std::array<int16_t, kCaptureRingCapacity> g_capture_ring{};
std::atomic<uint64_t> g_capture_write_index{0};
std::atomic<uint64_t> g_capture_read_index{0};
std::atomic<uint64_t> g_capture_dropped_samples{0};
std::atomic<uint64_t> g_capture_callback_count{0};
std::atomic<uint64_t> g_capture_input_frames{0};
std::atomic<uint64_t> g_capture_resampled_samples{0};
std::atomic<uint64_t> g_capture_invalid_buffers{0};
std::atomic<uint64_t> g_capture_last_buffer_frames{0};
std::atomic<uint32_t> g_capture_peak_milli{0};
std::atomic<uint32_t> g_capture_sample_rate_hz{0};
std::atomic<uint32_t> g_callbacks_in_flight{0};
std::atomic<bool> g_capture_enabled{false};
std::atomic<int> g_gain_percent{100};
std::atomic<int> g_bass_percent{50};
std::atomic<int> g_treble_percent{50};
std::atomic<uint64_t> g_tx_meter_snapshot{0};
std::atomic_flag g_capture_callback_active = ATOMIC_FLAG_INIT;

// These resampler fields are owned by the serialized AVAudioEngine input callback.
double g_source_sample_rate = 0.0;
double g_next_output_position = 0.0;
uint64_t g_source_sample_index = 0;
float g_previous_source_sample = 0.0F;
bool g_have_previous_source_sample = false;

class CallbackGuard final {
 public:
  CallbackGuard() { g_callbacks_in_flight.fetch_add(1, std::memory_order_acq_rel); }
  ~CallbackGuard() {
    g_callbacks_in_flight.fetch_sub(1, std::memory_order_acq_rel);
  }
};

class CaptureCallbackGuard final {
 public:
  CaptureCallbackGuard() = default;
  ~CaptureCallbackGuard() {
    g_capture_callback_active.clear(std::memory_order_release);
  }
};

void resetResampler(double sample_rate) {
  g_source_sample_rate = sample_rate;
  g_next_output_position = 0.0;
  g_source_sample_index = 0;
  g_previous_source_sample = 0.0F;
  g_have_previous_source_sample = false;
}

void pushCaptureSample(float sample) noexcept {
  const float bounded = std::max(-1.0F, std::min(1.0F, sample));
  const int16_t pcm = static_cast<int16_t>(bounded * 32767.0F);
  const uint64_t write_index =
      g_capture_write_index.load(std::memory_order_relaxed);
  const uint64_t read_index =
      g_capture_read_index.load(std::memory_order_acquire);
  if (write_index - read_index >= kCaptureRingCapacity) {
    g_capture_dropped_samples.fetch_add(1, std::memory_order_relaxed);
    return;
  }
  g_capture_ring[static_cast<size_t>(write_index) & kCaptureRingMask] = pcm;
  g_capture_write_index.store(write_index + 1, std::memory_order_release);
}

void captureMonoSample(float sample, double sample_rate) noexcept {
  if (!g_have_previous_source_sample) {
    g_previous_source_sample = sample;
    g_source_sample_index = 0;
    g_next_output_position = 0.0;
    g_have_previous_source_sample = true;
    pushCaptureSample(sample);
    g_next_output_position += sample_rate / AudioTx::kSampleRate;
    return;
  }

  const uint64_t current_index = g_source_sample_index + 1;
  while (g_next_output_position <= static_cast<double>(current_index)) {
    const double fraction = std::max(
        0.0, std::min(1.0, g_next_output_position -
                               static_cast<double>(g_source_sample_index)));
    const float interpolated = static_cast<float>(
        g_previous_source_sample +
        (sample - g_previous_source_sample) * fraction);
    pushCaptureSample(interpolated);
    g_next_output_position += sample_rate / AudioTx::kSampleRate;
  }
  g_previous_source_sample = sample;
  g_source_sample_index = current_index;
}

template <typename SampleReader>
float captureSamples(uint32_t sample_count,
                     uint32_t channel_count,
                     double sample_rate,
                     SampleReader read_sample) noexcept {
  if (sample_count == 0 || channel_count == 0 || !std::isfinite(sample_rate) ||
      sample_rate < 8000.0 || sample_rate > 192000.0) {
    return -1.0F;
  }
  if (g_source_sample_rate != sample_rate) {
    resetResampler(sample_rate);
  }
  float peak = 0.0F;
  for (uint32_t index = 0; index < sample_count; ++index) {
    const float left = read_sample(index, 0);
    const float mono = channel_count > 1
                           ? (left + read_sample(index, 1)) * 0.5F
                           : left;
    peak = std::max(peak, std::abs(mono));
    captureMonoSample(mono, sample_rate);
  }
  return peak;
}

size_t copyBytes(const std::vector<uint8_t>& bytes,
                 uint8_t* output,
                 size_t capacity) {
  if (output == nullptr || bytes.size() > capacity) {
    return 0;
  }
  std::copy(bytes.begin(), bytes.end(), output);
  return bytes.size();
}

}  // namespace

extern "C" bool svx_audio_tx_initialize(void) {
  g_tx_meter_snapshot.store(0, std::memory_order_release);
  try {
    if (g_audio_tx == nullptr) {
      g_audio_tx = std::make_unique<AudioTx>();
    }
    g_audio_tx->setGainPercent(g_gain_percent.load(std::memory_order_acquire));
    g_audio_tx->setToneControls(g_bass_percent.load(std::memory_order_acquire),
                                g_treble_percent.load(std::memory_order_acquire));
    return true;
  } catch (...) {
    g_audio_tx.reset();
    g_tx_meter_snapshot.store(0, std::memory_order_release);
    return false;
  }
}

extern "C" void svx_audio_tx_prepare_capture(void) {
  g_tx_meter_snapshot.store(0, std::memory_order_release);
  g_capture_enabled.store(false, std::memory_order_release);
  svx_audio_tx_wait_capture_idle();
  g_capture_read_index.store(0, std::memory_order_release);
  g_capture_write_index.store(0, std::memory_order_release);
  g_capture_dropped_samples.store(0, std::memory_order_release);
  g_capture_callback_count.store(0, std::memory_order_release);
  g_capture_input_frames.store(0, std::memory_order_release);
  g_capture_resampled_samples.store(0, std::memory_order_release);
  g_capture_invalid_buffers.store(0, std::memory_order_release);
  g_capture_last_buffer_frames.store(0, std::memory_order_release);
  g_capture_peak_milli.store(0, std::memory_order_release);
  g_capture_sample_rate_hz.store(0, std::memory_order_release);
  resetResampler(0.0);
  if (g_audio_tx != nullptr) {
    g_audio_tx->prepareForCapture();
    g_audio_tx->setGainPercent(g_gain_percent.load(std::memory_order_acquire));
    g_audio_tx->setToneControls(g_bass_percent.load(std::memory_order_acquire),
                                g_treble_percent.load(std::memory_order_acquire));
  }
}

extern "C" void svx_audio_tx_set_capture_enabled(bool enabled) {
  g_capture_enabled.store(enabled, std::memory_order_release);
}

extern "C" void svx_audio_tx_wait_capture_idle(void) {
  while (g_callbacks_in_flight.load(std::memory_order_acquire) != 0) {
    std::this_thread::yield();
  }
}

extern "C" void svx_audio_tx_capture_float(const float* channel0,
                                             const float* channel1,
                                             uint32_t channel_count,
                                             uint32_t sample_count,
                                             double sample_rate) {
  CallbackGuard callback_guard;
  if (!g_capture_enabled.load(std::memory_order_acquire) || channel0 == nullptr) {
    return;
  }
  g_capture_callback_count.fetch_add(1, std::memory_order_relaxed);
  g_capture_last_buffer_frames.store(sample_count, std::memory_order_relaxed);
  const uint32_t rate_hz = std::isfinite(sample_rate) && sample_rate > 0.0 &&
                                   sample_rate <= 192000.0
                               ? static_cast<uint32_t>(sample_rate + 0.5)
                               : 0;
  g_capture_sample_rate_hz.store(rate_hz, std::memory_order_relaxed);
  if (g_capture_callback_active.test_and_set(std::memory_order_acquire)) {
    g_capture_dropped_samples.fetch_add(sample_count, std::memory_order_relaxed);
    return;
  }
  CaptureCallbackGuard capture_guard;
  if (!g_capture_enabled.load(std::memory_order_acquire)) {
    return;
  }
  const uint64_t write_before =
      g_capture_write_index.load(std::memory_order_relaxed);
  const float peak = captureSamples(
      sample_count, channel_count, sample_rate,
      [channel0, channel1](uint32_t index, uint32_t channel) {
        const float* source = channel == 0 || channel1 == nullptr
                                  ? channel0
                                  : channel1;
        return source[index];
      });
  if (peak < 0.0F) {
    g_capture_invalid_buffers.fetch_add(1, std::memory_order_relaxed);
    return;
  }
  const uint64_t write_after =
      g_capture_write_index.load(std::memory_order_relaxed);
  g_capture_input_frames.fetch_add(sample_count, std::memory_order_relaxed);
  g_capture_resampled_samples.fetch_add(write_after - write_before,
                                        std::memory_order_relaxed);
  g_capture_peak_milli.store(
      static_cast<uint32_t>(std::min(1000.0F, peak * 1000.0F + 0.5F)),
      std::memory_order_relaxed);
}

extern "C" void svx_audio_tx_capture_int16(const int16_t* channel0,
                                              const int16_t* channel1,
                                              uint32_t channel_count,
                                              uint32_t sample_count,
                                              double sample_rate) {
  CallbackGuard callback_guard;
  if (!g_capture_enabled.load(std::memory_order_acquire) || channel0 == nullptr) {
    return;
  }
  g_capture_callback_count.fetch_add(1, std::memory_order_relaxed);
  g_capture_last_buffer_frames.store(sample_count, std::memory_order_relaxed);
  const uint32_t rate_hz = std::isfinite(sample_rate) && sample_rate > 0.0 &&
                                   sample_rate <= 192000.0
                               ? static_cast<uint32_t>(sample_rate + 0.5)
                               : 0;
  g_capture_sample_rate_hz.store(rate_hz, std::memory_order_relaxed);
  if (g_capture_callback_active.test_and_set(std::memory_order_acquire)) {
    g_capture_dropped_samples.fetch_add(sample_count, std::memory_order_relaxed);
    return;
  }
  CaptureCallbackGuard capture_guard;
  if (!g_capture_enabled.load(std::memory_order_acquire)) {
    return;
  }
  const uint64_t write_before =
      g_capture_write_index.load(std::memory_order_relaxed);
  const float peak = captureSamples(
      sample_count, channel_count, sample_rate,
      [channel0, channel1](uint32_t index, uint32_t channel) {
        const int16_t* source = channel == 0 || channel1 == nullptr
                                    ? channel0
                                    : channel1;
        return static_cast<float>(source[index]) / 32768.0F;
      });
  if (peak < 0.0F) {
    g_capture_invalid_buffers.fetch_add(1, std::memory_order_relaxed);
    return;
  }
  const uint64_t write_after =
      g_capture_write_index.load(std::memory_order_relaxed);
  g_capture_input_frames.fetch_add(sample_count, std::memory_order_relaxed);
  g_capture_resampled_samples.fetch_add(write_after - write_before,
                                        std::memory_order_relaxed);
  g_capture_peak_milli.store(
      static_cast<uint32_t>(std::min(1000.0F, peak * 1000.0F + 0.5F)),
      std::memory_order_relaxed);
}

extern "C" uint64_t svx_audio_tx_drain_capture_samples(void) {
  if (g_audio_tx == nullptr) {
    return 0;
  }
  std::array<int16_t, kDrainChunkSamples> samples{};
  uint64_t drained = 0;
  constexpr uint64_t kMaximumSamplesPerDrain = 4096;
  while (drained < kMaximumSamplesPerDrain) {
    const uint64_t read_index =
        g_capture_read_index.load(std::memory_order_relaxed);
    const uint64_t write_index =
        g_capture_write_index.load(std::memory_order_acquire);
    const uint64_t available = write_index - read_index;
    if (available == 0) {
      break;
    }
    const size_t count = static_cast<size_t>(std::min<uint64_t>(
        available, std::min<uint64_t>(kDrainChunkSamples,
                                      kMaximumSamplesPerDrain - drained)));
    const size_t ring_offset = static_cast<size_t>(read_index) & kCaptureRingMask;
    const size_t first_count =
        std::min(count, kCaptureRingCapacity - ring_offset);
    std::memcpy(samples.data(), g_capture_ring.data() + ring_offset,
                first_count * sizeof(int16_t));
    if (count > first_count) {
      std::memcpy(samples.data() + first_count, g_capture_ring.data(),
                  (count - first_count) * sizeof(int16_t));
    }
    g_audio_tx->pushCapturedPcm(samples.data(), count);
    g_capture_read_index.store(read_index + count, std::memory_order_release);
    drained += count;
  }
  return drained;
}

extern "C" void svx_audio_tx_discard_pending(void) {
  g_capture_enabled.store(false, std::memory_order_release);
  svx_audio_tx_wait_capture_idle();
  const uint64_t write_index =
      g_capture_write_index.load(std::memory_order_acquire);
  g_capture_read_index.store(write_index, std::memory_order_release);
  g_capture_dropped_samples.store(0, std::memory_order_release);
  if (g_audio_tx != nullptr) {
    g_audio_tx->prepareForCapture();
    g_audio_tx->setGainPercent(g_gain_percent.load(std::memory_order_acquire));
    g_audio_tx->setToneControls(g_bass_percent.load(std::memory_order_acquire),
                                g_treble_percent.load(std::memory_order_acquire));
  }
}

extern "C" void svx_audio_tx_queue_silence_frame(void) {
  if (g_audio_tx == nullptr) {
    return;
  }
  static constexpr std::array<int16_t, AudioTx::kFrameSamples> silence{};
  g_audio_tx->pushCapturedPcm(silence.data(), silence.size());
}

extern "C" void svx_audio_tx_set_gain_percent(int32_t gain_percent) {
  const int bounded = std::max(0, std::min(200, static_cast<int>(gain_percent)));
  g_gain_percent.store(bounded, std::memory_order_release);
}

extern "C" void svx_audio_tx_set_tone_percent(int32_t bass_percent,
                                                int32_t treble_percent) {
  const int bass = std::max(0, std::min(100, static_cast<int>(bass_percent)));
  const int treble =
      std::max(0, std::min(100, static_cast<int>(treble_percent)));
  g_bass_percent.store(bass, std::memory_order_release);
  g_treble_percent.store(treble, std::memory_order_release);
}

extern "C" int32_t svx_audio_tx_encode_next_frame(uint8_t* output,
                                                    size_t output_capacity,
                                                    size_t* output_size,
                                                    bool pad_partial_frame) {
  if (output_size != nullptr) {
    *output_size = 0;
  }
  if (g_audio_tx == nullptr || output == nullptr || output_size == nullptr) {
    return -1;
  }
  try {
    g_audio_tx->setGainPercent(g_gain_percent.load(std::memory_order_acquire));
    g_audio_tx->setToneControls(g_bass_percent.load(std::memory_order_acquire),
                                g_treble_percent.load(std::memory_order_acquire));
    const bool encoded = g_audio_tx->encodeNextFrame(
        output, output_capacity, *output_size, pad_partial_frame);
    const AudioMeter::Snapshot meter = g_audio_tx->meterSnapshot();
    const uint64_t packed_meter =
        (static_cast<uint64_t>(meter.rms_power_q31) << 32U) |
        meter.peak_magnitude;
    g_tx_meter_snapshot.store(
        svx::ios::updatedAudioMeterSnapshot(
            g_tx_meter_snapshot.load(std::memory_order_relaxed), encoded,
            packed_meter),
        std::memory_order_release);
    return encoded ? 1 : 0;
  } catch (...) {
    *output_size = 0;
    g_tx_meter_snapshot.store(0, std::memory_order_release);
    return -1;
  }
}

extern "C" uint64_t svx_audio_tx_take_dropped_samples(void) {
  const uint64_t capture_dropped =
      g_capture_dropped_samples.exchange(0, std::memory_order_acq_rel);
  const uint64_t encoder_dropped =
      g_audio_tx == nullptr ? 0 : g_audio_tx->takeDroppedSamples();
  return capture_dropped + encoder_dropped;
}

extern "C" void svx_audio_tx_get_capture_metrics(
    SvxAudioTxCaptureMetrics* metrics) {
  if (metrics == nullptr) {
    return;
  }
  metrics->callback_count =
      g_capture_callback_count.load(std::memory_order_acquire);
  metrics->valid_input_frames =
      g_capture_input_frames.load(std::memory_order_acquire);
  metrics->resampled_samples =
      g_capture_resampled_samples.load(std::memory_order_acquire);
  metrics->dropped_samples =
      g_capture_dropped_samples.load(std::memory_order_acquire);
  metrics->invalid_buffers =
      g_capture_invalid_buffers.load(std::memory_order_acquire);
  metrics->last_buffer_frames =
      g_capture_last_buffer_frames.load(std::memory_order_acquire);
  metrics->peak_milli =
      g_capture_peak_milli.load(std::memory_order_acquire);
  metrics->sample_rate_hz =
      g_capture_sample_rate_hz.load(std::memory_order_acquire);
}

extern "C" void svx_audio_tx_release(void) {
  g_capture_enabled.store(false, std::memory_order_release);
  svx_audio_tx_wait_capture_idle();
  g_capture_read_index.store(0, std::memory_order_release);
  g_capture_write_index.store(0, std::memory_order_release);
  g_audio_tx.reset();
  g_tx_meter_snapshot.store(0, std::memory_order_release);
}

extern "C" void svx_audio_tx_get_meter_snapshot(
    SvxAudioMeterSnapshot* snapshot) {
  if (snapshot == nullptr) {
    return;
  }
  const uint64_t packed = g_tx_meter_snapshot.load(std::memory_order_acquire);
  snapshot->rms_power_q31 = static_cast<uint32_t>(packed >> 32U);
  snapshot->peak_magnitude = static_cast<uint32_t>(packed);
}

extern "C" size_t svx_build_v1_udp_audio(uint16_t client_id,
                                           uint16_t sequence,
                                           const uint8_t* opus_payload,
                                           size_t opus_size,
                                           uint8_t* output,
                                           size_t output_capacity) {
  try {
    return copyBytes(svx::protocol::makeV1UdpAudioMessage(
                         client_id, sequence, opus_payload, opus_size),
                     output, output_capacity);
  } catch (...) {
    return 0;
  }
}

extern "C" size_t svx_build_v1_udp_flush(uint16_t client_id,
                                          uint16_t sequence,
                                          uint8_t* output,
                                          size_t output_capacity) {
  try {
    return copyBytes(svx::protocol::makeV1UdpFlushMessage(client_id, sequence),
                     output, output_capacity);
  } catch (...) {
    return 0;
  }
}
