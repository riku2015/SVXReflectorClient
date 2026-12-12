# SvxReflector Linux client (source port)

This folder is the Linux platform layer of the SvxReflector client. It reuses, without
modification, the shared C++ core (`../svxreflector_client_core`), the UI text component
(`../svxreflector_client_ui`) and the macOS reference desktop sources (`main.cpp`,
`simple_gui.cpp` and the speech-history storage/reader sources). The feature baseline is the
[macOS reference guide](../svxreflector_client_macos/README.md).

**Status:** source-only. There is no approved Linux distribution target, libc baseline or
CPU baseline. This release copy itself has **not** been built: the only Linux build so far was
an earlier development tree on Ubuntu 24.04 x86_64 (amd64), and that result does not carry over
to this copy automatically. This release copy was checked at source and build-configuration
level only: referenced files, include paths and the declared symbols the Linux backends
implement were reviewed, but no build was run. A full compile and CTest run on a Linux toolchain
is the verification step (commands below). The application has not been started and no GUI,
audio-device, microphone, PTT/TX or Wayland behaviour is confirmed. Do not treat a successful
build as proof of runtime behaviour.

## What is here

- `CMakeLists.txt` — a build that requires a Linux toolchain and reads the version and build
  number from the shared files at the release root. Target: `svxreflector-client-linux`.
  There is no install, packaging or release definition.
- `src/audio_backend_linux.cpp` — a 48 kHz mono S16 audio backend using SDL2 default input
  and output devices. The shared `AudioRx`/`AudioTx` and Opus encoding are unchanged.
  Capture and playback run concurrently.
- `src/voice_history_player_linux.cpp` — speech-history playback through an SDL2 queue and the
  shared `TempoProcessor`/Sonic library. The same speeds (75/100/150/200 %), mute behaviour,
  auto-next, end-of-queue and 5 s stall limit as the macOS/Windows ports are kept.
- `src/ptt_tone_linux.cpp` — plays the shared 300 Hz / 50 ms PTT cue PCM on its own SDL2 output
  and initializes the SDL audio subsystem on demand. It provides the shared
  `svx::macos::playPttTone()` symbol used by `main.cpp`; the name is a porting seam, not a
  macOS dependency. The cue never reaches the microphone, the Opus encoder or the network.
- `src/native_language_menu_linux.cpp` — a GTK3 radio menu for language and profile selection,
  a popup anchored to the SDL window's X11 native window, XDG-based main-window position
  persistence and settings-window placement. On non-X11 backends (for example Wayland) the
  menu opens at the pointer.
- `src/linux_port_policy.hpp` — pure XDG-path and window-placement helpers, tested without a
  GUI, audio or network.
- `src/voice_history_output_pcm.hpp` — the shared mute helper used by the SDL history player.
- `tests/` — the Linux policy test plus the shared offline test harnesses (protocol, audio,
  TX safety, reconnect intent, history, UI texts).
- `packaging/appimage/` — an AppImage type-2 packaging helper (`AppRun`, desktop entry, icon,
  `build-appimage.sh`, `APPIMAGE-RUNTIME-NOTICE.txt` and a guide). It wraps an
  already-built, verified package tree; it does not compile the application. See
  [packaging/appimage/README.md](packaging/appimage/README.md).

The shared `main.cpp` in this release snapshot stores a new GUI profile's port as `5300` and
does not ship a default host, username or password. Saved profiles persist address, port and
username; see [Security and storage](#security-and-storage) for the password behaviour.

## Requirements

Build on Linux with:

- CMake 3.20 or later and a C++17 compiler (GCC 9 or later recommended; `std::filesystem` is
  used directly, which needs no extra library on these versions)
- `pkg-config`
- OpenSSL 3.0 or later (development headers and libraries)
- Opus (development headers and libraries)
- SDL2 2.0.18 or later
- GTK+ 3.22 or later
- SQLite3 (development headers and libraries)
- Python 3 (only for the `ui_texts_json_test` CTest case)

On Ubuntu 24.04 the required development packages are:

```sh
sudo apt-get update
sudo apt-get install build-essential cmake pkg-config \
  libssl-dev libopus-dev libsdl2-dev libsqlite3-dev libgtk-3-dev python3
```

These packages also provide the versions seen in the earlier Ubuntu 24.04 x86_64 development
build: OpenSSL 3.0.x, Opus 1.4, SDL2 2.30, SQLite 3.45 and GTK 3.24.

## Build

Run every command from the **root of the release tree** (the directory that contains
`CLIENT_VERSION`, `svxreflector_client_core/`, `svxreflector_client_ui/`,
`svxreflector_client_macos/` and `svxreflector_client_linux/`). Keep all shared directories in
the same tree even if you build only the Linux client.

Configure and build the application:

```sh
cmake -S svxreflector_client_linux -B build-linux -DCMAKE_BUILD_TYPE=Release
cmake --build build-linux --target svxreflector-client-linux --parallel
```

To also build and run the offline tests:

```sh
cmake -S svxreflector_client_linux -B build-linux
cmake --build build-linux --parallel
ctest --test-dir build-linux --output-on-failure
```

`CMakeLists.txt` stops with a fatal error unless the configured target is Linux. `CTest` is
enabled by default, so the tests above are built unless you pass `-DBUILD_TESTING=OFF`.

### Build output

- Application: `build-linux/svxreflector-client-linux` (a dynamically linked executable).
- Static helper libraries and the CTest executables: also under `build-linux/`.
- `build-linux/compile_commands.json` is generated for editor/clangd use.

### Offline tests configured by this release

The release build defines 23 CTest cases: 21 in this project and 2 from the shared UI catalog
(`ui_texts_catalog_test`, `ui_texts_json_test`). Run `ctest` to verify them on your machine.
The tests do not use server credentials, microphones or speakers. They check source-level
logic, not physical audio, GUI rendering or network behaviour.

## Installation, signing and ABI limits

- There is **no** `install` rule, CPack configuration or signing step. A local build is not a
  distribution package.
- A binary built on Ubuntu 24.04 **x86_64 (amd64)** is a dynamically linked ELF. In the earlier
  development build its highest GLIBC symbol version was 2.38, so such a binary requires
  glibc >= 2.38. Hosts whose glibc is older than 2.38 are below that baseline and are not
  supported by that binary.
- There is no universal ABI. x86_64 (amd64) is the only architecture the development build
  exercised; **ARM64 (aarch64)**, musl-based systems and any other architecture need their own
  build. glibc, the dynamic loader and the kernel are always taken from the host.
- To produce a distributable artifact, build on the oldest distribution you intend to support,
  or in an equivalent container, and package the required user-space libraries alongside the
  executable.

## AppImage packaging (optional)

`packaging/appimage/build-appimage.sh` wraps an **already-built and verified** x86_64 package
tree into an AppImage type 2 by prepending the upstream AppImage type-2 runtime. It does not
recompile, strip, patch or otherwise change the packaged binaries.

This is a packaging helper only. It is separated from, and does not replace, a from-source
build: producing the input package tree (application binary, bundled `lib/`, launcher,
`BUILD-INFO.txt` and `SHA256SUMS`) is a separate packaging step that is not included in this
release. The runtime binary is also an external input. Full prerequisites, commands and
redistribution obligations are in [packaging/appimage/README.md](packaging/appimage/README.md).
The resulting AppImage has not been runtime-tested, signed or provided with zsync update data.

## Security and storage

- **V1 audio and heartbeat are unencrypted.** Use V1 only in an isolated test network with test
  credentials. Never enter production credentials on a test server.
- There is no default host, username or password. Set the server address, port and your own
  credentials in the application's server settings. The port prefill for a new profile is
  `5300`; it is only a form prefill.
- Profiles are written to the XDG settings file `~/.config/svxreflector-client/client-settings.ini`.
  In this release snapshot the shared `main.cpp` clears GUI profile passwords on Linux before
  saving, so passwords are kept only for the session and are not written to disk. Address, port
  and username are persisted. Base64 is used elsewhere only as an encoding, never as
  encryption; no keyring is used.
- The main-window position is stored under the same XDG config directory
  (`window-geometry`). The settings directory is created with `0700` permissions.
- Speech history is local and unencrypted, as in the macOS reference. Desktop lock, suspend and
  system audio interruptions are outside this source port's test coverage.
- Physical audio devices, the GTK menu under X11 and Wayland, PTT and TX are all unverified.
  PTT/TX and microphone/speaker use require a separate explicit test approval; they are not part
  of a build or offline test.

## Open parity gaps

- SDL default devices, the GTK language menu and Wayland anchoring must be confirmed on a target
  machine. Automated tests do not prove physical audio, microphone, PTT or TX.
- Wayland popup anchoring of the SDL window is unconfirmed; on X11 the popup is anchored as a
  GDK foreign window and the anchor is scaled from the renderer's logical canvas to GTK window
  coordinates.

## License

The project's own client code is licensed under the GNU General Public License version 3
**only** (`GPL-3.0-only`). See [LICENSE](../LICENSE) and
[THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md). Third-party components keep their own
terms; for example, the vendored Sonic library is Apache-2.0 and Opus and the AppImage runtime
have their own notices, which are listed with their sources.

**Platform build guides:** [macOS](../svxreflector_client_macos/README.md) · [Windows](../svxreflector_client_windows/README.md) · [Android](../svxreflector_client_android/README.md) · [iOS](../svxreflector_client_ios/README.md) · [Linux](../svxreflector_client_linux/README.md)

[V1 security limitations](../SECURITY.md) · [License](../LICENSE) · [Release overview](../README.md)