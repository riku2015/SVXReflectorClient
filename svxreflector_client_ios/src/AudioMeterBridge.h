#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SvxAudioMeterSnapshot {
  uint32_t rms_power_q31;
  uint32_t peak_magnitude;
} SvxAudioMeterSnapshot;

void svx_audio_rx_get_meter_snapshot(SvxAudioMeterSnapshot* snapshot);
void svx_audio_tx_get_meter_snapshot(SvxAudioMeterSnapshot* snapshot);

#ifdef __cplusplus
}
#endif
