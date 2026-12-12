#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>

class AudioOutputMute {
 public:
  void setHistoryPlaybackOwnsOutput(bool owns_output) noexcept {
    history_playback_owns_output_.store(owns_output, std::memory_order_release);
  }

  void setUserMuted(bool muted) noexcept {
    user_muted_.store(muted, std::memory_order_release);
  }

  bool isMuted() const noexcept {
    return user_muted_.load(std::memory_order_acquire) ||
           historyPlaybackOwnsOutput();
  }

  bool historyPlaybackOwnsOutput() const noexcept {
    return history_playback_owns_output_.load(std::memory_order_acquire);
  }

  void muteLivePcm(int16_t* samples, std::size_t count) const noexcept {
    if (samples != nullptr && isMuted()) {
      std::fill_n(samples, count, int16_t{0});
    }
  }

 private:
  std::atomic<bool> user_muted_{false};
  std::atomic<bool> history_playback_owns_output_{false};
};
