#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace voice_history_detail {
inline const std::int16_t* historyOutputPcm(const std::int16_t* source,
                                            std::size_t count, bool muted,
                                            std::vector<std::int16_t>& scratch) {
  if (!muted || source == nullptr || count == 0) return source;
  scratch.assign(count, 0);
  return scratch.data();
}
}  // namespace voice_history_detail
