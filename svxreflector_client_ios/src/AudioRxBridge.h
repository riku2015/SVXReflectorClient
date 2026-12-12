#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "AudioTxBridge.h"
#include "AudioMeterBridge.h"
#include "VoiceHistoryBridge.h"

#ifdef __cplusplus
extern "C" {
#endif

size_t svx_build_v1_version(uint8_t* output, size_t capacity);
size_t svx_build_v1_auth_response(const char* callsign,
                                 const uint8_t* digest,
                                 size_t digest_size,
                                 uint8_t* output,
                                 size_t capacity);
size_t svx_build_v1_udp_heartbeat(uint16_t client_id,
                                  uint16_t sequence,
                                  uint8_t* output,
                                  size_t capacity);
bool svx_is_forward_sequence16(uint16_t sequence, uint16_t previous_sequence);
bool svx_hmac_sha1(const uint8_t* key,
                   size_t key_size,
                   const uint8_t* message,
                   size_t message_size,
                   uint8_t output[20]);

bool svx_audio_rx_initialize(void);
bool svx_audio_rx_prepare_history_playback(void);
void svx_audio_rx_set_volume_percent(int32_t volume_percent);
void svx_audio_rx_set_output_suppressed(bool suppressed);
int svx_audio_rx_queue_opus(const uint8_t* packet, size_t packet_size);
typedef struct SvxAudioRxRenderMetrics {
  uint64_t callback_count;
  uint64_t rendered_samples;
  uint32_t peak_milli;
} SvxAudioRxRenderMetrics;

void svx_audio_rx_render_float(float* output, size_t sample_count);
void svx_audio_rx_get_render_metrics(SvxAudioRxRenderMetrics* metrics);
void svx_audio_rx_release(void);

#ifdef __cplusplus
}
#endif
