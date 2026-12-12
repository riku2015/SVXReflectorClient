#include "audio_backend.hpp"
#include "audio_output_mute.hpp"

#include "audio_rx.hpp"
#include "audio_tx.hpp"

#include <SDL.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>

namespace {

constexpr Uint16 kCallbackSamples = 1024;
constexpr size_t kCaptureRingCapacity = 32768;
constexpr size_t kCaptureRingMask = kCaptureRingCapacity - 1;
constexpr size_t kWorkerChunkSamples = 960;

static_assert((kCaptureRingCapacity & kCaptureRingMask) == 0,
              "The capture handoff ring must have a power-of-two capacity");
static_assert(AudioTx::kSampleRate == AudioRx::kSampleRate,
              "Capture and playback must use the same sample rate");
static_assert(std::atomic<uint32_t>::is_always_lock_free,
              "The SDL capture callback requires lock-free 32-bit atomics");
static_assert(std::atomic<bool>::is_always_lock_free,
              "The SDL capture callback requires lock-free boolean atomics");

// These values are exposed through the backend interface's integer error code.
enum AudioBackendError : int {
  kNoAudioError = 0,
  kSdlAudioInitFailed = 1,
  kCaptureDeviceOpenFailed = 2,
  kCaptureFormatUnsupported = 3,
  kCapturePrepareFailed = 4,
  kCaptureWorkerStartFailed = 5,
  kCaptureHandoffOverflow = 6,
  kCaptureWorkerFailed = 7,
  kPlaybackDeviceOpenFailed = 8,
  kPlaybackFormatUnsupported = 9,
  kPlaybackStartFailed = 10,
};

std::string sdlError(const char* operation) {
  const char* detail = SDL_GetError();
  std::string message(operation);
  message += ": ";
  message += (detail != nullptr && detail[0] != '\0')
                 ? detail
                 : "SDL did not provide additional error details";
  return message;
}

bool hasRequiredFormat(const SDL_AudioSpec& spec) noexcept {
  return spec.freq == static_cast<int>(AudioRx::kSampleRate) &&
         spec.format == AUDIO_S16SYS && spec.channels == 1;
}

std::string describeFormat(const SDL_AudioSpec& spec) {
  return "frequency=" + std::to_string(spec.freq) + " Hz, format=" +
         std::to_string(static_cast<unsigned int>(spec.format)) +
         ", channels=" + std::to_string(static_cast<unsigned int>(spec.channels));
}

void ensureSdlMainReady() {
  static std::once_flag ready_flag;
  std::call_once(ready_flag, [] { SDL_SetMainReady(); });
}

class SdlAudioInput final : public AudioInputBackend {
 public:
  explicit SdlAudioInput(AudioTx& transmitter) : transmitter_(transmitter) {}

  ~SdlAudioInput() override {
    (void)stopCapture();
    if (device_ != 0) {
      SDL_CloseAudioDevice(device_);
      device_ = 0;
    }
    if (audio_subsystem_initialized_) {
      SDL_QuitSubSystem(SDL_INIT_AUDIO);
      audio_subsystem_initialized_ = false;
    }
  }

  void startCapture() override {
    std::lock_guard<std::mutex> lifecycle_lock(lifecycle_mutex_);
    if (capture_active_.load(std::memory_order_acquire)) {
      return;
    }

    clearError();
    capture_overrun_.store(false, std::memory_order_release);
    worker_failed_.store(false, std::memory_order_release);
    dropped_capture_samples_.store(0, std::memory_order_release);

    if (!audio_subsystem_initialized_) {
      ensureSdlMainReady();
      if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        setError(kSdlAudioInitFailed,
                 sdlError("SDL_InitSubSystem(audio) failed"));
        throw std::runtime_error(errorMessage());
      }
      audio_subsystem_initialized_ = true;
    }

    if (device_ == 0) {
      SDL_AudioSpec desired{};
      desired.freq = static_cast<int>(AudioTx::kSampleRate);
      desired.format = AUDIO_S16SYS;
      desired.channels = 1;
      desired.samples = kCallbackSamples;
      desired.callback = captureCallback;
      desired.userdata = this;

      SDL_AudioSpec obtained{};
      device_ = SDL_OpenAudioDevice(nullptr, SDL_TRUE, &desired, &obtained, 0);
      if (device_ == 0) {
        setError(kCaptureDeviceOpenFailed,
                 sdlError("Could not open the default microphone"));
        throw std::runtime_error(errorMessage());
      }
      if (!hasRequiredFormat(obtained)) {
        const std::string message =
            "The default microphone did not accept 48 kHz mono signed-16 PCM (" +
            describeFormat(obtained) + ")";
        SDL_CloseAudioDevice(device_);
        device_ = 0;
        setError(kCaptureFormatUnsupported, message);
        throw std::runtime_error(errorMessage());
      }
    }

    try {
      transmitter_.prepareForCapture();
    } catch (const std::exception& error) {
      setError(kCapturePrepareFailed,
               std::string("Could not prepare microphone TX: ") + error.what());
      throw std::runtime_error(errorMessage());
    } catch (...) {
      setError(kCapturePrepareFailed,
               "Could not prepare microphone TX: unknown audio-core error");
      throw std::runtime_error(errorMessage());
    }

    capture_read_index_.store(0, std::memory_order_relaxed);
    capture_write_index_.store(0, std::memory_order_relaxed);
    worker_stop_.store(false, std::memory_order_release);
    try {
      capture_worker_ = std::thread(&SdlAudioInput::drainCaptureRing, this);
    } catch (const std::exception& error) {
      worker_stop_.store(true, std::memory_order_release);
      setError(kCaptureWorkerStartFailed,
               std::string("Could not start the microphone handoff worker: ") +
                   error.what());
      throw std::runtime_error(errorMessage());
    }

    capture_active_.store(true, std::memory_order_release);
    SDL_PauseAudioDevice(device_, 0);
  }

  bool stopCapture() noexcept override {
    std::lock_guard<std::mutex> lifecycle_lock(lifecycle_mutex_);

    if (device_ != 0) {
      SDL_PauseAudioDevice(device_, 1);
      // Synchronize with a callback that may have started before the pause.
      SDL_LockAudioDevice(device_);
      capture_active_.store(false, std::memory_order_release);
      SDL_UnlockAudioDevice(device_);
    } else {
      capture_active_.store(false, std::memory_order_release);
    }

    worker_stop_.store(true, std::memory_order_release);
    if (capture_worker_.joinable()) {
      capture_worker_.join();
    }

    return !capture_overrun_.load(std::memory_order_acquire) &&
           !worker_failed_.load(std::memory_order_acquire);
  }

  int errorCode() const noexcept override {
    if (worker_failed_.load(std::memory_order_acquire)) {
      return kCaptureWorkerFailed;
    }
    if (capture_overrun_.load(std::memory_order_acquire)) {
      return kCaptureHandoffOverflow;
    }
    return error_code_.load(std::memory_order_acquire);
  }

  std::string errorMessage() const override {
    const int code = errorCode();
    if (code == kCaptureHandoffOverflow) {
      return "Microphone handoff ring overflowed; " +
             std::to_string(dropped_capture_samples_.load(
                 std::memory_order_acquire)) +
             " captured samples were dropped";
    }
    if (code == kCaptureWorkerFailed) {
      return "Microphone handoff worker failed while forwarding captured PCM";
    }
    if (code == kNoAudioError) {
      return "No audio error";
    }
    return storedErrorMessage(code, "Microphone audio backend error");
  }

 private:
  static void captureCallback(void* userdata, Uint8* stream, int length) {
    if (userdata != nullptr) {
      static_cast<SdlAudioInput*>(userdata)->capturePcm(stream, length);
    }
  }

  void capturePcm(const Uint8* stream, int length) noexcept {
    if (stream == nullptr || length <= 0 ||
        !capture_active_.load(std::memory_order_acquire)) {
      return;
    }

    const size_t sample_count = static_cast<size_t>(length) / sizeof(int16_t);
    if (sample_count == 0) {
      return;
    }

    const uint32_t write_index =
        capture_write_index_.load(std::memory_order_relaxed);
    const uint32_t read_index =
        capture_read_index_.load(std::memory_order_acquire);
    const uint32_t queued = write_index - read_index;
    if (sample_count > kCaptureRingCapacity || queued > kCaptureRingCapacity ||
        sample_count > kCaptureRingCapacity - static_cast<size_t>(queued)) {
      dropped_capture_samples_.fetch_add(sample_count, std::memory_order_relaxed);
      capture_overrun_.store(true, std::memory_order_release);
      return;
    }

    const size_t ring_offset =
        static_cast<size_t>(write_index) & kCaptureRingMask;
    const size_t first_count =
        std::min(sample_count, kCaptureRingCapacity - ring_offset);
    std::memcpy(capture_ring_.data() + ring_offset, stream,
                first_count * sizeof(int16_t));
    if (sample_count > first_count) {
      std::memcpy(capture_ring_.data(),
                  stream + first_count * sizeof(int16_t),
                  (sample_count - first_count) * sizeof(int16_t));
    }
    capture_write_index_.store(
        write_index + static_cast<uint32_t>(sample_count),
        std::memory_order_release);
  }

  void drainCaptureRing() noexcept {
    try {
      std::array<int16_t, kWorkerChunkSamples> chunk{};
      for (;;) {
        const uint32_t read_index =
            capture_read_index_.load(std::memory_order_relaxed);
        const uint32_t write_index =
            capture_write_index_.load(std::memory_order_acquire);
        const size_t available = static_cast<size_t>(write_index - read_index);
        if (available != 0) {
          const size_t sample_count = std::min(available, chunk.size());
          const size_t ring_offset =
              static_cast<size_t>(read_index) & kCaptureRingMask;
          const size_t first_count =
              std::min(sample_count, kCaptureRingCapacity - ring_offset);
          std::memcpy(chunk.data(), capture_ring_.data() + ring_offset,
                      first_count * sizeof(int16_t));
          if (sample_count > first_count) {
            std::memcpy(chunk.data() + first_count, capture_ring_.data(),
                        (sample_count - first_count) * sizeof(int16_t));
          }
          capture_read_index_.store(
              read_index + static_cast<uint32_t>(sample_count),
              std::memory_order_release);
          transmitter_.pushCapturedPcm(chunk.data(), sample_count);
          continue;
        }

        if (worker_stop_.load(std::memory_order_acquire)) {
          return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
      }
    } catch (...) {
      worker_failed_.store(true, std::memory_order_release);
    }
  }

  void clearError() noexcept {
    error_code_.store(kNoAudioError, std::memory_order_release);
    try {
      std::lock_guard<std::mutex> lock(error_mutex_);
      error_message_.clear();
    } catch (...) {
    }
  }

  void setError(int code, const std::string& message) noexcept {
    error_code_.store(code, std::memory_order_release);
    try {
      std::lock_guard<std::mutex> lock(error_mutex_);
      error_message_ = message;
    } catch (...) {
    }
  }

  std::string storedErrorMessage(int code, const char* fallback) const {
    std::lock_guard<std::mutex> lock(error_mutex_);
    if (error_code_.load(std::memory_order_acquire) == code &&
        !error_message_.empty()) {
      return error_message_;
    }
    return fallback;
  }

  AudioTx& transmitter_;
  SDL_AudioDeviceID device_ = 0;
  bool audio_subsystem_initialized_ = false;
  std::array<int16_t, kCaptureRingCapacity> capture_ring_{};
  std::atomic<uint32_t> capture_write_index_{0};
  std::atomic<uint32_t> capture_read_index_{0};
  std::atomic<uint32_t> dropped_capture_samples_{0};
  std::atomic<bool> capture_active_{false};
  std::atomic<bool> worker_stop_{true};
  std::atomic<bool> capture_overrun_{false};
  std::atomic<bool> worker_failed_{false};
  std::thread capture_worker_;
  std::mutex lifecycle_mutex_;
  std::atomic<int> error_code_{kNoAudioError};
  mutable std::mutex error_mutex_;
  std::string error_message_;
};

class SdlAudioOutput final : public AudioOutputBackend {
 public:
  explicit SdlAudioOutput(AudioRx& receiver) : receiver_(receiver) {}

  ~SdlAudioOutput() override {
    started_.store(false, std::memory_order_release);
    if (device_ != 0) {
      SDL_PauseAudioDevice(device_, 1);
      SDL_CloseAudioDevice(device_);
      device_ = 0;
    }
    if (audio_subsystem_initialized_) {
      SDL_QuitSubSystem(SDL_INIT_AUDIO);
      audio_subsystem_initialized_ = false;
    }
  }

  bool isStarted() const noexcept override {
    return started_.load(std::memory_order_acquire);
  }

  void setOutputMuted(bool muted) noexcept override {
    history_output_mute_.setUserMuted(muted);
  }

  void setHistoryPlaybackOwnsOutput(bool owns_output) noexcept override {
    history_output_mute_.setHistoryPlaybackOwnsOutput(owns_output);
  }

  bool startPlayback() noexcept override {
    try {
      std::lock_guard<std::mutex> lifecycle_lock(lifecycle_mutex_);
      if (started_.load(std::memory_order_acquire)) {
        return true;
      }

      clearError();
      if (!audio_subsystem_initialized_) {
        ensureSdlMainReady();
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
          setError(kSdlAudioInitFailed,
                   sdlError("SDL_InitSubSystem(audio) failed"));
          return false;
        }
        audio_subsystem_initialized_ = true;
      }

      if (device_ == 0) {
        SDL_AudioSpec desired{};
        desired.freq = static_cast<int>(AudioRx::kSampleRate);
        desired.format = AUDIO_S16SYS;
        desired.channels = 1;
        desired.samples = kCallbackSamples;
        desired.callback = playbackCallback;
        desired.userdata = this;

        SDL_AudioSpec obtained{};
        device_ = SDL_OpenAudioDevice(nullptr, SDL_FALSE, &desired, &obtained, 0);
        if (device_ == 0) {
          setError(kPlaybackDeviceOpenFailed,
                   sdlError("Could not open the default playback device"));
          return false;
        }
        if (!hasRequiredFormat(obtained)) {
          const std::string message =
              "The default playback device did not accept 48 kHz mono signed-16 PCM (" +
              describeFormat(obtained) + ")";
          SDL_CloseAudioDevice(device_);
          device_ = 0;
          setError(kPlaybackFormatUnsupported, message);
          return false;
        }
      }

      started_.store(true, std::memory_order_release);
      SDL_PauseAudioDevice(device_, 0);
      return true;
    } catch (const std::exception& error) {
      try {
        setError(kPlaybackStartFailed,
                 std::string("Could not start SDL playback: ") + error.what());
      } catch (...) {
        error_code_.store(kPlaybackStartFailed, std::memory_order_release);
      }
      return false;
    } catch (...) {
      error_code_.store(kPlaybackStartFailed, std::memory_order_release);
      return false;
    }
  }

  int errorCode() const noexcept override {
    return error_code_.load(std::memory_order_acquire);
  }

  std::string errorMessage() const override {
    const int code = errorCode();
    if (code == kNoAudioError) {
      return "No audio error";
    }
    return storedErrorMessage(code, "Playback audio backend error");
  }

 private:
  static void playbackCallback(void* userdata, Uint8* stream, int length) {
    if (userdata == nullptr || stream == nullptr || length <= 0) {
      return;
    }

    auto* output = static_cast<SdlAudioOutput*>(userdata);
    const size_t sample_count = static_cast<size_t>(length) / sizeof(int16_t);
    auto* samples = reinterpret_cast<int16_t*>(stream);
    output->receiver_.renderPcm(samples, sample_count);
    output->history_output_mute_.muteLivePcm(samples, sample_count);
    if ((length % static_cast<int>(sizeof(int16_t))) != 0) {
      stream[length - 1] = 0;
    }
  }

  void clearError() noexcept {
    error_code_.store(kNoAudioError, std::memory_order_release);
    try {
      std::lock_guard<std::mutex> lock(error_mutex_);
      error_message_.clear();
    } catch (...) {
    }
  }

  void setError(int code, const std::string& message) noexcept {
    error_code_.store(code, std::memory_order_release);
    try {
      std::lock_guard<std::mutex> lock(error_mutex_);
      error_message_ = message;
    } catch (...) {
    }
  }

  std::string storedErrorMessage(int code, const char* fallback) const {
    std::lock_guard<std::mutex> lock(error_mutex_);
    if (error_code_.load(std::memory_order_acquire) == code &&
        !error_message_.empty()) {
      return error_message_;
    }
    return fallback;
  }

  AudioRx& receiver_;
  AudioOutputMute history_output_mute_;
  SDL_AudioDeviceID device_ = 0;
  bool audio_subsystem_initialized_ = false;
  std::atomic<bool> started_{false};
  std::mutex lifecycle_mutex_;
  std::atomic<int> error_code_{kNoAudioError};
  mutable std::mutex error_mutex_;
  std::string error_message_;
};

}  // namespace

std::unique_ptr<AudioInputBackend> createAudioInputBackend(AudioTx& transmitter) {
  return std::make_unique<SdlAudioInput>(transmitter);
}

std::unique_ptr<AudioOutputBackend> createAudioOutputBackend(AudioRx& receiver) {
  return std::make_unique<SdlAudioOutput>(receiver);
}
