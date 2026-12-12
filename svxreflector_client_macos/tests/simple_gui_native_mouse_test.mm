#import <Cocoa/Cocoa.h>
#import <ApplicationServices/ApplicationServices.h>

#include "simple_gui.hpp"
#include "native_language_menu.hpp"

#include <SDL.h>
#include <SDL_syswm.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

struct Record {
  Uint32 type;
  Uint32 window_id;
  int x;
  int y;
  Uint32 state;
};
std::vector<Record> records;
bool synthetic_left_button_down = false;
CGPoint synthetic_mouse_location = CGPointZero;

int SDLCALL watchEvent(void*, SDL_Event* event) {
  if (event->type == SDL_MOUSEBUTTONDOWN ||
      event->type == SDL_MOUSEBUTTONUP) {
    records.push_back({event->type, event->button.windowID, event->button.x,
                       event->button.y, SDL_GetMouseState(nullptr, nullptr)});
  } else if (event->type == SDL_MOUSEMOTION) {
    records.push_back({event->type, event->motion.windowID, event->motion.x,
                       event->motion.y, event->motion.state});
  }
  return 1;
}

void require(bool ok, const char* message) {
  if (!ok) throw std::runtime_error(message);
}

NSWindow* nativeWindow(SDL_Window* window) {
  SDL_SysWMinfo info{};
  SDL_VERSION(&info.version);
  require(SDL_GetWindowWMInfo(window, &info) == SDL_TRUE &&
              info.subsystem == SDL_SYSWM_COCOA,
          "SDL window did not expose its Cocoa NSWindow");
  return info.info.cocoa.window;
}

void pump(SimpleGui& gui, int milliseconds = 40) {
  const auto until = std::chrono::steady_clock::now() +
                     std::chrono::milliseconds(milliseconds);
  while (std::chrono::steady_clock::now() < until) {
    (void)gui.pollEvents(true, false);
    [NSApp updateWindows];
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
}

CGPoint screenPoint(SDL_Window* window, double x, double y,
                    double logical_width, double logical_height) {
  NSWindow* native = nativeWindow(window);
  NSView* content = native.contentView;
  const CGFloat sx = content.bounds.size.width / logical_width;
  const CGFloat sy = content.bounds.size.height / logical_height;
  const NSPoint p = [content convertPoint:NSMakePoint(
      x * sx, content.bounds.size.height - y * sy) toView:nil];
  const NSPoint s = [native convertPointToScreen:p];
  return CGPointMake(s.x, NSScreen.mainScreen.frame.size.height - s.y);
}

void postMove(CGPoint point) {
  CGEventRef event = CGEventCreateMouseEvent(nullptr, kCGEventMouseMoved,
                                             point, kCGMouseButtonLeft);
  require(event != nullptr, "CGEventCreateMouseEvent(move) failed");
  CGEventPost(kCGHIDEventTap, event);
  CFRelease(event);
}

void postButton(CGEventType type, CGPoint point) {
  CGEventRef event = CGEventCreateMouseEvent(nullptr, type, point,
                                              kCGMouseButtonLeft);
  require(event != nullptr, "CGEventCreateMouseEvent(button) failed");
  CGEventPost(kCGHIDEventTap, event);
  if (type == kCGEventLeftMouseDown) {
    synthetic_left_button_down = true;
    synthetic_mouse_location = point;
  } else if (type == kCGEventLeftMouseUp) {
    synthetic_left_button_down = false;
  }
  CFRelease(event);
}

void releaseSyntheticButtonAfterFailure() {
  if (!synthetic_left_button_down) return;
  CGEventRef release = CGEventCreateMouseEvent(
      nullptr, kCGEventLeftMouseUp, synthetic_mouse_location, kCGMouseButtonLeft);
  if (release != nullptr) {
    CGEventPost(kCGHIDEventTap, release);
    CFRelease(release);
  }
  synthetic_left_button_down = false;
}

void snapshot(const char* label) {
  const Uint32 buttons = SDL_GetMouseState(nullptr, nullptr);
  std::printf("%s SDL_LEFT=%s mask=0x%x records=%zu", label,
              (buttons & SDL_BUTTON_LMASK) != 0 ? "DOWN" : "UP", buttons,
              records.size());
  for (const Record& event : records) {
    const char* name = event.type == SDL_MOUSEBUTTONDOWN ? "DOWN" :
                       event.type == SDL_MOUSEBUTTONUP ? "UP" : "MOVE";
    std::printf(" [%s win=%u xy=%d,%d state=0x%x]", name, event.window_id,
                event.x, event.y, event.state);
  }
  std::puts("");
  records.clear();
}

bool waitFor(SimpleGui& gui, Uint32 type, int milliseconds = 1500) {
  const auto until = std::chrono::steady_clock::now() +
                     std::chrono::milliseconds(milliseconds);
  while (std::chrono::steady_clock::now() < until) {
    (void)gui.pollEvents(true, false);
    [NSApp updateWindows];
    if (std::any_of(records.begin(), records.end(),
                    [type](const Record& event) { return event.type == type; })) {
      return true;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  return false;
}

}  // namespace

int main() {
  @autoreleasepool {
    try {
      [NSApplication sharedApplication];
      [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
      [NSApp activateIgnoringOtherApps:YES];
      SimpleGui gui([](const std::vector<std::string>&, std::size_t)
                        -> std::optional<std::size_t> { return std::nullopt; });
      gui.render(SimpleGuiState{});
      SDL_Window* main = SDL_GetWindowFromID(1);
      require(main != nullptr, "Native test main window missing");
      SDL_AddEventWatch(watchEvent, nullptr);
      pump(gui, 200);

      CGPoint settings_point = screenPoint(main, 360, 49, 400, 680);
      postMove(settings_point);
      require(waitFor(gui, SDL_MOUSEMOTION), "Settings-target mouse motion not delivered");
      snapshot("BEFORE settings-open click");
      postButton(kCGEventLeftMouseDown, settings_point);
      require(waitFor(gui, SDL_MOUSEBUTTONDOWN), "Settings-open DOWN not delivered");
      snapshot("AFTER settings-open DOWN");
      postButton(kCGEventLeftMouseUp, settings_point);
      require(waitFor(gui, SDL_MOUSEBUTTONUP), "Settings-open UP not delivered");
      snapshot("AFTER settings-open UP");

      SDL_Window* settings = nullptr;
      for (Uint32 id = 1; id < 128; ++id) {
        SDL_Window* candidate = SDL_GetWindowFromID(id);
        if (candidate != nullptr && candidate != main) settings = candidate;
      }
      require(settings != nullptr, "Settings window was not created by native click");
      pump(gui);
      const Uint32 settings_id = SDL_GetWindowID(settings);
      const CGPoint back_point = screenPoint(settings, 220, 617, 440, 660);
      postMove(back_point);
      require(waitFor(gui, SDL_MOUSEMOTION), "Settings-Back mouse motion not delivered");
      snapshot("BEFORE Settings Back DOWN");
      postButton(kCGEventLeftMouseDown, back_point);
      require(waitFor(gui, SDL_MOUSEBUTTONDOWN), "Settings-Back DOWN not delivered");
      snapshot("IMMEDIATELY AFTER Settings Back DOWN/handler");
      std::printf("Settings SDL window exists immediately after DOWN: %s\n",
                  SDL_GetWindowFromID(settings_id) != nullptr ? "yes" : "no");
      postButton(kCGEventLeftMouseUp, back_point);
      const bool back_up_seen = waitFor(gui, SDL_MOUSEBUTTONUP, 800);
      snapshot("AFTER Settings Back UP wait");
      std::printf("Settings Back UP received: %s; settings window exists: %s\n",
                  back_up_seen ? "yes" : "no",
                  SDL_GetWindowFromID(settings_id) != nullptr ? "yes" : "no");
      pump(gui);

      const CGPoint audio_point = screenPoint(main, 318, 49, 400, 680);
      postMove(audio_point);
      require(waitFor(gui, SDL_MOUSEMOTION), "Audio-target mouse motion not delivered");
      snapshot("BEFORE first Audio DOWN");
      postButton(kCGEventLeftMouseDown, audio_point);
      const bool audio_down_seen = waitFor(gui, SDL_MOUSEBUTTONDOWN, 800);
      snapshot("AFTER first Audio DOWN");
      postButton(kCGEventLeftMouseUp, audio_point);
      const bool audio_up_seen = waitFor(gui, SDL_MOUSEBUTTONUP, 800);
      snapshot("AFTER first Audio UP");
      int window_count = 0;
      for (Uint32 id = 1; id < 128; ++id) {
        if (SDL_GetWindowFromID(id) != nullptr) ++window_count;
      }
      std::printf("FINAL audio_down=%s audio_up=%s windows=%d SDL_LEFT=0x%x\n",
                  audio_down_seen ? "yes" : "no", audio_up_seen ? "yes" : "no",
                  window_count, SDL_GetMouseState(nullptr, nullptr));
      SDL_DelEventWatch(watchEvent, nullptr);
      return audio_down_seen && audio_up_seen && window_count == 2 ? 0 : 1;
    } catch (const std::exception& error) {
      releaseSyntheticButtonAfterFailure();
      std::fprintf(stderr, "NATIVE_MOUSE_TEST_FAIL: %s\\n", error.what());
      return 1;
    }
  }
}
