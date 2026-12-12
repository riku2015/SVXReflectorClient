#pragma once

#include <AudioToolbox/AudioToolbox.h>
#include <cstddef>
#include <functional>

namespace voice_history_detail {
inline bool shouldCompleteWithoutAudioQueue(bool eos, std::size_t queuedFrames) {
  return eos && queuedFrames == 0;
}
static_assert(sizeof(UInt32) == 4, "AudioQueue IsRunning is a 32-bit UInt32 property");
using IsRunningGetter = std::function<OSStatus(UInt32*, UInt32*)>;

inline bool queryAudioQueueIsRunning(const IsRunningGetter& getter,
                                     bool& running) {
  UInt32 value = 1;
  UInt32 size = sizeof(value);
  const OSStatus status = getter(&value, &size);
  if (status != noErr || size != sizeof(value) || value > 1) return false;
  running = value != 0;
  return true;
}

template <typename Callback>
inline void notifyAudioQueueEosOnce(bool eos, bool running, bool& notified,
                                    Callback&& callback) {
  if (!eos || running || notified) return;
  notified = true;
  callback();
}
}  // namespace voice_history_detail
