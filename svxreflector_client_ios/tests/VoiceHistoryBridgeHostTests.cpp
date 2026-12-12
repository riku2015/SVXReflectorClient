#include "../src/VoiceHistoryBridge.h"

#include <opus.h>

#include <array>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>
#include <unistd.h>

namespace fs = std::filesystem;

namespace {
bool g_prepare_result = true;
int g_prepare_calls = 0;

std::string snapshot(SvxHistoryHandle *handle) {
  const size_t required = svx_history_snapshot_json(handle, nullptr, 0);
  assert(required > 1);
  std::vector<char> bytes(required);
  assert(svx_history_snapshot_json(handle, bytes.data(), bytes.size()) == required);
  return std::string(bytes.data());
}
}

extern "C" bool svx_audio_rx_prepare_history_playback(void) {
  ++g_prepare_calls;
  return g_prepare_result;
}

extern "C" void svx_audio_rx_set_output_suppressed(bool) {}

int main() {
  const fs::path root = fs::temp_directory_path() /
      ("svx-history-bridge-" + std::to_string(getpid()));
  fs::remove_all(root);

  SvxHistoryHandle *disabled = svx_history_create(root.c_str(), 100, false, 100);
  assert(disabled != nullptr);
  std::string json = snapshot(disabled);
  assert(json.find("\"recordingEnabled\":false") != std::string::npos);
  assert(fs::is_regular_file(root / "history" / "history.sqlite3"));
  std::array<char, 8> small{};
  small.fill('Q');
  const size_t required = svx_history_snapshot_json(disabled, small.data(), small.size());
  assert(required > small.size());
  for (char value : small) assert(value == 'Q');
  svx_history_destroy(disabled);

  SvxHistoryHandle *handle = svx_history_create(root.c_str(), 100, true, 100);
  assert(handle != nullptr);
  assert(fs::is_directory(root / "history"));
  for (const auto& item : fs::directory_iterator(root))
    assert(item.path() == root / "history");

  g_prepare_result = false;
  const uint64_t beforeSessionError = svx_history_change_revision(handle);
  svx_history_play_latest(handle);
  json = snapshot(handle);
  assert(json.find("Could not prepare output-only audio session") != std::string::npos);
  const uint64_t withSessionError = svx_history_change_revision(handle);
  assert(withSessionError > beforeSessionError);
  svx_history_play_latest(handle);
  assert(svx_history_change_revision(handle) == withSessionError);
  const int calls_before_gate = g_prepare_calls;
  svx_history_set_live_gate(handle, false, true);
  svx_history_play_latest(handle);
  assert(g_prepare_calls == calls_before_gate);
  svx_history_set_live_gate(handle, false, false);

  g_prepare_result = true;
  const uint64_t beforeSessionErrorClear = svx_history_change_revision(handle);
  const int calls_before_play = g_prepare_calls;
  svx_history_play_latest(handle);
  assert(g_prepare_calls == calls_before_play + 1);
  assert(svx_history_change_revision(handle) > beforeSessionErrorClear);

  const std::array<uint8_t, 3> opus_silence{{0xf8, 0xff, 0xfe}};
  assert(opus_packet_get_nb_samples(opus_silence.data(),
                                    static_cast<opus_int32>(opus_silence.size()),
                                    48000) > 0);
  const uint64_t beforeRecordingToggle = svx_history_change_revision(handle);
  svx_history_set_recording_enabled(handle, false);
  const uint64_t recordingDisabled = svx_history_change_revision(handle);
  assert(recordingDisabled > beforeRecordingToggle);
  svx_history_set_recording_enabled(handle, true);
  assert(svx_history_change_revision(handle) > recordingDisabled);

  const uint64_t beforeEntry = svx_history_change_revision(handle);
  const uint64_t generation = svx_history_session_begin(handle, "TEST", "offline");
  assert(generation != 0);
  svx_history_rx_packet(handle, generation, opus_silence.data(),
                        opus_silence.size(), "TEST", 1000);
  svx_history_session_end(handle, generation);

  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
  do {
    json = snapshot(handle);
    if (json.find("\"direction\":\"rx\"") != std::string::npos) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  } while (std::chrono::steady_clock::now() < deadline);
  assert(json.find("\"direction\":\"rx\"") != std::string::npos);
  assert(json.find("\"callsign\":\"TEST\"") != std::string::npos);
  assert(svx_history_change_revision(handle) > beforeEntry);
  for (const auto& item : fs::directory_iterator(root))
    assert(item.path() == root / "history");
  bool found_recording = false;
  for (const auto& item : fs::directory_iterator(root / "history")) {
    if (item.path().extension() == ".opus") found_recording = true;
  }
  assert(found_recording);

  svx_history_destroy(handle);
  fs::remove_all(root);
}
