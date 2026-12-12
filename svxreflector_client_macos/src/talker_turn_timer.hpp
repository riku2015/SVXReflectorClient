#pragma once

#include <chrono>

namespace talker_turn {

// Tracks how long the current remote talker has held the reflector channel so
// the desktop PTT area can show the elapsed seconds of the busy turn. The
// clock starts when a remote talker starts, resets when the talker changes, the
// turn ends, or the connection drops, and is reported as whole seconds. It is
// presentation-only: it never touches PTT/TX state or the protocol.
class Timer {
 public:
  using Clock = std::chrono::steady_clock;
  using TimePoint = Clock::time_point;

  // A (possibly new) remote talker started; (re)start the clock from now.
  // same_talker indicates if the same talker sent a duplicate TalkerStart.
  void onTalkerStart(TimePoint now, bool same_talker = false) {
    if (same_talker && running_) {
      return;
    }
    start_ = now;
    running_ = true;
  }

  // The active turn ended (TalkerStop, own transmit, or a non-remote start).
  void onTalkerStop() { running_ = false; }

  // The connection dropped; forget any in-progress turn.
  void onConnectionDropped() { running_ = false; }

  // Starts the clock if it is not already running. Used when a turn is already
  // in progress as the client connects and no TalkerStart is replayed.
  void ensureRunning(TimePoint now) {
    if (!running_) {
      start_ = now;
      running_ = true;
    }
  }

  bool running() const { return running_; }

  // Elapsed whole seconds since the current turn started, or -1 when no turn
  // is being timed.
  int elapsedSeconds(TimePoint now) const {
    if (!running_) {
      return -1;
    }
    return static_cast<int>(
        std::chrono::duration_cast<std::chrono::seconds>(now - start_).count());
  }

 private:
  TimePoint start_{};
  bool running_ = false;
};

}  // namespace talker_turn
