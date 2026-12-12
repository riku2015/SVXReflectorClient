import Combine
import Foundation

enum IOSAudioButtonGestureEvent {
    case tap
    case longPress
    case cancelled
}

enum IOSAudioButtonGestureAction: Equatable {
    case openAudioSettings
    case toggleMute
    case none
}

enum IOSAudioButtonGesturePolicy {
    static func action(for event: IOSAudioButtonGestureEvent) -> IOSAudioButtonGestureAction {
        switch event {
        case .tap: return .openAudioSettings
        case .longPress: return .toggleMute
        case .cancelled: return .none
        }
    }

    static func perform(_ event: IOSAudioButtonGestureEvent,
                        openAudioSettings: () -> Void,
                        toggleMute: () -> Void) {
        switch action(for: event) {
        case .openAudioSettings: openAudioSettings()
        case .toggleMute: toggleMute()
        case .none: break
        }
    }
}

enum IOSHistoryClockFormatter {
    static func string(startedUnixMs: Int64?, timeZone: TimeZone = .current) -> String {
        guard let startedUnixMs else { return "--:--:--" }
        let formatter = DateFormatter()
        formatter.locale = Locale(identifier: "en_US_POSIX")
        formatter.timeZone = timeZone
        formatter.dateFormat = "HH:mm:ss"
        return formatter.string(from: Date(timeIntervalSince1970: Double(startedUnixMs) / 1_000))
    }
}

struct VoiceHistoryEntry: Codable, Equatable, Identifiable {
    let id: String
    let callsign: String
    let endpoint: String
    let startedUnixMs: Int64
    let durationMs: Int64
    let bytes: UInt64
    let direction: String
    let interrupted: Bool
}

struct VoiceHistoryDayGroup: Identifiable, Equatable {
    let id: String
    let entries: [VoiceHistoryEntry]

    /// Summed surviving recording duration for the day, formatted as `M:SS MIN` (matches macOS).
    static func dayDurationText(for entries: [VoiceHistoryEntry]) -> String {
        let totalMs = entries.reduce(Int64(0)) { $0 + max(0, $1.durationMs) }
        let seconds = totalMs > 0 ? totalMs / 1_000 : 0
        return String(format: "%d:%02d MIN", seconds / 60, seconds % 60)
    }

    static func grouped(_ entries: [VoiceHistoryEntry], calendar: Calendar = .current,
                        timeZone: TimeZone = .current) -> [VoiceHistoryDayGroup] {
        let groupedEntries = Dictionary(grouping: entries) { entry in
            calendar.startOfDay(for: Date(timeIntervalSince1970: Double(entry.startedUnixMs) / 1_000))
        }
        let formatter = DateFormatter()
        formatter.locale = Locale(identifier: "en_US_POSIX")
        formatter.calendar = Calendar(identifier: .gregorian)
        formatter.timeZone = timeZone
        formatter.dateFormat = "yyyy-MM-dd"
        return groupedEntries.keys.sorted(by: >).compactMap { day in
            guard let dayEntries = groupedEntries[day] else { return nil }
            return VoiceHistoryDayGroup(
                id: formatter.string(from: day),
                entries: dayEntries.sorted { $0.startedUnixMs < $1.startedUnixMs })
        }
    }
}

struct VoiceHistorySelectionState: Equatable {
    private(set) var selectedID: String?
    private(set) var followsActivePlayback = true

    mutating func select(_ id: String) {
        selectedID = id
        followsActivePlayback = false
    }

    mutating func followActive(_ id: String?) {
        selectedID = id
        followsActivePlayback = true
    }

    mutating func activePlaybackChanged(to id: String?) {
        guard followsActivePlayback else { return }
        selectedID = id
    }

    mutating func consumePlayTarget(playbackState: String, currentID: String?) -> String? {
        let target: String?
        if playbackState == "paused", followsActivePlayback { target = currentID }
        else { target = selectedID ?? currentID }
        guard let target else { return nil }
        followActive(target)
        return target
    }
}

struct VoiceHistorySnapshot: Codable, Equatable {
    var revision: UInt64 = 0
    var entries: [VoiceHistoryEntry] = []
    var currentId: String?
    var playbackState = "stopped"
    var speedPercent = 100
    var usedBytes: UInt64 = 0
    var quotaBytes: UInt64 = 100_000_000
    var recordingEnabled = true
    var error: String?
}

protocol VoiceHistoryNativeAPI {
    func create(appSupportPath: String, limitMB: Int, enabled: Bool, speedPercent: Int, outputMuted: Bool) -> OpaquePointer?
    func setOutputMuted(handle: OpaquePointer, muted: Bool)
    func changeRevision(handle: OpaquePointer) -> UInt64
    func snapshot(handle: OpaquePointer, capacity: Int) -> (required: Int, json: String?)
    func play(handle: OpaquePointer, id: String)
    func playLatest(handle: OpaquePointer)
    func pause(handle: OpaquePointer)
    func resume(handle: OpaquePointer)
    func stop(handle: OpaquePointer)
    func setSpeed(handle: OpaquePointer, percent: Int)
    func setRecordingEnabled(handle: OpaquePointer, enabled: Bool)
    func setQuotaMB(handle: OpaquePointer, limitMB: Int)
    func clear(handle: OpaquePointer)
}

@MainActor
final class VoiceHistoryModel: ObservableObject {
    static let shared = VoiceHistoryModel()

    static let recordingKey = "history_recording_enabled"
    static let limitKey = "history_limit_mb"
    static let speedKey = "history_playback_speed_percent"
    static let outputMutedKey = "playback_muted"
    static let allowedSpeeds = [75, 100, 150, 200]

    @Published private(set) var snapshot = VoiceHistorySnapshot()
    @Published private(set) var isAvailable = false
    @Published var recordingEnabled: Bool { didSet { updateRecordingEnabled() } }
    @Published var limitMB: Int { didSet { updateLimit() } }
    @Published var speedPercent: Int { didSet { updateSpeed() } }
    @Published var outputMuted: Bool { didSet { updateOutputMuted() } }

    private let defaults: UserDefaults
    private var api: VoiceHistoryNativeAPI?
    private(set) var nativeHandle: OpaquePointer?
    private var lastGoodSnapshot = VoiceHistorySnapshot()
    private var lastChangeRevision: UInt64?

    init(defaults: UserDefaults = .standard) {
        self.defaults = defaults
        let enabled = defaults.object(forKey: Self.recordingKey) as? Bool ?? true
        let storedLimit = defaults.object(forKey: Self.limitKey) as? Int ?? 100
        let storedSpeed = defaults.object(forKey: Self.speedKey) as? Int ?? 100
        recordingEnabled = enabled
        outputMuted = defaults.object(forKey: Self.outputMutedKey) as? Bool ?? false
        limitMB = min(2_000, max(10, storedLimit))
        speedPercent = Self.allowedSpeeds.contains(storedSpeed) ? storedSpeed : 100
        snapshot.recordingEnabled = enabled
        snapshot.speedPercent = speedPercent
        snapshot.quotaBytes = UInt64(limitMB) * 1_000_000
        lastGoodSnapshot = snapshot
    }

    func configure(api: VoiceHistoryNativeAPI, appSupportURL: URL) {
        guard nativeHandle == nil else { return }
        self.api = api
        do {
            try FileManager.default.createDirectory(at: appSupportURL, withIntermediateDirectories: true)
            let historyURL = appSupportURL.appendingPathComponent("history", isDirectory: true)
            try FileManager.default.createDirectory(at: historyURL, withIntermediateDirectories: true)
            var values = URLResourceValues()
            values.isExcludedFromBackup = true
            var mutableURL = historyURL
            try mutableURL.setResourceValues(values)
            guard let handle = api.create(appSupportPath: appSupportURL.path,
                                          limitMB: limitMB,
                                          enabled: recordingEnabled,
                                          speedPercent: speedPercent,
                                          outputMuted: outputMuted) else {
                snapshot.error = "history.unavailable"
                return
            }
            nativeHandle = handle
            isAvailable = true
            refresh()
        } catch {
            snapshot.error = "history.unavailable"
        }
    }

    func refresh() {
        guard let api, let handle = nativeHandle else { return }
        let changeRevision = api.changeRevision(handle: handle)
        guard lastChangeRevision != changeRevision else { return }
        var capacity = 0
        for _ in 0..<3 {
            let result = api.snapshot(handle: handle, capacity: capacity)
            guard result.required > 0, result.required <= 8_000_000 else { break }
            if let json = result.json, let data = json.data(using: .utf8),
               let decoded = try? JSONDecoder().decode(VoiceHistorySnapshot.self, from: data),
               zip(decoded.entries, decoded.entries.dropFirst()).allSatisfy({ $0.0.startedUnixMs <= $0.1.startedUnixMs }) {
                lastGoodSnapshot = decoded
                lastChangeRevision = changeRevision
                if snapshot != decoded { snapshot = decoded }
                if !isAvailable { isAvailable = true }
                return
            }
            capacity = result.required
        }
        snapshot = lastGoodSnapshot
        snapshot.error = "history.error"
    }

    func play(id: String) {
        guard let api, let handle = nativeHandle else { return }
        if snapshot.currentId == id {
            if snapshot.playbackState == "paused" { api.resume(handle: handle) }
            else if snapshot.playbackState == "playing" { return }
            else { api.play(handle: handle, id: id) }
        } else {
            api.play(handle: handle, id: id)
        }
        refresh()
    }

    func playFromStart(id: String) {
        guard let api, let handle = nativeHandle else { return }
        api.play(handle: handle, id: id)
        refresh()
    }

    func latestEntryID() -> String? { snapshot.entries.last?.id }


    func playLatest() {
        guard let api, let handle = nativeHandle else { return }
        api.playLatest(handle: handle)
        refresh()
    }

    func pause() { command { $0.pause(handle: $1) } }
    func resume() { command { $0.resume(handle: $1) } }
    func stop() { command { $0.stop(handle: $1) } }
    func clear() { command { $0.clear(handle: $1) } }

    private func command(_ body: (VoiceHistoryNativeAPI, OpaquePointer) -> Void) {
        guard let api, let handle = nativeHandle else { return }
        body(api, handle)
        refresh()
    }

    private func updateOutputMuted() {
        defaults.set(outputMuted, forKey: Self.outputMutedKey)
        guard let api, let handle = nativeHandle else { return }
        api.setOutputMuted(handle: handle, muted: outputMuted)
    }

    private func updateRecordingEnabled() {
        defaults.set(recordingEnabled, forKey: Self.recordingKey)
        guard let api, let handle = nativeHandle else { return }
        api.setRecordingEnabled(handle: handle, enabled: recordingEnabled)
        refresh()
    }

    private func updateLimit() {
        let bounded = min(2_000, max(10, limitMB))
        if bounded != limitMB { limitMB = bounded; return }
        defaults.set(bounded, forKey: Self.limitKey)
        guard let api, let handle = nativeHandle else { return }
        api.setQuotaMB(handle: handle, limitMB: bounded)
        refresh()
    }

    private func updateSpeed() {
        let valid = Self.allowedSpeeds.contains(speedPercent) ? speedPercent : 100
        if valid != speedPercent { speedPercent = valid; return }
        defaults.set(valid, forKey: Self.speedKey)
        guard let api, let handle = nativeHandle else { return }
        api.setSpeed(handle: handle, percent: valid)
        refresh()
    }
}
