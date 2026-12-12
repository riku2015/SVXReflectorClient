#ifdef _WIN32
#include <SDL.h>
#include <SDL_system.h>
#include <windows.h>

#include "windows_power_signal.hpp"

namespace windows_power_signal {
static_assert(Bridge::power_broadcast_message == WM_POWERBROADCAST);
static_assert(Bridge::suspend_signal == PBT_APMSUSPEND);
static_assert(Bridge::resume_automatic_signal == PBT_APMRESUMEAUTOMATIC);
static_assert(Bridge::resume_suspend_signal == PBT_APMRESUMESUSPEND);
static_assert(Bridge::resume_critical_signal == PBT_APMRESUMECRITICAL);
namespace {
void SDLCALL windowsMessageCallback(void* userdata, void* hwnd,
                                    unsigned int message, Uint64 wparam,
                                    Sint64) {
  auto* hook = static_cast<Hook*>(userdata);
  if (hook != nullptr) hook->receive(hwnd, message, wparam);
}
}  // namespace

Hook::~Hook() { unregister(); }

bool Hook::registerForMainWindow(void* hwnd, Bridge& bridge) noexcept {
  unregister();
  if (hwnd == nullptr) return false;
  hwnd_ = hwnd;
  bridge_ = &bridge;
  bridge_->registerWindow(hwnd);
  SDL_SetWindowsMessageHook(&windowsMessageCallback, this);
  registered_ = true;
  return true;
}

void Hook::unregister() noexcept {
  if (!registered_) return;
  SDL_SetWindowsMessageHook(nullptr, nullptr);
  registered_ = false;
  hwnd_ = nullptr;
  if (bridge_ != nullptr) bridge_->unregister();
  bridge_ = nullptr;
}

}  // namespace windows_power_signal
#endif
