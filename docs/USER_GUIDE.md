# SVXReflectorClient User Guide

**Language:** English · [Suomi](USER_GUIDE.fi.md) · [Project README](../README.md)

A practical guide to the controls in this release copy. The client connects to a compatible SvxReflector using **V1 only**. This guide describes only behavior confirmed in this release tree; controls can differ by platform and display mode.

> [!CAUTION]
> **V1 traffic is unencrypted. Use only an isolated test reflector and test credentials.** Do not use production services, credentials, or personal information. No server or account is supplied with the client.

**Three shortcuts to try first:** Tap the speaker for **Audio settings**; hold it to **mute or unmute live reception**. Open the clock and double-click or double-tap a saved turn to **replay** it. If you only need the newest turn, choose **Listen to latest** on the main screen.

[Return to the project](../README.md) · [Build for your platform](../README.md#building-per-platform)

## Contents

- [Start here](#start-here)
- [Desktop controls](#desktop-controls)
- [Main screen and audio](#main-screen-and-audio)
- [Connection and profiles](#connection-and-profiles)
- [Transmit: PTT, lock, and timers](#transmit-ptt-lock-and-timers)
- [Speech history](#speech-history)
- [Settings reference](#settings-reference)
- [Platform differences](#platform-differences)
- [Troubleshooting](#troubleshooting)

## Start here

1. Open **Settings** and create or select a server profile. Enter the endpoint, port, username, and password supplied for your isolated test reflector. The prefilled port `5300` is not a server address.
2. Select the profile and press **Save**. In the desktop and Android server settings, saving validates and stores the profile **and connects**; it is not merely a draft save. **Delete** removes the selected profile immediately without reconnecting. The main-screen **Connect** button toggles the connection when a manual connection action is needed.
3. Wait until status is **Online** and microphone/PTT is ready before transmitting. Check that the **RX**/**TX** meters and speaker/mute state are as expected.
4. Use **Listen to latest** to hear the newest retained history turn, or press and hold the PTT surface to speak when the channel is available.

### Desktop controls

This map shows the Linux window. The same nine controls appear on macOS and Windows, with small differences in layout.

![Numbered desktop control map](images/controls-map.png)

| # | Control | What it does |
| ---: | --- | --- |
| 1 | Clock / history | Opens the local speech-history window. |
| 2 | Speaker / mute | Short click opens Audio settings; hold for at least 500 ms toggles live-output mute. The control is not a volume slider; adjust RX volume in Audio settings. |
| 3 | Gear / settings | Opens profile, audio, PTT, general, and information settings. |
| 4 | Server and connection status | Click the profile card to open the server picker. The status panel beside it is a separate control: click it to connect or disconnect. |
| 5 | Callsign and current speaker | Identifies your configured user and the currently reported talker when present. |
| 6 | RX/TX level meter | Shows receive/transmit audio level and clipping indication; it is a meter, not a volume control. |
| 7 | Main PTT / busy surface | Press and hold to transmit in hold mode; in toggle mode click to start/stop. A busy channel or unready connection prevents a usable transmission. |
| 8 | Listen to latest / stop | Starts playback of the newest retained history turn (which can be RX or TX); while playing, the control can stop playback. |
| 9 | PTT lock | **Off** = hold PTT to talk, release to stop. **On** = press PTT once to start and again to stop. The switch changes the input mode; it is not a microphone mute. |

## Main screen and audio

### Speaker, mute, and audio level

The mute/Audio shortcut gesture differs by platform:

| Platform | Short press/tap | Long press/hold | Mute target |
| --- | --- | --- | --- |
| macOS, Linux, Windows desktop | Opens Audio settings | At 500 ms, toggles mute; moving outside cancels | Live receive output only |
| Android Full and POC | Opens Audio settings | Toggles mute | Live receive output only |
| iOS | Opens Audio settings | At 500 ms, toggles mute | Live receive output only |

Mute does not disconnect you, mute the microphone, stop history recording, or delete recordings. **Saved history playback is not muted by this control** in the inspected implementations: desktop applies the setting to the live audio backend; Android changes the live RX `AudioTrack` volume while the history player writes its own output; iOS applies the mute flag to live RX output suppression. History playback has a separate output path. Live RX can also be suppressed while history playback owns output or while transmitting, to avoid competing audio. Use **RX volume** in Audio settings to adjust receive level; the shortcut itself is not a volume slider.

On Android, use **Audio settings** for **Mic gain** and **RX volume** sliders; the labels/descriptions identify their direction. A change to RX volume is not microphone gain. TX **Bass** and **Treble** are audio-shaping controls in the desktop Audio settings. Slider ranges/units are UI-specific; use the displayed values rather than treating them as calibrated radio measurements. Changes take effect immediately.

<a href="images/macos-audio-en.png"><img src="images/macos-audio-en.png" width="300" alt="macOS audio settings in English, distinguishing RX volume from microphone gain"></a>

<sub>RX volume controls received audio; Mic gain controls the microphone input. Changes apply immediately.</sub>

The RX/TX meter reports the audio level and can indicate clipping. It does not show network quality, RF signal strength, or guarantee that a remote listener can hear you. History recording includes both received (RX) turns and your own transmitted (TX) turns when recording is enabled; rows indicate direction.

### Listening

The main-screen latest button plays the newest retained history turn (RX or TX) and changes to a stop action while playback is active. The history view provides more playback controls, including pause/resume, stop, and speed. Playing a history recording is local playback; it does not retransmit it.

## Connection and profiles

Profiles hold a profile name and connection fields. There is no bundled server. The desktop and Android UI provide multiple named profiles. Selecting a profile in the server-settings editor fills the editing draft. In these settings, **Save** validates and stores the profile and then connects; **Cancel** discards the current draft. **Delete** takes effect immediately and does not reconnect; Android confirms deletion. Android's separate saved-profile picker on the main screen connects immediately when you choose a profile. The main-screen **Connect** / **Disconnect** control starts or stops the connection. Required endpoint and username fields and port-range checks are enforced by the UI. A saved profile is not evidence that the remote server is reachable.

<img src="images/macos-server.png" width="340" alt="macOS server profile settings">

<sub>English-language profile screen. Save connects; Delete is immediate and does not reconnect.</sub>

Typical status progression includes **Connecting**, authentication/registration states, **Online**, and then receive/transmit or busy states. The client first establishes its V1 session and then sets up UDP registration/heartbeat. PTT can remain unavailable until registration and microphone readiness complete. **Disconnect** closes the session; **Connect** starts it. With **Auto-reconnect** enabled, the client attempts to recover a lost connection; reconnecting does not mean it is already online or ready to transmit.

Status labels vary by platform and language. More specific connection failures can identify DNS/name resolution, timeout, TCP connection, authentication denial, invalid callsign, server rejection, or a closed connection. These labels describe the failure reported by the client/server; they do not diagnose causes the connection did not reveal. In particular, an authentication/login failure alone does **not** prove that the password is wrong: the reflector may use the same denial for an unknown or already-connected identity. Check the endpoint, account/callsign and server-side conditions without assuming a password diagnosis. Treat the displayed status and PTT-ready indication as authoritative. A busy channel means another station is active; wait for it to clear rather than repeatedly pressing PTT.

## Transmit: PTT, lock, and timers

PTT behavior depends on the selected mode and input. Always release a held control to stop transmitting. The UI shows countdown/finishing states when an automatic safety limit is reached; allow the client to finish releasing rather than assuming audio stops at the instant a timer begins.

| Input/mode | Start | Stop | Notes |
| --- | --- | --- | --- |
| Desktop mouse/touch, hold mode | Press and hold the main PTT surface | Release | Holding is momentary; moving off the surface is not documented as a safe alternative to release. |
| Desktop keyboard, hold mode | Hold the configured PTT key (default **Space**) | Release the key | Assign/reset the key in PTT settings. `Escape` cancels key assignment. `Q` is reserved. |
| Android touch, hold mode | Press and hold the PTT button | Release | Requires microphone permission and a ready session. |
| Toggle mode (where available) | Tap/click PTT once | Tap/click again | The on-screen hint changes to indicate that tapping stops transmission. Confirm the TX state before leaving the screen. |
| iOS touch | Follow the displayed **Press to talk** / **Tap to transmit** hint | Release in hold mode; tap again in toggle mode | iOS exposes explicit hold and toggle help in PTT settings. |

**Desktop timers:** Hold-to-talk uses the **TX timer** (1–300 seconds). Toggle mode and the desktop console use the **PTT lock timer** (1–60 seconds) instead. For example, a 4-second PTT lock timer limits toggle mode and console PTT to 4 seconds; a 13-second TX timer limits hold-to-talk to 13 seconds. Increasing a timer does not extend an ongoing transmission.

During an active timed transmission, the client can play a **local PTT cue** at 10, 8, 6, 4 and 2 seconds before that timer's deadline. It follows the active TX/lock timer deadline and does not change it. A cue is only scheduled when its remaining-time position is shorter than the active timer duration, so short timers do not cue at their start; delayed polling does not replay missed cues. This is a local reminder, not a server warning or guarantee that audio stops at the cue.

<a href="images/macos-ptt-en.png"><img src="images/macos-ptt-en.png" width="300" alt="macOS PTT settings in English, showing the lock and TX timers"></a>

<sub>Here, Space is the PTT key. The timer values (4 s and 13 s) are examples, not defaults.</sub>

**Hardware keys:** On Android, open **Settings → PTT settings**, choose **Set PTT key**, then press the desired hardware button when prompted. **Back** cancels key capture. The device must deliver a usable key code. On iOS you can map an external keyboard key, not the iPhone's side buttons.

A lock is a convenience, not a substitute for monitoring transmission. Use the visible locked/unlocked state and countdown. Release the input after the lock expires/when finished. Busy state, UDP registration, connection state, microphone permission, and TX safety logic can inhibit or end TX independently.

## Speech history

History is a **local** archive of voice turns, including received RX and your own transmitted TX audio, if recording is enabled and storage is available. It is not a server-side call log. Recording can be disabled; old entries may be removed by the configured storage limit or by clearing history. History is unavailable when its local service/storage cannot be opened. Do not record private conversations without authorization.

![macOS speech history](images/macos-history.png)

<sub>Finnish desktop controls, left to right: Play · Stop · playback speeds · Collapse days · Today · Latest. The highlighted row is selected. RX means received audio; TX means your own transmission.</sub>

<img src="images/android-history.png" width="360" alt="Android Full speech history, cropped and anonymised">

<sub>Android Full speech history, shown in Finnish. The controls are Play, Stop, speed, Collapse days, Today and Latest.</sub>

<img src="images/android-poc-history.png" width="320" alt="Android POC speech history with anonymised entries">

<sub>Android POC speech history. The left-side controls are Play/pause, Stop, speed and Collapse days; Today and Latest follow. Swipe horizontally if the controls do not all fit on screen.</sub>

### Playback and controls

![History playback sequence](images/guide-history-flow.svg)

| Action | Result |
| --- | --- |
| Select a recording row | Selects that entry. A desktop double-click, Android double-tap on the same entry within 450 ms, or iOS double-tap also starts playback; a single tap/click selects. Explicit Play controls are available on all three. |
| **Play** | Plays the selected entry, or resumes paused playback when the current selection permits it. |
| **Pause** | Pauses playback; selecting another entry and choosing Play plays the new selection. |
| **Stop** | Stops history playback. |
| Speed | Chooses one of **0.75×, 1×, 1.5×, 2×** in the shared desktop history UI; Android and iOS expose playback-speed controls as supported by their history view. |
| **Play today** | Starts the earliest retained turn dated today; desktop reports when today is empty, while Android/iOS do nothing if none exists. |
| **Jump to latest** | Opens the newest turn's day, selects it, scrolls it into view where supported, and starts playback. |
| **Collapse all** | Collapses day groups. The newest/current day's group may be opened as needed by a jump/play action. |
| **Listen to latest** on main screen | Starts newest saved-entry playback; when playback is active, the main control offers stop. |

Desktop history groups entries by local calendar day, newest day first. Initially, the newest day is expanded and older days are collapsed. Click a day heading to expand/collapse that day. A single click on a recording row selects it; double-clicking starts playback. Android uses a single-choice list; tapping a day heading expands/collapses it, and tapping the same recording row twice within 450 ms selects and starts playback. iOS row tap selects and double-tap starts playback. No long-press action for history rows was found in the inspected handlers.

**Play today** finds the earliest retained turn dated today (local calendar day), expands today's group, selects it, and starts playback from the beginning. If there is no turn today, desktop reports that there are no recordings; Android and iOS leave playback unchanged. **Jump to latest** finds the newest retained turn across all dates, opens its day, selects it, scrolls it into view where supported, and plays it. “Latest” is not necessarily a reception: because TX is also recorded, it may be your own most recent transmission. Selecting an entry alone does not delete it. Playback speed changes listening speed, not the original recording.

### Recording, storage, and deletion

In **Settings → General settings**, use **History recording** to enable/disable recording, and **History limit** to set the storage allowance. The UI also reports **History used**. Storage limits constrain local retention; this is not an unlimited archive. Use **Clear history** only when you intend to delete saved recordings. The UI asks for confirmation before clearing; confirm only after checking the warning. Clearing history is destructive and cannot be undone through the client. Exact storage implementation/retention timing can differ by platform; no promise is made that recordings survive uninstall or device cleanup.

## Settings reference

Open **Settings → General settings** to change the language, manage voice history recording or enable automatic reconnection.

<a href="images/macos-menu-en.png"><img src="images/macos-menu-en.png" width="320" alt="macOS Settings menu in English"></a> <a href="images/macos-general-en.png"><img src="images/macos-general-en.png" width="320" alt="macOS general settings in English, including language, history and reconnect options"></a>

<details>
<summary>See the Windows settings menu and its English labels</summary>

<img src="images/windows-settings.png" width="310" alt="Windows settings menu in Finnish">

From top to bottom: **Server settings**, **Audio settings**, **PTT settings**, **General settings**, **Info**, then **Back** at the bottom.

</details>

| Setting | Purpose |
| --- | --- |
| **Server / Profiles** | Create, select, edit, save, or delete named connection profiles. The profile stores the endpoint and login fields. |
| **Mic gain** | Adjusts the local microphone input level sent for TX. |
| **RX volume** | Adjusts local received-audio playback level. |
| **TX bass / TX treble** | Adjusts transmit audio tone where the platform exposes these controls. |
| **PTT key** | Captures a keyboard key for PTT on desktop; reset restores Space. Escape cancels capture; reserved/unusable keys are rejected. |
| **PTT mode** | Hold-to-talk or toggle behavior where offered; read the adjacent help text before transmitting. |
| **PTT lock timer** | Sets the timed PTT lock duration where exposed. |
| **TX timer** | Sets the TX safety timeout where exposed. |
| **Auto-reconnect** | Controls automatic connection recovery attempts. |
| **History recording / limit / used / clear** | Controls local history capture and storage management. Clear requires confirmation. |
| **Language** | Selects English or Finnish where exposed. |
| **Info** | Displays client/version information. |

<img src="images/android-poc-settings.png" width="320" alt="Android POC settings menu">

<sub>Android POC settings show the **FULL / ROIP** display switch, **Server settings** and **Audio settings**. Scroll to see more settings.</sub>

## Platform differences

| Platform | Confirmed interface notes |
| --- | --- |
| **macOS, Linux, Windows (desktop)** | Shared SDL desktop UI. Separate Settings and History windows. Mouse and touch event paths are present; keyboard focus/navigation and configurable Space-default PTT are supported. Desktop history has day groups, four speed choices, explicit playback controls, scroll and scrollbar. |
| **Android Full** | Full layout with settings, history dialog, touch PTT and optional hardware PTT-key mapping. Profile, audio and general/history controls are surfaced in Android screens. A foreground radio notification may show the active/connecting state. |
| **Android POC** | Compact display mode of the same Android app, not a separate feature set. Labels and actions are condensed; a short latest-history label is used. Open the gear icon and use the **FULL / ROIP** display switch in Settings. |
| **iOS** | SwiftUI interface with connection/talker status, touch PTT, hold/toggle mode help, configurable keyboard PTT, server profiles, audio controls, and a system Live Activity when available. History has its own view with grouped days and playback controls. |

### Platform screenshots

#### Android Full

<img src="images/android-full.png" width="290" alt="Android Full portrait display">

Full-mode speech history: [view the Android history screenshot](images/android-history.png).

#### Android POC

<img src="images/android-poc.png" width="320" alt="Android POC compact display, 160 by 128">

[Android POC radio image](images/poc-radio.jpg)

On the 160 × 128 display, the three icons at the top right are **History**, **Audio** and **Settings**. The large green area is PTT. The small bottom-left button replays the latest turn; the switch beside it selects PTT lock. The Finnish screenshot uses **KUUNT.VIIM.** for the latest turn and **PTT-LUKKO** for PTT lock.

#### iPhone

<img src="images/ios-main.png" width="320" alt="iPhone main screen showing the online indicator, waveform, speaker and settings shortcuts">

On iPhone, the **waveform** next to the connection indicator opens speech history. Tap the **speaker** for Audio settings or hold it to mute or unmute live reception. The **gear** opens Settings. Below the main PTT button, **Listen to latest** replays the newest saved turn and **PTT lock** switches between hold and toggle modes.

## Troubleshooting

| What you see | What to check |
| --- | --- |
| **Connecting** or reconnect countdown persists | Check the selected profile, endpoint and port. DNS errors indicate name resolution failed; TCP errors indicate a refused/unreachable connection; timeouts mean the client received no response in time. Confirm network reachability and that the server is a compatible isolated V1 test reflector. |
| Authentication/login denied | This reports a server-side denial, not necessarily a wrong password. Check the username/callsign and whether the identity is already connected; consult the reflector administrator for the reported rejection. |
| Connected, but PTT is unavailable | Wait for UDP registration and microphone readiness; check microphone permission and whether another station is busy. |
| **No live receive audio** | Check live mute, RX volume, the operating-system output route, and whether a talker is active. If only history is audible, live RX may be suppressed while history owns output. |
| No transmission audio | Check microphone permission/input route and Mic gain; confirm the PTT-ready status and release/retry only when the channel is clear. |
| No history entries | Check that History recording is enabled, local storage is available, and the history limit has not constrained retention. |
| **History does not play / is silent** | Select an entry and use Play (or the supported double-tap gesture). Check the history status and output device. The live mute shortcut does not mute saved-history playback; check system output and stop active TX/live-priority actions if playback reports busy. |

## Verified source scope

This guide was checked against the **release copy** under `SVXReflectorClient/`, not the parallel development tree. Relevant UI labels are in `svxreflector_client_ui/ui_texts.json`; shared desktop behavior is in `svxreflector_client_macos/src/simple_gui.cpp`; Android behavior is in `svxreflector_client_android/app/src/main/java/fi/svxlink/client/MainActivity.java`; iOS history is in `svxreflector_client_ios/src/VoiceHistoryView.swift` and `VoiceHistoryModel.swift`. UI details not made explicit by the source are intentionally described conservatively.
