#pragma once

#include <chrono>

class HistoryUsageRefreshPolicy {
 public:
  using Clock = std::chrono::steady_clock;
  using TimePoint = Clock::time_point;
  static constexpr auto kActiveInterval = std::chrono::seconds(1);
  static constexpr auto kIdleInterval = std::chrono::seconds(60);

  explicit HistoryUsageRefreshPolicy(TimePoint now) : last_refresh_(now) {}

  bool due(TimePoint now, bool recording_active) const {
    return now - last_refresh_ >=
           (recording_active ? kActiveInterval : kIdleInterval);
  }

  Clock::duration waitUntilDue(TimePoint now, bool recording_active) const {
    const auto deadline = last_refresh_ +
        (recording_active ? kActiveInterval : kIdleInterval);
    return now >= deadline ? Clock::duration::zero() : deadline - now;
  }

  void refreshed(TimePoint now) { last_refresh_ = now; }

 private:
  TimePoint last_refresh_;
};
