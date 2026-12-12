#pragma once

#include <cstddef>
#include <string>

namespace client_settings {

inline std::string uppercaseUsername(std::string value) {
  for (std::size_t index = 0; index < value.size(); ++index) {
    const unsigned char byte = static_cast<unsigned char>(value[index]);
    if (byte >= static_cast<unsigned char>('a') &&
        byte <= static_cast<unsigned char>('z')) {
      value[index] = static_cast<char>(byte - static_cast<unsigned char>('a') +
                                       static_cast<unsigned char>('A'));
      continue;
    }
    if (byte != 0xC3 || index + 1 == value.size()) {
      continue;
    }

    const unsigned char next = static_cast<unsigned char>(value[index + 1]);
    if (next == 0xA4) {
      value[index + 1] = static_cast<char>(0x84);
    } else if (next == 0xB6) {
      value[index + 1] = static_cast<char>(0x96);
    } else if (next == 0xA5) {
      value[index + 1] = static_cast<char>(0x85);
    }
  }
  return value;
}

}
