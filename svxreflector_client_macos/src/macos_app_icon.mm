#include "macos_app_icon.hpp"

#if defined(__APPLE__)

#import <Cocoa/Cocoa.h>

void svx_macos_apply_bundle_app_icon() {
  @autoreleasepool {
    NSApplication* application = [NSApplication sharedApplication];
    if (application == nil) {
      return;
    }

    NSBundle* bundle = [NSBundle mainBundle];
    NSURL* icon_url = [bundle URLForResource:@"AppIcon" withExtension:@"icns"];
    if (icon_url == nil) {
      icon_url = [bundle URLForResource:@"AppIcon"
                          withExtension:@"icns"
                           subdirectory:@"Resources"];
    }
    if (icon_url == nil) {
      return;
    }

    NSImage* icon = [[NSImage alloc] initWithContentsOfURL:icon_url];
    if (icon == nil) {
      return;
    }

    [application setApplicationIconImage:icon];
  }
}

#endif  // defined(__APPLE__)