#include "ptt_tone.hpp"

#include <AudioToolbox/AudioToolbox.h>
#include <dispatch/dispatch.h>

#include <atomic>
#include <cstring>
#include <memory>

namespace svx::macos {
namespace {

struct TonePlayback {
  AudioQueueRef queue = nullptr;
  AudioQueueBufferRef buffer = nullptr;
  std::atomic<bool> cleanup_queued{false};
};

void cleanupPlayback(void* user_data) {
  auto* playback = static_cast<TonePlayback*>(user_data);
  AudioQueueDispose(playback->queue, true);
  delete playback;
}

void queueStopped(void* user_data, AudioQueueRef,
                  AudioQueuePropertyID property_id) {
  if (property_id != kAudioQueueProperty_IsRunning) return;
  auto* playback = static_cast<TonePlayback*>(user_data);
  UInt32 running = 1;
  UInt32 size = sizeof(running);
  if (AudioQueueGetProperty(playback->queue, kAudioQueueProperty_IsRunning,
                            &running, &size) != noErr || running != 0) {
    return;
  }
  bool expected = false;
  if (playback->cleanup_queued.compare_exchange_strong(expected, true)) {
    dispatch_async_f(dispatch_get_main_queue(), playback, cleanupPlayback);
  }
}

void playbackFinished(void*, AudioQueueRef queue, AudioQueueBufferRef) {
  AudioQueueStop(queue, false);
}

}  // namespace

void playPttTone() {
  auto samples = makePttTonePcm();
  auto* playback = new (std::nothrow) TonePlayback;
  if (playback == nullptr) return;

  AudioStreamBasicDescription format{};
  format.mSampleRate = 48000.0;
  format.mFormatID = kAudioFormatLinearPCM;
  format.mFormatFlags = kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked;
  format.mBytesPerPacket = sizeof(std::int16_t);
  format.mFramesPerPacket = 1;
  format.mBytesPerFrame = sizeof(std::int16_t);
  format.mChannelsPerFrame = 1;
  format.mBitsPerChannel = 16;

  if (AudioQueueNewOutput(&format, playbackFinished, playback, nullptr, nullptr,
                          0, &playback->queue) != noErr ||
      AudioQueueAllocateBuffer(playback->queue,
          static_cast<UInt32>(samples.size() * sizeof(std::int16_t)),
          &playback->buffer) != noErr) {
    if (playback->queue != nullptr) AudioQueueDispose(playback->queue, true);
    delete playback;
    return;
  }
  if (AudioQueueAddPropertyListener(playback->queue,
          kAudioQueueProperty_IsRunning, queueStopped, playback) != noErr) {
    AudioQueueDispose(playback->queue, true);
    delete playback;
    return;
  }
  std::memcpy(playback->buffer->mAudioData, samples.data(),
              samples.size() * sizeof(std::int16_t));
  playback->buffer->mAudioDataByteSize =
      static_cast<UInt32>(samples.size() * sizeof(std::int16_t));
  if (AudioQueueEnqueueBuffer(playback->queue, playback->buffer, 0, nullptr) != noErr) {
    AudioQueueDispose(playback->queue, true);
    delete playback;
    return;
  }
  if (AudioQueueStart(playback->queue, nullptr) != noErr) {
    AudioQueueDispose(playback->queue, true);
    delete playback;
  }
}

}  // namespace svx::macos
