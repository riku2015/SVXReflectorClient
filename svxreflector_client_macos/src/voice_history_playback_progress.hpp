#pragma once

#include <chrono>
#include <cstdint>

namespace voice_history_detail {

class PlaybackProgress {
 public:
  using Clock = std::chrono::steady_clock;
  static constexpr auto kStallLimit = std::chrono::milliseconds(5000);

  void reset() { started_ = false; }
  bool update(std::uint64_t progress, bool active, Clock::time_point now = Clock::now()) {
    if (!active) {
      started_ = false;
      return false;
    }
    if (!started_ || progress != progress_) {
      progress_ = progress;
      changed_ = now;
      started_ = true;
      return false;
    }
    return now - changed_ >= kStallLimit;
  }

 private:
  std::uint64_t progress_ = 0;
  Clock::time_point changed_{};
  bool started_ = false;
};

}  // namespace voice_history_detail
