#pragma once

#if defined(__APPLE__)

// Sets the running application's macOS Dock/application icon explicitly from
// the bundle's AppIcon.icns.
//
// SDL assigns NSApp.applicationIconImage only from
// SDL_SetWindowIcon() -> Cocoa_SetWindowIcon(); it never applies the bundled
// icon on its own, so without an explicit assignment the Dock relies entirely
// on macOS's default bundle-icon resolution. This helper makes the intended
// icon explicit instead.
//
// Must be called on the main thread after SDL has initialized the video
// subsystem (i.e. after NSApplication exists), for example right after the
// GUI object has been constructed. It never changes code signing or the
// bundle contents, and it is a no-op if the icon resource or NSApplication is
// unavailable.
void svx_macos_apply_bundle_app_icon();

#endif  // defined(__APPLE__)