#include "voice_history.hpp"
#include "history_usage_refresh_policy.hpp"
#include "voice_history_player.hpp"

#include <opus.h>
#include <sqlite3.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include "filesystem_compat.hpp"
#include <fstream>
#include <limits>
#include <mutex>
#include <queue>
#include <random>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <unordered_set>
#include <variant>

namespace fs = svx_filesystem;
namespace voice_history {
namespace {
constexpr std::uint64_t kBytesPerMb = 1000000;

void setPrivatePermissions(const fs::path& path, fs::perms permissions) {
#ifndef _WIN32
  fs::permissions(path, permissions, fs::perm_options::replace);
#else
  (void)path;
  (void)permissions;
#endif
}

std::string makeId() {
  static std::mt19937_64 rng{std::random_device{}()};
  static std::mutex mutex;
  std::lock_guard<std::mutex> lock(mutex);
  std::array<unsigned char, 16> bytes{};
  for (auto& byte : bytes) byte = static_cast<unsigned char>(rng());
  bytes[6] = static_cast<unsigned char>((bytes[6] & 15) | 64);
  bytes[8] = static_cast<unsigned char>((bytes[8] & 63) | 128);
  char id[40];
  std::snprintf(id, sizeof(id),
      "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
      bytes[0], bytes[1], bytes[2], bytes[3], bytes[4], bytes[5], bytes[6], bytes[7],
      bytes[8], bytes[9], bytes[10], bytes[11], bytes[12], bytes[13], bytes[14], bytes[15]);
  return id;
}

bool isHistoryId(const std::string& id) {
  if (id.size() != 36) return false;
  for (std::size_t i = 0; i < id.size(); ++i) {
    if (i == 8 || i == 13 || i == 18 || i == 23) {
      if (id[i] != '-') return false;
    } else if (!((id[i] >= '0' && id[i] <= '9') || (id[i] >= 'a' && id[i] <= 'f'))) {
      return false;
    }
  }
  return true;
}

void put32(std::vector<unsigned char>& out, std::uint32_t value) {
  for (int i = 0; i < 4; ++i) out.push_back(static_cast<unsigned char>(value >> (i * 8)));
}
void put64(std::vector<unsigned char>& out, std::uint64_t value) {
  for (int i = 0; i < 8; ++i) out.push_back(static_cast<unsigned char>(value >> (i * 8)));
}
std::uint32_t oggCrc(const std::vector<unsigned char>& bytes) {
  std::uint32_t crc = 0;
  for (auto byte : bytes) {
    crc ^= std::uint32_t(byte) << 24;
    for (int i = 0; i < 8; ++i)
      crc = (crc & 0x80000000u) ? (crc << 1) ^ 0x04c11db7u : crc << 1;
  }
  return crc;
}
}

class Impl final : public Service {
  struct Begin { std::string callsign, endpoint; bool outgoing; std::uint64_t generation; };
  struct Packet { std::vector<std::uint8_t> bytes; bool outgoing; std::uint64_t generation; };
  struct End { bool outgoing, interrupted; };
  struct Rename { std::string callsign; bool outgoing; };
  struct Limit { int mb; };
  struct Clear {};
  struct RecordingEnabled { bool enabled; std::uint64_t generation; };
  struct Command { int type; std::string id; double speed; std::uint64_t generation = 0; };
  using Event = std::variant<Begin, Packet, End, Rename, Limit, Clear, RecordingEnabled, Command>;
  static constexpr std::size_t kQueueLimit = 256;

  std::string directory_;
  sqlite3* db_ = nullptr;
  std::unique_ptr<voice_history_detail::Player> player_;
  std::thread worker_;
  mutable std::mutex queueMutex_;
  std::condition_variable queueCv_;
  std::queue<Event> queue_;
  bool closing_ = false;
  std::string queueError_;
  mutable std::mutex snapshotMutex_;
  Snapshot published_;
  Snapshot state_;
  std::atomic<std::uint64_t> changeRevision_{0};
  std::uint64_t lastPublishedStateRevision_ = std::numeric_limits<std::uint64_t>::max();
  std::uint64_t lastPublishedUsedBytes_ = std::numeric_limits<std::uint64_t>::max();
  std::chrono::steady_clock::time_point lastUsageRevisionAt_{};
  std::mutex playerMutex_;
  std::atomic<bool> transmitting_{false};
  std::atomic<bool> playbackOwnsOutput_{false};
  std::atomic<std::size_t> pendingPlaybackStarts_{0};
  std::atomic<bool> recordingEnabled_{true};
  std::atomic<bool> outputMuted_{false};
  bool playerOutputMuted_ = false;
  std::atomic<std::uint64_t> recordingGeneration_{0};
  std::atomic<std::uint64_t> generation_{0};
  bool latestPlayback_ = false;
  bool playbackCompletionPending_ = false;

  std::ofstream output_;
  std::string activeId_;
  std::string activeCallsign_, activeEndpoint_;
  bool activeOutgoing_ = false;
  std::int64_t startedMs_ = 0, durationMs_ = 0;
  std::uint64_t granule_ = 0;
  std::uint32_t serial_ = 0, sequence_ = 0;

  fs::path pathFor(const std::string& id, const char* extension) const {
    if (!isHistoryId(id)) throw std::runtime_error("Invalid voice history identifier: " + id);
    return fs::path(directory_) / (id + extension);
  }
  void publish() {
    playbackOwnsOutput_.store(state_.playback != PlaybackState::Stopped, std::memory_order_release);
    bool changed = state_.revision != lastPublishedStateRevision_;
    if (changed) lastPublishedStateRevision_ = state_.revision;
    const auto now = std::chrono::steady_clock::now();
    const bool usageChanged = state_.used_bytes != lastPublishedUsedBytes_;
    if (usageChanged && (lastPublishedUsedBytes_ == std::numeric_limits<std::uint64_t>::max() ||
                         now - lastUsageRevisionAt_ >= std::chrono::seconds(1))) {
      lastPublishedUsedBytes_ = state_.used_bytes;
      lastUsageRevisionAt_ = now;
      changed = true;
    }
    {
      std::lock_guard<std::mutex> lock(snapshotMutex_);
      published_ = state_;
    }
    if (changed) changeRevision_.fetch_add(1, std::memory_order_release);
  }
  void setQueueError(const std::string& message) {
    if (queueError_ == message) return;
    queueError_ = message;
    changeRevision_.fetch_add(1, std::memory_order_release);
  }
  void setError(const std::string& message) {
    state_.error = message;
    ++state_.revision;
  }
  std::uint64_t scanDiskUsage() const {
    std::uint64_t total = 0;
    std::error_code ec;
    for (const auto& item : fs::directory_iterator(directory_, ec)) {
      if (ec) throw std::runtime_error("Cannot scan voice history directory: " + ec.message());
      if (!item.is_regular_file(ec)) {
        if (ec) throw std::runtime_error("Cannot inspect voice history entry: " + ec.message());
        continue;
      }
      const auto size = item.file_size(ec);
      if (ec) throw std::runtime_error("Cannot read voice history file size: " + ec.message());
      total += size;
    }
    return total;
  }
  std::uint64_t diskUsed() const { return state_.used_bytes; }
  void refreshDiskUsage() { state_.used_bytes = scanDiskUsage(); }
  void deleteEntry(const Entry& entry) {
    if (isHistoryId(entry.id)) {
      std::error_code ec;
      const auto file = pathFor(entry.id, ".opus");
      const auto bytes = fs::file_size(file, ec);
      ec.clear();
      const bool removed = fs::remove(file, ec);
      if (ec) throw std::runtime_error("Cannot remove voice history recording: " + ec.message());
      if (removed && bytes != static_cast<std::uintmax_t>(-1))
        state_.used_bytes = bytes > state_.used_bytes ? 0 : state_.used_bytes - bytes;
    }
    sqlite3_stmt* statement = nullptr;
    if (sqlite3_prepare_v2(db_, "DELETE FROM entries WHERE id=?", -1, &statement, nullptr) != SQLITE_OK)
      throw std::runtime_error(sqlite3_errmsg(db_));
    sqlite3_bind_text(statement, 1, entry.id.c_str(), -1, SQLITE_TRANSIENT);
    const int result = sqlite3_step(statement);
    sqlite3_finalize(statement);
    if (result != SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(db_));
  }
  void prune() {
    const auto limit = std::uint64_t(state_.limit_mb) * kBytesPerMb;
    while (diskUsed() >= limit && !state_.entries.empty()) {
      auto oldest = state_.entries.front();
      if (oldest.id == activeId_) break;
      deleteEntry(oldest);
      state_.entries.erase(state_.entries.begin());
    }
    state_.used_bytes = diskUsed();
  }
  std::uint64_t emitPage(const std::vector<unsigned char>& packet, bool eos, std::uint64_t granule,
                         bool bos = false) {
    std::vector<unsigned char> page{'O','g','g','S',0,
        static_cast<unsigned char>((eos ? 4 : 0) | (bos ? 2 : 0))};
    put64(page, granule);
    put32(page, serial_);
    put32(page, sequence_++);
    put32(page, 0);
    std::vector<unsigned char> lacing;
    if (!packet.empty()) {
      for (std::size_t size = packet.size(); size >= 255; size -= 255) lacing.push_back(255);
      lacing.push_back(static_cast<unsigned char>(packet.size() % 255));
    }
    page.push_back(static_cast<unsigned char>(lacing.size()));
    page.insert(page.end(), lacing.begin(), lacing.end());
    page.insert(page.end(), packet.begin(), packet.end());
    const auto crc = oggCrc(page);
    for (int i = 0; i < 4; ++i) page[22 + i] = static_cast<unsigned char>(crc >> (i * 8));
    output_.write(reinterpret_cast<const char*>(page.data()), static_cast<std::streamsize>(page.size()));
    if (!output_) throw std::runtime_error("Cannot write voice history recording");
    return page.size();
  }
  void writeHeaders() {
    serial_ = static_cast<std::uint32_t>(std::hash<std::string>{}(activeId_));
    sequence_ = 0;
    emitPage({'O','p','u','s','H','e','a','d',1,1,0,0,0x80,0xbb,0,0,0,0,0}, false, 0, true);
    emitPage({'O','p','u','s','T','a','g','s',7,0,0,0,'S','v','x','L','i','n','k',0,0,0,0}, false, 0);
    output_.flush();
    if (!output_) throw std::runtime_error("Cannot write voice history headers");
  }
  void finish(bool interrupted) {
    if (activeId_.empty()) return;
    if (durationMs_ == 0) {
      output_.close();
      fs::remove(pathFor(activeId_, ".part"));
      removePending(activeId_);
      activeId_.clear();
      return;
    }
    emitPage({}, true, granule_);
    output_.flush();
    if (!output_) throw std::runtime_error("Cannot finish voice history recording");
    output_.close();
    const auto part = pathFor(activeId_, ".part");
    const auto final = pathFor(activeId_, ".opus");
    fs::rename(part, final);
    Entry entry{activeId_, activeCallsign_, activeEndpoint_, startedMs_, durationMs_,
                fs::file_size(final), activeOutgoing_, interrupted};
    insertEntry(entry);
    removePending(activeId_);
    state_.entries.push_back(entry);
    refreshDiskUsage();
    std::sort(state_.entries.begin(), state_.entries.end(),
              [](const Entry& a, const Entry& b) { return a.started_unix_ms < b.started_unix_ms; });
    activeId_.clear();
    prune();
    ++state_.revision;
  }
  void insertEntry(const Entry& entry) {
    sqlite3_stmt* statement = nullptr;
    const char* sql = "INSERT OR REPLACE INTO entries(id,callsign,endpoint,started,duration,bytes,outgoing,interrupted,file) VALUES(?,?,?,?,?,?,?,?,?)";
    if (sqlite3_prepare_v2(db_, sql, -1, &statement, nullptr) != SQLITE_OK)
      throw std::runtime_error(sqlite3_errmsg(db_));
    sqlite3_bind_text(statement, 1, entry.id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(statement, 2, entry.callsign.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(statement, 3, entry.endpoint.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(statement, 4, entry.started_unix_ms);
    sqlite3_bind_int64(statement, 5, entry.duration_ms);
    sqlite3_bind_int64(statement, 6, static_cast<sqlite3_int64>(entry.bytes));
    sqlite3_bind_int(statement, 7, entry.outgoing);
    sqlite3_bind_int(statement, 8, entry.interrupted);
    const auto file = entry.id + ".opus";
    sqlite3_bind_text(statement, 9, file.c_str(), -1, SQLITE_TRANSIENT);
    const int result = sqlite3_step(statement);
    sqlite3_finalize(statement);
    if (result != SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(db_));
  }
  void removePending(const std::string& id) {
    sqlite3_stmt* statement = nullptr;
    if (sqlite3_prepare_v2(db_, "DELETE FROM pending WHERE id=?", -1, &statement, nullptr) != SQLITE_OK)
      throw std::runtime_error(sqlite3_errmsg(db_));
    sqlite3_bind_text(statement, 1, id.c_str(), -1, SQLITE_TRANSIENT);
    const int result = sqlite3_step(statement);
    sqlite3_finalize(statement);
    if (result != SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(db_));
  }
  void begin(const Begin& event) {
    if (!activeId_.empty()) finish(true);
    if (!recordingEnabled_.load(std::memory_order_acquire) ||
        event.generation != recordingGeneration_.load(std::memory_order_acquire)) return;
    refreshDiskUsage();
    prune();
    if (diskUsed() < std::uint64_t(state_.limit_mb) * kBytesPerMb &&
        (state_.error == "Voice history quota is full" ||
         state_.error == "Voice history recording stopped at quota limit"))
      state_.error.clear();
    if (diskUsed() >= std::uint64_t(state_.limit_mb) * kBytesPerMb) {
      setError("Voice history quota is full");
      return;
    }
    activeId_ = makeId();
    activeCallsign_ = event.callsign;
    activeEndpoint_ = event.endpoint;
    activeOutgoing_ = event.outgoing;
    startedMs_ = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    durationMs_ = 0;
    granule_ = 0;
    const auto part = pathFor(activeId_, ".part");
    output_.open(part, std::ios::binary | std::ios::trunc);
    if (!output_) throw std::runtime_error("Cannot create voice history recording");
    setPrivatePermissions(part, fs::perms::owner_read | fs::perms::owner_write);
    writeHeaders();
    sqlite3_stmt* statement = nullptr;
    if (sqlite3_prepare_v2(db_, "INSERT OR REPLACE INTO pending(id,callsign,endpoint) VALUES(?,?,?)",
                           -1, &statement, nullptr) != SQLITE_OK)
      throw std::runtime_error(sqlite3_errmsg(db_));
    sqlite3_bind_text(statement, 1, activeId_.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(statement, 2, activeCallsign_.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(statement, 3, activeEndpoint_.c_str(), -1, SQLITE_TRANSIENT);
    const int result = sqlite3_step(statement);
    sqlite3_finalize(statement);
    if (result != SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(db_));
    refreshDiskUsage();
    const auto headroom_limit = std::uint64_t(state_.limit_mb) * kBytesPerMb;
    while (diskUsed() + 32 > headroom_limit && !state_.entries.empty()) {
      auto oldest = state_.entries.front();
      if (oldest.id == activeId_) break;
      deleteEntry(oldest);
      state_.entries.erase(state_.entries.begin());
    }
    if (diskUsed() + 32 > headroom_limit) {
      output_.close();
      fs::remove(part);
      removePending(activeId_);
      activeId_.clear();
      setError("Voice history quota is full");
    }
  }
  void packet(const Packet& event) {
    if (!recordingEnabled_.load(std::memory_order_acquire) ||
        event.generation != recordingGeneration_.load(std::memory_order_acquire) ||
        activeId_.empty() || activeOutgoing_ != event.outgoing) return;
    const int samples = opus_packet_get_nb_samples(event.bytes.data(),
        static_cast<opus_int32>(event.bytes.size()), 48000);
    if (samples < 0) { setError("Invalid Opus packet dropped"); return; }
    const auto limit = std::uint64_t(state_.limit_mb) * kBytesPerMb;
    const auto estimate = static_cast<std::uint64_t>(event.bytes.size()) + 64;
    while (diskUsed() + estimate + 32 > limit && !state_.entries.empty()) {
      deleteEntry(state_.entries.front());
      state_.entries.erase(state_.entries.begin());
    }
    if (diskUsed() + estimate + 32 > limit) {
      setError("Voice history recording stopped at quota limit");
      finish(true);
      return;
    }
    std::vector<unsigned char> data(event.bytes.begin(), event.bytes.end());
    const auto pageBytes = emitPage(data, false, granule_ + static_cast<std::uint64_t>(samples));
    state_.used_bytes += pageBytes;
    granule_ += static_cast<std::uint64_t>(samples);
    durationMs_ += samples * 1000 / 48000;
  }
  void clearOwnedFiles() {
    for (const auto& item : fs::directory_iterator(directory_)) {
      const auto extension = item.path().extension().string();
      const auto stem = item.path().stem().string();
      if (isHistoryId(stem) && (extension == ".opus" || extension == ".part")) fs::remove(item.path());
    }
  }
  void playback(const Command& command) {
    if (transmitting_.load(std::memory_order_acquire) && command.type != 2 && command.type != 3) return;
    if (command.type == 0 || command.type == 5) {
      std::string id = command.id;
      if (command.type == 5) {
        if (state_.entries.empty()) return;
        latestPlayback_ = true;
        id = state_.entries.back().id;
      } else if (id.empty()) {
        if (state_.playback == PlaybackState::Paused) {
          const bool completionPending = playbackCompletionPending_;
          {
            std::lock_guard<std::mutex> lock(playerMutex_);
            if (transmitting_.load(std::memory_order_acquire)) return;
            if (!completionPending) player_->resume();
          }
          state_.playback = PlaybackState::Playing;
          if (completionPending) {
            playbackCompletionPending_ = false;
            playback(Command{4, {}, 0, generation_.load()});
          }
          ++state_.revision;
          return;
        }
        const auto current = std::find_if(state_.entries.begin(), state_.entries.end(),
            [&](const Entry& entry) { return entry.id == state_.current_id; });
        if (current != state_.entries.end()) id = current->id;
        else {
          if (state_.entries.empty()) return;
          id = state_.entries.back().id;
        }
      }
      if (command.type == 0 && !id.empty()) latestPlayback_ = false;
      auto found = std::find_if(state_.entries.begin(), state_.entries.end(),
                                [&](const Entry& entry) { return entry.id == id; });
      if (found == state_.entries.end()) return;
      const auto generation = ++generation_;
      playbackCompletionPending_ = false;
      std::string playerError;
      std::lock_guard<std::mutex> lock(playerMutex_);
      if (transmitting_.load(std::memory_order_acquire)) return;
      player_->stop();
      auto ended = [this, generation] {
        std::lock_guard<std::mutex> queueLock(queueMutex_);
        if (closing_) return;
        queue_.push(Command{4, {}, 0, generation});
        queueCv_.notify_one();
      };
      const bool outputMuted = outputMuted_.load(std::memory_order_acquire);
      if (playerOutputMuted_ != outputMuted) {
        player_->setOutputMuted(outputMuted);
        playerOutputMuted_ = outputMuted;
      }
      if (!player_->open(pathFor(id, ".opus").string(), latestPlayback_ ? 1.0 : state_.speed, ended, playerError)) {
        ++generation_;
        player_->stop();
        setError(playerError);
        state_.playback = PlaybackState::Stopped;
        state_.current_id.clear();
      } else {
        state_.current_id = id;
        state_.playback = PlaybackState::Playing;
      }
    } else if (command.type == 1) {
      std::lock_guard<std::mutex> lock(playerMutex_);
      if (!transmitting_.load(std::memory_order_acquire)) { player_->pause(); state_.playback = PlaybackState::Paused; }
    } else if (command.type == 2) {
      ++generation_;
      std::lock_guard<std::mutex> lock(playerMutex_);
      player_->stop(); state_.playback = PlaybackState::Stopped; latestPlayback_ = false; playbackCompletionPending_ = false;
    } else if (command.type == 3) {
      state_.speed = command.speed;
      std::lock_guard<std::mutex> lock(playerMutex_);
      if (!latestPlayback_ && !player_->setSpeed(command.speed) &&
          (state_.playback == PlaybackState::Playing || state_.playback == PlaybackState::Paused)) {
        const std::string playerError = player_->error();
        ++generation_;
        playbackCompletionPending_ = false;
        player_->stop();
        setError(playerError.empty() ? "Player rejected speed" : playerError);
        state_.playback = PlaybackState::Stopped;
        state_.current_id.clear();
      }
    } else if (command.type == 4 && command.generation == generation_.load()) {
      std::string playerError;
      { std::lock_guard<std::mutex> lock(playerMutex_); playerError = player_->error(); }
      if (!playerError.empty()) {
        ++generation_;
        playbackCompletionPending_ = false;
        { std::lock_guard<std::mutex> lock(playerMutex_); player_->stop(); }
        setError(playerError);
        state_.playback = PlaybackState::Stopped;
        state_.current_id.clear();
      } else if (state_.playback == PlaybackState::Paused) {
        playbackCompletionPending_ = true;
      } else if (state_.playback == PlaybackState::Playing) {
        auto current = std::find_if(state_.entries.begin(), state_.entries.end(),
            [&](const Entry& entry) { return entry.id == state_.current_id; });
        if (current != state_.entries.end() && ++current != state_.entries.end())
          playback(Command{0, current->id, 0});
        else { playbackCompletionPending_ = false; state_.playback = PlaybackState::Stopped; state_.current_id.clear(); }
      }
    }
    ++state_.revision;
  }
  void handle(const Event& event) {
    std::visit([&](auto& value) {
      using T = std::decay_t<decltype(value)>;
      if constexpr (std::is_same_v<T, Begin>) begin(value);
      else if constexpr (std::is_same_v<T, Packet>) packet(value);
      else if constexpr (std::is_same_v<T, End>) {
        if (!activeId_.empty() && activeOutgoing_ == value.outgoing) finish(value.interrupted);
      } else if constexpr (std::is_same_v<T, Rename>) {
        if (!activeId_.empty() && activeOutgoing_ == value.outgoing &&
            (activeCallsign_ == "(unknown)" || activeCallsign_ == "(unknown callsign)") &&
            !value.callsign.empty() && value.callsign != "(unknown)" &&
            value.callsign != "(unknown callsign)") {
          activeCallsign_ = value.callsign;
          sqlite3_stmt* statement = nullptr;
          if (sqlite3_prepare_v2(db_, "UPDATE pending SET callsign=? WHERE id=?", -1, &statement, nullptr) != SQLITE_OK)
            throw std::runtime_error(sqlite3_errmsg(db_));
          sqlite3_bind_text(statement, 1, activeCallsign_.c_str(), -1, SQLITE_TRANSIENT);
          sqlite3_bind_text(statement, 2, activeId_.c_str(), -1, SQLITE_TRANSIENT);
          const int result = sqlite3_step(statement);
          sqlite3_finalize(statement);
          if (result != SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(db_));
          ++state_.revision;
        }
      } else if constexpr (std::is_same_v<T, Limit>) {
        state_.limit_mb = std::clamp(value.mb, kMinLimitMb, kMaxLimitMb);
        refreshDiskUsage();
        prune(); ++state_.revision;
      } else if constexpr (std::is_same_v<T, RecordingEnabled>) {
        if (!value.enabled && !activeId_.empty()) finish(true);
      } else if constexpr (std::is_same_v<T, Clear>) {
        ++generation_;
        { std::lock_guard<std::mutex> lock(playerMutex_); player_->stop(); }
        state_.playback = PlaybackState::Stopped; state_.current_id.clear();
        if (!activeId_.empty()) { output_.close(); activeId_.clear(); }
        if (sqlite3_exec(db_, "DELETE FROM entries; DELETE FROM pending", nullptr, nullptr, nullptr) != SQLITE_OK)
          throw std::runtime_error(sqlite3_errmsg(db_));
        clearOwnedFiles();
        state_.entries.clear(); refreshDiskUsage(); ++state_.revision;
      } else if constexpr (std::is_same_v<T, Command>) playback(value);
    }, event);
  }
  void run() {
    HistoryUsageRefreshPolicy refreshPolicy(std::chrono::steady_clock::now());
    auto refreshDiskUsageIfDue = [&] {
      const auto now = std::chrono::steady_clock::now();
      if (!refreshPolicy.due(now, output_.is_open())) return;
      if (output_.is_open()) {
        output_.flush();
        if (!output_) throw std::runtime_error("Cannot flush voice history recording");
      }
      try {
        refreshDiskUsage();
      } catch (...) {
        refreshPolicy.refreshed(now);
        throw;
      }
      refreshPolicy.refreshed(now);
    };
    for (;;) {
      Event event;
      {
        std::unique_lock<std::mutex> lock(queueMutex_);
        const auto waitStart = std::chrono::steady_clock::now();
        auto waitDuration = refreshPolicy.waitUntilDue(waitStart, output_.is_open());
        if (state_.playback == PlaybackState::Playing)
          waitDuration = std::min(
              waitDuration, std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                               std::chrono::milliseconds(20)));
        queueCv_.wait_for(lock, waitDuration,
                          [&] { return closing_ || !queue_.empty(); });
        if (queue_.empty() && closing_) break;
        if (queue_.empty()) {
          lock.unlock();
          std::string playerError;
          { std::lock_guard<std::mutex> playerLock(playerMutex_); playerError = player_->error(); }
          try { refreshDiskUsageIfDue(); }
          catch (const std::exception& error) {
            setError(error.what());
            if (output_.is_open()) output_.close();
            if (!activeId_.empty()) {
              fs::remove(pathFor(activeId_, ".part"));
              try { removePending(activeId_); } catch (...) {}
              activeId_.clear();
            }
          }
          if (!playerError.empty()) {
            ++generation_;
            playbackCompletionPending_ = false;
            setError(playerError);
            { std::lock_guard<std::mutex> playerLock(playerMutex_); player_->stop(); }
            state_.playback = PlaybackState::Stopped; state_.current_id.clear();
            publish();
          }
          continue;
        }
        event = std::move(queue_.front());
        queue_.pop();
      }
      const auto* command = std::get_if<Command>(&event);
      const bool pendingStart = command && (command->type == 0 || command->type == 5);
      try {
        handle(event);
        refreshDiskUsageIfDue();
      }
      catch (const std::exception& error) {
        setError(error.what());
        if (output_.is_open()) output_.close();
        if (!activeId_.empty()) {
          fs::remove(pathFor(activeId_, ".part"));
          try { removePending(activeId_); } catch (...) {}
          activeId_.clear();
        }
        try { refreshDiskUsage(); } catch (...) {}
        state_.playback = PlaybackState::Stopped; state_.current_id.clear();
      }
      publish();
      if (pendingStart) pendingPlaybackStarts_.fetch_sub(1, std::memory_order_acq_rel);
    }
    if (!activeId_.empty()) {
      try { finish(true); } catch (...) { if (output_.is_open()) output_.close(); }
    }
    try { refreshDiskUsage(); } catch (...) {}
    publish();
  }
  bool enqueue(Event event) {
    std::lock_guard<std::mutex> lock(queueMutex_);
    if (closing_ || queue_.size() >= kQueueLimit) {
      setQueueError("Voice history queue full or stopped");
      return false;
    }
    queue_.push(std::move(event));
    queueCv_.notify_one();
    return true;
  }
  void loadDatabase() {
    const auto path = (fs::path(directory_) / "history.sqlite3").string();
    if (sqlite3_open(path.c_str(), &db_) != SQLITE_OK) throw std::runtime_error("Cannot open history database");
    setPrivatePermissions(path, fs::perms::owner_read | fs::perms::owner_write);
    const char* schema = "PRAGMA journal_mode=DELETE;"
        "CREATE TABLE IF NOT EXISTS entries(id TEXT PRIMARY KEY,callsign TEXT,endpoint TEXT,started INTEGER,duration INTEGER,bytes INTEGER,outgoing INTEGER,interrupted INTEGER,file TEXT);"
        "CREATE TABLE IF NOT EXISTS pending(id TEXT PRIMARY KEY,callsign TEXT,endpoint TEXT);";
    if (sqlite3_exec(db_, schema, nullptr, nullptr, nullptr) != SQLITE_OK) throw std::runtime_error(sqlite3_errmsg(db_));
    sqlite3_stmt* statement = nullptr;
    if (sqlite3_prepare_v2(db_, "SELECT id,callsign,endpoint,started,duration,bytes,outgoing,interrupted FROM entries ORDER BY started", -1, &statement, nullptr) != SQLITE_OK)
      throw std::runtime_error(sqlite3_errmsg(db_));
    std::vector<Entry> loaded;
    while (sqlite3_step(statement) == SQLITE_ROW) {
      Entry entry;
      const auto* id = reinterpret_cast<const char*>(sqlite3_column_text(statement, 0));
      entry.id = id ? id : "";
      const auto* callsign = reinterpret_cast<const char*>(sqlite3_column_text(statement, 1));
      const auto* endpoint = reinterpret_cast<const char*>(sqlite3_column_text(statement, 2));
      entry.callsign = callsign ? callsign : "";
      entry.endpoint = endpoint ? endpoint : "";
      entry.started_unix_ms = sqlite3_column_int64(statement, 3);
      entry.duration_ms = sqlite3_column_int64(statement, 4);
      entry.bytes = static_cast<std::uint64_t>(sqlite3_column_int64(statement, 5));
      entry.outgoing = sqlite3_column_int(statement, 6) != 0;
      entry.interrupted = sqlite3_column_int(statement, 7) != 0;
      loaded.push_back(std::move(entry));
    }
    sqlite3_finalize(statement);
    std::unordered_set<std::string> indexed;
    for (const auto& entry : loaded) {
      if (!isHistoryId(entry.id) || !fs::exists(pathFor(entry.id, ".opus"))) deleteEntry(entry);
      else { indexed.insert(entry.id); state_.entries.push_back(entry); }
    }
    for (const auto& item : fs::directory_iterator(directory_)) {
      const auto extension = item.path().extension().string();
      const auto id = item.path().stem().string();
      if (isHistoryId(id) && extension == ".part") fs::remove(item.path());
      else if (isHistoryId(id) && extension == ".opus" && indexed.count(id) == 0) fs::remove(item.path());
    }
    if (sqlite3_exec(db_, "DELETE FROM pending", nullptr, nullptr, nullptr) != SQLITE_OK)
      throw std::runtime_error(sqlite3_errmsg(db_));
  }
 public:
  Impl(std::string directory, int limit)
      : directory_(std::move(directory)), player_(voice_history_detail::createPlayer()) {
    try {
      fs::create_directories(directory_);
      setPrivatePermissions(directory_, fs::perms::owner_all);
      state_.limit_mb = std::clamp(limit, kMinLimitMb, kMaxLimitMb);
      loadDatabase();
      refreshDiskUsage();
      prune();
    } catch (const std::exception& error) { state_.error = error.what(); }
    publish();
    worker_ = std::thread([this] { run(); });
  }
  ~Impl() override {
    transmitting_.store(true, std::memory_order_release);
    { std::lock_guard<std::mutex> lock(playerMutex_); player_->stop(); }
    { std::lock_guard<std::mutex> lock(queueMutex_); closing_ = true; }
    queueCv_.notify_all();
    if (worker_.joinable()) worker_.join();
    if (db_) sqlite3_close(db_);
  }
  void beginTurn(const std::string& callsign, const std::string& endpoint, bool outgoing) override {
    std::lock_guard<std::mutex> lock(queueMutex_);
    if (closing_ || !recordingEnabled_.load(std::memory_order_acquire)) return;
    if (queue_.size() >= kQueueLimit) { setQueueError("Voice history queue full or stopped"); return; }
    queue_.push(Begin{callsign, endpoint, outgoing, recordingGeneration_.load(std::memory_order_acquire)});
    queueCv_.notify_one();
  }
  void appendPacket(const std::uint8_t* data, std::size_t size, bool outgoing) override {
    if (!data || size == 0 || size > 1275) return;
    Packet packet; packet.bytes.assign(data, data + size); packet.outgoing = outgoing;
    std::lock_guard<std::mutex> lock(queueMutex_);
    if (closing_ || !recordingEnabled_.load(std::memory_order_acquire)) return;
    packet.generation = recordingGeneration_.load(std::memory_order_acquire);
    if (queue_.size() >= kQueueLimit) { setQueueError("Voice history queue full or stopped"); return; }
    queue_.push(std::move(packet));
    queueCv_.notify_one();
  }
  void endTurn(bool outgoing, bool interrupted) override { enqueue(End{outgoing, interrupted}); }
  void updateTurnCallsign(const std::string& callsign, bool outgoing) override {
    enqueue(Rename{callsign, outgoing});
  }
  void setLimitMb(int mb) override { enqueue(Limit{mb}); }
  void setRecordingEnabled(bool enabled) override {
    std::lock_guard<std::mutex> lock(queueMutex_);
    if (recordingEnabled_.load(std::memory_order_relaxed) == enabled) return;
    if (!enabled) recordingGeneration_.fetch_add(1, std::memory_order_acq_rel);
    recordingEnabled_.store(enabled, std::memory_order_release);
    if (closing_) return;
    if (!enabled) {
      std::queue<Event> retained;
      while (!queue_.empty()) {
        Event event = std::move(queue_.front()); queue_.pop();
        if (!std::holds_alternative<Packet>(event) && !std::holds_alternative<Begin>(event)) retained.push(std::move(event));
      }
      queue_.swap(retained);
      queue_.push(RecordingEnabled{false, recordingGeneration_.load(std::memory_order_acquire)});
    } else {
      queue_.push(RecordingEnabled{true, recordingGeneration_.load(std::memory_order_acquire)});
    }
    queueCv_.notify_one();
  }
  void clear() override { enqueue(Clear{}); }
  void play(const std::string& id) override {
    std::lock_guard<std::mutex> lock(queueMutex_);
    if (closing_ || queue_.size() >= kQueueLimit) {
      setQueueError("Voice history queue full or stopped");
      return;
    }
    pendingPlaybackStarts_.fetch_add(1, std::memory_order_acq_rel);
    queue_.push(Command{0, id, 0});
    queueCv_.notify_one();
  }
  void playLatest() override {
    std::lock_guard<std::mutex> lock(queueMutex_);
    if (closing_ || queue_.size() >= kQueueLimit) {
      setQueueError("Voice history queue full or stopped");
      return;
    }
    pendingPlaybackStarts_.fetch_add(1, std::memory_order_acq_rel);
    queue_.push(Command{5, {}, 0});
    queueCv_.notify_one();
  }
  void pause() override { enqueue(Command{1, {}, 0}); }
  void stop() override { enqueue(Command{2, {}, 0}); }
  void setSpeed(double speed) override {
    if (speed == .75 || speed == 1 || speed == 1.5 || speed == 2) enqueue(Command{3, {}, speed});
  }
  void setLiveActivity(bool receiving, bool transmitting) override {
    (void)receiving;
    const bool wasTransmitting = transmitting_.exchange(transmitting, std::memory_order_acq_rel);
    if (transmitting && !wasTransmitting) enqueue(Command{2, {}, 0});
  }
  bool playbackOwnsOutput() const override {
    return playbackOwnsOutput_.load(std::memory_order_acquire) ||
           pendingPlaybackStarts_.load(std::memory_order_acquire) != 0;
  }
  void setOutputMuted(bool muted) override {
    if (outputMuted_.exchange(muted, std::memory_order_acq_rel) == muted) return;
    std::lock_guard<std::mutex> lock(playerMutex_);
    const bool latestIntent = outputMuted_.load(std::memory_order_acquire);
    if (playerOutputMuted_ != latestIntent) {
      player_->setOutputMuted(latestIntent);
      playerOutputMuted_ = latestIntent;
    }
  }
  std::uint64_t changeRevision() const override {
    return changeRevision_.load(std::memory_order_acquire);
  }
  Snapshot snapshot() const override {
    Snapshot result;
    { std::lock_guard<std::mutex> lock(snapshotMutex_); result = published_; }
    { std::lock_guard<std::mutex> lock(queueMutex_); if (!queueError_.empty()) result.error = queueError_; }
    return result;
  }
};

std::unique_ptr<Service> createService(const std::string& directory, int limitMb) {
  return std::make_unique<Impl>(directory, limitMb);
}
}
