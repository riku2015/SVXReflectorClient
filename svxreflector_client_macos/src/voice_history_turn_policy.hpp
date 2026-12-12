#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>

namespace voice_history {

struct TurnTransition {
  bool end_current = false;
  bool begin_next = false;
  bool outgoing = false;
  bool interrupted = false;
  bool update_callsign = false;
  std::string callsign;
};

class TurnPolicy {
 public:
  explicit TurnPolicy(std::int64_t idle_fallback_ms = 1000,
                      std::int64_t tail_drain_ms = 250)
      : idle_fallback_ms_(idle_fallback_ms), tail_drain_ms_(tail_drain_ms) {}

  TurnTransition onTalkerStart(const std::string& callsign) {
    if (recording_ && outgoing_ && callsign == callsign_) return {};
    if (recording_ && isUnknown(callsign_) && !stop_seen_ && isKnown(callsign)) {
      callsign_ = callsign;
      TurnTransition transition;
      transition.update_callsign = true;
      transition.callsign = callsign;
      transition.outgoing = outgoing_;
      return transition;
    }
    TurnTransition transition;
    if (recording_ && !outgoing_) transition.end_current = true;
    if (recording_ && outgoing_) {
      pending_callsign_ = callsign;
      return transition;
    }
    recording_ = false;
    stop_seen_ = false;
    pending_callsign_ = callsign;
    return transition;
  }

  TurnTransition onTalkerStop(const std::string& callsign, std::int64_t now_ms) {
    if ((!recording_ && pending_callsign_ != callsign) ||
        (recording_ && !isUnknown(callsign_) && callsign_ != callsign)) {
      return {};
    }
    TurnTransition transition;
    if (recording_ && isUnknown(callsign_) && isKnown(callsign)) {
      callsign_ = callsign;
      transition.update_callsign = true;
      transition.callsign = callsign;
      transition.outgoing = outgoing_;
    }
    stop_seen_ = true;
    close_at_ms_ = now_ms + tail_drain_ms_;
    return transition;
  }

  TurnTransition onUdpFlush(std::int64_t now_ms) {
    if (!recording_) return {};
    stop_seen_ = true;
    close_at_ms_ = now_ms + tail_drain_ms_;
    return {};
  }

  TurnTransition onAudioPacket(const std::string& observed_callsign,
                               std::int64_t now_ms) {
    TurnTransition transition;
    std::string packet_callsign = observed_callsign.empty() ? "(unknown)" : observed_callsign;
    if (!pending_callsign_.empty() && !recording_) {
      packet_callsign = pending_callsign_;
      pending_callsign_.clear();
    }
    if (recording_ && !outgoing_ && packet_callsign != "(unknown)" &&
        callsign_ != "(unknown)" && packet_callsign != callsign_) {
      transition.end_current = true;
      recording_ = false;
      stop_seen_ = false;
    }
    if (!recording_) {
      transition.begin_next = true;
      transition.callsign = packet_callsign;
      transition.outgoing = false;
      callsign_ = packet_callsign;
      outgoing_ = false;
      recording_ = true;
    }
    last_packet_ms_ = now_ms;
    if (stop_seen_) close_at_ms_ = now_ms + tail_drain_ms_;
    return transition;
  }

  TurnTransition beginOutgoing(const std::string& callsign) {
    TurnTransition transition;
    transition.end_current = recording_;
    transition.begin_next = true;
    transition.outgoing = true;
    transition.callsign = callsign;
    transition.interrupted = transition.end_current;
    callsign_ = callsign;
    outgoing_ = true;
    recording_ = true;
    stop_seen_ = false;
    pending_callsign_.clear();
    return transition;
  }

  TurnTransition endOutgoing(bool interrupted) {
    if (!recording_ || !outgoing_) return {};
    TurnTransition transition;
    transition.end_current = true;
    transition.outgoing = true;
    transition.interrupted = interrupted;
    recording_ = false;
    outgoing_ = false;
    stop_seen_ = false;
    return transition;
  }

  TurnTransition pollIdle(std::int64_t now_ms) {
    if (!recording_ || outgoing_) return {};
    const bool tail_elapsed = stop_seen_ && now_ms >= close_at_ms_;
    const bool idle_elapsed = now_ms - last_packet_ms_ >= idle_fallback_ms_;
    if (!tail_elapsed && !idle_elapsed) return {};
    TurnTransition transition;
    transition.end_current = true;
    recording_ = false;
    outgoing_ = false;
    stop_seen_ = false;
    return transition;
  }

  TurnTransition finish(bool interrupted) {
    if (!recording_) return {};
    TurnTransition transition;
    transition.end_current = true;
    transition.outgoing = outgoing_;
    transition.interrupted = interrupted;
    recording_ = false;
    outgoing_ = false;
    stop_seen_ = false;
    pending_callsign_.clear();
    return transition;
  }

  bool recording() const { return recording_; }
  bool outgoing() const { return outgoing_; }
  const std::string& callsign() const { return callsign_; }

 private:
  static bool isUnknown(const std::string& callsign) {
    return callsign.empty() || callsign == "(unknown)" || callsign == "(unknown callsign)";
  }
  static bool isKnown(const std::string& callsign) { return !isUnknown(callsign); }

  std::int64_t idle_fallback_ms_;
  std::int64_t tail_drain_ms_;
  std::int64_t last_packet_ms_ = 0;
  std::int64_t close_at_ms_ = 0;
  bool recording_ = false;
  bool outgoing_ = false;
  bool stop_seen_ = false;
  std::string callsign_;
  std::string pending_callsign_;
};

}  // namespace voice_history
