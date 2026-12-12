# SvxReflector iOS client (V1)

An experimental SwiftUI-based iOS client for the SvxReflector system (V1 protocol, unencrypted traffic). This folder is a release copy: source code, offline tests and iOS build files without signatures, provisioning profiles, Git history, build outputs or images.

## Security and connection identity

- The application does **not** contain preconfigured test or production credentials or a default host. A fresh installation does not connect to anything until the user enters and saves the server address, port, username and password.
- The runtime explicitly requires a valid address and identifier: an empty host, port 0 or an empty username is rejected before the first socket attempt. The previous test credential fallback has been removed and is not used in any form.
- The port prefill for a new profile is `5300`; it is only a form prefill, not a connection address.
- V1 audio and heartbeat are **unencrypted**. Use the connection only in an isolated test environment with test credentials. Do not enter production credentials on the test server.
- Profiles and their passwords are stored in the device's `UserDefaults` settings in JSON/Base64 form. Base64 is not encryption.

## Required tools

- macOS (the build must be done on macOS)
- Xcode with the iOS SDK and `xcodebuild`/`xcrun`; the target is `iphoneos`
- CMake >= 3.25
- Xcode

No network downloads: the vendored Opus source in `third_party/opus-1.5.2/` is compiled as part of the build, and SQLite is taken from the iOS SDK (see below).

## Release tree structure

This iOS folder assumes the following sibling entries in the same release tree (they are delivered separately):

```
SVXReflectorClient/
  CLIENT_VERSION / CLIENT_BUILD_NUMBER / client_version.cmake
  svxreflector_client_ios/          <- this folder
  svxreflector_client_core/         <- shared protocol/audio core
  svxreflector_client_ui/ui_texts.json
  svxreflector_client_macos/src/    <- shared speech history sources (voice_history*, history-usage-policy)
  third_party/opus-1.5.2/            <- vendored Opus source (extracted)
```

Paths are relative so that the whole tree can be moved anywhere. The iOS build does not fetch anything from the network: the CMake project requires the vendored `third_party/opus-1.5.2/CMakeLists.txt` and compiles that source, and SQLite is taken from the iphoneos SDK via `xcrun --sdk iphoneos --show-sdk-path`. No archive is unpacked.

## Build

### Unsigned iphoneos verification build

The deployment target is iOS 15.0, architecture arm64, SDK `iphoneos`. The simulator is not supported with this build configuration (CMake pins the SDK, architecture and supported platforms to the `iphoneos` device), so the simplest check is an unsigned device SDK build:

```sh
cmake -S svxreflector_client_ios -B build-ios -G Xcode \
  -DCMAKE_SYSTEM_NAME=iOS \
  -DCMAKE_OSX_SYSROOT=iphoneos \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0 \
  -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DCMAKE_XCODE_GENERATE_SCHEME=ON \
  -DSVX_IOS_CODE_SIGNING=OFF && \
xcodebuild -project build-ios/SvxReflectorIOS.xcodeproj \
  -scheme SvxReflectorIOS -destination 'generic/platform=iOS' \
  CODE_SIGNING_ALLOWED=NO build
```

> Use the actual generated project path above (`build-ios/SvxReflectorIOS.xcodeproj`; the generator creates the top-level project only). The products are `SvxReflector.app` with the embedded `SvxReflectorLiveActivityExtension.appex`, under `build-ios/Release-iphoneos/` (or `build-ios/Debug-iphoneos/`).

### On device with your own team and bundle ID

Your own development team and bundle ID are set with CMake parameters — the release copy does not include anyone's personal team, account or provisioning profile, and they must not be added to the repository:

```sh
cmake -S svxreflector_client_ios -B build-ios -G Xcode \
  -DCMAKE_SYSTEM_NAME=iOS \
  -DCMAKE_OSX_SYSROOT=iphoneos \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0 \
  -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DCMAKE_XCODE_GENERATE_SCHEME=ON \
  -DSVX_IOS_BUNDLE_ID="com.example.svxreflector" \
  -DSVX_IOS_DEVELOPMENT_TEAM="YOURTEAMID" \
  -DSVX_IOS_CODE_SIGNING=ON
# after that: open build-ios/SvxReflectorIOS.xcodeproj in Xcode,
# select your own team, or build with xcodebuild for the destination device
```

`SVX_IOS_LIVEACTIVITY_BUNDLE_ID` is automatically derived as `<bundle>.liveactivity`; it can also be set separately. The Live Activity extension requires iOS 16.1+, the main application iOS 15.0+. Both targets use `CODE_SIGN_STYLE=Automatic`: `SVX_IOS_CODE_SIGNING` maps to `CODE_SIGNING_ALLOWED`, and `SVX_IOS_DEVELOPMENT_TEAM` fills `DEVELOPMENT_TEAM` (empty means Xcode automatic signing or an unsigned compile-check).

### Parameters summary

| Parameter | Default | Meaning |
|---|---|---|
| `SVX_IOS_BUNDLE_ID` | `fi.svxlink.client.ios` | Bundle ID of the main application (replace with your own) |
| `SVX_IOS_LIVEACTIVITY_BUNDLE_ID` | `<SVX_IOS_BUNDLE_ID>.liveactivity` | Bundle ID of the Live Activity extension |
| `SVX_IOS_DEVELOPMENT_TEAM` | `""` | Apple development team ID for device builds |
| `SVX_IOS_CODE_SIGNING` | `ON` | `CODE_SIGNING_ALLOWED` setting for the app and the extension |

Version and build number come from the `CLIENT_VERSION` and `CLIENT_BUILD_NUMBER` files at the root of the release tree; they are not hardcoded in this folder.

## Installing on a device

Installation uses a signed IPA and a developer profile suitable for the device. This release copy is not signed with the author's keys. When installing on a device, verify the target UDID and the profile used; the installation itself does not launch the application and is not a runtime test.

## Tests

The `tests/` folder contains offline tests (Swift/C++) that do not open network or audio devices; their input values are clearly fictitious test values and not the application's default credentials. For example, a profile test:

```sh
swiftc -O svxreflector_client_ios/src/IOSServerProfiles.swift \
  svxreflector_client_ios/tests/IOSServerProfilesOfflineTests.swift \
  -o /tmp/ios-server-profiles-test && /tmp/ios-server-profiles-test
```

C++ offline tests are built by the host-side test system; they check shared protocol/codec/PCM handling and not iOS's AVAudioEngine, microphone permission or physical RX/TX audio. Device behaviour (microphone permission during PTT, routes, duty/busy locking, TX on an isolated test reflector) is verified on a physical device.

## Limitations

- V1/OPUS only; IPv4 (DNS names are resolved to IPv4), no IPv6.
- iOS may limit background audio, Live Activity updates and process lifetime; a plist setting does not guarantee a persistent socket.
- This is a development-stage client, not a production-ready distribution without your own signing, bundle ID and device and network testing.

## License

GPL-3.0-only (GNU GPLv3, only this version) — see the project root `LICENSE`. Copyright (c) 2026 SvxReflector Client contributors. Third-party components retain their own license terms (e.g., Opus libopus and Sonic, see `svxreflector_client_core/third_party/sonic/LICENSE`).

**Platform build guides:** [macOS](../svxreflector_client_macos/README.md) · [Windows](../svxreflector_client_windows/README.md) · [Android](../svxreflector_client_android/README.md) · [iOS](../svxreflector_client_ios/README.md) · [Linux](../svxreflector_client_linux/README.md)