#pragma once

#include <chrono>

class AudioHeaderGesture {
 public:
  using Clock = std::chrono::steady_clock;
  enum class Action { None, OpenSettings, ToggleMute };

  void begin(Clock::time_point now) noexcept {
    active_ = true;
    cancelled_ = false;
    fired_ = false;
    started_ = now;
  }

  void cancel() noexcept {
    active_ = false;
    cancelled_ = true;
  }

  Action update(bool inside, Clock::time_point now) noexcept {
    if (!active_) return Action::None;
    if (!inside) {
      cancel();
      return Action::None;
    }
    if (!fired_ && now - started_ >= std::chrono::milliseconds(500)) {
      fired_ = true;
      return Action::ToggleMute;
    }
    return Action::None;
  }

  Action release(bool inside, Clock::time_point now) noexcept {
    const Action elapsed = update(inside, now);
    const bool was_cancelled = cancelled_;
    const bool already_fired = fired_;
    active_ = false;
    if (elapsed == Action::ToggleMute) return elapsed;
    if (!was_cancelled && !already_fired && inside) return Action::OpenSettings;
    return Action::None;
  }

  bool active() const noexcept { return active_; }

 private:
  Clock::time_point started_{};
  bool active_ = false;
  bool cancelled_ = false;
  bool fired_ = false;
};
