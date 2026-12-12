#pragma once

namespace svx::ios {

inline bool liveOutputSuppressed(bool user_muted,
                                 bool history_owns_output,
                                 bool transmitting) noexcept {
  // This gate controls only live RX rendering; history playback has its own output path.
  return user_muted || history_owns_output || transmitting;
}

}  // namespace svx::ios
