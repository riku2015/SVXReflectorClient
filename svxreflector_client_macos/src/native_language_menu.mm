#import <Cocoa/Cocoa.h>
#import <objc/runtime.h>

#include "native_language_menu.hpp"
#include "window_geometry.hpp"

#include <SDL_syswm.h>

#include <string>

@interface SvxWindowPositionTracker : NSObject
@property(nonatomic, weak) NSWindow* window;
- (void)windowMoved:(NSNotification*)notification;
@end

@interface SvxLanguageMenuTarget : NSObject
@property(nonatomic) NSInteger selectedIndex;
- (void)selectLanguage:(id)sender;
@end

@implementation SvxWindowPositionTracker
- (void)windowMoved:(NSNotification*)notification {
  NSWindow* window = notification.object;
  [[NSUserDefaults standardUserDefaults]
      setObject:NSStringFromPoint(window.frame.origin)
         forKey:@"SvxReflectorMainWindowOrigin"];
}
@end

@implementation SvxLanguageMenuTarget
- (void)selectLanguage:(id)sender {
  self.selectedIndex = [sender tag];
}
@end

namespace {

NSString* makeNSString(const std::string& value) {
  return [[NSString alloc] initWithBytes:value.data()
                                  length:value.size()
                                encoding:NSUTF8StringEncoding];
}

NSWindow* cocoaWindowFor(SDL_Window* window) {
  if (window == nullptr) {
    return nil;
  }
  SDL_SysWMinfo window_info{};
  SDL_VERSION(&window_info.version);
  if (SDL_GetWindowWMInfo(window, &window_info) != SDL_TRUE ||
      window_info.subsystem != SDL_SYSWM_COCOA) {
    return nil;
  }
  return window_info.info.cocoa.window;
}

}  // namespace

void restoreAndTrackMainWindowPosition(SDL_Window* window) {
  NSWindow* cocoa_window = cocoaWindowFor(window);
  if (cocoa_window == nil) {
    return;
  }
  NSUserDefaults* defaults = [NSUserDefaults standardUserDefaults];
  NSString* saved = [defaults stringForKey:@"SvxReflectorMainWindowOrigin"];
  if (saved != nil) {
    NSPoint origin = NSPointFromString(saved);
    NSRect frame = cocoa_window.frame;
    frame.origin = origin;
    const CGFloat titlebar_height = MAX(24.0, cocoa_window.frame.size.height -
                                                 cocoa_window.contentView.frame.size.height);
    BOOL visible = NO;
    for (NSScreen* screen in NSScreen.screens) {
      const NSRect work = screen.visibleFrame;
      if (window_geometry::titlebarWithinWorkArea(
              {frame.origin.x, frame.origin.y, frame.size.width, frame.size.height},
              {work.origin.x, work.origin.y, work.size.width, work.size.height},
              titlebar_height)) {
        visible = YES;
        break;
      }
    }
    if (!visible && NSScreen.screens.count > 0) {
      const NSRect work = NSScreen.mainScreen.visibleFrame;
      const window_geometry::Rect adjusted = window_geometry::keepTitlebarReachable(
          {frame.origin.x, frame.origin.y, frame.size.width, frame.size.height},
          {work.origin.x, work.origin.y, work.size.width, work.size.height},
          titlebar_height);
      frame.origin = NSMakePoint(adjusted.x, adjusted.y);
    }
    [cocoa_window setFrameOrigin:frame.origin];
  }
  SvxWindowPositionTracker* tracker = [[SvxWindowPositionTracker alloc] init];
  tracker.window = cocoa_window;
  [[NSNotificationCenter defaultCenter]
      addObserver:tracker selector:@selector(windowMoved:)
             name:NSWindowDidMoveNotification object:cocoa_window];
  static char tracker_key;
  objc_setAssociatedObject(cocoa_window, &tracker_key, tracker,
                           OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}

void positionSettingsWindowNearMain(SDL_Window* settings_window,
                                    SDL_Window* main_window) {
  NSWindow* settings = cocoaWindowFor(settings_window);
  NSWindow* main = cocoaWindowFor(main_window);
  if (settings == nil || main == nil) {
    return;
  }
  NSRect frame = settings.frame;
  NSRect main_frame = main.frame;
  frame.origin = NSMakePoint(NSMaxX(main_frame) + 12,
                             NSMaxY(main_frame) - frame.size.height);
  NSScreen* screen = main.screen != nil ? main.screen : NSScreen.mainScreen;
  const NSRect work = screen.visibleFrame;
  const window_geometry::Rect adjusted = window_geometry::keepTitlebarReachable(
      {frame.origin.x, frame.origin.y, frame.size.width, frame.size.height},
      {work.origin.x, work.origin.y, work.size.width, work.size.height}, 28.0);
  [settings setFrameOrigin:NSMakePoint(adjusted.x, adjusted.y)];
}

bool activateNativeWindowIfAppActive(SDL_Window* window) {
  if (![NSApp isActive]) {
    return false;
  }
  NSWindow* cocoa_window = cocoaWindowFor(window);
  if (cocoa_window == nil) {
    return false;
  }
  [cocoa_window makeKeyAndOrderFront:nil];
  return true;
}

std::optional<std::size_t> showNativeLanguageMenu(
    SDL_Window* window, const SDL_Rect& anchor,
    const std::vector<std::string>& labels, std::size_t selected_index) {
  if (window == nullptr || labels.empty() ||
      selected_index >= labels.size()) {
    return std::nullopt;
  }

  NSWindow* cocoa_window = cocoaWindowFor(window);
  if (cocoa_window == nil) {
    return std::nullopt;
  }
  NSView* content_view = cocoa_window.contentView;
  if (content_view == nil) {
    return std::nullopt;
  }

  @autoreleasepool {
    NSMenu* menu = [[NSMenu alloc] initWithTitle:@""];
    SvxLanguageMenuTarget* target = [[SvxLanguageMenuTarget alloc] init];
    target.selectedIndex = -1;

    for (std::size_t index = 0; index < labels.size(); ++index) {
      NSString* title = makeNSString(labels[index]);
      if (title == nil) {
        continue;
      }
      NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:title
                                                   action:@selector(selectLanguage:)
                                            keyEquivalent:@""];
      item.target = target;
      item.tag = static_cast<NSInteger>(index);
      item.state = index == selected_index ? NSControlStateValueOn
                                            : NSControlStateValueOff;
      [menu addItem:item];
    }

    if (menu.numberOfItems == 0) {
      return std::nullopt;
    }

    const NSRect bounds = content_view.bounds;
    const CGFloat scale_x = bounds.size.width / 440.0;
    const CGFloat scale_y = bounds.size.height / 660.0;
    const NSPoint location = NSMakePoint(
        anchor.x * scale_x,
        bounds.size.height - (anchor.y + anchor.h) * scale_y);
    [menu popUpMenuPositioningItem:nil atLocation:location inView:content_view];

    if (target.selectedIndex < 0 ||
        static_cast<std::size_t>(target.selectedIndex) >= labels.size()) {
      return std::nullopt;
    }
    return static_cast<std::size_t>(target.selectedIndex);
  }
}
