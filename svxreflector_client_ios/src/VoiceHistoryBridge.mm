#import "VoiceHistoryBridge.h"

#include "AudioRxBridge.h"
#include "voice_history.hpp"
#include "voice_history_turn_policy.hpp"
#include "LiveOutputPriorityPolicy.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>

struct SvxHistoryHandle {
  std::mutex mutex;
  std::unique_ptr<voice_history::Service> service;
  voice_history::TurnPolicy turns;
  uint64_t generation = 0;
  std::string endpoint;
  std::string sessionCallsign;
  bool txActive = false;
  bool userMuted = false;
  bool liveReceiving = false;
  bool liveTransmitting = false;
  bool recordingEnabled = true;
  std::string sessionError;
  uint64_t localRevision = 0;
};

namespace {
std::string quoteJson(const std::string& value) {
  std::ostringstream out;
  out << '"';
  for (unsigned char c : value) {
    switch (c) {
      case '"': out << "\\\""; break;
      case '\\': out << "\\\\"; break;
      case '\b': out << "\\b"; break;
      case '\f': out << "\\f"; break;
      case '\n': out << "\\n"; break;
      case '\r': out << "\\r"; break;
      case '\t': out << "\\t"; break;
      default:
        if (c < 0x20) {
          constexpr char hex[] = "0123456789abcdef";
          out << "\\u00" << hex[c >> 4] << hex[c & 0x0f];
        } else out << static_cast<char>(c);
    }
  }
  out << '"';
  return out.str();
}

bool valid(SvxHistoryHandle* h, uint64_t generation) {
  return h != nullptr && generation != 0 && generation == h->generation;
}

void setSessionError(SvxHistoryHandle* h, const std::string& error) {
  if (h->sessionError == error) return;
  h->sessionError = error;
  ++h->localRevision;
}

void clearSessionError(SvxHistoryHandle* h) {
  setSessionError(h, {});
}

void updateLiveOutputPriority(SvxHistoryHandle* h) {
  svx_audio_rx_set_output_suppressed(svx::ios::liveOutputSuppressed(
      h->userMuted, h->service->playbackOwnsOutput(), h->liveTransmitting));
}

void applyTransition(SvxHistoryHandle* h,
                     const voice_history::TurnTransition& transition) {
  if (transition.end_current) h->service->endTurn(transition.outgoing, transition.interrupted);
  if (transition.update_callsign)
    h->service->updateTurnCallsign(transition.callsign, transition.outgoing);
  if (transition.begin_next)
    h->service->beginTurn(transition.callsign, h->endpoint, transition.outgoing);
}
std::string snapshotJson(const voice_history::Snapshot& s,
                         bool recording,
                         const std::string& session_error) {
  std::ostringstream out;
  out << "{\"revision\":" << s.revision << ",\"entries\":[";
  for (size_t i = 0; i < s.entries.size(); ++i) {
    const auto& e = s.entries[i];
    if (i) out << ',';
    out << "{\"id\":" << quoteJson(e.id)
        << ",\"callsign\":" << quoteJson(e.callsign)
        << ",\"endpoint\":" << quoteJson(e.endpoint)
        << ",\"startedUnixMs\":" << e.started_unix_ms
        << ",\"durationMs\":" << e.duration_ms
        << ",\"bytes\":" << e.bytes
        << ",\"direction\":" << quoteJson(e.outgoing ? "tx" : "rx")
        << ",\"interrupted\":" << (e.interrupted ? "true" : "false") << '}';
  }
  out << "],\"currentId\":";
  if (s.current_id.empty()) out << "null";
  else out << quoteJson(s.current_id);
  const char* playback = "stopped";
  if (s.playback == voice_history::PlaybackState::Playing) playback = "playing";
  else if (s.playback == voice_history::PlaybackState::Paused) playback = "paused";
  out << ",\"playbackState\":" << quoteJson(playback)
      << ",\"speedPercent\":" << static_cast<int>(std::lround(s.speed * 100.0))
      << ",\"usedBytes\":" << s.used_bytes
      << ",\"quotaBytes\":" << static_cast<uint64_t>(s.limit_mb) * 1000000ULL
      << ",\"recordingEnabled\":" << (recording ? "true" : "false")
      << ",\"error\":";
  const std::string& error = session_error.empty() ? s.error : session_error;
  if (error.empty()) out << "null"; else out << quoteJson(error);
  out << '}';
  return out.str();
}
}

extern "C" SvxHistoryHandle *svx_history_create_with_output_muted(const char *path,
                                                                  int32_t limit_mb,
                                                                  bool recording_enabled,
                                                                  int32_t speed_percent,
                                                                  bool output_muted) {
  if (path == nullptr || *path == '\0') return nullptr;
  try {
    auto h = std::make_unique<SvxHistoryHandle>();
    h->recordingEnabled = recording_enabled;
    h->userMuted = output_muted;
    const auto history_path = (std::filesystem::path(path) / "history").string();
    h->service = voice_history::createService(history_path, std::clamp(limit_mb, 10, 2000));
    h->service->setRecordingEnabled(recording_enabled);
    h->service->setLimitMb(limit_mb);
    if (speed_percent == 75 || speed_percent == 100 || speed_percent == 150 || speed_percent == 200)
      h->service->setSpeed(static_cast<double>(speed_percent) / 100.0);
    return h.release();
  } catch (...) { return nullptr; }
}

extern "C" SvxHistoryHandle *svx_history_create(const char *path,
                                                  int32_t limit_mb,
                                                  bool recording_enabled,
                                                  int32_t speed_percent) {
  return svx_history_create_with_output_muted(path, limit_mb, recording_enabled,
                                              speed_percent, false);
}

extern "C" void svx_history_destroy(SvxHistoryHandle *h) { delete h; }

extern "C" uint64_t svx_history_change_revision(SvxHistoryHandle *h) {
  if (!h) return 0;
  std::lock_guard<std::mutex> lock(h->mutex);
  return h->service->changeRevision() + h->localRevision;
}

extern "C" size_t svx_history_snapshot_json(SvxHistoryHandle *h,
                                               char *output,
                                               size_t capacity) {
  if (!h) return 0;
  std::lock_guard<std::mutex> lock(h->mutex);
  try {
    const auto s = h->service->snapshot();
    updateLiveOutputPriority(h);
    const auto json = snapshotJson(s, h->recordingEnabled, h->sessionError);
    const size_t required = json.size() + 1;
    if (!output || capacity == 0 || capacity < required) return required;
    std::copy(json.begin(), json.end(), output);
    output[json.size()] = '\0';
    return required;
  } catch (...) { return 0; }
}

extern "C" void svx_history_play(SvxHistoryHandle *h, const char *id) {
  if (!h || !id) return;
  std::lock_guard<std::mutex> lock(h->mutex);
  if (h->liveTransmitting) return;
  if (!svx_audio_rx_prepare_history_playback()) {
    setSessionError(h, "Could not prepare output-only audio session for history playback");
    return;
  }
  clearSessionError(h);
  const auto s = h->service->snapshot();
  if (s.playback == voice_history::PlaybackState::Playing && s.current_id == id) return;
  if (s.playback == voice_history::PlaybackState::Paused && s.current_id == id) {
    h->service->play("");
  } else {
    h->service->play(id);
  }
  updateLiveOutputPriority(h);
}
extern "C" void svx_history_play_latest(SvxHistoryHandle *h) {
  if (!h) return;
  std::lock_guard<std::mutex> lock(h->mutex);
  if (h->liveTransmitting) return;
  if (!svx_audio_rx_prepare_history_playback()) {
    setSessionError(h, "Could not prepare output-only audio session for history playback");
    return;
  }
  clearSessionError(h);
  h->service->playLatest();
  updateLiveOutputPriority(h);
}
extern "C" void svx_history_pause(SvxHistoryHandle *h) {
  if (h) {
    std::lock_guard<std::mutex> lock(h->mutex);
    h->service->pause();
    updateLiveOutputPriority(h);
  }
}
extern "C" void svx_history_resume(SvxHistoryHandle *h) {
  if (!h) return;
  std::lock_guard<std::mutex> lock(h->mutex);
  if (h->liveTransmitting) return;
  const auto s = h->service->snapshot();
  if (s.playback != voice_history::PlaybackState::Paused) return;
  if (!svx_audio_rx_prepare_history_playback()) {
    setSessionError(h, "Could not prepare output-only audio session for history playback");
    return;
  }
  clearSessionError(h);
  h->service->play("");
  updateLiveOutputPriority(h);
}
extern "C" void svx_history_stop(SvxHistoryHandle *h) {
  if (!h) return;
  std::lock_guard<std::mutex> lock(h->mutex);
  h->service->stop();
  updateLiveOutputPriority(h);
}
extern "C" void svx_history_set_output_muted(SvxHistoryHandle *h, bool muted) {
  if (!h) return;
  std::lock_guard<std::mutex> lock(h->mutex);
  h->userMuted = muted;
  updateLiveOutputPriority(h);
}
extern "C" void svx_history_set_speed_percent(SvxHistoryHandle *h, int32_t percent) {
  if (h && (percent == 75 || percent == 100 || percent == 150 || percent == 200)) {
    std::lock_guard<std::mutex> lock(h->mutex);
    h->service->setSpeed(static_cast<double>(percent) / 100.0);
  }
}
extern "C" void svx_history_set_recording_enabled(SvxHistoryHandle *h, bool enabled) {
  if (h) {
    std::lock_guard<std::mutex> lock(h->mutex);
    if (h->recordingEnabled != enabled) {
      h->recordingEnabled = enabled;
      ++h->localRevision;
    }
    h->service->setRecordingEnabled(enabled);
  }
}
extern "C" void svx_history_set_quota_mb(SvxHistoryHandle *h, int32_t mb) {
  if (h) { std::lock_guard<std::mutex> lock(h->mutex); h->service->setLimitMb(std::clamp(mb, 10, 2000)); }
}
extern "C" void svx_history_clear(SvxHistoryHandle *h) {
  if (!h) return;
  std::lock_guard<std::mutex> lock(h->mutex);
  h->service->clear();
  updateLiveOutputPriority(h);
}

extern "C" uint64_t svx_history_session_begin(SvxHistoryHandle *h,
                                                 const char *callsign,
                                                 const char *endpoint) {
  if (!h) return 0;
  std::lock_guard<std::mutex> lock(h->mutex);
  if (h->turns.recording()) h->service->endTurn(h->turns.outgoing(), true);
  h->turns = voice_history::TurnPolicy{};
  h->txActive = false;
  h->sessionCallsign = callsign ? callsign : "(unknown)";
  h->endpoint = endpoint ? endpoint : "";
  ++h->generation;
  if (h->generation == 0) ++h->generation;
  h->liveReceiving = false;
  h->liveTransmitting = false;
  h->service->setLiveActivity(false, false);
  updateLiveOutputPriority(h);
  return h->generation;
}
extern "C" void svx_history_session_end(SvxHistoryHandle *h, uint64_t gen) {
  if (!h) return;
  std::lock_guard<std::mutex> lock(h->mutex);
  if (!valid(h, gen)) return;
  if (h->turns.recording()) h->service->endTurn(h->turns.outgoing(), true);
  h->turns.finish(true);
  h->txActive = false;
  h->liveReceiving = false;
  h->liveTransmitting = false;
  h->service->setLiveActivity(false, false);
  updateLiveOutputPriority(h);
  ++h->generation;
}
extern "C" void svx_history_rx_talker_start(SvxHistoryHandle *h, uint64_t gen, const char *callsign) {
  if (!h) return;
  std::lock_guard<std::mutex> lock(h->mutex);
  if (!valid(h, gen)) return;
  applyTransition(h, h->turns.onTalkerStart(callsign ? callsign : "(unknown)"));
}
extern "C" void svx_history_rx_talker_stop(SvxHistoryHandle *h, uint64_t gen, const char *callsign, int64_t now) {
  if (!h) return;
  std::lock_guard<std::mutex> lock(h->mutex);
  if (!valid(h, gen)) return;
  applyTransition(h, h->turns.onTalkerStop(callsign ? callsign : "(unknown)", now));
}
extern "C" void svx_history_rx_packet(SvxHistoryHandle *h, uint64_t gen, const uint8_t *opus, size_t size, const char *observed, int64_t now) {
  if (!h || !opus || size == 0) return;
  std::lock_guard<std::mutex> lock(h->mutex);
  if (!valid(h, gen)) return;
  applyTransition(h, h->turns.onAudioPacket(observed ? observed : "", now));
  if (h->turns.recording() && !h->turns.outgoing()) h->service->appendPacket(opus, size, false);
}
extern "C" void svx_history_rx_flush(SvxHistoryHandle *h, uint64_t gen, int64_t now) {
  if (!h) return;
  std::lock_guard<std::mutex> lock(h->mutex);
  if (!valid(h, gen)) return;
  applyTransition(h, h->turns.onUdpFlush(now));
}
extern "C" void svx_history_poll_idle(SvxHistoryHandle *h, uint64_t gen, int64_t now) {
  if (!h) return;
  std::lock_guard<std::mutex> lock(h->mutex);
  if (!valid(h, gen)) return;
  applyTransition(h, h->turns.pollIdle(now));
  updateLiveOutputPriority(h);
}
extern "C" void svx_history_tx_begin(SvxHistoryHandle *h, uint64_t gen, const char *callsign) {
  if (!h) return;
  std::lock_guard<std::mutex> lock(h->mutex);
  if (!valid(h, gen)) return;
  applyTransition(h, h->turns.beginOutgoing(callsign ? callsign : h->sessionCallsign));
  h->txActive = true;
}
extern "C" void svx_history_tx_packet_sent(SvxHistoryHandle *h, uint64_t gen, const uint8_t *opus, size_t size) {
  if (!h || !opus || size == 0) return;
  std::lock_guard<std::mutex> lock(h->mutex);
  if (!valid(h, gen) || !h->txActive || !h->turns.recording() || !h->turns.outgoing()) return;
  h->service->appendPacket(opus, size, true);
}
extern "C" void svx_history_tx_end(SvxHistoryHandle *h, uint64_t gen, bool interrupted) {
  if (!h) return;
  std::lock_guard<std::mutex> lock(h->mutex);
  if (!valid(h, gen) || !h->txActive) return;
  applyTransition(h, h->turns.endOutgoing(interrupted));
  h->txActive = false;
}
extern "C" void svx_history_set_live_gate(SvxHistoryHandle *h, bool receiving, bool transmitting) {
  if (!h) return;
  std::lock_guard<std::mutex> lock(h->mutex);
  h->liveReceiving = receiving;
  h->liveTransmitting = transmitting;
  h->service->setLiveActivity(receiving, transmitting);
  updateLiveOutputPriority(h);
}
