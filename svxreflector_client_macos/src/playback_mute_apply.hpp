#pragma once

namespace playback_mute_detail {
template <typename HistoryService, typename LiveBackend>
void apply(bool muted, HistoryService* history, LiveBackend* live) {
  (void)history;
  if (live != nullptr) live->setOutputMuted(muted);
}
}  // namespace playback_mute_detail
