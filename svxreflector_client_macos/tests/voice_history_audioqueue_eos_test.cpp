#include "../src/voice_history_audioqueue_eos.hpp"

#include <cassert>
#include <cstdint>

int main() {
  assert(voice_history_detail::shouldCompleteWithoutAudioQueue(true, 0));
  assert(!voice_history_detail::shouldCompleteWithoutAudioQueue(false, 0));
  assert(!voice_history_detail::shouldCompleteWithoutAudioQueue(true, 1));
  int calls = 0;
  bool running = false;
  const auto getter = [&](UInt32* value, UInt32* size) -> OSStatus {
    assert(*size == 4);
    ++calls;
    *value = calls == 1 ? 1u : 0u;
    *size = 4;
    return noErr;
  };
  assert(voice_history_detail::queryAudioQueueIsRunning(getter, running));
  assert(running && calls == 1);
  assert(voice_history_detail::queryAudioQueueIsRunning(getter, running));
  assert(!running && calls == 2);

  bool notified = false;
  int completions = 0;
  voice_history_detail::notifyAudioQueueEosOnce(true, running, notified,
      [&] { ++completions; });
  voice_history_detail::notifyAudioQueueEosOnce(true, running, notified,
      [&] { ++completions; });
  assert(completions == 1);

  notified = false;
  running = false;
  bool error_reported = false;
  const bool ok = voice_history_detail::queryAudioQueueIsRunning(
      [&](UInt32*, UInt32* size) -> OSStatus {
        assert(*size == 4);
        *size = 4;
        return -1;
      }, running);
  assert(!ok);
  if (!ok) error_reported = true;
  if (ok) voice_history_detail::notifyAudioQueueEosOnce(
      true, running, notified, [&] { ++completions; });
  assert(error_reported && !notified && completions == 1);
}
