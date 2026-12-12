#include "../src/voice_history_playback_progress.hpp"
#include <cassert>
#include <chrono>
#include <cstdint>
#include <iostream>

int main() {
  using Policy = voice_history_detail::PlaybackProgress;
  using namespace std::chrono_literals;
  const auto start = Policy::Clock::time_point{};
  Policy p;
  assert(!p.update(0, true, start));
  assert(!p.update(0, true, start + 4999ms));
  assert(p.update(0, true, start + 5000ms));
  p.reset();
  assert(!p.update(0, true, start));
  assert(!p.update(1, true, start + 10s));
  assert(!p.update(2, true, start + 20s));
  assert(!p.update(2, false, start + 40s));
  assert(!p.update(2, true, start + 100s));
  assert(p.update(2, true, start + 105s));
  p.reset();
  auto completedSamples = std::uint64_t{0};
  for (int second = 0; second < 30; ++second) {
    completedSamples += 48000;
    const auto now = start + std::chrono::seconds(second);
    assert(!p.update(completedSamples, true, now));
    assert(!p.update(completedSamples, true, now + 500ms));
  }
  p.reset();
  std::uint64_t totalQueuedFrames = 9600;
  constexpr std::uint64_t queuedFrames = 9600;
  for (int second = 0; second < 30; ++second) {
    totalQueuedFrames += 48000;
    const auto consumed = totalQueuedFrames - queuedFrames;
    const auto now = start + std::chrono::seconds(second);
    assert(!p.update(consumed, true, now));
    assert(!p.update(consumed, true, now + 500ms));
  }
  std::cout << "voice_history_progress_test passed\n";
}
