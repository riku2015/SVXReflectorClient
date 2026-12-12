#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace voice_history {
inline constexpr int kMinLimitMb = 10;
inline constexpr int kMaxLimitMb = 2000;
inline constexpr int kDefaultLimitMb = 100;

enum class PlaybackState { Stopped, Playing, Paused };
struct Entry {
  std::string id, callsign, endpoint;
  std::int64_t started_unix_ms = 0, duration_ms = 0;
  std::uint64_t bytes = 0;
  bool outgoing = false, interrupted = false;
};
struct Snapshot {
  std::vector<Entry> entries;
  std::string current_id, error;
  PlaybackState playback = PlaybackState::Stopped;
  double speed = 1.0;
  std::uint64_t used_bytes = 0, revision = 0;
  int limit_mb = kDefaultLimitMb;
};
class Service {
 public:
  virtual ~Service() = default;
  virtual void beginTurn(const std::string& callsign, const std::string& endpoint, bool outgoing) = 0;
  virtual void appendPacket(const std::uint8_t* data, std::size_t size, bool outgoing) = 0;
  virtual void endTurn(bool outgoing, bool interrupted = false) = 0;
  virtual void updateTurnCallsign(const std::string&, bool) {}
  virtual void setRecordingEnabled(bool) {}
  virtual void setOutputMuted(bool) {}
  virtual void setLimitMb(int) = 0;
  virtual void clear() = 0;
  virtual void play(const std::string& id = {}) = 0;
  virtual void playLatest() = 0;
  virtual void pause() = 0;
  virtual void stop() = 0;
  virtual void setSpeed(double) = 0;
  virtual void setLiveActivity(bool receiving, bool transmitting) = 0;
  virtual Snapshot snapshot() const = 0;
  virtual std::uint64_t changeRevision() const { return snapshot().revision; }
  virtual bool playbackOwnsOutput() const { return snapshot().playback != PlaybackState::Stopped; }
};
std::unique_ptr<Service> createService(const std::string& directory, int limit_mb = kDefaultLimitMb);
}
