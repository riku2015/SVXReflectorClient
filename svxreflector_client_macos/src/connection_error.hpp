#pragma once

#include <string>
#include <string_view>

namespace svx::connection_error {

// Categories for a failed V1 connection attempt. They are derived only from
// the exception text of the attempt; no cause is inferred when the reflector
// has not transmitted that information.
enum class Kind {
  None,
  Dns,
  Timeout,
  Tcp,
  AuthenticationDenied,
  InvalidCallsign,
  ServerRejected,
  Closed,
  Other,
};

inline bool contains(std::string_view haystack, std::string_view needle) noexcept {
  return haystack.find(needle) != std::string_view::npos;
}

// Markers that the client itself prepends to an explicit reflector error:
//   expectType():  "<stage>: reflector error: <server text>"
//   login loop:    "Reflector rejected <callsign>: <server text>"
inline constexpr std::string_view kRejectedMarker = "Reflector rejected ";
inline constexpr std::string_view kReflectorErrorMarker = "reflector error: ";

// True only when the message is one the client built around an explicit
// reflector error frame (MsgError). A bare server-text fragment is not enough.
inline bool hasServerErrorContext(std::string_view error_message) noexcept {
  return contains(error_message, kRejectedMarker) ||
         contains(error_message, kReflectorErrorMarker);
}

// The reflector-provided text of an explicit server error, or an empty view
// when the message is not in a recognised server-error context.
inline std::string_view serverErrorReason(std::string_view error_message) noexcept {
  if (const auto pos = error_message.find(kReflectorErrorMarker);
      pos != std::string_view::npos) {
    return error_message.substr(pos + kReflectorErrorMarker.size());
  }
  if (const auto pos = error_message.find(kRejectedMarker);
      pos != std::string_view::npos) {
    const std::string_view rest = error_message.substr(pos + kRejectedMarker.size());
    const auto separator = rest.rfind(": ");
    if (separator != std::string_view::npos) {
      return rest.substr(separator + 2);
    }
  }
  return {};
}

inline Kind classify(std::string_view error_message) noexcept {
  if (error_message.empty()) {
    return Kind::None;
  }
  // Explicit reflector errors are classified before any local-network
  // heuristics, so a server text such as "... timed out" is not mistaken for a
  // local connect/login timeout. The auth labels are only applied when the
  // text really is the reflector reason, not an arbitrary substring elsewhere.
  if (hasServerErrorContext(error_message)) {
    const std::string_view reason = serverErrorReason(error_message);
    if (reason == "Access denied") {
      return Kind::AuthenticationDenied;
    }
    if (reason == "Invalid callsign") {
      return Kind::InvalidCallsign;
    }
    return Kind::ServerRejected;
  }
  if (contains(error_message, "Could not resolve host")) {
    return Kind::Dns;
  }
  // A connect/login/heartbeat attempt that never gets an answer is a timeout,
  // while a refused/unreachable connect is a TCP failure.
  if (contains(error_message, "timed out") ||
      contains(error_message, "timeout")) {
    return Kind::Timeout;
  }
  if (contains(error_message, "Could not connect to")) {
    return Kind::Tcp;
  }
  if (contains(error_message, "Reflector closed")) {
    return Kind::Closed;
  }
  return Kind::Other;
}

// Returns the localization key for a specific failure, or nullptr when the
// generic "connection failed" text should be used (unknown/empty cause).
inline const char* statusKey(Kind kind) noexcept {
  switch (kind) {
    case Kind::Dns: return "status.error_dns";
    case Kind::Timeout: return "status.error_timeout";
    case Kind::Tcp: return "status.error_tcp";
    case Kind::AuthenticationDenied: return "status.error_auth_denied";
    case Kind::InvalidCallsign: return "status.error_callsign";
    case Kind::ServerRejected: return "status.error_server";
    case Kind::Closed: return "status.error_closed";
    case Kind::None:
    case Kind::Other:
      return nullptr;
  }
  return nullptr;
}

// Chooses the connection-slot status text. A specific cause is shown even
// while an automatic retry is pending, so the latest error stays visible
// between attempts; the reconnect countdown is rendered separately and keeps
// running. "status.connecting" is only a fallback when there is no specific
// cause to show.
inline std::string failureStatusKey(Kind kind, bool retry_armed,
                                    bool auto_reconnect,
                                    bool manually_offline) {
  // A manual offline state always reads as disconnected and must not show a
  // stale error from an earlier attempt.
  if (manually_offline) {
    return std::string("status.disconnected");
  }
  if (const char* specific = statusKey(kind)) {
    return std::string(specific);
  }
  if (retry_armed && auto_reconnect) {
    return std::string("status.connecting");
  }
  return std::string("status.connection_failed");
}

}  // namespace svx::connection_error