#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "AudioMeterBridge.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SvxAudioTxCaptureMetrics {
  uint64_t callback_count;
  uint64_t valid_input_frames;
  uint64_t resampled_samples;
  uint64_t dropped_samples;
  uint64_t invalid_buffers;
  uint64_t last_buffer_frames;
  uint32_t peak_milli;
  uint32_t sample_rate_hz;
} SvxAudioTxCaptureMetrics;

bool svx_audio_tx_initialize(void);
void svx_audio_tx_prepare_capture(void);
void svx_audio_tx_set_capture_enabled(bool enabled);
void svx_audio_tx_wait_capture_idle(void);
void svx_audio_tx_capture_float(const float* channel0,
                                const float* channel1,
                                uint32_t channel_count,
                                uint32_t sample_count,
                                double sample_rate);
void svx_audio_tx_capture_int16(const int16_t* channel0,
                                const int16_t* channel1,
                                uint32_t channel_count,
                                uint32_t sample_count,
                                double sample_rate);
uint64_t svx_audio_tx_drain_capture_samples(void);
void svx_audio_tx_discard_pending(void);
void svx_audio_tx_queue_silence_frame(void);
void svx_audio_tx_set_gain_percent(int32_t gain_percent);
void svx_audio_tx_set_tone_percent(int32_t bass_percent, int32_t treble_percent);
int32_t svx_audio_tx_encode_next_frame(uint8_t* output,
                                       size_t output_capacity,
                                       size_t* output_size,
                                       bool pad_partial_frame);
uint64_t svx_audio_tx_take_dropped_samples(void);
void svx_audio_tx_get_capture_metrics(SvxAudioTxCaptureMetrics* metrics);
void svx_audio_tx_release(void);

size_t svx_build_v1_udp_audio(uint16_t client_id,
                              uint16_t sequence,
                              const uint8_t* opus_payload,
                              size_t opus_size,
                              uint8_t* output,
                              size_t output_capacity);
size_t svx_build_v1_udp_flush(uint16_t client_id,
                             uint16_t sequence,
                             uint8_t* output,
                             size_t output_capacity);

#ifdef __cplusplus
}
#endif
