#pragma once

#include <array>
#include <chrono>
#include <cstddef>

// Schedules the local PTT cue during the final warning window of an active
// TX timer. The deadline is the exact monotonic deadline owned by
// TxSafetyTimer, so the warning follows the timer selected by the current
// transmit mode without duplicating or changing the limit.
class TxTimerWarning final {
 public:
  using Clock = std::chrono::steady_clock;
  using TimePoint = Clock::time_point;

  static constexpr int kWindowSeconds = 10;
  static constexpr int kIntervalSeconds = 2;
  static constexpr std::array<int, 5> kCueSeconds{10, 8, 6, 4, 2};

  void reset() noexcept {
    active_ = false;
    started_at_ = TimePoint{};
    deadline_ = TimePoint{};
    armed_.fill(false);
    emitted_.fill(false);
  }

  void start(TimePoint started_at, TimePoint deadline) noexcept {
    started_at_ = started_at;
    deadline_ = deadline;
    active_ = deadline > started_at;
    emitted_.fill(false);
    rearm();
  }

  // A limit change may only shorten the current deadline. Already emitted
  // cue positions stay emitted so a shortened limit cannot replay them.
  void updateDeadline(TimePoint started_at, TimePoint deadline) noexcept {
    if (!active_ || started_at != started_at_) {
      return;
    }
    deadline_ = deadline;
    if (deadline_ <= started_at_) {
      active_ = false;
      return;
    }
    rearm();
  }

  bool active() const noexcept { return active_; }

  // Returns the cue position in whole seconds before the deadline (10, 8, 6,
  // 4 or 2), or 0 when no cue is due. A delayed call reports at most one cue
  // and marks every crossed position as emitted, so missed cues are not
  // replayed as a backlog. Positions equal to or longer than the active limit
  // are not armed; a very short timer therefore never cues at its start.
  int poll(TimePoint now) noexcept {
    if (!active_ || now >= deadline_) {
      return 0;
    }
    int due = 0;
    for (std::size_t i = 0; i < kCueSeconds.size(); ++i) {
      if (!armed_[i]) {
        continue;
      }
      if (now < deadline_ - std::chrono::seconds(kCueSeconds[i])) {
        continue;
      }
      if (!emitted_[i]) {
        due = kCueSeconds[i];
      }
      emitted_[i] = true;
    }
    return due;
  }

 private:
  void rearm() noexcept {
    const auto duration = deadline_ - started_at_;
    for (std::size_t i = 0; i < kCueSeconds.size(); ++i) {
      armed_[i] = std::chrono::seconds(kCueSeconds[i]) < duration;
    }
  }

  TimePoint started_at_{};
  TimePoint deadline_{};
  std::array<bool, kCueSeconds.size()> armed_{};
  std::array<bool, kCueSeconds.size()> emitted_{};
  bool active_ = false;
};