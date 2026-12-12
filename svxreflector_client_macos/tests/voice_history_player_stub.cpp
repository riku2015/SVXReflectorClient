#include "../src/voice_history_player.hpp"
#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace voice_history_detail {
class Fake final : public Player {
 public:
  bool open(const std::string& path, double requestedSpeed, std::function<void()> done, std::string&) override {
    std::unique_lock<std::mutex> lock(m);
    mutedAtOpen.push_back(outputMuted);
    openEntered = true;
    cv.notify_all();
    cv.wait(lock, [] { return !blockOpen; });
    callback = std::move(done);
    lastPath = path;
    speed = requestedSpeed;
    ++openCount;
    playing = true;
    lastError.clear();
    return true;
  }
  void resume() override { std::lock_guard<std::mutex> lock(m); playing = true; ++resumeCount; }
  void pause() override { std::lock_guard<std::mutex> lock(m); playing = false; }
  void stop() override { std::lock_guard<std::mutex> lock(m); playing = false; callback = {}; lastError.clear(); }
  bool setSpeed(double value) override { std::lock_guard<std::mutex> lock(m); speed = value; return true; }
  void setOutputMuted(bool muted) override { std::lock_guard<std::mutex> lock(m); outputMuted = muted; ++muteCallCount; }
  bool pollFinished() override { return false; }
  std::string error() const override { std::lock_guard<std::mutex> lock(m); return lastError; }

  static std::mutex m;
  static std::condition_variable cv;
  static bool blockOpen, openEntered;
  static std::function<void()> callback;
  static bool playing;
  static double speed;
  static std::string lastPath, lastError;
  static int openCount, resumeCount, muteCallCount;
  static bool outputMuted;
  static std::vector<bool> mutedAtOpen;
};
std::mutex Fake::m;
std::condition_variable Fake::cv;
bool Fake::blockOpen = false, Fake::openEntered = false;
std::function<void()> Fake::callback;
bool Fake::playing = false;
double Fake::speed = 1;
std::string Fake::lastPath, Fake::lastError;
int Fake::openCount = 0, Fake::resumeCount = 0, Fake::muteCallCount = 0;
bool Fake::outputMuted = false;
std::vector<bool> Fake::mutedAtOpen;
std::unique_ptr<Player> createPlayer() { return std::make_unique<Fake>(); }
void fakeBlockOpen() { std::lock_guard<std::mutex> lock(Fake::m); Fake::blockOpen = true; Fake::openEntered = false; }
void fakeWaitOpen() { std::unique_lock<std::mutex> lock(Fake::m); Fake::cv.wait(lock, [] { return Fake::openEntered; }); }
void fakeReleaseOpen() { { std::lock_guard<std::mutex> lock(Fake::m); Fake::blockOpen = false; } Fake::cv.notify_all(); }
void fakeFail(const std::string& message) { std::function<void()> done; { std::lock_guard<std::mutex> lock(Fake::m); Fake::lastError = message; Fake::playing = false; done = Fake::callback; } if (done) done(); }
void fakeFinish() { std::function<void()> f; { std::lock_guard<std::mutex> lock(Fake::m); f = Fake::callback; } if (f) f(); }
std::function<void()> fakeCallback() { std::lock_guard<std::mutex> lock(Fake::m); return Fake::callback; }
double fakeSpeed() { std::lock_guard<std::mutex> lock(Fake::m); return Fake::speed; }
bool fakePlaying() { std::lock_guard<std::mutex> lock(Fake::m); return Fake::playing; }
std::string fakeLastPath() { std::lock_guard<std::mutex> lock(Fake::m); return Fake::lastPath; }
int fakeOpenCount() { std::lock_guard<std::mutex> lock(Fake::m); return Fake::openCount; }
int fakeResumeCount() { std::lock_guard<std::mutex> lock(Fake::m); return Fake::resumeCount; }
bool fakeMutedAtOpen(int index) { std::lock_guard<std::mutex> lock(Fake::m); return index >= 0 && static_cast<std::size_t>(index) < Fake::mutedAtOpen.size() && Fake::mutedAtOpen[static_cast<std::size_t>(index)]; }
bool fakeCurrentMuted() { std::lock_guard<std::mutex> lock(Fake::m); return Fake::outputMuted; }
int fakeMuteCallCount() { std::lock_guard<std::mutex> lock(Fake::m); return Fake::muteCallCount; }
}
