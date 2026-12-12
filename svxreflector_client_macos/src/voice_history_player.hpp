#pragma once
#include <functional>
#include <memory>
#include <string>

namespace voice_history_detail {
class Player {
 public:
  virtual ~Player() = default;
  virtual bool open(const std::string&, double, std::function<void()>, std::string&) = 0;
  virtual void resume() = 0;
  virtual void pause() = 0;
  virtual void stop() = 0;
  virtual bool setSpeed(double) = 0;
  virtual void setOutputMuted(bool) {}
  virtual bool pollFinished() = 0;
  virtual std::string error() const = 0;
};
std::unique_ptr<Player> createPlayer();
}
