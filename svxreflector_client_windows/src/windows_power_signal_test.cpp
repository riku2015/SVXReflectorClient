#include "windows_power_signal.hpp"

#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
  if (!condition) throw std::runtime_error(message);
}
}

int main() {
  using windows_power_signal::Bridge;
  Bridge bridge;
  int main_window = 1;
  int extra_window = 2;
  bridge.registerWindow(&main_window);

  bridge.receive(&extra_window, Bridge::power_broadcast_message,
                 Bridge::resume_automatic_signal);
  require(!bridge.takeIntent().recover,
          "broadcast from extra window was accepted");
  bridge.receive(&main_window, Bridge::power_broadcast_message,
                 Bridge::suspend_signal);
  bridge.receive(&main_window, Bridge::power_broadcast_message,
                 Bridge::resume_automatic_signal);
  bridge.receive(&main_window, Bridge::power_broadcast_message,
                 Bridge::resume_suspend_signal);
  bridge.receive(&main_window, Bridge::power_broadcast_message,
                 Bridge::resume_critical_signal);
  const auto resumed = bridge.takeIntent();
  require(resumed.recover && resumed.release_ptt,
          "resume did not request recovery and PTT release");
  require(!bridge.takeIntent().recover,
          "duplicate resume caused repeated recovery");

  bridge.receive(&main_window, Bridge::power_broadcast_message,
                 Bridge::suspend_signal);
  bridge.receive(&main_window, Bridge::power_broadcast_message,
                 Bridge::resume_suspend_signal);
  const auto next_cycle = bridge.takeIntent();
  require(next_cycle.recover && next_cycle.release_ptt,
          "next suspend/resume cycle was not accepted");
  bridge.unregister();
  bridge.receive(&main_window, Bridge::power_broadcast_message,
                 Bridge::resume_automatic_signal);
  require(!bridge.takeIntent().recover,
          "unregistered bridge retained callback state");
  bridge.registerWindow(&main_window);
  bridge.receive(&main_window, Bridge::power_broadcast_message,
                 Bridge::resume_critical_signal);
  require(bridge.takeIntent().recover,
          "re-registered bridge failed to accept resume");
  return 0;
}
