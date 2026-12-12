<div align="center">

<a href="#overview"><img src="docs/images/brand-mark.svg" alt="SVXReflectorClient — a radio beacon mark and wordmark" width="550"></a>

**Your own reflector. Your voice. Five platforms.**

<a href="#building-per-platform"><img src="docs/images/brand-badge-platforms.svg" alt="Five platform clients" width="166"></a> <a href="LICENSE"><img src="docs/images/brand-badge-license.svg" alt="GPL-3.0-only" width="132"></a>

<a href="https://github.com/riku2015/SVXReflectorClient/releases"><img src="docs/images/brand-cta-download.svg" alt="Downloads" width="300"></a> <a href="docs/USER_GUIDE.md"><img src="docs/images/brand-cta-guide.svg" alt="Explore controls" width="300"></a>

[Downloads](https://github.com/riku2015/SVXReflectorClient/releases) · [Build from source](#building-per-platform) · [English guide](docs/USER_GUIDE.md) · [Suomenkielinen opas](docs/USER_GUIDE.fi.md)

[Old radios](#bring-your-old-poc-radio-back-to-life) · [Overview](#overview) · [Quick start](#quick-start) · [Architecture](#architecture) · [CLI](#desktop-command-line-mode) · [Screenshots](#screenshots) · [Security](#security) · [License](#license)

<a href="docs/images/showcase.png"><img src="docs/images/showcase.png" alt="SVXReflectorClient interface showcase across supported platforms" width="920"></a>

</div>

## Bring your old PoC radio back to life

<a href="docs/images/poc-radio.jpg"><img align="right" src="docs/images/poc-radio-framed.png" width="200" alt="A handheld Android PoC radio running the 160 × 128 compact layout"></a>

If Zello no longer runs well on your Android 5.1 PoC or RoIP handset, put it back to work with **your own compatible SvxReflector**. The radio pictured here runs the same Android app as a full-size phone, on a **160 × 128** screen.

1. Follow the [Android build guide](svxreflector_client_android/README.md).
2. Open **Settings → FULL / ROIP** and switch to the compact layout.
3. Map the physical PTT key if Android passes its key code to the app.

Android 5.1 (API 22) is the minimum, not a guarantee for every device. The client uses SvxReflector, not Zello accounts or channels. See [Quick start](#quick-start) before connecting.

<br clear="right">

## Overview

A cross-platform graphical client for compatible SvxReflector servers: Opus voice, push-to-talk, named server profiles, RX/TX meters and local speech history. Linux, macOS, Windows, Android and iOS share protocol/audio components and English/Finnish UI text. V1 is the only supported connection mode in this release; V3 authentication is future work, not a current feature.

- **No default server or bundled account.** Configure your own authorized reflector and credentials.

- **GPL-3.0-only.** See [LICENSE](LICENSE); third-party components retain their own terms.

## Downloads

[Browse all versions and downloads on GitHub Releases](https://github.com/riku2015/SVXReflectorClient/releases). Choose a version, open its **Assets** section, and select the package that matches your operating system and architecture. Source code archives are not installation packages. Available release assets may vary by version; do not assume a binary is available unless it is listed in that release's Assets.

To build from source instead, choose a [platform guide](#building-per-platform) below.

## Building per platform

Build from the release-tree root and keep shared core, UI texts and third-party sources in place. Each platform guide explains its prerequisites and verification limits.

| Platform | Build guide | Release-copy status |
| --- | --- | --- |
| **Linux** | [Linux build](svxreflector_client_linux/README.md) | Source-only; no build run in this copy. No approved distribution, libc or CPU baseline. |
| **macOS** | [macOS build](svxreflector_client_macos/README.md) | Primary development and reference platform; local `.app` is not signed or notarized. |
| **Windows** | [Windows build](svxreflector_client_windows/README.md) | Native x64 MSVC route documented; not run on a Windows device. |
| **Android** | [Android build](svxreflector_client_android/README.md) | Full and POC modes; Gradle packaging and installation not confirmed in this copy. |
| **iOS** | [iOS build](svxreflector_client_ios/README.md) | Experimental iOS 15+ client; signing and device setup are your responsibility. |

## Explore the controls

[English user guide](docs/USER_GUIDE.md) · [Suomenkielinen käyttöopas](docs/USER_GUIDE.fi.md)

Find the speaker shortcut, replay a saved call and learn how PTT lock changes the controls.

## Quick start

**Before connecting:** V1 traffic is unencrypted. Use only an isolated test reflector and test credentials.

1. Choose one of the [five platform build guides](#building-per-platform) and build locally.
2. Create a profile for an **isolated test reflector** with its address, port, username and test password. Port `5300` is only a form prefill; no host or account is bundled.
3. Confirm receive audio and levels. Test PTT only in that isolated test environment.

On the server, `TG_FOR_V1_CLIENTS` selects the talkgroup assigned to V1 clients in `svxreflector.conf`:

```ini
[GLOBAL]
TG_FOR_V1_CLIENTS=1
```

`1` is an example; use your own talkgroup number. This setting is not encryption or authentication. The server default is `1`; the sample configuration uses `999`.

## Architecture

All five clients use the shared UI text catalog and protocol/audio core. The only supported connection path here is V1.

```mermaid
flowchart TD
    C[Linux · macOS · Windows · Android · iOS] --> U[Shared UI text catalog · English / Finnish]
    C --> K[Shared protocol and audio core · Opus · PCM · speech history]
    K --> V[V1 · TCP control · UDP heartbeat · Opus audio]
    V --> R[Compatible SvxReflector server]
```

## Desktop command-line mode

Linux, macOS and Windows share the desktop console-capable entry point. The graphical window opens by default; `--textmode` or `--console` selects terminal mode. `--help` prints usage without connecting; `--connect HOST[:PORT]` sets the endpoint, `--user`/`--callsign` and `--password` set V1 identity, and `--verbose` prints diagnostics. In a V1 console session, Space toggles microphone PTT and `q` quits. Never pass a real password on the command line: it may remain in shell history or the process list.

<a href="docs/images/desktop-cli-help.png"><img src="docs/images/desktop-cli-help.png" alt="Terminal showing the console controls and diagnostic options in svxreflector-client --help" width="720"></a>

<sub>Selected lines from the installed macOS client’s <code>--help</code> output. No connection was made. The CLI in this release copy has not been run.</sub>

<details>
<summary>Print the built-in help (does not connect)</summary>

```sh
build-linux/svxreflector-client-linux --help
build-macos/svxreflector-client.app/Contents/MacOS/svxreflector-client --help
build-windows/Release/svxreflector-client-windows.exe --help
```

</details>

## Screenshots

These screenshots show different builds with example profile details. Select an image to see it at full size.

<div align="center">

**Desktop · Linux, macOS and Windows**

<a href="docs/images/linux-main.png"><img src="docs/images/linux-main.png" alt="Linux main window with the radio online" width="240"></a> <a href="docs/images/macos-main.png"><img src="docs/images/macos-main.png" alt="macOS main window" width="242"></a> <a href="docs/images/windows-main.png"><img src="docs/images/windows-main.png" alt="Windows main window with a busy channel" width="248"></a>

**Mobile · Android Full and iPhone**

<a href="docs/images/android-full.png"><img src="docs/images/android-full.png" alt="Android Full mode" width="250"></a> <a href="docs/images/ios-main.png"><img src="docs/images/ios-main.png" alt="iPhone main screen with audio levels and PTT controls" width="267"></a>

**Speech history and server profiles · macOS**

<a href="docs/images/macos-history.png"><img src="docs/images/macos-history.png" alt="SVXReflectorClient speech history on macOS; identifying details anonymised" width="360"></a> <a href="docs/images/macos-server.png"><img src="docs/images/macos-server.png" alt="SVXReflectorClient server settings on macOS; identifying details anonymised" width="230"></a>

**Compact radio · Android POC**

<a href="docs/images/android-poc.png"><img src="docs/images/android-poc.png" alt="SVXReflectorClient Android POC main screen; identifying details anonymised" width="300"></a> <a href="docs/images/android-poc-history.png"><img src="docs/images/android-poc-history.png" alt="Android POC speech history with playback controls" width="300"></a> <a href="docs/images/android-poc-settings.png"><img src="docs/images/android-poc-settings.png" alt="Android POC settings menu showing the FULL / ROIP switch, Server settings and Audio settings" width="300"></a>

<a href="docs/USER_GUIDE.md#speech-history">See Android Full speech history and playback controls in the user guide</a>.

</div>

## Security

> [!WARNING]
> **V1 is unencrypted.** TCP control, UDP heartbeat and audio are not protected. Use V1 only on an isolated test network, with test credentials. Never use production credentials or sensitive traffic.

There is no default host, bundled account or production credential. On some platforms profile passwords are stored locally without encryption; Base64 encoding is not encryption. A command-line password may be exposed in shell history or the process list. Read [SECURITY.md](SECURITY.md) for reporting guidance; do not include credentials, private keys, full captures or recordings in reports.

## Contributing

Read [CONTRIBUTING.md](CONTRIBUTING.md) before opening a change. State which platforms you built or tested and what remains untested. Remove credentials, server addresses, callsigns, device identifiers and secrets from reports and images.

- [Contributing guide](CONTRIBUTING.md)
- [Publishing checklist](docs/PUBLISHING.md)

## License

The project's own client code is licensed under the **GNU General Public License version 3 only** (`GPL-3.0-only`); no later versions are selected. See [LICENSE](LICENSE).

Copyright (c) 2026 SvxReflector Client contributors. Third-party components retain their own license terms; see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

<p align="center"><sub>SVXReflectorClient · GPL-3.0-only · No default server · V1 traffic is unencrypted</sub></p>
