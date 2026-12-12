# Windows build

You need Windows, CMake 3.20 or later, the Visual Studio 2022 C++ tools (Desktop development with C++) and the Windows SDK. Install OpenSSL, Opus and SDL2.

The SQLite 3.54.1 amalgamation is already extracted in this release at
`third_party/sqlite-amalgamation-3540100/` (`sqlite3.c`, `sqlite3.h`) next to the pinned
`sqlite-amalgamation-3540100.zip`. **CMake does not unzip archives:** `CMakeLists.txt`
requires the extracted `sqlite3.c` and `sqlite3.h` beside the zip and verifies their SHA3-256
hashes and the `3.54.1` version string. If you replace that directory with only the zip,
extract those two files next to it or the configure step stops with an error.

## Native x64 build with vcpkg

Enable vcpkg using its [own installation guide](https://learn.microsoft.com/vcpkg/get_started/get-started-msbuild). Set `VCPKG_ROOT` to point to your own vcpkg installation. Run in PowerShell from the root of the release tree:

```powershell
& "$env:VCPKG_ROOT/vcpkg.exe" install openssl:x64-windows opus:x64-windows sdl2:x64-windows
cmake -S svxreflector_client_windows -B build-windows -G "Visual Studio 17 2022" -A x64 `
  "-DCMAKE_TOOLCHAIN_FILE=$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" `
  -DVCPKG_TARGET_TRIPLET=x64-windows -DVCPKG_MANIFEST_MODE=OFF
cmake --build build-windows --config Release --target svxreflector-client-windows --parallel
```

The result is `build-windows/Release/svxreflector-client-windows.exe`. The application icon is embedded from `resources/svxreflector-client-windows.ico`; CMake and the `windows_app_icon` CTest case validate the nine-image ICO resource. If you use dynamic libraries, keep the required DLLs next to the EXE. A MinGW cross-build requires a separate LLVM-MinGW toolchain and prepared OpenSSL, Opus and SDL2 dependencies; that toolchain is not bundled in this release copy. The native MSVC route and running the application have not been confirmed on a Windows device.

Set the server and credentials from the UI. The console mode does not attempt to connect without the required settings. V3 is a separate connection test mode, not an audio or PTT mode.

**Platform build guides:** [macOS](../svxreflector_client_macos/README.md) · [Windows](../svxreflector_client_windows/README.md) · [Android](../svxreflector_client_android/README.md) · [iOS](../svxreflector_client_ios/README.md) · [Linux](../svxreflector_client_linux/README.md)

[V1 security limitations](../SECURITY.md) · [License](../LICENSE)