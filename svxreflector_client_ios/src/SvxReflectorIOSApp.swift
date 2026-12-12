import Combine
import Foundation
import SwiftUI
import UIKit

@main
struct SvxReflectorIOSApp: App {
    var body: some Scene {
        WindowGroup {
            ContentView()
        }
    }
}

enum RadioPalette {
    static let background = Color(red: 0.035, green: 0.06, blue: 0.09)
    static let panel = Color(red: 0.067, green: 0.106, blue: 0.149)
    static let accent = Color(red: 0.35, green: 0.9, blue: 0.62)
    static let text = Color(red: 0.91, green: 0.94, blue: 0.95)
    static let muted = Color(red: 0.49, green: 0.58, blue: 0.63)
    static let blue = Color(red: 0.40, green: 0.71, blue: 1.0)
}

private struct IOSVoiceHistoryNativeAPI: VoiceHistoryNativeAPI {
    func create(appSupportPath: String, limitMB: Int, enabled: Bool, speedPercent: Int, outputMuted: Bool) -> OpaquePointer? {
        appSupportPath.withCString {
            svx_history_create_with_output_muted($0, Int32(limitMB), enabled, Int32(speedPercent), outputMuted)
        }
    }

    func setOutputMuted(handle: OpaquePointer, muted: Bool) {
        svx_history_set_output_muted(handle, muted)
    }

    func changeRevision(handle: OpaquePointer) -> UInt64 {
        svx_history_change_revision(handle)
    }

    func snapshot(handle: OpaquePointer, capacity: Int) -> (required: Int, json: String?) {
        guard capacity > 0 else {
            return (Int(svx_history_snapshot_json(handle, nil, 0)), nil)
        }
        var buffer = [CChar](repeating: 0, count: capacity)
        let required = buffer.withUnsafeMutableBufferPointer {
            Int(svx_history_snapshot_json(handle, $0.baseAddress, $0.count))
        }
        guard required > 0, required <= capacity,
              buffer.indices.contains(required - 1), buffer[required - 1] == 0 else {
            return (required, nil)
        }
        return (required, String(cString: buffer))
    }

    func play(handle: OpaquePointer, id: String) { id.withCString { svx_history_play(handle, $0) } }
    func playLatest(handle: OpaquePointer) { svx_history_play_latest(handle) }
    func pause(handle: OpaquePointer) { svx_history_pause(handle) }
    func resume(handle: OpaquePointer) { svx_history_resume(handle) }
    func stop(handle: OpaquePointer) { svx_history_stop(handle) }
    func setSpeed(handle: OpaquePointer, percent: Int) { svx_history_set_speed_percent(handle, Int32(percent)) }
    func setRecordingEnabled(handle: OpaquePointer, enabled: Bool) { svx_history_set_recording_enabled(handle, enabled) }
    func setQuotaMB(handle: OpaquePointer, limitMB: Int) { svx_history_set_quota_mb(handle, Int32(limitMB)) }
    func clear(handle: OpaquePointer) { svx_history_clear(handle) }
}

enum IOSCallsign {
    static func uppercase(_ value: String) -> String {
        let pairs = [("a", "A"), ("b", "B"), ("c", "C"), ("d", "D"),
                     ("e", "E"), ("f", "F"), ("g", "G"), ("h", "H"),
                     ("i", "I"), ("j", "J"), ("k", "K"), ("l", "L"),
                     ("m", "M"), ("n", "N"), ("o", "O"), ("p", "P"),
                     ("q", "Q"), ("r", "R"), ("s", "S"), ("t", "T"),
                     ("u", "U"), ("v", "V"), ("w", "W"), ("x", "X"),
                     ("y", "Y"), ("z", "Z"), ("ä", "Ä"), ("ö", "Ö"), ("å", "Å")]
        return pairs.reduce(value) { result, pair in
            result.replacingOccurrences(of: pair.0, with: pair.1)
        }
    }
}

enum IOSLocalization {
    private static let catalog: [String: [String: String]] = {
        guard let url = Bundle.main.url(forResource: "ui_texts", withExtension: "json")
                ?? Bundle.main.url(forResource: "ui_texts", withExtension: "json", subdirectory: "Resources"),
              let data = try? Data(contentsOf: url),
              let value = try? JSONSerialization.jsonObject(with: data),
              let catalog = value as? [String: [String: String]] else {
            return [:]
        }
        return catalog
    }()

    static func languageCode(_ value: String) -> String {
        value == "fi" ? "fi" : "en"
    }

    static func text(_ key: String, language: String) -> String {
        let selected = languageCode(language)
        return catalog[selected]?[key] ?? catalog["en"]?[key] ?? key
    }

    static func status(_ value: String, language: String) -> String {
        let selected = languageCode(language)
        let exact: [String: String] = [
            "Disconnected": "status.disconnected",
            "Connecting": "status.connecting",
            "Online": "status.online",
            "Connect to the reflector before using PTT": "status.connect_to_use_ptt",
            "PTT is locked until UDP registration is verified": "status.ptt_locked_until_udp",
            "Waiting for microphone permission…": "status.waiting_mic_permission",
            "Microphone permission is disabled in iOS Settings": "status.mic_permission_disabled",
            "Microphone permission was not granted": "status.mic_permission_denied",
            "Microphone permission is unavailable": "status.mic_permission_unavailable",
            "Microphone ready; starting transmission…": "status.microphone_ready",
            "Microphone transmission stopped by an audio interruption": "status.microphone_interrupted",
            "Disconnecting…": "status.disconnecting",
            "Finishing TX audio…": "status.finishing_tx"
        ]
        if let key = exact[value] { return text(key, language: selected) }
        if value.hasPrefix("Failed: ") {
            let detail = String(value.dropFirst("Failed: ".count))
            if let key = V1ConnectionErrorClassifier.specificStatusKey(for: detail) {
                return text(key, language: selected)
            }
            return text("status.failed_prefix", language: selected) + failure(detail, language: selected)
        }
        if let suffix = value.removingPrefix("Connecting to ") {
            return text("status.connecting_to", language: selected) + suffix
        }
        if let suffix = value.removingPrefix("Connecting as ") {
            return text("status.connecting_as", language: selected) + suffix
        }
        if let suffix = value.removingPrefix("Registering UDP as ") {
            return text("status.registering_udp_as", language: selected) + suffix
        }

        if let suffix = value.removingPrefix("Microphone TX failed: ") {
            return text("status.microphone_tx_failed_prefix", language: selected) + suffix
        }

        return value
    }

    private static func failure(_ value: String, language: String) -> String {
        let keys: [String: String] = [
            "Server address is required": "settings.error_server_required",
            "Port must be between 1 and 65535": "settings.error_port_range",
            "Username is required": "settings.error_username_required"
        ]
        guard let key = keys[value] else { return value }
        return text(key, language: language)
    }
}

private extension String {
    func removingPrefix(_ prefix: String) -> String? {
        hasPrefix(prefix) ? String(dropFirst(prefix.count)) : nil
    }

    func removingSuffix(_ suffix: String) -> String? {
        hasSuffix(suffix) ? String(dropLast(suffix.count)) : nil
    }
}

private struct ContentView: View {
    @StateObject private var client = V1RxClient()
    @State private var mainLayoutIsCompact = false
    @StateObject private var history = VoiceHistoryModel.shared
    @State private var meterPresentation = IOSMeterPresentationPolicy()
    @State private var meterFrame = IOSMeterPresentation(rmsDBFS: -60, peakDBFS: -60, clipped: false)
    @State private var latestPlaybackPendingUntil: TimeInterval?
    @State private var lastReconnectCountdownRefresh: TimeInterval = 0
    @Environment(\.scenePhase) private var scenePhase

    private var meterUpdates: AnyPublisher<Date, Never> {
        guard IOSPeriodicRefreshPolicy.shouldRun(
            sceneIsActive: scenePhase == .active,
            viewIsVisible: !isModalPresented) else {
            return Empty(completeImmediately: false).eraseToAnyPublisher()
        }
        return Timer.publish(every: IOSPeriodicRefreshPolicy.mainMeterInterval, on: .main, in: .common)
            .autoconnect().eraseToAnyPublisher()
    }

    private var historyUpdates: AnyPublisher<Date, Never> {
        guard IOSPeriodicRefreshPolicy.shouldRun(
            sceneIsActive: scenePhase == .active,
            viewIsVisible: !isModalPresented) else {
            return Empty(completeImmediately: false).eraseToAnyPublisher()
        }
        return Timer.publish(every: IOSPeriodicRefreshPolicy.mainHistoryInterval, on: .main, in: .common)
            .autoconnect().eraseToAnyPublisher()
    }
    @AppStorage("ios_ui_language") private var language = "en"
    @AppStorage("ios_auto_reconnect_enabled") private var autoReconnectEnabled = true
    @AppStorage("ios_server_host") private var serverHost = V1RxClient.serverHost
    @AppStorage("ios_server_port") private var serverPort = String(V1RxClient.serverPort)
    @AppStorage("ios_server_username") private var serverUsername = ""
    @AppStorage("ios_rx_volume_percent") private var rxVolumePercent = 100
    @AppStorage("ios_mic_gain_percent") private var micGainPercent = 100
    @AppStorage("ios_tx_bass_percent") private var txBassPercent = 50
    @AppStorage("ios_tx_treble_percent") private var txTreblePercent = 50
    @AppStorage("ios_ptt_lock_timer_seconds") private var pttLockTimerSeconds = 60
    @AppStorage("ios_tx_timer_seconds") private var txTimerSeconds = 61
    @AppStorage("ios_ptt_toggle_mode") private var toggleMode = false
    @AppStorage("ios_ptt_hardware_key") private var pttHardwareKey = -1
    @AppStorage("ios_ptt_hardware_key_label") private var pttHardwareKeyLabel = "Not set"
    // No built-in credential prefill: a fresh install has no valid target
    // and must not connect until the user saves server/port/username.
    @State private var password = ""
    @State private var serverProfileBook = IOSServerProfiles.load(from: .standard)
    @State private var isShowingSettings = false
    @State private var isShowingAudioSettings = false

    @State private var isShowingHistory = false
    @State private var isShowingProfiles = false
    @State private var isShowingDirectServerSettings = false
    @State private var isCapturingPTTKey = false
    @State private var touchPTTHeld = false
    @State private var hardwarePTTHeld = false
    @State private var activePTTGestureIsToggle = false
    @State private var startupConnectPolicy = V1StartupConnectPolicy()

    private var isModalPresented: Bool {
        isShowingSettings || isShowingAudioSettings || isShowingHistory || isShowingProfiles || isShowingDirectServerSettings
    }

    private var isOnlineForIndicator: Bool {
        client.isActive && client.isUDPRegistered
    }

    private var headerConnectionStatus: String {
        if client.isActive {
            return localized(client.isUDPRegistered ? "status.online" : "status.connecting")
        }
        return localized(client.status.hasPrefix("Failed:") ? "status.connection_failed" : "status.disconnected")
    }

    private var latestPlaybackButtonKey: String {
        history.snapshot.playbackState == "playing" || history.snapshot.playbackState == "paused"
            ? "history.stop" : "history.latest"
    }

    private var activeProfileName: String {
        serverProfileBook.profiles.first(where: { $0.id == serverProfileBook.activeProfileID })?.name
            .trimmingCharacters(in: .whitespacesAndNewlines) ?? ""
    }

    private var latestRecordingClock: String {
        IOSHistoryClockFormatter.string(startedUnixMs: history.snapshot.entries.last?.startedUnixMs)
    }

    /// Localized busy text plus the current remote talker's elapsed seconds, or
    /// nil when the channel is not busy with another station.
    private var channelBusyStatusText: String? {
        guard client.channelBusyElapsedSeconds >= 0 else { return nil }
        return "\(localized("main.channel_busy")) \(client.channelBusyElapsedSeconds) \(localized("main.seconds_short"))"
    }

    var body: some View {
        GeometryReader { geometry in
            let compact = geometry.size.height < 700
            ZStack {
                RadioPalette.background.ignoresSafeArea()
                VStack(spacing: 0) {
                    RadioPalette.accent.frame(height: 5)
                    VStack(spacing: compact ? 7 : 14) {
                        header
                        endpointCard
                        stationCard
                        audioCard
                        pttCard
                    }
                    .padding(.horizontal, compact ? 14 : 18)
                    .padding(.top, compact ? 6 : 14)
                    .padding(.bottom, compact ? 6 : 12)
                    .frame(maxWidth: 480)
                    .frame(maxWidth: .infinity)
                    Spacer(minLength: 0)
                    Text(displayVersion)
                        .font(.system(size: 9, weight: .medium, design: .monospaced))
                        .foregroundColor(RadioPalette.muted)
                        .frame(maxWidth: .infinity, alignment: .trailing)
                        .padding(.horizontal, 10)
                        .padding(.vertical, 3)
                        .accessibilityIdentifier("mainDisplayVersion")
                }
                HardwarePTTKeyMonitor(
                    active: !isModalPresented,
                    isCapturing: false,
                    targetKeyCode: pttHardwareKey >= 0 ? UInt16(pttHardwareKey) : nil,
                    onCaptured: { _, _ in },
                    onPTTDown: hardwarePTTDown,
                    onPTTUp: hardwarePTTUp,
                    onPTTCancel: { client.setPTTRequested(false) })
                    .frame(width: 1, height: 1)
                    .opacity(0.01)
                    .allowsHitTesting(false)
            }
            .onAppear { mainLayoutIsCompact = compact }
            .onChange(of: geometry.size.height) { height in
                mainLayoutIsCompact = height < 700
            }
        }
        .preferredColorScheme(.dark)
        .sheet(isPresented: $isShowingSettings) {
            SettingsView(serverHost: $serverHost,
                         serverPort: $serverPort,
                         serverUsername: $serverUsername,
                         password: $password,
                         serverProfileBook: $serverProfileBook,
                         rxVolumePercent: $rxVolumePercent,
                         micGainPercent: $micGainPercent,
                         txBassPercent: $txBassPercent,
                         txTreblePercent: $txTreblePercent,
                         pttLockTimerSeconds: $pttLockTimerSeconds,
                         txTimerSeconds: $txTimerSeconds,
                         pttHardwareKey: $pttHardwareKey,
                         pttHardwareKeyLabel: $pttHardwareKeyLabel,
                         isCapturingPTTKey: $isCapturingPTTKey,
                         language: $language,
                         autoReconnectEnabled: $autoReconnectEnabled,
                         history: history,
                         onSaveServer: { host, portText, username, sessionPassword in
                             let normalizedUsername = IOSCallsign.uppercase(username)
                             serverHost = host
                             serverPort = portText
                             serverUsername = normalizedUsername
                             password = sessionPassword
                             if let port = UInt16(portText) {
                                 client.restart(serverHost: host, serverPort: port,
                                                username: normalizedUsername, password: sessionPassword)
                                 isShowingSettings = false
                             }
                         })
                .preferredColorScheme(.dark)
        }
        .onChange(of: rxVolumePercent) { value in
            client.setRxVolumePercent(value)
        }
        .onChange(of: micGainPercent) { value in
            client.setMicGainPercent(value)
        }
        .onChange(of: autoReconnectEnabled) { enabled in
            client.setAutoReconnectEnabled(enabled)
        }
        .onChange(of: txBassPercent) { _ in applyTransmitToneSettings() }
        .onChange(of: txTreblePercent) { _ in applyTransmitToneSettings() }
        .onChange(of: pttLockTimerSeconds) { _ in applyPttTimerSettings() }
        .onChange(of: txTimerSeconds) { _ in applyPttTimerSettings() }
        .onChange(of: toggleMode) { _ in applyPttTimerSettings() }
        .sheet(isPresented: $isShowingAudioSettings) {
            NavigationView {
                AudioSettingsView(rxVolumePercent: $rxVolumePercent,
                                  micGainPercent: $micGainPercent,
                                  txBassPercent: $txBassPercent,
                                  txTreblePercent: $txTreblePercent,
                                  language: activeLanguage)
                    .toolbar {
                        ToolbarItem(placement: .navigationBarTrailing) {
                            Button(localized("ios.settings.done")) { isShowingAudioSettings = false }
                                .foregroundColor(RadioPalette.accent)
                        }
                    }
            }
            .navigationViewStyle(StackNavigationViewStyle())
            .preferredColorScheme(.dark)
        }
        .sheet(isPresented: $isShowingProfiles) {
            ServerProfilesView(profiles: serverProfileBook.profiles,
                               activeProfileID: serverProfileBook.activeProfileID,
                               language: activeLanguage,
                               onSelect: activateProfile,
                               onSettings: { isShowingProfiles = false; isShowingDirectServerSettings = true },
                               onCancel: { isShowingProfiles = false })
                .preferredColorScheme(.dark)
        }
        .sheet(isPresented: $isShowingDirectServerSettings) {
            NavigationView {
                ServerSettingsView(serverHost: $serverHost, serverPort: $serverPort,
                                   serverUsername: $serverUsername, password: $password,
                                   serverProfileBook: $serverProfileBook, language: activeLanguage,
                                   onSave: { host, portText, username, sessionPassword in
                                       applyServerSettings(host: host, portText: portText,
                                                           username: username, sessionPassword: sessionPassword)
                                   })
            }
            .navigationViewStyle(StackNavigationViewStyle())
            .preferredColorScheme(.dark)
        }
        .fullScreenCover(isPresented: $isShowingHistory) {
            VoiceHistoryView(model: history, language: activeLanguage)
                .preferredColorScheme(.dark)
        }
        .onReceive(meterUpdates) { _ in
            updateMeterFrame()
            let now = ProcessInfo.processInfo.systemUptime
            if IOSPeriodicRefreshPolicy.isDue(
                now: now, lastRefresh: lastReconnectCountdownRefresh,
                minimumInterval: IOSPeriodicRefreshPolicy.reconnectCountdownInterval) {
                client.refreshReconnectCountdown()
                lastReconnectCountdownRefresh = now
            }
        }
        .onChange(of: history.outputMuted) { _ in updateLiveActivityMetadata() }
        .onChange(of: serverProfileBook.activeProfileID) { _ in updateLiveActivityMetadata() }
        .onChange(of: serverProfileBook.profiles) { _ in updateLiveActivityMetadata() }
        .onChange(of: language) { _ in updateLiveActivityMetadata() }
        .onReceive(historyUpdates) { _ in
            history.refresh()
            let state = history.snapshot.playbackState
            if state == "playing" || state == "paused"
                || (latestPlaybackPendingUntil.map { ProcessInfo.processInfo.systemUptime >= $0 } ?? false) {
                latestPlaybackPendingUntil = nil
            }
        }
        .onChange(of: isModalPresented) { showing in
            if showing { client.setPTTRequested(false) }
            else { isCapturingPTTKey = false }
        }
        .onChange(of: scenePhase) { phase in
            if #available(iOS 16.1, *) {
                RadioLiveActivityController.shared.setForeground(phase == .active)
            }
            if phase != .active {
                touchPTTHeld = false
                hardwarePTTHeld = false
                activePTTGestureIsToggle = false
                client.setPTTPhysicalHeld(false)
                client.setPTTRequested(false)
            }
        }
        .onAppear {
            if #available(iOS 16.1, *) {
                RadioLiveActivityController.shared.setForeground(scenePhase == .active)
                client.setLiveActivityObserver { snapshot in
                    RadioLiveActivityController.shared.updateRuntime(snapshot)
                }
                updateLiveActivityMetadata()
            }
            let normalizedLanguage = IOSLocalization.languageCode(language)
            if language != normalizedLanguage { language = normalizedLanguage }
            let normalizedUsername = IOSCallsign.uppercase(serverUsername)
            if serverUsername != normalizedUsername { serverUsername = normalizedUsername }
            if let activeID = serverProfileBook.activeProfileID,
               let profile = serverProfileBook.profiles.first(where: { $0.id == activeID }) {
                serverHost = profile.host
                serverPort = profile.port
                serverUsername = IOSCallsign.uppercase(profile.username)
                password = profile.password
            }
            let supportURL = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask).first!
            history.configure(api: IOSVoiceHistoryNativeAPI(), appSupportURL: supportURL)
            client.setHistoryHandle(history.nativeHandle)
            client.setRxVolumePercent(rxVolumePercent)
            client.setMicGainPercent(micGainPercent)
            client.setAutoReconnectEnabled(autoReconnectEnabled)
            applyTransmitToneSettings()
            applyPttTimerSettings()
            let validStartupConfiguration = !serverHost.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty
                && UInt16(serverPort).map { $0 > 0 } == true
                && !serverUsername.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty
            if startupConnectPolicy.claim(validConfiguration: validStartupConfiguration),
               let port = UInt16(serverPort), port > 0 {
                client.start(serverHost: serverHost,
                             serverPort: port,
                             username: IOSCallsign.uppercase(serverUsername),
                             password: password)
            }
        }
    }

    private func updateLiveActivityMetadata() {
        guard #available(iOS 16.1, *) else { return }
        let profileName = serverProfileBook.profiles.first(where: { $0.id == serverProfileBook.activeProfileID })?.name
            .trimmingCharacters(in: .whitespacesAndNewlines)
        let labels = IOSLiveActivityLabels(
            connected: localized("status.connected"),
            connecting: localized("status.connecting"),
            disconnected: localized("status.disconnected"),
            retrying: localized("live_activity.retrying"),
            stale: localized("live_activity.stale"),
            speakingPrefix: localized("live_activity.speaking"),
            muted: localized("audio.muted"),
            audioEnabled: localized("live_activity.audio_enabled"))
        RadioLiveActivityController.shared.updateMetadata(
            profileName: profileName?.isEmpty == false ? profileName! : IOSCallsign.uppercase(serverUsername),
            muted: history.outputMuted,
            labels: labels)
    }

    private func applyTransmitToneSettings() {
        client.setTransmitTonePercent(bass: txBassPercent, treble: txTreblePercent)
    }

    private func applyPttTimerSettings() {
        client.setPttTimerSettings(lockSeconds: pttLockTimerSeconds,
                                   holdSeconds: txTimerSeconds,
                                   lockMode: toggleMode)
    }

    private var activeLanguage: String {
        IOSLocalization.languageCode(language)
    }

    private func localized(_ key: String) -> String {
        IOSLocalization.text(key, language: activeLanguage)
    }

    private var localizedPTTKeyLabel: String {
        if pttHardwareKeyLabel.hasPrefix("Key ") {
            return localized("ios.ptt.key_prefix") + String(pttHardwareKeyLabel.dropFirst(4))
        }
        return pttHardwareKeyLabel
    }

    private var header: some View {
        HStack(spacing: 6) {
            VStack(alignment: .leading, spacing: 1) {
                Text("SVX")
                    .font(.system(size: 31, weight: .black, design: .rounded))
                    .foregroundColor(RadioPalette.accent)
                Text(localized("main.field_radio"))
                    .font(.system(size: 15, weight: .bold, design: .monospaced))
                    .foregroundColor(RadioPalette.text)
                Text(activeProfileName.isEmpty ? client.callsign : activeProfileName)
                    .font(.system(size: 9, weight: .medium, design: .monospaced))
                    .foregroundColor(RadioPalette.muted)
                    .lineLimit(1)
                    .minimumScaleFactor(0.65)

            }
            Spacer(minLength: 4)
            Button(action: toggleConnection) {
                HStack(spacing: 5) {
                    Circle()
                        .fill(isOnlineForIndicator ? Color.green : Color.red)
                        .frame(width: 8, height: 8)
                    Text(headerConnectionStatus)
                        .font(.system(size: 11, weight: .semibold, design: .monospaced))
                        .lineLimit(1)
                        .minimumScaleFactor(0.75)
                }
                .foregroundColor(RadioPalette.text)
                .frame(width: 84, height: 36)
                .background(RadioPalette.panel)
                .clipShape(RoundedRectangle(cornerRadius: 11))
            }
            .accessibilityLabel(client.isActive
                                 ? localized("main.disconnect")
                                 : localized("main.connect"))
            Button {
                client.setPTTRequested(false)
                isShowingHistory = true
            } label: {
                Image(systemName: "waveform.path")
                    .font(.system(size: 16, weight: .semibold))
                    .foregroundColor(RadioPalette.text)
                    .frame(width: 36, height: 36)
                    .background(RadioPalette.panel)
                    .clipShape(RoundedRectangle(cornerRadius: 11))
            }
            .accessibilityLabel(localized("history.title"))
            AudioMuteButton(isMuted: history.outputMuted,
                            accessibilityLabel: localized("settings.audio_title"),
                            accessibilityHint: localized("audio.shortcut_hint"),
                            muteActionLabel: localized(history.outputMuted ? "audio.unmute" : "audio.mute"),
                            onTap: {
                                client.setPTTRequested(false)
                                isShowingAudioSettings = true
                            },
                            onLongPress: { history.outputMuted.toggle() })
                .frame(width: 36, height: 36)
            Button {
                client.setPTTRequested(false)
                isShowingSettings = true
            } label: {
                Image(systemName: "gearshape.fill")
                    .font(.system(size: 17, weight: .semibold))
                    .foregroundColor(RadioPalette.text)
                    .frame(width: 36, height: 36)
                    .background(RadioPalette.panel)
                    .clipShape(RoundedRectangle(cornerRadius: 11))
            }
            .accessibilityLabel(localized("main.settings_accessibility"))
        }
        .frame(maxWidth: .infinity, alignment: .leading)
    }


    private var endpointCard: some View {
        Button {
            client.setPTTRequested(false)
            if serverProfileBook.profiles.isEmpty { isShowingDirectServerSettings = true }
            else { isShowingProfiles = true }
        } label: {
            VStack(alignment: .leading, spacing: mainLayoutIsCompact ? 4 : 7) {
                sectionLabel("main.reflector_endpoint")
                if activeProfileName.isEmpty {
                    Text(IOSServerProfiles.endpointLabel(host: serverHost, port: serverPort))
                        .font(.system(size: 17, weight: .medium, design: .monospaced))
                        .foregroundColor(RadioPalette.text)
                        .lineLimit(1)
                        .minimumScaleFactor(0.7)
                } else {
                    Text(activeProfileName)
                        .font(.system(size: 17, weight: .semibold, design: .monospaced))
                        .foregroundColor(RadioPalette.text)
                        .lineLimit(1)
                        .minimumScaleFactor(0.7)
                    Text(IOSServerProfiles.endpointLabel(host: serverHost, port: serverPort))
                        .font(.system(size: 12, weight: .medium, design: .monospaced))
                        .foregroundColor(RadioPalette.muted)
                        .lineLimit(1)
                        .minimumScaleFactor(0.7)
                }
                if let seconds = client.reconnectWaitSeconds {
                    if let failureKey = V1ConnectionErrorClassifier.specificStatusKey(for: client.lastFailureMessage) {
                        Text(localized(failureKey))
                            .font(.system(size: 12, weight: .medium, design: .monospaced))
                            .foregroundColor(.orange)
                            .fixedSize(horizontal: false, vertical: true)
                    }
                    Text("\(localized("status.reconnect_wait")) \(seconds) s")
                        .font(.system(size: 12, weight: .medium, design: .monospaced))
                        .foregroundColor(RadioPalette.accent)
                        .fixedSize(horizontal: false, vertical: true)
                        .accessibilityIdentifier("connectionStatus")
                } else if let status = IOSServerStatusPresentation.message(status: client.status,
                                                                          isActive: client.isActive,
                                                                          isUDPRegistered: client.isUDPRegistered) {
                    Text(IOSLocalization.status(status, language: activeLanguage))
                        .font(.system(size: 12, weight: .medium, design: .monospaced))
                        .foregroundColor(status.hasPrefix("Failed:")
                                         || status.hasPrefix("Microphone TX failed:")
                                         || status.contains("permission")
                                         || status.contains("interruption")
                                         ? .orange : RadioPalette.muted)
                        .fixedSize(horizontal: false, vertical: true)
                        .accessibilityIdentifier("connectionStatus")
                }
            }
            .frame(maxWidth: .infinity, alignment: .leading)
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .radioCard(compact: mainLayoutIsCompact)
    }

    private var stationCard: some View {
        HStack(spacing: 10) {
            VStack(alignment: .leading, spacing: mainLayoutIsCompact ? 4 : 7) {
                sectionLabel("main.my_callsign")
                Text(client.callsign)
                    .font(.system(size: 17, weight: .semibold, design: .monospaced))
                    .foregroundColor(RadioPalette.blue)
                    .lineLimit(1)
                    .minimumScaleFactor(0.7)
            }
            .frame(maxWidth: .infinity, alignment: .leading)
            VStack(alignment: .leading, spacing: mainLayoutIsCompact ? 4 : 7) {
                sectionLabel("ios.main.talker_channel")
                Text(client.talker == "NONE" ? localized("main.no_talker") : client.talker)
                    .font(.system(size: 16, weight: .semibold, design: .monospaced))
                    .foregroundColor(client.talker == "NONE" ? RadioPalette.muted : .orange)
                    .lineLimit(1)
                    .minimumScaleFactor(0.65)
            }
            .frame(maxWidth: .infinity, alignment: .leading)
        }
        .radioCard(compact: mainLayoutIsCompact)
    }

    private var audioCard: some View {
        Group {
            if scenePhase == .active && !isModalPresented {
                ActiveAudioMeter(meter: IOSMeterReading(rmsDBFS: meterFrame.rmsDBFS,
                                                        peakDBFS: meterFrame.peakDBFS,
                                                        clipped: meterFrame.clipped),
                                 isTransmitting: client.isTransmitting,
                                 sourceActive: client.rxMeterSourceActive,
                                 language: activeLanguage)
            } else {
                ActiveAudioMeter(meter: IOSMeterReading(rmsDBFS: -60, peakDBFS: -60, clipped: false),
                                 isTransmitting: client.isTransmitting,
                                 sourceActive: client.rxMeterSourceActive,
                                 language: activeLanguage)
            }
        }
        .radioCard(compact: mainLayoutIsCompact)
    }

    private var pttCard: some View {
        VStack(spacing: mainLayoutIsCompact ? 7 : 12) {
            HStack {
                sectionLabel("ios.main.push_to_talk")
                Spacer()
                Text(channelBusyStatusText
                     ?? (client.isTransmitting ? localized("main.tx_on")
                         : (client.isUDPRegistered ? localized("ios.main.ready") : localized("ios.main.locked"))))
                    .font(.system(size: 10, weight: .bold, design: .monospaced))
                    .foregroundColor((channelBusyStatusText != nil || client.isTransmitting) ? .orange : RadioPalette.muted)
                    .lineLimit(1)
                    .minimumScaleFactor(0.7)
                    .accessibilityIdentifier("channelBusyStatus")
            }
            HoldToTalkButton(
                title: client.isTxTimedOut ? localized("main.tx_timeout")
                    : (client.isTransmitting ? localized("status.transmitting") : localized("ios.main.press_to_talk")),
                subtitle: client.isTxTimedOut ? localized("main.tx_timeout_release")
                    : (client.isTransmitting && client.txRemainingSeconds >= 0
                       ? "\(client.txRemainingSeconds) \(localized("main.seconds_short"))"
                       : (toggleMode ? localized("main.tap_to_transmit") : localized("main.hold_to_talk"))),
                isTransmitting: client.isTransmitting,
                accessibilityHint: toggleMode
                    ? localized("ios.main.tap_accessibility_hint")
                    : localized("ios.main.hold_accessibility_hint"),
                toggleMode: toggleMode,
                onPress: { pressPTTInput(.touch) },
                onRelease: { releasePTTInput(.touch) })
                .frame(height: mainLayoutIsCompact ? 88 : 112)
                .accessibilityLabel(client.isTransmitting
                                     ? localized("ios.main.stop_transmitting_accessibility")
                                     : localized("ios.main.push_to_talk_accessibility"))
            HStack(alignment: .top, spacing: 10) {
                VStack(spacing: 2) {
                    Button {
                        if history.snapshot.playbackState == "playing" || history.snapshot.playbackState == "paused" {
                            latestPlaybackPendingUntil = nil
                            history.stop()
                        } else if latestPlaybackPendingUntil == nil {
                            latestPlaybackPendingUntil = ProcessInfo.processInfo.systemUptime + 2
                            history.playLatest()
                        }
                    } label: {
                        VStack(spacing: 0) {
                            Text(localized(latestPlaybackButtonKey))
                                .font(.system(size: 11, weight: .bold, design: .monospaced))
                                .lineLimit(1)
                                .minimumScaleFactor(0.7)
                            Text(latestRecordingClock)
                                .font(.system(size: 10, weight: .medium, design: .monospaced))
                                .foregroundColor(RadioPalette.muted)
                                .lineLimit(1)
                                .minimumScaleFactor(0.8)
                        }
                        .frame(maxWidth: .infinity, minHeight: 42, maxHeight: 42)
                        .background(RadioPalette.panel)
                        .clipShape(RoundedRectangle(cornerRadius: 9))
                    }
                    .buttonStyle(.plain)
                    .foregroundColor(RadioPalette.accent)
                    .accessibilityLabel("\(localized(latestPlaybackButtonKey)), \(latestRecordingClock)")
                }
                .frame(maxWidth: .infinity)
                Toggle(isOn: $toggleMode) {
                    VStack(alignment: .leading, spacing: 2) {
                        Text(localized("main.toggle_mode"))
                            .font(.system(size: 11, weight: .medium, design: .monospaced))
                            .foregroundColor(RadioPalette.text)
                        Text(localized(toggleMode ? "main.ptt_lock_on" : "main.ptt_lock_off"))
                            .font(.system(size: 9, weight: .bold, design: .monospaced))
                            .foregroundColor(toggleMode ? RadioPalette.accent : RadioPalette.muted)
                    }
                }
                .tint(RadioPalette.accent)
                .fixedSize()
                .frame(height: 42)
                .accessibilityLabel(localized("ios.main.toggle_accessibility"))
            }
            HStack(spacing: 6) {
                Image(systemName: "keyboard")
                Text(pttHardwareKey >= 0
                     ? localized("ios.main.hardware_ptt_prefix") + localizedPTTKeyLabel
                     : localized("ios.main.touch_ptt_hint"))
            }
            .font(.system(size: 10, weight: .medium, design: .monospaced))
            .foregroundColor(RadioPalette.muted)
            .frame(maxWidth: .infinity, alignment: .leading)
        }
        .radioCard(compact: mainLayoutIsCompact)
    }


    private func updateMeterFrame() {
        guard scenePhase == .active, !isModalPresented else {
            meterFrame = IOSMeterPresentation(rmsDBFS: -60, peakDBFS: -60, clipped: false)
            return
        }
        let direction: IOSMeterDirection = client.isTransmitting ? .tx :
            (client.rxMeterSourceActive ? .rx : .idle)
        var snapshot = SvxAudioMeterSnapshot(rms_power_q31: 0, peak_magnitude: 0)
        if direction == .tx {
            svx_audio_tx_get_meter_snapshot(&snapshot)
        } else if direction == .rx {
            svx_audio_rx_get_meter_snapshot(&snapshot)
        }
        let rms = snapshot.rms_power_q31 == 0 ? -120.0 : 10.0 * log10(Double(snapshot.rms_power_q31) / 2_147_483_648.0)
        let peak = snapshot.peak_magnitude == 0 ? -120.0 : 20.0 * log10(Double(snapshot.peak_magnitude) / 32_768.0)
        let clipped = snapshot.rms_power_q31 >= 2_147_450_000 || snapshot.peak_magnitude >= 32_767
        meterFrame = meterPresentation.update(direction: direction, epoch: client.meterEpoch,
                                              rmsDBFS: rms, peakDBFS: peak,
                                              clipped: clipped, nowMs: Int64(ProcessInfo.processInfo.systemUptime * 1_000))
    }

    private func sectionLabel(_ key: String) -> some View {
        Text(localized(key))
            .font(.system(size: 10, weight: .medium, design: .monospaced))
            .foregroundColor(RadioPalette.muted)
    }

    private func toggleConnection() {
        if client.isActive {
            client.setPTTRequested(false)
            client.stop()
            return
        }
        let host = serverHost.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !host.isEmpty else {
            client.reportError("Server address is required")
            return
        }
        guard let port = UInt16(serverPort), port > 0 else {
            client.reportError("Port must be between 1 and 65535")
            return
        }
        client.start(serverHost: host,
                     serverPort: port,
                     username: IOSCallsign.uppercase(serverUsername),
                     password: password)
    }

    private func applyServerSettings(host: String, portText: String, username: String, sessionPassword: String) {
        serverHost = host
        serverPort = portText
        serverUsername = IOSCallsign.uppercase(username)
        password = sessionPassword
        isShowingDirectServerSettings = false
        if let port = UInt16(portText) {
            client.restart(serverHost: host, serverPort: port,
                           username: serverUsername, password: sessionPassword)
        }
    }

    private func activateProfile(_ profile: IOSServerProfile) {
        let updatedBook = IOSServerProfiles.select(id: profile.id, in: serverProfileBook)
        guard IOSServerProfiles.save(updatedBook, to: .standard) else { return }
        serverProfileBook = updatedBook
        serverHost = profile.host
        serverPort = profile.port
        serverUsername = IOSCallsign.uppercase(profile.username)
        password = profile.password
        isShowingProfiles = false
        if let port = UInt16(profile.port) {
            client.restart(serverHost: profile.host, serverPort: port,
                           username: serverUsername, password: profile.password)
        }
    }

    private enum PTTInputSource {
        case touch
        case hardware
    }

    private var anyPTTInputHeld: Bool { touchPTTHeld || hardwarePTTHeld }

    private func pressPTTInput(_ source: PTTInputSource) {
        let wasHeld = anyPTTInputHeld
        switch source {
        case .touch:
            guard !touchPTTHeld else { return }
            touchPTTHeld = true
        case .hardware:
            guard !hardwarePTTHeld else { return }
            hardwarePTTHeld = true
        }
        client.setPTTPhysicalHeld(true)
        guard !wasHeld else { return }
        activePTTGestureIsToggle = toggleMode
        if toggleMode {
            client.setPTTRequested(!(client.isPTTRequested || client.isTransmitting))
        } else {
            client.setPTTRequested(true)
        }
    }

    private func releasePTTInput(_ source: PTTInputSource) {
        switch source {
        case .touch:
            guard touchPTTHeld else { return }
            touchPTTHeld = false
        case .hardware:
            guard hardwarePTTHeld else { return }
            hardwarePTTHeld = false
        }
        guard !anyPTTInputHeld else { return }
        client.setPTTPhysicalHeld(false)
        if !activePTTGestureIsToggle {
            client.setPTTRequested(false)
        }
        activePTTGestureIsToggle = false
    }

    private func hardwarePTTDown() { pressPTTInput(.hardware) }
    private func hardwarePTTUp() { releasePTTInput(.hardware) }
}

private struct IOSMeterReading {
    let rmsDBFS: Double
    let peakDBFS: Double
    let clipped: Bool
}

private struct ActiveAudioMeter: View {
    let meter: IOSMeterReading
    let isTransmitting: Bool
    let sourceActive: Bool
    let language: String

    private var localized: (String) -> String {
        { IOSLocalization.text($0, language: language) }
    }

    private var active: Bool { isTransmitting || sourceActive || meter.peakDBFS > -60 }

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack {
                Text(localized("main.audio_levels"))
                    .font(.system(size: 10, weight: .medium, design: .monospaced))
                    .foregroundColor(RadioPalette.muted)
                Text(String(format: "%.0f / %.0f dBFS", active ? max(-60, meter.rmsDBFS) : -60,
                            active ? max(-60, meter.peakDBFS) : -60))
                    .font(.system(size: 9, weight: .medium, design: .monospaced))
                    .foregroundColor(RadioPalette.text)
                    .fixedSize()
                if meter.clipped && active {
                    Text(localized("main.meter_clip"))
                        .font(.system(size: 9, weight: .bold, design: .monospaced))
                        .foregroundColor(.red)
                        .fixedSize()
                }
                Spacer(minLength: 0)
                Text(isTransmitting ? localized("main.meter_tx") : localized("main.meter_rx"))
                    .font(.system(size: 10, weight: .bold, design: .monospaced))
                    .foregroundColor(isTransmitting ? .orange : RadioPalette.accent)
            }
            HStack(spacing: 9) {
                Canvas { context, size in
                    let rms = active ? max(0, min(1, (max(-60, meter.rmsDBFS) + 60) / 60)) : 0
                    let peak = active ? max(0, min(1, (max(-60, meter.peakDBFS) + 60) / 60)) : 0
                    let gap: CGFloat = 2
                    let segmentWidth = max(0, (size.width - gap * 9) / 10)
                    let segmentHeight: CGFloat = 7
                    for index in 0..<10 {
                        let x = CGFloat(index) * (segmentWidth + gap)
                        let rect = CGRect(x: x, y: (size.height - segmentHeight) / 2,
                                          width: segmentWidth, height: segmentHeight)
                        let isLit = active && CGFloat(rms) >= CGFloat(index + 1) / 10
                        let color: Color = index < 6 ? RadioPalette.accent : (index < 8 ? .yellow : .red)
                        context.fill(Path(roundedRect: rect, cornerRadius: 1),
                                     with: .color(isLit ? color : RadioPalette.muted.opacity(0.25)))
                    }
                    let peakX = min(size.width - 3, max(3, size.width * peak))
                    var marker = Path()
                    marker.move(to: CGPoint(x: peakX, y: 0))
                    marker.addLine(to: CGPoint(x: peakX, y: size.height))
                    context.stroke(marker, with: .color(active ? .white : .clear), lineWidth: 2)
                    var cap = Path()
                    cap.move(to: CGPoint(x: peakX - 3, y: 1))
                    cap.addLine(to: CGPoint(x: peakX + 3, y: 1))
                    context.stroke(cap, with: .color(active ? .black : .clear), lineWidth: 3)
                    context.stroke(cap, with: .color(active ? .white : .clear), lineWidth: 1)
                }
                .frame(maxWidth: .infinity, alignment: .leading)
                .frame(height: 20)
            }
        }
        .accessibilityElement(children: .combine)
        .accessibilityLabel(localized("main.audio_levels"))
    }
}

private struct ServerProfilesView: View {
    let profiles: [IOSServerProfile]
    let activeProfileID: UUID?
    let language: String
    let onSelect: (IOSServerProfile) -> Void
    let onSettings: () -> Void
    let onCancel: () -> Void

    private func localized(_ key: String) -> String { IOSLocalization.text(key, language: language) }

    var body: some View {
        NavigationView {
            List(profiles) { profile in
                Button { onSelect(profile) } label: {
                    HStack(spacing: 12) {
                        VStack(alignment: .leading, spacing: 3) {
                            Text(profile.name)
                                .font(.system(size: 16, weight: .semibold))
                                .foregroundColor(RadioPalette.text)
                            Text(profile.summary.endpoint)
                                .font(.system(size: 13, weight: .medium, design: .monospaced))
                                .foregroundColor(RadioPalette.blue)
                            Text(profile.summary.username)
                                .font(.system(size: 11, weight: .medium, design: .monospaced))
                                .foregroundColor(RadioPalette.muted)
                        }
                        Spacer()
                        if profile.id == activeProfileID {
                            Image(systemName: "checkmark")
                                .font(.system(size: 15, weight: .bold))
                                .foregroundColor(RadioPalette.accent)
                        }
                    }
                    .padding(.vertical, 4)
                }
                .listRowBackground(RadioPalette.panel)
            }
            .navigationTitle(localized("settings.profiles"))
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .navigationBarLeading) {
                    Button(localized("settings.cancel"), action: onCancel)
                }
                ToolbarItem(placement: .navigationBarTrailing) {
                    Button(localized("settings.server_title"), action: onSettings)
                }
            }
        }
        .navigationViewStyle(StackNavigationViewStyle())
        .preferredColorScheme(.dark)
    }
}

private struct HoldToTalkButton: UIViewRepresentable {
    let title: String
    let subtitle: String
    let isTransmitting: Bool
    let accessibilityHint: String
    let toggleMode: Bool
    let onPress: () -> Void
    let onRelease: () -> Void

    func makeCoordinator() -> Coordinator {
        Coordinator(parent: self)
    }

    func makeUIView(context: Context) -> UIButton {
        let button = UIButton(type: .custom)
        button.layer.cornerRadius = 18
        button.layer.borderWidth = 1
        button.addTarget(context.coordinator, action: #selector(Coordinator.press), for: .touchDown)
        button.addTarget(context.coordinator, action: #selector(Coordinator.finishTouch), for: [.touchUpInside, .touchUpOutside, .touchCancel])
        update(button)
        return button
    }

    func updateUIView(_ button: UIButton, context: Context) {
        context.coordinator.parent = self
        update(button)
    }

    private func update(_ button: UIButton) {
        let color = isTransmitting ? UIColor.systemRed : UIColor(red: 0.12, green: 0.22, blue: 0.27, alpha: 1)
        button.backgroundColor = color
        button.layer.borderColor = (isTransmitting ? UIColor.orange : UIColor(red: 0.35, green: 0.9, blue: 0.62, alpha: 0.7)).cgColor
        button.setTitle("\(title)\n\(subtitle)", for: .normal)
        button.setTitleColor(.white, for: .normal)
        button.titleLabel?.font = .monospacedSystemFont(ofSize: 16, weight: .bold)
        button.titleLabel?.numberOfLines = 2
        button.titleLabel?.textAlignment = .center
        button.accessibilityHint = accessibilityHint
    }

    final class Coordinator: NSObject {
        var parent: HoldToTalkButton
        init(parent: HoldToTalkButton) { self.parent = parent }
        @objc func press() { parent.onPress() }
        @objc func finishTouch() { parent.onRelease() }
    }
}

private var displayVersion: String {
    Bundle.main.object(forInfoDictionaryKey: "SVXDisplayVersion") as? String
        ?? Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String
        ?? ""
}

private struct SettingsView: View {
    @Environment(\.dismiss) private var dismiss
    @Binding var serverHost: String
    @Binding var serverPort: String
    @Binding var serverUsername: String
    @Binding var password: String
    @Binding var serverProfileBook: IOSServerProfileBook
    @Binding var rxVolumePercent: Int
    @Binding var micGainPercent: Int
    @Binding var txBassPercent: Int
    @Binding var txTreblePercent: Int
    @Binding var pttLockTimerSeconds: Int
    @Binding var txTimerSeconds: Int
    @Binding var pttHardwareKey: Int
    @Binding var pttHardwareKeyLabel: String
    @Binding var isCapturingPTTKey: Bool
    @Binding var language: String
    @Binding var autoReconnectEnabled: Bool
    @ObservedObject var history: VoiceHistoryModel
    let onSaveServer: (String, String, String, String) -> Void

    private var activeLanguage: String { IOSLocalization.languageCode(language) }

    private func localized(_ key: String) -> String {
        IOSLocalization.text(key, language: activeLanguage)
    }

    var body: some View {
        NavigationView {
            Form {
                Section {
                    NavigationLink(destination: ServerSettingsView(
                        serverHost: $serverHost,
                        serverPort: $serverPort,
                        serverUsername: $serverUsername,
                        password: $password,
                        serverProfileBook: $serverProfileBook,
                        language: activeLanguage,
                        onSave: onSaveServer)) {
                        Label(localized("settings.server_title"), systemImage: "network")
                    }
                    NavigationLink(destination: AudioSettingsView(
                        rxVolumePercent: $rxVolumePercent,
                        micGainPercent: $micGainPercent,
                        txBassPercent: $txBassPercent,
                        txTreblePercent: $txTreblePercent,
                        language: activeLanguage)) {
                        Label(localized("settings.audio_title"), systemImage: "speaker.wave.2")
                    }
                    NavigationLink(destination: PTTSettingsView(
                        pttLockTimerSeconds: $pttLockTimerSeconds,
                        txTimerSeconds: $txTimerSeconds,
                        pttHardwareKey: $pttHardwareKey,
                        pttHardwareKeyLabel: $pttHardwareKeyLabel,
                        isCapturingPTTKey: $isCapturingPTTKey,
                        language: activeLanguage)) {
                        Label(localized("settings.ptt_title"), systemImage: "dot.radiowaves.left.and.right")
                    }
                    NavigationLink(destination: GeneralSettingsView(
                        language: $language,
                        autoReconnectEnabled: $autoReconnectEnabled,
                        history: history,
                        displayLanguage: activeLanguage)) {
                        Label(localized("settings.general_title"), systemImage: "gearshape")
                    }
                    NavigationLink(destination: AppInfoView(displayLanguage: activeLanguage)) {
                        Label(localized("settings.info_title"), systemImage: "info.circle")
                    }
                }
            }
            .navigationTitle(localized("settings.title"))
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .navigationBarTrailing) {
                    Button(localized("ios.settings.done")) { dismiss() }
                        .foregroundColor(RadioPalette.accent)
                }
            }
        }
        .navigationViewStyle(StackNavigationViewStyle())
        .onDisappear { isCapturingPTTKey = false }
    }
}

private struct GeneralSettingsView: View {
    @Binding var language: String
    @Binding var autoReconnectEnabled: Bool
    @ObservedObject var history: VoiceHistoryModel
    let displayLanguage: String
    @State private var isConfirmingClearHistory = false

    private func localized(_ key: String) -> String {
        IOSLocalization.text(key, language: displayLanguage)
    }

    var body: some View {
        Form {
            Section(header: Text(localized("settings.general_subtitle"))) {

                Toggle(localized("settings.auto_reconnect"), isOn: $autoReconnectEnabled)
                    .tint(RadioPalette.accent)
                Toggle(localized("history.recording"), isOn: $history.recordingEnabled)
                    .tint(RadioPalette.accent)
                Stepper(value: $history.limitMB, in: 10...2_000) {
                    Text("\(localized("history.limit")): \(history.limitMB) MB")
                }
                Text("\(history.snapshot.usedBytes) / \(history.snapshot.quotaBytes) bytes")
                    .font(.footnote.monospaced())
                    .foregroundColor(RadioPalette.muted)
                Button(localized("history.clear"), role: .destructive) {
                    isConfirmingClearHistory = true
                }
                Picker(localized("settings.language"), selection: $language) {
                    Text(localized("settings.language_english")).tag("en")
                    Text(localized("settings.language_finnish")).tag("fi")
                }
                .pickerStyle(MenuPickerStyle())
                .accentColor(RadioPalette.accent)
                .foregroundColor(RadioPalette.text)
                .listRowBackground(RadioPalette.panel)
            }
        }
        .navigationTitle(localized("settings.general_title"))
        .navigationBarTitleDisplayMode(.inline)
        .alert(localized("history.clear_confirm"), isPresented: $isConfirmingClearHistory) {
            Button(localized("history.clear"), role: .destructive) { history.clear() }
            Button(localized("settings.cancel"), role: .cancel) { }
        }
    }
}

private struct AppInfoView: View {
    let displayLanguage: String

    private var displayVersion: String {
        Bundle.main.object(forInfoDictionaryKey: "SVXDisplayVersion") as? String
            ?? Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String
            ?? ""
    }

    private func localized(_ key: String) -> String {
        IOSLocalization.text(key, language: displayLanguage)
    }

    var body: some View {
        Form {
            Section {
                HStack {
                    Text(localized("app.version"))
                    Spacer()
                    Text(displayVersion).foregroundColor(RadioPalette.muted)
                }
                HStack {
                    Text(localized("app.build"))
                    Spacer()
                    Text(Bundle.main.object(forInfoDictionaryKey: "CFBundleVersion") as? String ?? "")
                        .foregroundColor(RadioPalette.muted)
                }
                HStack {
                    Text(localized("app.author"))
                    Spacer()
                    Text(localized("app.author_name")).foregroundColor(RadioPalette.muted)
                }
            }
        }
        .navigationTitle(localized("settings.info_title"))
        .navigationBarTitleDisplayMode(.inline)
    }
}

private final class AudioMuteImageView: UIImageView {
    var onAccessibilityActivate: (() -> Void)?

    override func accessibilityActivate() -> Bool {
        onAccessibilityActivate?()
        return true
    }
}

private struct AudioMuteButton: UIViewRepresentable {
    let isMuted: Bool
    let accessibilityLabel: String
    let accessibilityHint: String
    let muteActionLabel: String
    let onTap: () -> Void
    let onLongPress: () -> Void

    func makeCoordinator() -> Coordinator { Coordinator(parent: self) }

    func makeUIView(context: Context) -> AudioMuteImageView {
        let view = AudioMuteImageView()
        view.isUserInteractionEnabled = true
        view.frame = CGRect(x: 0, y: 0, width: 36, height: 36)
        view.contentMode = .center
        view.layer.cornerRadius = 11
        view.backgroundColor = UIColor(RadioPalette.panel)
        view.accessibilityTraits = .button
        let tap = UITapGestureRecognizer(target: context.coordinator, action: #selector(Coordinator.tapped))
        let hold = UILongPressGestureRecognizer(target: context.coordinator, action: #selector(Coordinator.longPressed(_:)))
        hold.minimumPressDuration = 0.5
        tap.require(toFail: hold)
        view.addGestureRecognizer(hold)
        view.addGestureRecognizer(tap)
        context.coordinator.tap = tap
        context.coordinator.hold = hold
        view.onAccessibilityActivate = { [weak coordinator = context.coordinator] in coordinator?.tapped() }
        update(view, coordinator: context.coordinator)
        return view
    }

    func updateUIView(_ view: AudioMuteImageView, context: Context) {
        context.coordinator.parent = self
        update(view, coordinator: context.coordinator)
    }

    private func update(_ view: AudioMuteImageView, coordinator: Coordinator) {
        let symbol = UIImage(systemName: isMuted ? "speaker.slash.fill" : "speaker.wave.2.fill")
        let config = UIImage.SymbolConfiguration(pointSize: 16, weight: .semibold)
        let tint = isMuted ? UIColor.systemRed : UIColor(RadioPalette.text)
        view.image = symbol?.withConfiguration(config).withTintColor(tint, renderingMode: .alwaysOriginal)
        view.isAccessibilityElement = true
        view.accessibilityLabel = accessibilityLabel
        view.accessibilityHint = accessibilityHint
        view.accessibilityCustomActions = [UIAccessibilityCustomAction(name: muteActionLabel) { [weak coordinator] _ in
            coordinator?.parent.onLongPress()
            return true
        }]
    }

    final class Coordinator: NSObject {
        var parent: AudioMuteButton
        weak var tap: UITapGestureRecognizer?
        weak var hold: UILongPressGestureRecognizer?

        init(parent: AudioMuteButton) { self.parent = parent }
        @objc func tapped() {
            IOSAudioButtonGesturePolicy.perform(.tap, openAudioSettings: parent.onTap, toggleMute: {})
        }
        @objc func longPressed(_ recognizer: UILongPressGestureRecognizer) {
            guard recognizer.state == .began else { return }
            IOSAudioButtonGesturePolicy.perform(.longPress, openAudioSettings: {}, toggleMute: parent.onLongPress)
        }
    }
}

private struct AudioSettingsView: View {
    @Binding var rxVolumePercent: Int
    @Binding var micGainPercent: Int
    @Binding var txBassPercent: Int
    @Binding var txTreblePercent: Int
    let language: String

    private var rxVolumeBinding: Binding<Double> {
        Binding(get: { Double(rxVolumePercent) },
                set: { rxVolumePercent = Int($0.rounded()) })
    }

    private var micGainBinding: Binding<Double> {
        Binding(get: { Double(micGainPercent) },
                set: { micGainPercent = Int($0.rounded()) })
    }

    private func localized(_ key: String) -> String {
        IOSLocalization.text(key, language: language)
    }

    private func toneBinding(for value: Binding<Int>) -> Binding<Double> {
        Binding(get: { Double(value.wrappedValue) },
                set: { value.wrappedValue = Int($0.rounded()) })
    }

    var body: some View {
        Form {
            Section(header: Text(localized("main.audio_levels"))) {
                settingsSlider(titleKey: "main.mic_gain",
                               accessibilityKey: "ios.audio.mic_accessibility",
                               value: micGainBinding, isMicGain: true, range: 0...200)
                settingsSlider(titleKey: "main.rx_volume",
                               accessibilityKey: "ios.audio.rx_accessibility",
                               value: rxVolumeBinding, isMicGain: false, range: 0...100)
                settingsSlider(titleKey: "settings.tx_bass",
                               accessibilityKey: "settings.tx_bass",
                               value: toneBinding(for: $txBassPercent), isMicGain: false, range: 0...100)
                settingsSlider(titleKey: "settings.tx_treble",
                               accessibilityKey: "settings.tx_treble",
                               value: toneBinding(for: $txTreblePercent), isMicGain: false, range: 0...100)
            }
        }
        .navigationTitle(localized("settings.audio_title"))
        .navigationBarTitleDisplayMode(.inline)
    }

    private func settingsSlider(titleKey: String,
                                accessibilityKey: String,
                                value: Binding<Double>,
                                isMicGain: Bool,
                                range: ClosedRange<Double>) -> some View {
        VStack(alignment: .leading, spacing: 8) {
            HStack {
                Text(localized(titleKey))
                Spacer()
                Text("\(Int(value.wrappedValue))%")
                    .monospacedDigit()
                    .foregroundColor(RadioPalette.muted)
            }
            Slider(value: value, in: range, step: 5)
                .tint(isMicGain ? RadioPalette.blue : RadioPalette.accent)
                .accessibilityLabel(localized(accessibilityKey))
        }
        .padding(.vertical, 4)
    }
}

private struct ServerSettingsView: View {
    @Environment(\.dismiss) private var dismiss
    @Binding var serverHost: String
    @Binding var serverPort: String
    @Binding var serverUsername: String
    @Binding var password: String
    @Binding var serverProfileBook: IOSServerProfileBook
    @State private var editor: IOSServerProfileEditorState
    @State private var validationError: String?
    @State private var didSave = false
    /// Focus state for keyboard progression.
    @FocusState private var focusedField: Field?
    /// Track if we should auto-focus the first empty field on appear.
    @State private var shouldAutoFocus = true
    let language: String
    let onSave: (String, String, String, String) -> Void

    enum Field: Hashable {
        case profileName, host, port, username, password
    }

    init(serverHost: Binding<String>,
         serverPort: Binding<String>,
         serverUsername: Binding<String>,
         password: Binding<String>,
         serverProfileBook: Binding<IOSServerProfileBook>,
         language: String,
         onSave: @escaping (String, String, String, String) -> Void) {
        _serverHost = serverHost
        _serverPort = serverPort
        _serverUsername = serverUsername
        _password = password
        _serverProfileBook = serverProfileBook
        _editor = State(initialValue: IOSServerProfileEditorState(
            book: serverProfileBook.wrappedValue,
            selectedProfileID: serverProfileBook.wrappedValue.activeProfileID,
            serverHost: serverHost.wrappedValue,
            serverPort: serverPort.wrappedValue,
            serverUsername: IOSCallsign.uppercase(serverUsername.wrappedValue),
            password: password.wrappedValue))
        self.language = language
        self.onSave = onSave
    }

    private func editorBinding<Value>(_ keyPath: WritableKeyPath<IOSServerProfileEditorState, Value>) -> Binding<Value> {
        Binding(get: { editor[keyPath: keyPath] },
                set: { editor[keyPath: keyPath] = $0 })
    }

    private var selectedProfileBinding: Binding<UUID?> {
        Binding(get: { editor.selectedProfileID },
                set: { editor.selectProfile($0); validationError = nil; focusedField = nil })
    }

    private func localized(_ key: String) -> String {
        IOSLocalization.text(key, language: language)
    }

    private func focusedBinding(_ field: Field,
                                _ keyPath: WritableKeyPath<IOSServerProfileEditorState, String>) -> Binding<String> {
        Binding(
            get: { editor[keyPath: keyPath] },
            set: { newValue in
                editor[keyPath: keyPath] = newValue
                if validationError != nil { validationError = nil }
            }
        )
    }

    private var usernameBinding: Binding<String> {
        Binding(
            get: { editor.username },
            set: { newValue in
                editor.username = IOSCallsign.uppercase(newValue)
                if validationError != nil { validationError = nil }
            }
        )
    }
    var body: some View {
        Form {
            // Validation error at top for visibility (not hidden in last section)
            if let validationError {
                Section {
                    Text(localized(validationError))
                        .font(.footnote)
                        .foregroundColor(.orange)
                        .accessibilityIdentifier("validationError")
                }
                .listRowBackground(Color.clear)
            }
            Section(header: Text(localized("settings.server_title"))) {
                Picker(localized("settings.profiles"), selection: selectedProfileBinding) {
                    Text(localized("settings.profile_none")).tag(Optional<UUID>.none)
                    ForEach(serverProfileBook.profiles) { profile in
                        Text("\(profile.name) — \(profile.summary.endpoint) — \(profile.summary.username)")
                            .tag(Optional(profile.id))
                    }
                }
                .pickerStyle(MenuPickerStyle())
                TextField(localized("settings.profile_name_label"),
                          text: focusedBinding(.profileName, \.name))
                    .focused($focusedField, equals: .profileName)
                    .textInputAutocapitalization(.words)
                    .autocorrectionDisabled(true)
            }
            Section {
                Button(action: beginNewProfile) {
                    Label(localized("settings.profile_new"), systemImage: "plus")
                        .frame(maxWidth: .infinity, alignment: .leading)
                }
                .buttonStyle(.bordered)
                .tint(RadioPalette.accent)
            }
            Section {
                TextField(localized("settings.server_label"),
                          text: focusedBinding(.host, \.host))
                    .focused($focusedField, equals: .host)
                    .keyboardType(.URL)
                    .textInputAutocapitalization(.never)
                    .autocorrectionDisabled(true)
                TextField(localized("settings.port_label"),
                          text: focusedBinding(.port, \.port))
                    .focused($focusedField, equals: .port)
                    .keyboardType(.numberPad)
                TextField(localized("settings.username_label"),
                          text: usernameBinding)
                    .focused($focusedField, equals: .username)
                    .textInputAutocapitalization(.characters)
                    .autocorrectionDisabled(true)
                SecureField(localized("settings.password_label"),
                            text: focusedBinding(.password, \.password))
                    .focused($focusedField, equals: .password)
                    .textInputAutocapitalization(.never)
                    .autocorrectionDisabled(true)
                if editor.selectedProfileID != nil {
                    Button(localized("settings.profile_delete"), role: .destructive, action: deleteSelectedProfile)
                }
            }
            Section {
                Text(localized("ios.server.callsign_hint"))
                    .font(.footnote)
                    .foregroundColor(RadioPalette.muted)
                Text(localized("ios.server.save_hint"))
                    .font(.footnote)
                    .foregroundColor(RadioPalette.muted)
            }
        }
        .navigationTitle(localized("settings.server_title"))
        .navigationBarTitleDisplayMode(.inline)
        .navigationBarBackButtonHidden(true)
        .toolbar {
            ToolbarItem(placement: .navigationBarLeading) {
                Button(localized("settings.cancel"), action: discardAndClose)
                    .foregroundColor(RadioPalette.text)
            }
            ToolbarItem(placement: .navigationBarTrailing) {
                Button(localized("settings.save"), action: save)
                    .foregroundColor(RadioPalette.accent)
            }
            // Keyboard toolbar for field progression (Next/Previous/Done)
            ToolbarItemGroup(placement: .keyboard) {
                Button(localized("ios.keyboard.previous"), action: focusPrevious)
                    .disabled(focusedField == .profileName)
                Button(localized("ios.keyboard.next"), action: focusNext)
                    .disabled(focusedField == .password)
                Spacer()
                Button(localized("ios.settings.done"), action: { focusedField = nil })
            }
        }
        .onAppear {
            if shouldAutoFocus {
                autoFocusFirstEmptyField()
                shouldAutoFocus = false
            }
        }
        .onChange(of: editor.selectedProfileID) { _ in
            // Profile selection change clears focus; auto-focus on new draft.
            focusedField = nil
            if editor.selectedProfileID == nil {
                autoFocusFirstEmptyField()
            }
        }
        .onDisappear {
            if !didSave { discardDraft() }
        }
    }

    private func autoFocusFirstEmptyField() {
        if editor.name.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty {
            focusedField = .profileName
        } else if editor.host.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty {
            focusedField = .host
        } else if editor.port.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty {
            focusedField = .port
        } else if editor.username.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty {
            focusedField = .username
        } else if editor.password.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty {
            focusedField = .password
        }
    }

    private func focusNext() {
        switch focusedField {
        case .profileName: focusedField = .host
        case .host: focusedField = .port
        case .port: focusedField = .username
        case .username: focusedField = .password
        case .password: focusedField = nil
        case .none: break
        }
    }

    private func focusPrevious() {
        switch focusedField {
        case .profileName: focusedField = nil
        case .host: focusedField = .profileName
        case .port: focusedField = .host
        case .username: focusedField = .port
        case .password: focusedField = .username
        case .none: break
        }
    }

    private func save() {
        let validation = IOSServerProfiles.validation(
            name: editor.name,
            host: editor.host,
            port: editor.port,
            username: editor.username)
        if let key = validation.localizedKey {
            validationError = key
            // Focus the offending field for immediate correction.
            switch validation {
            case .serverRequired: focusedField = .host
            case .portRange: focusedField = .port
            case .usernameRequired: focusedField = .username
            case .profileNameRequired: focusedField = .profileName
            default: break
            }
            return
        }
        let host = editor.host.trimmingCharacters(in: .whitespacesAndNewlines)
        let portText = editor.port.trimmingCharacters(in: .whitespacesAndNewlines)
        guard let port = UInt16(portText), port > 0 else {
            validationError = "settings.error_port_range"
            focusedField = .port
            return
        }
        let username = IOSCallsign.uppercase(editor.username)
            .trimmingCharacters(in: .whitespacesAndNewlines)
        editor.host = host
        editor.port = String(port)
        editor.username = username
        guard let profile = editor.save(to: .standard) else {
            validationError = "settings.error_profile_save_failed"
            return
        }
        serverProfileBook = editor.book
        didSave = true
        onSave(profile.host, profile.port, profile.username, profile.password)
    }

    private func beginNewProfile() {
        editor.beginNewDraft()
        validationError = nil
        focusedField = .profileName
    }

    private func deleteSelectedProfile() {
        guard let updatedBook = editor.deleteSelected(to: .standard) else { return }
        serverProfileBook = updatedBook
        validationError = nil
        focusedField = .profileName
    }

    private func discardAndClose() {
        discardDraft()
        dismiss()
    }

    private func discardDraft() {
        editor.discardChanges(book: serverProfileBook,
                              selectedProfileID: serverProfileBook.activeProfileID,
                              serverHost: serverHost,
                              serverPort: serverPort,
                              serverUsername: serverUsername,
                              password: password)
        validationError = nil
        focusedField = nil
    }
}

private struct PTTSettingsView: View {
    @Binding var pttLockTimerSeconds: Int
    @Binding var txTimerSeconds: Int
    @Binding var pttHardwareKey: Int
    @Binding var pttHardwareKeyLabel: String
    @Binding var isCapturingPTTKey: Bool
    let language: String

    private func localized(_ key: String) -> String {
        IOSLocalization.text(key, language: language)
    }

    private var displayedKeyLabel: String {
        guard pttHardwareKey >= 0 else { return localized("ios.ptt.not_set") }
        if pttHardwareKeyLabel.hasPrefix("Key ") {
            return localized("ios.ptt.key_prefix") + String(pttHardwareKeyLabel.dropFirst(4))
        }
        return pttHardwareKeyLabel
    }

    var body: some View {
        Form {
            Section {
                Stepper(value: $pttLockTimerSeconds, in: 1...60) {
                    Text(localized("settings.ptt_lock_timer"))
                    + Text(": \(pttLockTimerSeconds) s")
                }
                Stepper(value: $txTimerSeconds, in: 1...300) {
                    Text(localized("settings.tx_timer"))
                    + Text(": \(txTimerSeconds) s")
                }
            }
            Section(header: Text(localized("ios.ptt.keyboard_section"))) {
                HStack {
                    VStack(alignment: .leading, spacing: 4) {
                        Text(localized("ios.ptt.key_label"))
                        Text(displayedKeyLabel)
                            .font(.footnote)
                            .foregroundColor(RadioPalette.muted)
                    }
                    Spacer()
                    Button(isCapturingPTTKey
                           ? localized("ios.ptt.press_key")
                           : localized("ios.ptt.set_key")) {
                        isCapturingPTTKey = true
                    }
                    .font(.system(size: 11, weight: .bold, design: .monospaced))
                    .foregroundColor(RadioPalette.accent)
                }
                if pttHardwareKey >= 0 {
                    Button(localized("ios.ptt.touchscreen_only")) {
                        pttHardwareKey = -1
                        pttHardwareKeyLabel = "Not set"
                        isCapturingPTTKey = false
                    }
                    .foregroundColor(.orange)
                }
                Text(localized("ios.ptt.keyboard_help"))
                    .font(.footnote)
                    .foregroundColor(RadioPalette.muted)
                HardwarePTTKeyMonitor(
                    active: true,
                    isCapturing: isCapturingPTTKey,
                    targetKeyCode: pttHardwareKey >= 0 ? UInt16(pttHardwareKey) : nil,
                    onCaptured: { keyCode, label in
                        pttHardwareKey = Int(keyCode)
                        pttHardwareKeyLabel = label
                        isCapturingPTTKey = false
                    },
                    onPTTDown: {},
                    onPTTUp: {},
                    onPTTCancel: {})
                    .frame(width: 1, height: 1)
                    .opacity(0.01)
                    .allowsHitTesting(false)
            }
        }
        .navigationTitle(localized("settings.ptt_title"))
        .navigationBarTitleDisplayMode(.inline)
        .onDisappear { isCapturingPTTKey = false }
    }
}

private struct HardwarePTTKeyMonitor: UIViewRepresentable {
    let active: Bool
    let isCapturing: Bool
    let targetKeyCode: UInt16?
    let onCaptured: (UInt16, String) -> Void
    let onPTTDown: () -> Void
    let onPTTUp: () -> Void
    let onPTTCancel: () -> Void

    func makeCoordinator() -> Coordinator { Coordinator(parent: self) }

    func makeUIView(context: Context) -> KeyMonitorView {
        let view = KeyMonitorView()
        view.coordinator = context.coordinator
        view.backgroundColor = .clear
        return view
    }

    func updateUIView(_ view: KeyMonitorView, context: Context) {
        context.coordinator.parent = self
        view.coordinator = context.coordinator
        if active {
            DispatchQueue.main.async {
                guard view.window?.hasFocusedTextInput != true else { return }
                _ = view.becomeFirstResponder()
            }
        } else if view.isFirstResponder {
            view.resignFirstResponder()
        }
    }

    final class Coordinator: NSObject {
        var parent: HardwarePTTKeyMonitor
        var pressedPTTKeyCode: UInt16?
        init(parent: HardwarePTTKeyMonitor) { self.parent = parent }
    }

    final class KeyMonitorView: UIView {
        weak var coordinator: Coordinator?
        override var canBecomeFirstResponder: Bool { true }

        override func pressesBegan(_ presses: Set<UIPress>, with event: UIPressesEvent?) {
            guard let key = presses.first?.key,
                  let coordinator else {
                super.pressesBegan(presses, with: event)
                return
            }
            let parent = coordinator.parent
            let code = UInt16(truncatingIfNeeded: key.keyCode.rawValue)
            let label = key.charactersIgnoringModifiers.isEmpty
                ? "Key \(code)" : key.charactersIgnoringModifiers
            if parent.isCapturing {
                parent.onCaptured(code, label)
            } else if parent.active, parent.targetKeyCode == Optional(code) {
                if coordinator.pressedPTTKeyCode == nil {
                    coordinator.pressedPTTKeyCode = code
                    parent.onPTTDown()
                }
            } else {
                super.pressesBegan(presses, with: event)
            }
        }

        override func pressesEnded(_ presses: Set<UIPress>, with event: UIPressesEvent?) {
            guard let key = presses.first?.key,
                  let coordinator else {
                super.pressesEnded(presses, with: event)
                return
            }
            let parent = coordinator.parent
            let code = UInt16(truncatingIfNeeded: key.keyCode.rawValue)
            if coordinator.pressedPTTKeyCode == code {
                coordinator.pressedPTTKeyCode = nil
                parent.onPTTUp()
            } else {
                super.pressesEnded(presses, with: event)
            }
        }

        override func pressesCancelled(_ presses: Set<UIPress>, with event: UIPressesEvent?) {
            if let coordinator,
               let code = coordinator.pressedPTTKeyCode,
               presses.contains(where: { $0.key.map { UInt16(truncatingIfNeeded: $0.keyCode.rawValue) == code } ?? false }) {
                coordinator.parent.onPTTCancel()
            }
            super.pressesCancelled(presses, with: event)
        }
    }
}

private extension UIWindow {
    var hasFocusedTextInput: Bool {
        func containsFocusedTextInput(_ view: UIView) -> Bool {
            if view.isFirstResponder && (view is UITextField || view is UITextView) { return true }
            return view.subviews.contains(where: containsFocusedTextInput)
        }
        return containsFocusedTextInput(self)
    }
}

private extension View {
    func radioCard(compact: Bool = false) -> some View {
        padding(compact ? 10 : 15)
            .frame(maxWidth: .infinity, alignment: .leading)
            .background(RadioPalette.panel)
            .clipShape(RoundedRectangle(cornerRadius: 14))
            .overlay {
                RoundedRectangle(cornerRadius: 14)
                    .stroke(Color.white.opacity(0.08), lineWidth: 1)
            }
    }
}
