# macOS build

You need macOS, Xcode Command Line Tools and CMake 3.20 or later. Install the dependencies for example with Homebrew:

```sh
brew install cmake pkg-config opus sdl2 openssl@3 sqlite3
```

Run from the root of the release tree:

```sh
cmake -S svxreflector_client_macos -B build-macos \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$(brew --prefix openssl@3)"
cmake --build build-macos --target svxreflector-client --parallel
```

The result is `build-macos/svxreflector-client.app`. A local build is not a signed and notarized distribution package. Set the server and credentials in the application's server settings. In console mode (`--textmode`) use the `--help` guide as needed; the given password may appear in the command history or process list, so prefer the application's server profile. Without a usable connection target the console returns an error and does not attempt a connection. The V3 connection test mode requires its own certificate setup and does not provide V1's audio or PTT features.

## Architecture and deployment target

The CMake project does not pin an architecture or a deployment target, so the default build
uses the host machine's native architecture (arm64 on Apple Silicon, x86_64 on Intel) and the
installed SDK's default deployment target.

- A **universal** binary (both slices) can be requested with
  `-DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"`, but it is neither configured nor tested in this
  release copy; build and verify each slice yourself.
- **Intel / High Sierra:** the release sources include a POSIX `filesystem_compat` fallback and
  a post-link symbol check for targets below macOS 10.15. Build an x86_64 Intel app with
  `-DCMAKE_OSX_ARCHITECTURES=x86_64 -DCMAKE_OSX_DEPLOYMENT_TARGET=10.13`; the resulting local
  app is not a distributable ZIP. Package dependencies for Intel must also be x86_64 and have
  deployment compatibility with macOS 10.13.
- **Apple Silicon:** use the host-native arm64 build above; it uses the installed SDK's default
  deployment target unless explicitly set. This release does not make the arm64 output a
  High Sierra target.

## Offline tests

```sh
cmake --build build-macos --parallel
ctest --test-dir build-macos --output-on-failure
```

The tests do not use server credentials. `simple_gui_localization_test` may fail on the previously known history speed selection check; it is not a build error.

**Platform build guides:** [macOS](../svxreflector_client_macos/README.md) · [Windows](../svxreflector_client_windows/README.md) · [Android](../svxreflector_client_android/README.md) · [iOS](../svxreflector_client_ios/README.md) · [Linux](../svxreflector_client_linux/README.md)

[V1 security limitations](../SECURITY.md) · [License](../LICENSE)