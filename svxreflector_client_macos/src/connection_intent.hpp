#pragma once

#include "auto_reconnect.hpp"

class ConnectionIntent final {
 public:
  enum class Action { Disconnect, CancelRetry, Connect };

  Action toggle(bool connected, bool retry_pending,
                AutoReconnectBackoff& backoff) noexcept {
    retry_suppressed_until_connected_ = true;
    backoff.cancel();
    if (connected) {
      manually_offline_ = true;
      return Action::Disconnect;
    }
    if (retry_pending) {
      manually_offline_ = true;
      return Action::CancelRetry;
    }
    manually_offline_ = false;
    return Action::Connect;
  }

  void prepareExplicitConnectionAttempt() noexcept {
    retry_suppressed_until_connected_ = false;
    manually_offline_ = false;
  }

  void markConnected(AutoReconnectBackoff& backoff) noexcept {
    retry_suppressed_until_connected_ = false;
    manually_offline_ = false;
    backoff.resetAfterConnection();
  }

  bool scheduleRetry(bool auto_reconnect, bool eligible,
                     AutoReconnectBackoff::TimePoint now,
                     AutoReconnectBackoff& backoff) const noexcept {
    if (!auto_reconnect || !eligible || retry_suppressed_until_connected_) {
      return false;
    }
    backoff.scheduleAfterFailure(now);
    return true;
  }

  bool setAutoReconnect(bool enabled, bool eligible,
                        AutoReconnectBackoff::TimePoint now,
                        AutoReconnectBackoff& backoff) const noexcept {
    if (!enabled) {
      backoff.cancel();
      return false;
    }
    return scheduleRetry(true, eligible, now, backoff);
  }

  bool retrySuppressedUntilConnected() const noexcept {
    return retry_suppressed_until_connected_;
  }

  bool manuallyOffline() const noexcept { return manually_offline_; }

 private:
  bool retry_suppressed_until_connected_ = false;
  bool manually_offline_ = false;
};
