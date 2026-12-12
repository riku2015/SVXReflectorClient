#include "voice_history.hpp"
#include "voice_history_player.hpp"
#include "history_tempo.hpp"
#include "voice_history_output_pcm.hpp"

#include <opus.h>
#include <SDL.h>

#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

namespace {
void tempoBufferedDrainRegression() {
  constexpr std::size_t chunk_size = 4800;
  constexpr int source_chunks = 300;
  const std::int16_t source[chunk_size] = {};
  std::vector<std::int16_t> output(chunk_size);
  for (const double speed : {0.75, 1.0, 1.5, 2.0}) {
    voice_history_detail::TempoProcessor tempo;
    tempo.reset();
    assert(tempo.setSpeed(speed));
    std::size_t max_buffered = 0;
    std::size_t total_output = 0;
    for (int chunk = 0; chunk < source_chunks; ++chunk) {
      assert(tempo.available() == 0);
      assert(tempo.push(source, chunk_size));
      while (tempo.available() != 0) {
        max_buffered = std::max(max_buffered, tempo.available());
        const auto count = tempo.read(output.data(), output.size());
        assert(count != 0);
        total_output += count;
      }
    }
    assert(tempo.finish());
    assert(tempo.setSpeed(1.0));
    while (tempo.available() != 0) {
      max_buffered = std::max(max_buffered, tempo.available());
      const auto count = tempo.read(output.data(), output.size());
      assert(count != 0);
      total_output += count;
    }
    assert(!tempo.error());
    const auto expected_output = static_cast<std::size_t>(
        (static_cast<double>(source_chunks * chunk_size) / speed));
    assert(total_output >= expected_output * 85 / 100);
    assert(total_output <= expected_output * 115 / 100);
    assert(max_buffered < 2 * chunk_size);
  }
}
}  // namespace

int main() {
  const std::int16_t history_pcm[]{500, -250, 100};
  std::vector<std::int16_t> muted_output;
  const auto* unchanged = voice_history_detail::historyOutputPcm(
      history_pcm, 3, false, muted_output);
  assert(unchanged == history_pcm && muted_output.empty());
  const auto* silent = voice_history_detail::historyOutputPcm(
      history_pcm, 3, true, muted_output);
  assert(silent != history_pcm && muted_output.size() == 3);
  assert(muted_output[0] == 0 && muted_output[1] == 0 && muted_output[2] == 0);
  assert(history_pcm[0] == 500 && history_pcm[1] == -250 && history_pcm[2] == 100);
  tempoBufferedDrainRegression();
  assert(SDL_setenv("SDL_AUDIODRIVER", "dummy", 1) == 0);
  const auto root = std::filesystem::temp_directory_path() / "svx_history_sdl_player_test";
  std::filesystem::remove_all(root);
  std::filesystem::create_directories(root);

  int opus_error = 0;
  OpusEncoder* encoder = opus_encoder_create(48000, 1, OPUS_APPLICATION_VOIP, &opus_error);
  assert(encoder != nullptr && opus_error == OPUS_OK);
  std::vector<unsigned char> packet(1275);
  std::vector<opus_int16> pcm(960, 700);
  const int packet_size = opus_encode(encoder, pcm.data(), 960, packet.data(),
                                      static_cast<opus_int32>(packet.size()));
  opus_encoder_destroy(encoder);
  assert(packet_size > 0);
  packet.resize(static_cast<std::size_t>(packet_size));

  auto service = voice_history::createService(root.string(), 10);
  for (const char* callsign : {"N0CALL", "K1CALL"}) {
    service->beginTurn(callsign, "offline", false);
    for (int frame = 0; frame < 100; ++frame)
      service->appendPacket(packet.data(), packet.size(), false);
    service->endTurn(false);
  }
  voice_history::Snapshot snapshot;
  for (int attempt = 0; attempt < 500; ++attempt) {
    snapshot = service->snapshot();
    if (snapshot.entries.size() == 2) break;
    std::this_thread::sleep_for(10ms);
  }
  assert(snapshot.entries.size() == 2);

  auto player = voice_history_detail::createPlayer();
  std::atomic<int> completed{0};
  std::string error;
  const auto missing_recording = (root / "missing.opus").string();
  assert(!player->open(missing_recording, 1.0, {}, error));
  const auto recording = root / (snapshot.entries.front().id + ".opus");
  assert(SDL_InitSubSystem(SDL_INIT_AUDIO) == 0);
  player->setOutputMuted(true);
  assert(player->open(recording.string(), 0.75, [&] { ++completed; }, error));
  SDL_QuitSubSystem(SDL_INIT_AUDIO);
  assert((SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO) != 0);
  player->pause();
  std::this_thread::sleep_for(150ms);
  assert(completed.load() == 0);
  player->resume();
  assert(player->setSpeed(1.5));
  for (int attempt = 0; attempt < 500 && completed.load() == 0; ++attempt)
    std::this_thread::sleep_for(10ms);
  assert(completed.load() == 1);
  assert(player->pollFinished());
  assert(!player->pollFinished());

  completed = 0;
  assert(player->open(recording.string(), 2.0, [&] { ++completed; }, error));
  std::this_thread::sleep_for(50ms);
  player->stop();
  std::this_thread::sleep_for(150ms);
  assert(completed.load() == 0);
  assert((SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO) == 0);

  service->play(snapshot.entries.front().id);
  for (int attempt = 0; attempt < 100 &&
       service->snapshot().playback != voice_history::PlaybackState::Playing; ++attempt)
    std::this_thread::sleep_for(1ms);
  assert(service->snapshot().playback == voice_history::PlaybackState::Playing);
  std::this_thread::sleep_for(50ms);
  service->stop();
  for (int attempt = 0; attempt < 100 &&
       service->snapshot().playback != voice_history::PlaybackState::Stopped; ++attempt)
    std::this_thread::sleep_for(1ms);
  std::this_thread::sleep_for(150ms);
  const auto stopped = service->snapshot();
  assert(stopped.playback == voice_history::PlaybackState::Stopped);
  assert(stopped.current_id == snapshot.entries.front().id);

  const auto moved_recording = recording.string() + ".held";
  std::error_code rename_error;
  std::filesystem::rename(recording, moved_recording, rename_error);
  assert(!rename_error);
  std::filesystem::rename(moved_recording, recording, rename_error);
  assert(!rename_error);

  service.reset();
  std::filesystem::remove_all(root);
  return 0;
}
