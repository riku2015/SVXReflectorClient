#include "voice_history_player.hpp"
#include "voice_history_reader.hpp"
#include "history_tempo.hpp"
#include "voice_history_playback_progress.hpp"
#include "voice_history_output_pcm.hpp"

#include <SDL.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace voice_history_detail {
namespace {
constexpr SDL_AudioFormat kFormat = AUDIO_S16SYS;
constexpr int kSampleRate = 48000;
constexpr std::size_t kChunkSamples = 4800;
constexpr Uint32 kMaxQueuedBytes = 19200;

class WindowsPlayer final : public Player {
 public:
  ~WindowsPlayer() override { stop(); }

  bool open(const std::string& path, double rate, std::function<void()> done,
            std::string& error) override {
    std::lock_guard<std::mutex> operation(operation_);
    shutdown();
    if (!tempo_.validSpeed(rate)) {
      error = "Unsupported playback speed";
      return false;
    }
    if (!reader_.open(path, error)) {
      reader_ = OggOpusReader{};
      std::lock_guard<std::mutex> lock(mutex_);
      last_error_ = error;
      return false;
    }
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
      error = std::string("SDL audio initialization failed: ") + SDL_GetError();
      reader_ = OggOpusReader{};
      return false;
    }
    owns_audio_subsystem_ = true;
    SDL_AudioSpec desired{};
    desired.freq = kSampleRate;
    desired.format = kFormat;
    desired.channels = 1;
    desired.samples = 2048;
    device_ = SDL_OpenAudioDevice(nullptr, 0, &desired, &obtained_, 0);
    if (device_ == 0 || obtained_.freq != kSampleRate || obtained_.format != kFormat ||
        obtained_.channels != 1) {
      error = std::string("SDL history playback device unavailable: ") + SDL_GetError();
      shutdown();
      return false;
    }
    {
      std::lock_guard<std::mutex> lock(mutex_);
      speed_ = rate;
      callback_ = std::move(done);
      last_error_.clear();
      stopping_ = false;
      paused_ = false;
      finished_ = false;
      eos_ = false;
      queued_frames_ = 0;
      terminal_notified_ = false;
      output_progress_.reset();
    }
    SDL_PauseAudioDevice(device_, 0);
    try {
      worker_ = std::thread(&WindowsPlayer::run, this);
    } catch (...) {
      error = "Cannot start history playback worker";
      shutdown();
      return false;
    }
    return true;
  }

  void resume() override {
    std::lock_guard<std::mutex> operation(operation_);
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (stopping_ || device_ == 0) return;
      paused_ = false;
    }
    SDL_PauseAudioDevice(device_, 0);
    cv_.notify_all();
  }

  void pause() override {
    std::lock_guard<std::mutex> operation(operation_);
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (stopping_ || device_ == 0) return;
      paused_ = true;
    }
    SDL_PauseAudioDevice(device_, 1);
    cv_.notify_all();
  }

  void stop() override {
    std::lock_guard<std::mutex> operation(operation_);
    shutdown();
    std::lock_guard<std::mutex> lock(mutex_);
    callback_ = {};
    last_error_.clear();
    finished_ = false;
    paused_ = false;
    eos_ = false;
  }

  bool setSpeed(double rate) override {
    if (!tempo_.validSpeed(rate)) return false;
    std::lock_guard<std::mutex> lock(mutex_);
    speed_ = rate;
    cv_.notify_all();
    return true;
  }

  void setOutputMuted(bool muted) override {
    output_muted_.store(muted, std::memory_order_release);
  }

  bool pollFinished() override {
    std::lock_guard<std::mutex> lock(mutex_);
    if (finished_) {
      finished_ = false;
      return true;
    }
    return false;
  }

  std::string error() const override {
    std::lock_guard<std::mutex> lock(mutex_);
    return last_error_;
  }

 private:
  void shutdown() {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      stopping_ = true;
      cv_.notify_all();
    }
    if (device_ != 0) {
      SDL_PauseAudioDevice(device_, 1);
      SDL_ClearQueuedAudio(device_);
    }
    if (worker_.joinable()) worker_.join();
    pending_pcm_.clear();
    pending_offset_ = 0;
    reader_ = OggOpusReader{};
    if (device_ != 0) {
      SDL_CloseAudioDevice(device_);
      device_ = 0;
    }
    if (owns_audio_subsystem_) {
      SDL_QuitSubSystem(SDL_INIT_AUDIO);
      owns_audio_subsystem_ = false;
    }
  }

  bool isPaused() {
    std::lock_guard<std::mutex> lock(mutex_);
    return paused_;
  }

  bool isStopping() {
    std::lock_guard<std::mutex> lock(mutex_);
    return stopping_;
  }

  bool waitUntilResumed() {
    std::unique_lock<std::mutex> lock(mutex_);
    if (stopping_) return false;
    if (paused_) {
      output_progress_.reset();
      cv_.wait(lock, [this] { return stopping_ || !paused_; });
      output_progress_.reset();
    }
    return !stopping_;
  }

  double requestedSpeed() {
    std::lock_guard<std::mutex> lock(mutex_);
    return speed_;
  }

  void fail(const std::string& message) {
    std::function<void()> done;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (stopping_ || terminal_notified_) return;
      last_error_ = message;
      stopping_ = true;
      terminal_notified_ = true;
      done = std::move(callback_);
      cv_.notify_all();
    }
    if (done) done();
  }

  std::uint64_t consumedFrames() const {
    const auto queued = static_cast<std::uint64_t>(SDL_GetQueuedAudioSize(device_) / sizeof(std::int16_t));
    return queued_frames_ > queued ? queued_frames_ - queued : 0;
  }

  bool queuePending() {
    if (pending_offset_ >= pending_pcm_.size()) return true;
    while (SDL_GetQueuedAudioSize(device_) > kMaxQueuedBytes) {
      if (isPaused()) output_progress_.update(SDL_GetQueuedAudioSize(device_), false,
                                              PlaybackProgress::Clock::now());
      if (!waitUntilResumed()) return false;
      const auto consumed = consumedFrames();
      if (output_progress_.update(consumed, !isPaused(),
                                  PlaybackProgress::Clock::now())) {
        fail("History output queue made no progress for 5000 ms");
        return false;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    const auto count = pending_pcm_.size() - pending_offset_;
    const auto bytes = static_cast<Uint32>(count * sizeof(std::int16_t));
    std::vector<std::int16_t> muted_chunk;
    const auto* queue_data = historyOutputPcm(
        pending_pcm_.data() + pending_offset_, count,
        output_muted_.load(std::memory_order_acquire), muted_chunk);
    if (SDL_QueueAudio(device_, queue_data, bytes) != 0) {
      fail(std::string("SDL_QueueAudio failed: ") + SDL_GetError());
      return false;
    }
    queued_frames_ += count;
    pending_offset_ = pending_pcm_.size();
    pending_pcm_.clear();
    pending_offset_ = 0;
    return true;
  }

  void run() {
    struct TempoCleanup {
      TempoProcessor& processor;
      ~TempoCleanup() { processor.stop(); }
    } cleanup{tempo_};
    tempo_.reset();
    double applied_speed = requestedSpeed();
    if (!tempo_.setSpeed(applied_speed)) {
      fail("Cannot set history tempo");
      return;
    }
    std::vector<std::int16_t> decoded;
    for (;;) {
      if (!waitUntilResumed()) return;
      const double requested = requestedSpeed();
      if (requested != applied_speed) {
        if (!tempo_.setSpeed(requested)) {
          fail("Cannot update history tempo");
          return;
        }
        applied_speed = requested;
      }

      if (pending_offset_ < pending_pcm_.size()) {
        if (!queuePending()) return;
        continue;
      }

      const auto available = tempo_.available();
      if (available != 0) {
        pending_pcm_.resize(std::min<std::size_t>(available, kChunkSamples));
        const auto count = tempo_.read(pending_pcm_.data(), pending_pcm_.size());
        pending_pcm_.resize(count);
        pending_offset_ = 0;
        if (count != 0) continue;
      }

      if (!eos_) {
        decoded.clear();
        bool end = false;
        std::string reader_error;
        if (!reader_.read(decoded, kChunkSamples, end, reader_error)) {
          fail(reader_error);
          return;
        }
        eos_ = end;
        if (!decoded.empty() && !tempo_.push(decoded.data(), decoded.size())) {
          fail("History tempo input buffer overflow");
          return;
        }
        if (eos_ && !tempo_.finish()) {
          fail("Cannot finish history tempo stream");
          return;
        }
        continue;
      }

      // The DSP has been finished and fully drained before SDL's queue tail starts.
      const auto queued_bytes = SDL_GetQueuedAudioSize(device_);
      if (queued_bytes != 0) {
        if (output_progress_.update(consumedFrames(), !isPaused(),
                                    PlaybackProgress::Clock::now())) {
          fail("History output drain made no progress for 5000 ms");
          return;
        }
        std::unique_lock<std::mutex> lock(mutex_);
        if (paused_) {
          output_progress_.update(consumedFrames(), false, PlaybackProgress::Clock::now());
          cv_.wait(lock, [this] { return stopping_ || !paused_; });
        }
        else cv_.wait_for(lock, std::chrono::milliseconds(10),
                          [this] { return stopping_ || paused_; });
        if (stopping_) return;
        continue;
      }

      std::function<void()> done;
      {
        std::unique_lock<std::mutex> lock(mutex_);
        if (stopping_) return;
        if (paused_) {
          cv_.wait(lock, [this] { return stopping_ || !paused_; });
          if (stopping_) return;
          continue;
        }
        if (queued_frames_ == 0) {
          finished_ = true;
          stopping_ = true;
          done = std::move(callback_);
          lock.unlock();
          if (done) done();
          return;
        }
        const auto output_period = std::chrono::duration<double>(
            static_cast<double>(obtained_.samples) / obtained_.freq);
        const auto tail = std::chrono::duration_cast<std::chrono::milliseconds>(
            output_period * 2 + std::chrono::milliseconds(25));
        cv_.wait_for(lock, tail, [this] { return stopping_ || paused_; });
        if (stopping_) return;
        if (paused_) continue;
        finished_ = true;
        stopping_ = true;
        done = std::move(callback_);
      }
      if (done) done();
      return;
    }
  }

  mutable std::mutex mutex_;
  std::mutex operation_;
  std::condition_variable cv_;
  OggOpusReader reader_;
  TempoProcessor tempo_;
  std::vector<std::int16_t> pending_pcm_;
  std::uint64_t queued_frames_ = 0;
  PlaybackProgress output_progress_;
  std::size_t pending_offset_ = 0;
  std::thread worker_;
  SDL_AudioDeviceID device_ = 0;
  SDL_AudioSpec obtained_{};
  bool owns_audio_subsystem_ = false;
  bool stopping_ = true;
  bool paused_ = false;
  bool finished_ = false;
  bool eos_ = false;
  bool terminal_notified_ = false;
  double speed_ = 1.0;
  std::string last_error_;
  std::function<void()> callback_;
  std::atomic<bool> output_muted_{false};
};
}  // namespace

std::unique_ptr<Player> createPlayer() { return std::make_unique<WindowsPlayer>(); }
}  // namespace voice_history_detail
