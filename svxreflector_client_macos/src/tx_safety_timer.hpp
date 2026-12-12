#pragma once

#include <algorithm>
#include <chrono>

class TxSafetyTimer final {
 public:
  using Clock = std::chrono::steady_clock;
  using TimePoint = Clock::time_point;

  static constexpr int kDefaultPttLockTimerSeconds = 60;
  static constexpr int kDefaultTxTimerSeconds = 61;

  static constexpr int clampPttLockSeconds(int seconds) noexcept {
    return seconds < 1 ? 1 : (seconds > 60 ? 60 : seconds);
  }

  static constexpr int clampTxSeconds(int seconds) noexcept {
    return seconds < 1 ? 1 : (seconds > 300 ? 300 : seconds);
  }

  void start(TimePoint now, int ptt_lock_seconds, int tx_seconds,
             bool use_ptt_lock_timer) noexcept {
    if (active_) {
      updateLimits(ptt_lock_seconds, tx_seconds, use_ptt_lock_timer);
      return;
    }
    started_at_ = now;
    ptt_lock_seconds_ = clampPttLockSeconds(ptt_lock_seconds);
    tx_seconds_ = clampTxSeconds(tx_seconds);
    use_ptt_lock_timer_ = use_ptt_lock_timer;
    deadline_ = started_at_ + std::chrono::seconds(activeLimitSeconds());
    active_ = true;
  }

  void updateLimits(int ptt_lock_seconds, int tx_seconds,
                    bool use_ptt_lock_timer) noexcept {
    ptt_lock_seconds_ = clampPttLockSeconds(ptt_lock_seconds);
    tx_seconds_ = clampTxSeconds(tx_seconds);
    use_ptt_lock_timer_ = use_ptt_lock_timer;
    if (active_) {
      const TimePoint candidate =
          started_at_ + std::chrono::seconds(activeLimitSeconds());
      deadline_ = std::min(deadline_, candidate);
    }
  }

  bool active() const noexcept { return active_; }

  bool expired(TimePoint now) const noexcept {
    return active_ && now >= deadline_;
  }

  int remainingSeconds(TimePoint now) const noexcept {
    if (!active_) {
      return -1;
    }
    if (now >= deadline_) {
      return 0;
    }
    const auto remaining = deadline_ - now;
    auto seconds = std::chrono::duration_cast<std::chrono::seconds>(remaining);
    if (seconds < remaining) {
      seconds += std::chrono::seconds(1);
    }
    return static_cast<int>(seconds.count());
  }

  TimePoint startedAt() const noexcept { return started_at_; }
  TimePoint pttLockDeadline() const noexcept {
    return started_at_ + std::chrono::seconds(ptt_lock_seconds_);
  }
  TimePoint txLimitDeadline() const noexcept {
    return started_at_ + std::chrono::seconds(tx_seconds_);
  }
  TimePoint deadline() const noexcept { return deadline_; }
  bool usesPttLockTimer() const noexcept { return use_ptt_lock_timer_; }

  void stop() noexcept { active_ = false; }

 private:
  int activeLimitSeconds() const noexcept {
    return use_ptt_lock_timer_ ? ptt_lock_seconds_ : tx_seconds_;
  }

  TimePoint started_at_{};
  TimePoint deadline_{};
  int ptt_lock_seconds_ = kDefaultPttLockTimerSeconds;
  int tx_seconds_ = kDefaultTxTimerSeconds;
  bool use_ptt_lock_timer_ = false;
  bool active_ = false;
};
