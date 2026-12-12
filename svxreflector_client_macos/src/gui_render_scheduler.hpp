#pragma once

#include <chrono>

class GuiRenderScheduler {
 public:
  using Clock = std::chrono::steady_clock;
  using TimePoint = Clock::time_point;

  static constexpr auto kActiveInterval = std::chrono::milliseconds(16);
  static constexpr auto kIdleInterval = std::chrono::milliseconds(100);

  bool due(TimePoint now, bool active, bool immediate = false) {
    if (!initialized_ || active != active_) {
      initialized_ = true;
      active_ = active;
      next_ = now;
    }
    if (!immediate && now < next_) return false;
    next_ = now + (active ? kActiveInterval : kIdleInterval);
    return true;
  }

 private:
  bool initialized_ = false;
  bool active_ = false;
  TimePoint next_{};
};
