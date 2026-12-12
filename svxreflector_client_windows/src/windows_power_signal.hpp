#pragma once

#include <atomic>
#include <cstdint>

namespace windows_power_signal {

class Bridge {
 public:
  void registerWindow(void* hwnd) noexcept {
    hwnd_.store(hwnd, std::memory_order_release);
    resume_seen_.store(false, std::memory_order_release);
    pending_recovery_.store(false, std::memory_order_release);
    pending_release_.store(false, std::memory_order_release);
  }

  void unregister() noexcept {
    hwnd_.store(nullptr, std::memory_order_release);
    pending_recovery_.store(false, std::memory_order_release);
    pending_release_.store(false, std::memory_order_release);
  }

  void receive(void* hwnd, unsigned int message, std::uint64_t wparam) noexcept {
    if (hwnd == nullptr || hwnd != hwnd_.load(std::memory_order_acquire) ||
        message != power_broadcast_message) return;
    if (wparam == suspend_signal) {
      resume_seen_.store(false, std::memory_order_release);
      pending_release_.store(true, std::memory_order_release);
    } else if (wparam == resume_automatic_signal ||
               wparam == resume_suspend_signal ||
               wparam == resume_critical_signal) {
      pending_release_.store(true, std::memory_order_release);
      if (!resume_seen_.exchange(true, std::memory_order_acq_rel)) {
        pending_recovery_.store(true, std::memory_order_release);
      }
    }
  }

  struct Intent {
    bool recover = false;
    bool release_ptt = false;
  };

  Intent takeIntent() noexcept {
    return {pending_recovery_.exchange(false, std::memory_order_acq_rel),
            pending_release_.exchange(false, std::memory_order_acq_rel)};
  }

  static constexpr unsigned int power_broadcast_message = 0x0218;
  static constexpr std::uint64_t suspend_signal = 0x0004;
  static constexpr std::uint64_t resume_automatic_signal = 0x0012;
  static constexpr std::uint64_t resume_suspend_signal = 0x0007;
  static constexpr std::uint64_t resume_critical_signal = 0x0006;

 private:
  std::atomic<void*> hwnd_{nullptr};
  std::atomic<bool> resume_seen_{false};
  std::atomic<bool> pending_recovery_{false};
  std::atomic<bool> pending_release_{false};
};

#ifdef _WIN32
class Hook {
 public:
  Hook() = default;
  ~Hook();
  Hook(const Hook&) = delete;
  Hook& operator=(const Hook&) = delete;

  bool registerForMainWindow(void* hwnd, Bridge& bridge) noexcept;
  void unregister() noexcept;
  void receive(void* hwnd, unsigned int message, std::uint64_t wparam) noexcept {
    if (bridge_ != nullptr) bridge_->receive(hwnd, message, wparam);
  }

 private:
  void* hwnd_ = nullptr;
  Bridge* bridge_ = nullptr;
  bool registered_ = false;
};
#endif

}  // namespace windows_power_signal
