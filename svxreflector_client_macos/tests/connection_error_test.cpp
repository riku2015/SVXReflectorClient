#include "connection_error.hpp"
#include "ui_texts.hpp"

#include <cassert>
#include <cstddef>
#include <string>
#include <string_view>

namespace {

std::size_t utf8Length(std::string_view text) {
  std::size_t count = 0;
  for (const unsigned char byte : text) {
    if ((byte & 0xC0u) != 0x80u) {
      ++count;
    }
  }
  return count;
}

}  // namespace

int main() {
  using svx::connection_error::Kind;
  using svx::connection_error::classify;
  using svx::connection_error::failureStatusKey;
  using svx::connection_error::statusKey;

  // Empty/unknown text must not invent a cause.
  assert(classify("") == Kind::None);
  assert(classify("Something unexpected") == Kind::Other);
  assert(statusKey(Kind::None) == nullptr);
  assert(statusKey(Kind::Other) == nullptr);

  // DNS resolution failure is distinct from a TCP connect failure.
  assert(classify("Could not resolve host: nodename nor servname provided, "
                  "or not known") == Kind::Dns);
  assert(std::string(statusKey(Kind::Dns)) == "status.error_dns");

  // A refused or unreachable TCP connect is a TCP failure.
  assert(classify("Could not connect to reflector.example:5300: Connection refused") ==
         Kind::Tcp);
  assert(classify("Could not connect to reflector.example:5300: No route to host") ==
         Kind::Tcp);
  assert(std::string(statusKey(Kind::Tcp)) == "status.error_tcp");

  // A connect/login that never gets an answer is a timeout, not a TCP failure.
  assert(classify("Could not connect to reflector.example:5300: TCP connect timed out") ==
         Kind::Timeout);
  assert(classify("V1 login timed out") == Kind::Timeout);
  // Dropped sessions reconnect because of heartbeat timeouts; keep that cause
  // visible between retries too.
  assert(classify("UDP heartbeat timeout") == Kind::Timeout);
  assert(classify("TCP heartbeat timeout") == Kind::Timeout);
  assert(std::string(statusKey(Kind::Timeout)) == "status.error_timeout");

  // The reflector's explicit "Access denied" (wrong password, unknown user or
  // an already-connected callsign) is an authentication rejection; the text
  // itself does not reveal which one.
  assert(classify("Reflector rejected USER1: Access denied") ==
         Kind::AuthenticationDenied);
  assert(classify("waiting for V1 authentication challenge: reflector error: "
                  "Access denied") == Kind::AuthenticationDenied);
  assert(std::string(statusKey(Kind::AuthenticationDenied)) ==
         "status.error_auth_denied");

  // A malformed callsign is its own auth-stage error.
  assert(classify("Reflector rejected USER1: Invalid callsign") ==
         Kind::InvalidCallsign);
  assert(classify("waiting for V1 authentication challenge: reflector error: "
                  "Invalid callsign") == Kind::InvalidCallsign);
  assert(std::string(statusKey(Kind::InvalidCallsign)) == "status.error_callsign");

  // Auth labels must require a confirmed reflector-error context, not an
  // arbitrary substring in some other message.
  assert(classify("Access denied") == Kind::Other);
  assert(classify("Invalid callsign") == Kind::Other);
  assert(classify("TLS read failed: Access denied") == Kind::Other);
  assert(classify("Could not connect to host: Access denied") == Kind::Tcp);

  // A server reason that merely contains "timed out" is a server error, never
  // a local timeout.
  assert(classify("Reflector rejected USER1: Operation timed out") ==
         Kind::ServerRejected);
  assert(classify("waiting for V1 authentication challenge: reflector error: "
                  "timed out") == Kind::ServerRejected);
  assert(classify("Reflector rejected USER1: session timeout") ==
         Kind::ServerRejected);
  // Long server reasons stay in the generic server category.
  assert(classify("Reflector rejected USER1: Access denied by policy") ==
         Kind::ServerRejected);
  assert(classify("waiting for V1 authentication challenge: reflector error: "
                  "Unsupported protocol version 1.0. Must be at least 1.1.") ==
         Kind::ServerRejected);
  assert(classify("Reflector rejected USER1: Authentication response unexpected") ==
         Kind::ServerRejected);
  assert(std::string(statusKey(Kind::ServerRejected)) == "status.error_server");

  // A cleanly closed connection is reported separately.
  assert(classify("Reflector closed the TCP connection") == Kind::Closed);
  assert(std::string(statusKey(Kind::Closed)) == "status.error_closed");

  // A specific cause stays visible while an automatic retry is pending; the
  // reconnect countdown is rendered separately by the GUI.
  assert(failureStatusKey(Kind::AuthenticationDenied, true, true, false) ==
         "status.error_auth_denied");
  assert(failureStatusKey(Kind::Dns, true, true, false) == "status.error_dns");
  assert(failureStatusKey(Kind::Tcp, true, true, false) == "status.error_tcp");
  assert(failureStatusKey(Kind::Timeout, true, true, false) ==
         "status.error_timeout");
  assert(failureStatusKey(Kind::Closed, true, true, false) == "status.error_closed");

  // Without a specific cause, the retry-armed state still shows CONNECTING.
  assert(failureStatusKey(Kind::None, true, true, false) == "status.connecting");
  assert(failureStatusKey(Kind::Other, true, true, false) == "status.connecting");

  // No retry, manual offline and auto-reconnect-off fall back as before.
  assert(failureStatusKey(Kind::None, false, true, false) ==
         "status.connection_failed");
  assert(failureStatusKey(Kind::None, false, true, true) == "status.disconnected");
  assert(failureStatusKey(Kind::None, true, false, false) ==
         "status.connection_failed");
  assert(failureStatusKey(Kind::Other, true, false, false) ==
         "status.connection_failed");
  // A manually offline window must not show a stale specific error.
  assert(failureStatusKey(Kind::None, false, false, true) == "status.disconnected");
  assert(failureStatusKey(Kind::Dns, false, true, true) == "status.disconnected");
  assert(failureStatusKey(Kind::AuthenticationDenied, false, true, true) ==
         "status.disconnected");

  // FI/EN labels must resolve and fit the connection slot: fitText(..., 14)
  // at 6 px/character inside a 112 px box.
  const Kind kinds[] = {
      Kind::Dns,          Kind::Timeout,          Kind::Tcp,
      Kind::AuthenticationDenied, Kind::InvalidCallsign, Kind::ServerRejected,
      Kind::Closed,
  };
  for (const Kind kind : kinds) {
    const char* key = statusKey(kind);
    assert(key != nullptr);
    const char* english = svxreflector_client_ui::text("en", key);
    const char* finnish = svxreflector_client_ui::text("fi", key);
    assert(english != nullptr && finnish != nullptr);
    const std::size_t english_length = utf8Length(english);
    const std::size_t finnish_length = utf8Length(finnish);
    assert(english_length > 0 && english_length <= 14);
    assert(finnish_length > 0 && finnish_length <= 14);
    assert(english_length * 6 <= 112);
    assert(finnish_length * 6 <= 112);
  }

  return 0;
}