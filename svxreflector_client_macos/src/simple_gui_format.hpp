#pragma once

#include <string>
#include <string_view>

namespace simple_gui_format {

inline std::string formatSeconds(int value, std::string_view unit) {
  return std::to_string(value) + " " + std::string(unit);
}

}  // namespace simple_gui_format
