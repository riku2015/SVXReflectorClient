#pragma once

#include <chrono>
#include <cstddef>
#include <limits>

class AutoReconnectBackoff final {
 public:
  using Clock = std::chrono::steady_clock;
  using TimePoint = Clock::time_point;

  TimePoint scheduleAfterFailure(TimePoint now) noexcept {
    const auto delay = scheduled_retry_count_ < 2
                           ? std::chrono::milliseconds(2500)
                           : std::chrono::seconds(10);
    if (scheduled_retry_count_ < 2) {
      ++scheduled_retry_count_;
    }
    due_at_ = now + delay;
    scheduled_ = true;
    return due_at_;
  }

  bool consumeIfDue(TimePoint now) noexcept {
    if (!scheduled_ || now < due_at_) {
      return false;
    }
    scheduled_ = false;
    return true;
  }

  bool scheduled() const noexcept { return scheduled_; }
  TimePoint dueAt() const noexcept { return due_at_; }
  int secondsRemaining(TimePoint now) const noexcept {
    if (!scheduled_ || now >= due_at_) return -1;
    const auto seconds = std::chrono::ceil<std::chrono::seconds>(due_at_ - now).count();
    return seconds > std::numeric_limits<int>::max()
               ? std::numeric_limits<int>::max()
               : static_cast<int>(seconds);
  }

  void resetAfterConnection() noexcept {
    scheduled_retry_count_ = 0;
    scheduled_ = false;
  }

  void cancel() noexcept { resetAfterConnection(); }

 private:
  std::size_t scheduled_retry_count_ = 0;
  TimePoint due_at_{};
  bool scheduled_ = false;
};
