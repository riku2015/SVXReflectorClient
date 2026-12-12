#include "../src/simple_gui.hpp"
#include "../src/history_day_duration.hpp"

#include <SDL.h>

#include <cassert>
#include <chrono>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace {
class FakeHistory final : public voice_history::Service {
 public:
  voice_history::Snapshot data;
  std::string played_id;
  std::vector<std::string> play_requests;
  std::vector<double> play_speeds;
  double speed = 1.0;
  void beginTurn(const std::string&, const std::string&, bool) override {}
  void appendPacket(const std::uint8_t*, std::size_t, bool) override {}
  void endTurn(bool, bool) override {}
  void setLimitMb(int) override {}
  void clear() override {}
  void play(const std::string& id = {}) override { played_id = id; play_requests.push_back(id); play_speeds.push_back(speed); }
  void playLatest() override {}
  void pause() override { data.playback = voice_history::PlaybackState::Paused; }
  void stop() override { data.playback = voice_history::PlaybackState::Stopped; }
  void setSpeed(double value) override { speed = value; data.speed = value; }
  void setLiveActivity(bool, bool) override {}
  voice_history::Snapshot snapshot() const override { return data; }
};

void push(SDL_Event event) { assert(SDL_PushEvent(&event) == 1); }
void click(Uint32 window_id, int x, int y, Uint8 clicks = 1) {
  SDL_Event down{};
  down.type = SDL_MOUSEBUTTONDOWN;
  down.button.windowID = window_id;
  down.button.button = SDL_BUTTON_LEFT;
  down.button.state = SDL_PRESSED;
  down.button.clicks = clicks;
  down.button.x = x;
  down.button.y = y;
  push(down);
  SDL_Event up = down;
  up.type = SDL_MOUSEBUTTONUP;
  up.button.state = SDL_RELEASED;
  push(up);
}
Uint32 findExtraWindow(Uint32 main_id) {
  for (Uint32 id = 1; id < 128; ++id)
    if (id != main_id && SDL_GetWindowFromID(id) != nullptr) return id;
  return 0;
}
}  // namespace

int main() {
  assert(historyDayDuration(0) == "0:00 MIN");
  assert(historyDayDuration(59000) == "0:59 MIN");
  assert(historyDayDuration(60000) == "1:00 MIN");
  assert(historyDayDuration(3634000) == "60:34 MIN");
  SimpleGui gui([](const std::vector<std::string>&, std::size_t)
                    -> std::optional<std::size_t> { return std::nullopt; });
  FakeHistory history;
  for (int i = 0; i < 24; ++i) {
    voice_history::Entry entry;
    entry.id = "entry-" + std::to_string(i);
    entry.callsign = "CALL";
    entry.started_unix_ms = 1792454400000LL + i * 1000;
    entry.duration_ms = 1000;
    history.data.entries.push_back(entry);
  }
  history.data.revision = 1;
  gui.setHistoryService(&history);
  SimpleGuiState state;
  gui.render(state);
  SDL_Window* main_window = SDL_GetWindowFromID(1);
  assert(main_window != nullptr);
  const Uint32 main_id = SDL_GetWindowID(main_window);
  click(main_id, 276, 49);
  (void)gui.pollEvents(false, false);
  const Uint32 history_id = findExtraWindow(main_id);
  assert(history_id != 0);
  gui.render(state);

  SDL_Event drag_down{};
  drag_down.type = SDL_MOUSEBUTTONDOWN;
  drag_down.button.windowID = history_id;
  drag_down.button.button = SDL_BUTTON_LEFT;
  drag_down.button.state = SDL_PRESSED;
  drag_down.button.x = 609;
  drag_down.button.y = 94;
  push(drag_down);
  (void)gui.pollEvents(false, false);

  SDL_Event motion{};
  motion.type = SDL_MOUSEMOTION;
  motion.motion.windowID = history_id;
  motion.motion.x = 609;
  motion.motion.y = 474;
  motion.motion.state = SDL_BUTTON_LMASK;
  push(motion);
  (void)gui.pollEvents(false, false);

  SDL_Event drag_up = drag_down;
  drag_up.type = SDL_MOUSEBUTTONUP;
  drag_up.button.state = SDL_RELEASED;
  drag_up.button.y = 474;
  push(drag_up);
  (void)gui.pollEvents(false, false);

  gui.render(state);
  click(history_id, 100, 105, 2);
  (void)gui.pollEvents(false, false);
  assert(history.played_id == "entry-16");

  history.data.current_id = "entry-16";
  history.data.playback = voice_history::PlaybackState::Playing;
  std::this_thread::sleep_for(std::chrono::milliseconds(160));
  gui.render(state);
  click(history_id, 382, 60); // 172 + 3.5 * 60 = 382 center (2x button)
  (void)gui.pollEvents(false, false);
  assert(history.speed == 2.0);

  history.data.current_id = "entry-2";
  std::this_thread::sleep_for(std::chrono::milliseconds(160));
  gui.render(state);
  click(history_id, 130, 60); // Click STOP button
  (void)gui.pollEvents(false, false);
  click(history_id, 55, 60);  // Click PLAY button
  (void)gui.pollEvents(false, false);
  assert(history.play_requests.back() == "entry-2");
  assert(history.speed == 2.0);

  history.data.playback = voice_history::PlaybackState::Playing;
  std::this_thread::sleep_for(std::chrono::milliseconds(160));
  gui.render(state);
  click(history_id, 100, 236);
  (void)gui.pollEvents(false, false);
  history.data.current_id = "entry-3";
  std::this_thread::sleep_for(std::chrono::milliseconds(160));
  gui.render(state);
  click(history_id, 130, 60); // Click STOP button
  (void)gui.pollEvents(false, false);
  click(history_id, 55, 60);  // Click PLAY button
  (void)gui.pollEvents(false, false);
  assert(history.play_requests.back() == "entry-5");
  assert(history.played_id == "entry-5");

  click(history_id, 55, 60);  // Click PAUSE toggle (index 0)
  (void)gui.pollEvents(false, false);
  history.data.playback = voice_history::PlaybackState::Paused;
  assert(history.data.playback == voice_history::PlaybackState::Paused);
  const std::size_t requests_before_collapsed_row = history.play_requests.size();
  std::this_thread::sleep_for(std::chrono::milliseconds(160));
  gui.render(state);
  click(history_id, 100, 153);
  (void)gui.pollEvents(false, false);
  assert(history.play_requests.size() == requests_before_collapsed_row);
  assert(history.data.current_id == "entry-3");
  const std::size_t requests_before_latest = history.play_requests.size();
  click(history_id, 583, 60); // Click LATEST button
  (void)gui.pollEvents(false, false);
  assert(history.play_requests.size() == requests_before_latest + 1);
  assert(history.played_id == "entry-23");
  assert(history.speed == 2.0);
  assert(history.play_speeds.back() == 2.0);

  // LATEST force-restarts even when the latest entry is already playing.
  history.data.current_id = "entry-23";
  history.data.playback = voice_history::PlaybackState::Playing;
  std::this_thread::sleep_for(std::chrono::milliseconds(160));
  gui.render(state);
  const std::size_t requests_before_latest_restart = history.play_requests.size();
  click(history_id, 583, 60);
  (void)gui.pollEvents(false, false);
  assert(history.play_requests.size() == requests_before_latest_restart + 1);
  assert(history.played_id == "entry-23");

  history.data.entries.clear();
  for (int i = 0; i < 5; ++i) {
    voice_history::Entry entry;
    entry.id = "today-" + std::to_string(i);
    entry.callsign = "TODAY";
    entry.started_unix_ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count() - (5 - i) * 1000;
    entry.duration_ms = 1000;
    history.data.entries.push_back(entry);
  }
  ++history.data.revision;
  std::this_thread::sleep_for(std::chrono::milliseconds(160));
  gui.render(state);
  click(history_id, 526, 60); // Click TÄNÄÄN / TODAY button
  (void)gui.pollEvents(false, false);
  assert(history.played_id == "today-0");
  assert(history.play_speeds.back() == 2.0);

  // TÄNÄÄN force-restarts even when today's oldest entry is already playing.
  history.data.current_id = "today-0";
  history.data.playback = voice_history::PlaybackState::Playing;
  std::this_thread::sleep_for(std::chrono::milliseconds(160));
  gui.render(state);
  const std::size_t requests_before_today_restart = history.play_requests.size();
  click(history_id, 526, 60);
  (void)gui.pollEvents(false, false);
  assert(history.play_requests.size() == requests_before_today_restart + 1);
  assert(history.played_id == "today-0");

  history.data.entries.clear();
  ++history.data.revision;
  std::this_thread::sleep_for(std::chrono::milliseconds(160));
  gui.render(state);
  const std::size_t requests_before_empty_today = history.play_requests.size();
  click(history_id, 526, 60);
  (void)gui.pollEvents(false, false);
  assert(history.play_requests.size() == requests_before_empty_today);

  history.data.entries.clear();
  ++history.data.revision;
  std::this_thread::sleep_for(std::chrono::milliseconds(160));
  gui.render(state);
  const std::size_t requests_before_empty_latest = history.play_requests.size();
  click(history_id, 583, 60);
  (void)gui.pollEvents(false, false);
  assert(history.play_requests.size() == requests_before_empty_latest);
  assert(history.speed == 2.0);
  return 0;
}
