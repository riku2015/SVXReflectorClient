#include "AudioTxBridge.h"

#include <opus.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace {

void require(bool condition, const char* message) {
  if (!condition) {
    std::fprintf(stderr, "FAIL: %s\n", message);
    std::exit(1);
  }
}

}  // namespace

int main() {
  require(svx_audio_tx_initialize(), "TX encoder initialized");
  svx_audio_tx_prepare_capture();
  svx_audio_tx_set_capture_enabled(false);

  std::array<float, 1024> delayed_beep{};
  for (size_t index = 0; index < delayed_beep.size(); ++index) {
    delayed_beep[index] = 0.16F * std::sin(
        2.0 * 3.14159265358979323846 * 300.0 * static_cast<double>(index) / 48000.0);
  }

  svx_audio_tx_capture_float(delayed_beep.data(), nullptr, 1,
                             static_cast<uint32_t>(delayed_beep.size()), 48000.0);
  SvxAudioTxCaptureMetrics metrics{};
  svx_audio_tx_get_capture_metrics(&metrics);
  require(metrics.callback_count == 0 && metrics.resampled_samples == 0,
          "buffer delivered while capture is closed is rejected");

  // Model a previously recorded microphone buffer delivered after the gate opens.
  // The capture API has no sample-time parameter, so it cannot distinguish this
  // stale buffer from genuinely new microphone samples.
  svx_audio_tx_discard_pending();
  svx_audio_tx_set_capture_enabled(true);
  svx_audio_tx_capture_float(delayed_beep.data(), nullptr, 1,
                             static_cast<uint32_t>(delayed_beep.size()), 48000.0);
  svx_audio_tx_get_capture_metrics(&metrics);
  require(metrics.callback_count == 1 && metrics.valid_input_frames == delayed_beep.size(),
          "late-delivered beep buffer is accepted after gate reopens");
  require(svx_audio_tx_drain_capture_samples() == delayed_beep.size(),
          "accepted delayed samples drain into AudioTx PCM input");

  std::array<uint8_t, 1275> opus_packet{};
  size_t opus_size = 0;
  require(svx_audio_tx_encode_next_frame(opus_packet.data(), opus_packet.size(),
                                         &opus_size, false) == 1 && opus_size > 0,
          "delayed beep samples produce an Opus frame");
  std::array<uint8_t, 1283> udp_packet{};
  const size_t udp_size = svx_build_v1_udp_audio(
      7, 9, opus_packet.data(), opus_size, udp_packet.data(), udp_packet.size());
  require(udp_size == opus_size + 8,
          "encoded delayed beep is ready for V1 UDP send");

  svx_audio_tx_release();
  require(svx_audio_tx_initialize(), "fresh TX encoder initialized for first-frame silence");
  svx_audio_tx_prepare_capture();
  svx_audio_tx_set_capture_enabled(false);
  svx_audio_tx_queue_silence_frame();
  opus_size = 0;
  require(svx_audio_tx_encode_next_frame(opus_packet.data(), opus_packet.size(),
                                         &opus_size, false) == 1 && opus_size > 0,
          "a queued 960-sample silence frame reaches the production Opus encoder");
  const size_t silence_udp_size = svx_build_v1_udp_audio(
      7, 10, opus_packet.data(), opus_size, udp_packet.data(), udp_packet.size());
  require(silence_udp_size == opus_size + 8 && udp_packet[1] == 101,
          "the first silent Opus frame builds a V1 type-101 UDP packet");
  OpusDecoder* decoder = opus_decoder_create(48000, 1, nullptr);
  require(decoder != nullptr, "offline Opus decoder created");
  std::array<int16_t, 960> decoded{};
  const int decoded_samples = opus_decode(decoder, opus_packet.data(),
                                          static_cast<opus_int32>(opus_size),
                                          decoded.data(), decoded.size(), 0);
  opus_decoder_destroy(decoder);
  require(decoded_samples == 960, "silence payload decodes as one 20 ms frame");
  int peak = 0;
  for (const int16_t sample : decoded) {
    peak = std::max(peak, std::abs(static_cast<int>(sample)));
  }
  require(peak <= 64, "fresh-encoder silence payload decodes at a near-zero peak");

  svx_audio_tx_release();
  std::puts("Tone capture and initial silence-frame offline test passed: closed-gate callback rejected; queued 960-sample silence encoded and built as V1 UDP type 101");
  return 0;
}
