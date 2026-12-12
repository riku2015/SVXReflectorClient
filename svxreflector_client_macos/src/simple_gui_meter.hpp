#pragma once

#include <algorithm>
#include <cmath>
#include <chrono>
#include <iomanip>
#include <sstream>
#include <string>

namespace simple_gui_meter {

inline constexpr float kFloorDbfs = -60.0f;
inline constexpr float kCeilingDbfs = 0.0f;
inline constexpr float kPositivePcmFullScaleDbfs = -0.00026507636f;
inline constexpr int kRefreshIntervalMs = 100;
inline constexpr int kPeakHoldMs = 2000;

inline float boundedDbfs(float dbfs) noexcept;

class PeakHold {
 public:
  using Clock = std::chrono::steady_clock;

  float update(float peak_dbfs, Clock::time_point now) noexcept {
    const float peak = boundedDbfs(peak_dbfs);
    if (!initialized_) {
      if (peak > kFloorDbfs) {
        held_peak_ = peak;
        expires_at_ = now + std::chrono::milliseconds(kPeakHoldMs);
        initialized_ = true;
      }
    } else if (peak > held_peak_) {
      held_peak_ = peak;
      expires_at_ = now + std::chrono::milliseconds(kPeakHoldMs);
    } else if (now >= expires_at_) {
      held_peak_ = peak;
      initialized_ = peak > kFloorDbfs;
      if (initialized_) {
        expires_at_ = now + std::chrono::milliseconds(kPeakHoldMs);
      }
    }
    return held_peak_;
  }

  void reset() noexcept {
    initialized_ = false;
    held_peak_ = kFloorDbfs;
    expires_at_ = Clock::time_point{};
  }

  bool isHolding(Clock::time_point now) const noexcept {
    return initialized_ && now < expires_at_;
  }

 private:
  float held_peak_ = kFloorDbfs;
  Clock::time_point expires_at_{};
  bool initialized_ = false;
};

struct Presentation {
  float rms_dbfs = kFloorDbfs;
  float peak_dbfs = kFloorDbfs;
  bool active = false;
};

class RxActivity {
 public:
  void onTalkerStart() noexcept {
    active_ = true;
    talker_known_ = true;
    fallback_allowed_ = false;
  }
  bool onAudioPacket() noexcept {
    if (active_ || !fallback_allowed_) return false;
    active_ = true;
    return true;
  }
  void onTalkerStop(bool matches_active_talker) noexcept {
    if (matches_active_talker || !talker_known_) {
      active_ = false;
      talker_known_ = false;
      fallback_allowed_ = false;
    }
  }
  bool active() const noexcept { return active_; }

 private:
  bool active_ = false;
  bool talker_known_ = false;
  bool fallback_allowed_ = true;
};

class PresentationPolicy {
 public:
  using Clock = PeakHold::Clock;

  Presentation update(float rms_dbfs, float peak_dbfs, bool source_active,
                      bool transmitting, Clock::time_point now) noexcept {
    if (mode_initialized_ && transmitting != transmitting_) {
      peak_hold_.reset();
    }
    mode_initialized_ = true;
    transmitting_ = transmitting;
    const float peak = peak_hold_.update(
        source_active ? peak_dbfs : kFloorDbfs, now);
    return {source_active ? boundedDbfs(rms_dbfs) : kFloorDbfs,
            peak, source_active || peak_hold_.isHolding(now)};
  }

  void onRxStart() noexcept {
    peak_hold_.reset();
    mode_initialized_ = true;
    transmitting_ = false;
  }

 private:
  PeakHold peak_hold_;
  bool mode_initialized_ = false;
  bool transmitting_ = false;
};

enum class Segment { Green, Yellow, Red };

inline Segment segmentAtPercent(float percent) noexcept {
  if (percent < 60.0f) return Segment::Green;
  if (percent < 80.0f) return Segment::Yellow;
  return Segment::Red;
}

inline int boundaryPixel(float percent, int width) noexcept {
  if (width <= 0) return 0;
  return static_cast<int>(std::lround(
      std::clamp(percent, 0.0f, 100.0f) * width / 100.0f));
}

inline constexpr int kSegmentCount = 10;
inline constexpr int kSegmentGap = 2;

inline int segmentWidth(int track_width, int segment_count = kSegmentCount,
                        int gap = kSegmentGap) noexcept {
  if (track_width <= 0 || segment_count <= 0 || gap < 0) return 0;
  const int available = track_width - gap * (segment_count - 1);
  return available > 0 ? available / segment_count : 0;
}

inline Segment segmentAtIndex(int index) noexcept {
  return index < 6 ? Segment::Green : index < 8 ? Segment::Yellow : Segment::Red;
}

inline int segmentOffset(int index, int segment_width,
                         int gap = kSegmentGap) noexcept {
  return index < 0 ? 0 : index * (segment_width + gap);
}

inline int segmentFillWidth(float percent, int index, int track_width,
                            int segment_count = kSegmentCount,
                            int gap = kSegmentGap) noexcept {
  const int width = segmentWidth(track_width, segment_count, gap);
  if (width <= 0 || index < 0 || index >= segment_count) return 0;
  const float scaled = std::clamp(percent, 0.0f, 100.0f) * segment_count / 100.0f;
  const float in_segment = std::clamp(scaled - index, 0.0f, 1.0f);
  return static_cast<int>(std::lround(in_segment * width));
}

inline float boundedDbfs(float dbfs) noexcept {
  if (std::isnan(dbfs)) {
    return kFloorDbfs;
  }
  return std::clamp(dbfs, kFloorDbfs, kCeilingDbfs);
}


inline int barWidth(float dbfs, int width) noexcept {
  if (width <= 0) {
    return 0;
  }
  const float normalized =
      (boundedDbfs(dbfs) - kFloorDbfs) / (kCeilingDbfs - kFloorDbfs);
  return static_cast<int>(std::lround(normalized * width));
}

inline int peakMarkerLeft(float dbfs, int track_width, int marker_width) noexcept {
  if (track_width <= 0 || marker_width <= 0) {
    return 0;
  }
  const int bounded_marker_width = std::min(marker_width, track_width);
  const int center = barWidth(dbfs, track_width);
  return std::clamp(center - bounded_marker_width / 2, 0,
                    track_width - bounded_marker_width);
}

inline std::string formatDbfs(float dbfs) {
  if (std::isnan(dbfs)) {
    return "--.-";
  }
  if (std::isinf(dbfs)) {
    return dbfs < 0.0f ? "-INF" : "+INF";
  }
  std::ostringstream text;
  text << std::fixed << std::setprecision(1);
  if (dbfs > 0.0f) {
    text << '+';
  }
  text << dbfs;
  return text.str();
}

inline bool isClipping(float peak_dbfs) noexcept {
  return peak_dbfs >= kPositivePcmFullScaleDbfs;
}

}  // namespace simple_gui_meter
