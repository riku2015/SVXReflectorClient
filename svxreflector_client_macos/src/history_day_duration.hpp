#pragma once

#include <cstdint>
#include <string>

inline std::string historyDayDuration(std::int64_t duration_ms) {
  const auto seconds = duration_ms > 0 ? duration_ms / 1000 : 0;
  const auto remainder = seconds % 60;
  return std::to_string(seconds / 60) + ":" + (remainder < 10 ? "0" : "") +
         std::to_string(remainder) + " MIN";
}
