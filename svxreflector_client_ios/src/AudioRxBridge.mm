#import "AudioRxBridge.h"
#import <AVFoundation/AVFoundation.h>

#include "audio_rx.hpp"
#include "protocol_core.hpp"

#include <CommonCrypto/CommonHMAC.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace {

std::unique_ptr<AudioRx> g_audio_rx;
std::atomic<int> g_rx_volume_percent{100};
std::atomic<bool> g_rx_output_suppressed{false};
std::atomic<uint64_t> g_rx_meter_snapshot{0};
std::atomic<uint64_t> g_rx_render_callback_count{0};
std::atomic<uint64_t> g_rx_rendered_samples{0};
std::atomic<uint32_t> g_rx_render_peak_milli{0};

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

extern "C" size_t svx_build_v1_version(uint8_t* output, size_t capacity) {
  return copyBytes(svx::protocol::makeV1ProtocolVersionMessage(), output,
                   capacity);
}

extern "C" size_t svx_build_v1_auth_response(const char* callsign,
                                             const uint8_t* digest,
                                             size_t digest_size,
                                             uint8_t* output,
                                             size_t capacity) {
  if (callsign == nullptr || digest == nullptr) {
    return 0;
  }
  try {
    const std::vector<uint8_t> digest_bytes(digest, digest + digest_size);
    return copyBytes(
        svx::protocol::makeV1AuthResponseMessage(callsign, digest_bytes),
        output, capacity);
  } catch (...) {
    return 0;
  }
}

extern "C" size_t svx_build_v1_udp_heartbeat(uint16_t client_id,
                                              uint16_t sequence,
                                              uint8_t* output,
                                              size_t capacity) {
  return copyBytes(svx::protocol::makeV1UdpHeartbeatMessage(client_id, sequence),
                   output, capacity);
}

extern "C" bool svx_is_forward_sequence16(uint16_t sequence,
                                           uint16_t previous_sequence) {
  return svx::protocol::isForwardSequence16(sequence, previous_sequence);
}

extern "C" bool svx_hmac_sha1(const uint8_t* key,
                               size_t key_size,
                               const uint8_t* message,
                               size_t message_size,
                               uint8_t output[20]) {
  if ((key == nullptr && key_size != 0) || message == nullptr || output == nullptr) {
    return false;
  }
  static const uint8_t empty_key = 0;
  CCHmac(kCCHmacAlgSHA1, key == nullptr ? &empty_key : key, key_size,
         message, message_size, output);
  return true;
}

extern "C" bool svx_audio_rx_initialize(void) {
  try {
    g_rx_output_suppressed.store(false, std::memory_order_release);
    g_rx_meter_snapshot.store(0, std::memory_order_release);
    g_audio_rx = std::make_unique<AudioRx>();
    g_audio_rx->setVolumePercent(
        g_rx_volume_percent.load(std::memory_order_acquire));
    g_rx_render_callback_count.store(0, std::memory_order_release);
    g_rx_rendered_samples.store(0, std::memory_order_release);
    g_rx_render_peak_milli.store(0, std::memory_order_release);
    return true;
  } catch (...) {
    g_audio_rx.reset();
    g_rx_meter_snapshot.store(0, std::memory_order_release);
    return false;
  }
}

extern "C" bool svx_audio_rx_prepare_history_playback(void) {
  @autoreleasepool {
    AVAudioSession *session = [AVAudioSession sharedInstance];
    NSError *error = nil;
    const NSString *category = session.category;
    const bool category_is_live =
        [category isEqualToString:AVAudioSessionCategoryPlayAndRecord];
    const bool category_is_playback =
        [category isEqualToString:AVAudioSessionCategoryPlayback];
    if (!category_is_live && !category_is_playback &&
        ![session setCategory:AVAudioSessionCategoryPlayback
                         mode:AVAudioSessionModeDefault
                      options:0
                        error:&error]) {
      return false;
    }
    return [session setActive:YES error:&error];
  }
}

extern "C" void svx_audio_rx_set_volume_percent(int32_t volume_percent) {
  g_rx_volume_percent.store(std::clamp(static_cast<int>(volume_percent), 0, 100),
                            std::memory_order_release);
}

extern "C" void svx_audio_rx_set_output_suppressed(bool suppressed) {
  g_rx_output_suppressed.store(suppressed, std::memory_order_release);
}

extern "C" int svx_audio_rx_queue_opus(const uint8_t* packet,
                                        size_t packet_size) {
  if (g_audio_rx == nullptr || packet == nullptr || packet_size == 0 ||
      packet_size > AudioRx::kMaxEncodedPacketBytes) {
    return static_cast<int>(AudioRx::Result::InvalidPacket);
  }
  uint32_t decoded_samples = 0;
  return static_cast<int>(g_audio_rx->decodeAndQueue(
      packet, packet_size, decoded_samples));
}

extern "C" void svx_audio_rx_render_float(float* output,
                                           size_t sample_count) {
  if (output == nullptr || sample_count == 0) {
    return;
  }

  constexpr size_t kChunkSamples = AudioRx::kOutputBufferSamples;
  std::array<int16_t, kChunkSamples> pcm{};
  float peak = 0.0F;
  size_t offset = 0;
  while (offset < sample_count) {
    const size_t chunk_size = std::min(kChunkSamples, sample_count - offset);
    if (g_audio_rx != nullptr) {
      g_audio_rx->setVolumePercent(
          g_rx_volume_percent.load(std::memory_order_acquire));
      g_audio_rx->renderPcm(pcm.data(), chunk_size);
    } else {
      std::fill(pcm.begin(), pcm.begin() + chunk_size, 0);
    }
    const bool suppressed =
        g_rx_output_suppressed.load(std::memory_order_acquire);
    for (size_t index = 0; index < chunk_size; ++index) {
      const float sample = static_cast<float>(pcm[index]) / 32768.0F;
      output[offset + index] = suppressed ? 0.0F : sample;
      peak = std::max(peak, std::abs(sample));
    }
    offset += chunk_size;
  }

  if (g_audio_rx != nullptr) {
    const AudioMeter::Snapshot meter = g_audio_rx->meterSnapshot();
    g_rx_meter_snapshot.store(
        (static_cast<uint64_t>(meter.rms_power_q31) << 32U) |
            meter.peak_magnitude,
        std::memory_order_release);
  } else {
    g_rx_meter_snapshot.store(0, std::memory_order_release);
  }

  g_rx_render_callback_count.fetch_add(1, std::memory_order_relaxed);
  g_rx_rendered_samples.fetch_add(sample_count, std::memory_order_relaxed);
  const uint32_t peak_milli = static_cast<uint32_t>(
      std::min(1000.0F, peak * 1000.0F + 0.5F));
  uint32_t interval_peak =
      g_rx_render_peak_milli.load(std::memory_order_relaxed);
  while (peak_milli > interval_peak &&
         !g_rx_render_peak_milli.compare_exchange_weak(
             interval_peak, peak_milli, std::memory_order_relaxed)) {
  }
}

extern "C" void svx_audio_rx_get_render_metrics(
    SvxAudioRxRenderMetrics* metrics) {
  if (metrics == nullptr) {
    return;
  }
  metrics->callback_count =
      g_rx_render_callback_count.exchange(0, std::memory_order_acq_rel);
  metrics->rendered_samples =
      g_rx_rendered_samples.load(std::memory_order_acquire);
  metrics->peak_milli =
      g_rx_render_peak_milli.exchange(0, std::memory_order_acq_rel);
}

extern "C" void svx_audio_rx_release(void) {
  g_rx_output_suppressed.store(false, std::memory_order_release);
  g_audio_rx.reset();
  g_rx_meter_snapshot.store(0, std::memory_order_release);
}

extern "C" void svx_audio_rx_get_meter_snapshot(
    SvxAudioMeterSnapshot* snapshot) {
  if (snapshot == nullptr) {
    return;
  }
  const uint64_t packed = g_rx_meter_snapshot.load(std::memory_order_acquire);
  snapshot->rms_power_q31 = static_cast<uint32_t>(packed >> 32U);
  snapshot->peak_magnitude = static_cast<uint32_t>(packed);
}
