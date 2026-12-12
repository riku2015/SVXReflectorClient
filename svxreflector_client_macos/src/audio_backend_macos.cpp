#include "audio_backend.hpp"
#include "audio_output_mute.hpp"

#include "audio_rx.hpp"
#include "audio_tx.hpp"

#include <AudioToolbox/AudioQueue.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>

namespace {

constexpr UInt32 kChannels = 1;
constexpr UInt32 kBytesPerSample = sizeof(int16_t);
constexpr size_t kQueueBufferCount = 3;
constexpr auto kGracefulStopTimeout = std::chrono::milliseconds(500);

std::runtime_error audioQueueError(const char* operation, OSStatus status) {
  return std::runtime_error(std::string(operation) + " failed (AudioQueue status " +
                            std::to_string(status) + ")");
}

std::string audioQueueStatus(OSStatus status) {
  return "AudioQueue status " + std::to_string(status);
}

AudioStreamBasicDescription makePcmFormat(double sample_rate) {
  AudioStreamBasicDescription format{};
  format.mSampleRate = sample_rate;
  format.mFormatID = kAudioFormatLinearPCM;
  format.mFormatFlags = kLinearPCMFormatFlagIsSignedInteger |
                        kLinearPCMFormatFlagIsPacked;
  format.mBytesPerPacket = kBytesPerSample;
  format.mFramesPerPacket = 1;
  format.mBytesPerFrame = kBytesPerSample;
  format.mChannelsPerFrame = kChannels;
  format.mBitsPerChannel = 8 * kBytesPerSample;
  format.mReserved = 0;
  return format;
}

class AudioQueueInput final : public AudioInputBackend {
 public:
  explicit AudioQueueInput(AudioTx& transmitter)
      : transmitter_(transmitter), format_(makePcmFormat(AudioTx::kSampleRate)) {}

  ~AudioQueueInput() override {
    (void)stopCapture();
    (void)releaseQueue();
  }

  void startCapture() override {
    if (queue_release_failed_) {
      throw std::runtime_error(
          "Previous microphone AudioQueue could not be safely disposed; restart the client");
    }
    if (capture_active_.load(std::memory_order_acquire)) {
      return;
    }

    input_error_.store(noErr, std::memory_order_release);
    transmitter_.prepareForCapture();

    if (queue_ == nullptr) {
      const OSStatus status = AudioQueueNewInput(
          &format_, inputCallback, this, nullptr, nullptr, 0, &queue_);
      if (status != noErr) {
        queue_ = nullptr;
        throw audioQueueError("AudioQueueNewInput (check macOS microphone permission)",
                              status);
      }
    }

    const OSStatus reset_queue_status = AudioQueueReset(queue_);
    if (reset_queue_status != noErr) {
      throw audioQueueError("AudioQueueReset for microphone input",
                            reset_queue_status);
    }

    for (auto& buffer : queue_buffers_) {
      if (buffer == nullptr) {
        const OSStatus allocate_status = AudioQueueAllocateBuffer(
            queue_, kInputBufferBytes, &buffer);
        if (allocate_status != noErr) {
          (void)releaseQueue();
          throw audioQueueError("AudioQueueAllocateBuffer for microphone input",
                                allocate_status);
        }
      }
      const OSStatus enqueue_status =
          AudioQueueEnqueueBuffer(queue_, buffer, 0, nullptr);
      if (enqueue_status != noErr) {
        (void)releaseQueue();
        throw audioQueueError("AudioQueueEnqueueBuffer for microphone input",
                              enqueue_status);
      }
    }

    capture_active_.store(true, std::memory_order_release);
    const OSStatus start_status = AudioQueueStart(queue_, nullptr);
    if (start_status != noErr) {
      capture_active_.store(false, std::memory_order_release);
      (void)releaseQueue();
      throw audioQueueError(
          "AudioQueueStart microphone input (check macOS microphone permission)",
          start_status);
    }
    queue_started_ = true;
  }

  bool stopCapture() noexcept override {
    {
      std::lock_guard<std::mutex> lock(reenqueue_mutex_);
      capture_active_.store(false, std::memory_order_release);
    }
    if (queue_ == nullptr || !queue_started_) {
      return true;
    }

    bool stopped_gracefully = false;
    const OSStatus stop_status = AudioQueueStop(queue_, false);
    if (stop_status != noErr) {
      input_error_.store(stop_status, std::memory_order_release);
    } else {
      const auto deadline = std::chrono::steady_clock::now() +
                            kGracefulStopTimeout;
      while (std::chrono::steady_clock::now() < deadline) {
        UInt32 is_running = 1;
        UInt32 property_size = sizeof(is_running);
        const OSStatus property_status = AudioQueueGetProperty(
            queue_, kAudioQueueProperty_IsRunning, &is_running, &property_size);
        if (property_status != noErr) {
          input_error_.store(property_status, std::memory_order_release);
          break;
        }
        if (is_running == 0 &&
            callbacks_in_flight_.load(std::memory_order_acquire) == 0) {
          stopped_gracefully = true;
          break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
      }
    }

    if (stopped_gracefully) {
      queue_started_ = false;
      return releaseQueue();
    }

    const OSStatus immediate_status = AudioQueueStop(queue_, true);
    if (immediate_status != noErr) {
      input_error_.store(immediate_status, std::memory_order_release);
    } else {
      queue_started_ = false;
    }
    (void)releaseQueue();
    return false;
  }

  int errorCode() const noexcept override {
    return static_cast<int>(input_error_.load(std::memory_order_acquire));
  }

  std::string errorMessage() const override {
    return audioQueueStatus(input_error_.load(std::memory_order_acquire));
  }

 private:
  static constexpr UInt32 kInputBufferBytes = static_cast<UInt32>(
      AudioTx::kFrameSamples * sizeof(int16_t));

  static void inputCallback(
      void* user_data, AudioQueueRef queue, AudioQueueBufferRef buffer,
      const AudioTimeStamp* start_time, UInt32 packet_count,
      const AudioStreamPacketDescription* packet_descriptions) {
    (void)start_time;
    (void)packet_count;
    (void)packet_descriptions;
    static_cast<AudioQueueInput*>(user_data)->captureInput(queue, buffer);
  }

  void captureInput(AudioQueueRef queue,
                    AudioQueueBufferRef buffer) noexcept {
    callbacks_in_flight_.fetch_add(1, std::memory_order_acq_rel);
    const size_t sample_count = buffer->mAudioDataByteSize / sizeof(int16_t);
    if (sample_count > 0) {
      transmitter_.pushCapturedPcm(
          static_cast<const int16_t*>(buffer->mAudioData), sample_count);
    }

    {
      std::lock_guard<std::mutex> lock(reenqueue_mutex_);
      if (capture_active_.load(std::memory_order_acquire)) {
        const OSStatus status = AudioQueueEnqueueBuffer(queue, buffer, 0, nullptr);
        if (status != noErr) {
          input_error_.store(status, std::memory_order_release);
        }
      }
    }
    callbacks_in_flight_.fetch_sub(1, std::memory_order_release);
  }

  bool releaseQueue() noexcept {
    {
      std::lock_guard<std::mutex> lock(reenqueue_mutex_);
      capture_active_.store(false, std::memory_order_release);
    }
    if (queue_ == nullptr) {
      queue_buffers_.fill(nullptr);
      return true;
    }

    const bool was_started = queue_started_;
    const OSStatus stop_status = AudioQueueStop(queue_, true);
    if (stop_status == noErr) {
      queue_started_ = false;
    } else if (was_started) {
      input_error_.store(stop_status, std::memory_order_release);
    }

    const OSStatus dispose_status = AudioQueueDispose(queue_, true);
    if (dispose_status != noErr) {
      input_error_.store(dispose_status, std::memory_order_release);
      queue_release_failed_ = true;
      return false;
    }

    queue_ = nullptr;
    queue_started_ = false;
    queue_buffers_.fill(nullptr);
    queue_release_failed_ = false;
    while (callbacks_in_flight_.load(std::memory_order_acquire) != 0) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
  }

  AudioTx& transmitter_;
  AudioStreamBasicDescription format_{};
  AudioQueueRef queue_ = nullptr;
  std::array<AudioQueueBufferRef, kQueueBufferCount> queue_buffers_{};
  std::mutex reenqueue_mutex_;
  std::atomic<uint32_t> callbacks_in_flight_{0};
  std::atomic<OSStatus> input_error_{noErr};
  std::atomic<bool> capture_active_{false};
  bool queue_started_ = false;
  bool queue_release_failed_ = false;
};

class AudioQueueOutput final : public AudioOutputBackend {
 public:
  explicit AudioQueueOutput(AudioRx& receiver)
      : receiver_(receiver), format_(makePcmFormat(AudioRx::kSampleRate)) {
    try {
      OSStatus status = AudioQueueNewOutput(&format_, outputCallback, this, nullptr,
                                            nullptr, 0, &queue_);
      if (status != noErr) {
        throw audioQueueError("AudioQueueNewOutput", status);
      }

      const UInt32 buffer_size = static_cast<UInt32>(
          AudioRx::kOutputBufferSamples * sizeof(int16_t));
      for (auto& buffer : queue_buffers_) {
        status = AudioQueueAllocateBuffer(queue_, buffer_size, &buffer);
        if (status != noErr) {
          throw audioQueueError("AudioQueueAllocateBuffer", status);
        }
      }
    } catch (...) {
      release();
      throw;
    }
  }

  ~AudioQueueOutput() override { release(); }

  bool isStarted() const noexcept override { return queue_started_; }

  void setOutputMuted(bool muted) noexcept override {
    history_output_mute_.setUserMuted(muted);
  }

  void setHistoryPlaybackOwnsOutput(bool owns_output) noexcept override {
    history_output_mute_.setHistoryPlaybackOwnsOutput(owns_output);
  }

  bool startPlayback() noexcept override {
    for (auto& buffer : queue_buffers_) {
      render(buffer);
      const OSStatus status = AudioQueueEnqueueBuffer(queue_, buffer, 0, nullptr);
      if (status != noErr) {
        output_error_.store(status, std::memory_order_release);
        return false;
      }
    }

    const OSStatus status = AudioQueueStart(queue_, nullptr);
    if (status != noErr) {
      output_error_.store(status, std::memory_order_release);
      return false;
    }
    queue_started_ = true;
    return true;
  }

  int errorCode() const noexcept override {
    return static_cast<int>(output_error_.load(std::memory_order_acquire));
  }

  std::string errorMessage() const override {
    return audioQueueStatus(output_error_.load(std::memory_order_acquire));
  }

 private:
  static void outputCallback(void* user_data, AudioQueueRef queue,
                             AudioQueueBufferRef buffer) {
    auto* output = static_cast<AudioQueueOutput*>(user_data);
    output->render(buffer);
    const OSStatus status = AudioQueueEnqueueBuffer(queue, buffer, 0, nullptr);
    if (status != noErr) {
      output->output_error_.store(status, std::memory_order_release);
    }
  }

  void render(AudioQueueBufferRef buffer) noexcept {
    auto* output = static_cast<int16_t*>(buffer->mAudioData);
    const size_t output_count =
        buffer->mAudioDataBytesCapacity / sizeof(int16_t);
    receiver_.renderPcm(output, output_count);
    history_output_mute_.muteLivePcm(output, output_count);
    buffer->mAudioDataByteSize =
        static_cast<UInt32>(output_count * sizeof(int16_t));
  }

  void release() noexcept {
    if (queue_ != nullptr) {
      (void)AudioQueueStop(queue_, true);
      (void)AudioQueueDispose(queue_, true);
      queue_ = nullptr;
    }
    queue_buffers_.fill(nullptr);
  }

  AudioRx& receiver_;
  AudioStreamBasicDescription format_{};
  AudioQueueRef queue_ = nullptr;
  std::array<AudioQueueBufferRef, kQueueBufferCount> queue_buffers_{};
  std::atomic<OSStatus> output_error_{noErr};
  AudioOutputMute history_output_mute_;
  bool queue_started_ = false;
};

}  // namespace

std::unique_ptr<AudioInputBackend> createAudioInputBackend(AudioTx& transmitter) {
  return std::make_unique<AudioQueueInput>(transmitter);
}

std::unique_ptr<AudioOutputBackend> createAudioOutputBackend(AudioRx& receiver) {
  return std::make_unique<AudioQueueOutput>(receiver);
}
