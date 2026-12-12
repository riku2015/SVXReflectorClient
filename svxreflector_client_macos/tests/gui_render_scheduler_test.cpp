#include "gui_render_scheduler.hpp"
#include "history_usage_refresh_policy.hpp"

#include <cassert>
#include <chrono>

int main() {
  using namespace std::chrono;
  const GuiRenderScheduler::TimePoint origin{};
  GuiRenderScheduler scheduler;

  assert(scheduler.due(origin, false));
  assert(!scheduler.due(origin + milliseconds(99), false));
  assert(scheduler.due(origin + milliseconds(50), false, true));
  assert(!scheduler.due(origin + milliseconds(149), false));
  assert(scheduler.due(origin + milliseconds(150), false));

  // Becoming active schedules a render immediately; active renders stay at 16 ms.
  assert(scheduler.due(origin + milliseconds(151), true));
  assert(!scheduler.due(origin + milliseconds(166), true));
  assert(scheduler.due(origin + milliseconds(167), true));

  // Returning to idle cannot inherit the active cadence or wait out its old deadline.
  assert(scheduler.due(origin + milliseconds(168), false));
  assert(!scheduler.due(origin + milliseconds(267), false));
  assert(scheduler.due(origin + milliseconds(268), false));
  HistoryUsageRefreshPolicy usage_policy(origin);
  assert(!usage_policy.due(origin + seconds(59), false));
  assert(usage_policy.waitUntilDue(origin + seconds(59), false) == seconds(1));
  assert(usage_policy.due(origin + seconds(60), false));
  assert(usage_policy.waitUntilDue(origin + seconds(60), false) == HistoryUsageRefreshPolicy::Clock::duration::zero());
  HistoryUsageRefreshPolicy active_usage_policy(origin);
  assert(!active_usage_policy.due(origin + milliseconds(999), true));
  assert(active_usage_policy.waitUntilDue(origin + milliseconds(999), true) == milliseconds(1));
  assert(active_usage_policy.due(origin + seconds(1), true));
  active_usage_policy.refreshed(origin + seconds(1));
  assert(!active_usage_policy.due(origin + seconds(1), false));

  return 0;
}
