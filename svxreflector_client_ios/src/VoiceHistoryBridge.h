#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SvxHistoryHandle SvxHistoryHandle;

SvxHistoryHandle *svx_history_create(const char *app_support_path,
                                     int32_t limit_mb,
                                     bool recording_enabled,
                                     int32_t speed_percent);
SvxHistoryHandle *svx_history_create_with_output_muted(const char *app_support_path,
                                                      int32_t limit_mb,
                                                      bool recording_enabled,
                                                      int32_t speed_percent,
                                                      bool output_muted);
void svx_history_destroy(SvxHistoryHandle *handle);
uint64_t svx_history_change_revision(SvxHistoryHandle *handle);
size_t svx_history_snapshot_json(SvxHistoryHandle *handle,
                                 char *output,
                                 size_t capacity);
void svx_history_play(SvxHistoryHandle *handle, const char *entry_id);
void svx_history_play_latest(SvxHistoryHandle *handle);
void svx_history_pause(SvxHistoryHandle *handle);
void svx_history_resume(SvxHistoryHandle *handle);
void svx_history_stop(SvxHistoryHandle *handle);
void svx_history_set_speed_percent(SvxHistoryHandle *handle, int32_t percent);
void svx_history_set_output_muted(SvxHistoryHandle *handle, bool muted);
void svx_history_set_recording_enabled(SvxHistoryHandle *handle, bool enabled);
void svx_history_set_quota_mb(SvxHistoryHandle *handle, int32_t limit_mb);
void svx_history_clear(SvxHistoryHandle *handle);

// Runtime-only hooks. Session generations reject delayed work from old V1 sessions.
uint64_t svx_history_session_begin(SvxHistoryHandle *handle,
                                   const char *callsign,
                                   const char *endpoint);
void svx_history_session_end(SvxHistoryHandle *handle, uint64_t generation);
void svx_history_rx_talker_start(SvxHistoryHandle *handle,
                                 uint64_t generation,
                                 const char *callsign);
void svx_history_rx_talker_stop(SvxHistoryHandle *handle,
                                uint64_t generation,
                                const char *callsign,
                                int64_t monotonic_ms);
void svx_history_rx_packet(SvxHistoryHandle *handle,
                          uint64_t generation,
                          const uint8_t *opus,
                          size_t size,
                          const char *observed_callsign,
                          int64_t monotonic_ms);
void svx_history_rx_flush(SvxHistoryHandle *handle,
                          uint64_t generation,
                          int64_t monotonic_ms);
void svx_history_poll_idle(SvxHistoryHandle *handle,
                           uint64_t generation,
                           int64_t monotonic_ms);
void svx_history_tx_begin(SvxHistoryHandle *handle,
                          uint64_t generation,
                          const char *callsign);
void svx_history_tx_packet_sent(SvxHistoryHandle *handle,
                                uint64_t generation,
                                const uint8_t *opus,
                                size_t size);
void svx_history_tx_end(SvxHistoryHandle *handle,
                        uint64_t generation,
                        bool interrupted);
void svx_history_set_live_gate(SvxHistoryHandle *handle,
                               bool receiving,
                               bool transmitting);

#ifdef __cplusplus
}
#endif
