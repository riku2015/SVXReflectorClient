import Foundation

private final class MockVoiceHistoryAPI: VoiceHistoryNativeAPI {
    var snapshotValue = VoiceHistorySnapshot()
    var changeToken: UInt64 = 1
    var failSnapshots = false
    private(set) var lastLimit = 0
    private(set) var lastEnabled = true
    private(set) var lastSpeed = 100
    private(set) var lastOutputMuted = false
    private(set) var playCount = 0
    private(set) var playLatestCount = 0
    private(set) var resumeCount = 0
    private(set) var snapshotCount = 0

    func create(appSupportPath: String, limitMB: Int, enabled: Bool, speedPercent: Int, outputMuted: Bool) -> OpaquePointer? {
        lastLimit = limitMB
        lastEnabled = enabled
        lastSpeed = speedPercent
        lastOutputMuted = outputMuted
        return OpaquePointer(bitPattern: 1)
    }

    func setOutputMuted(handle: OpaquePointer, muted: Bool) { lastOutputMuted = muted }
    func changeRevision(handle: OpaquePointer) -> UInt64 { changeToken }

    func snapshot(handle: OpaquePointer, capacity: Int) -> (required: Int, json: String?) {
        snapshotCount += 1
        guard !failSnapshots, let data = try? JSONEncoder().encode(snapshotValue),
              let json = String(data: data, encoding: .utf8) else { return (32, nil) }
        let required = data.count + 1
        return capacity >= required ? (required, json) : (required, nil)
    }

    func play(handle: OpaquePointer, id: String) {
        changeToken &+= 1
        playCount += 1
        snapshotValue.currentId = id
        snapshotValue.playbackState = "playing"
    }
    func playLatest(handle: OpaquePointer) {
        changeToken &+= 1
        playLatestCount += 1
        snapshotValue.currentId = snapshotValue.entries.last?.id
        snapshotValue.playbackState = snapshotValue.currentId == nil ? "stopped" : "playing"
    }
    func pause(handle: OpaquePointer) { changeToken &+= 1; snapshotValue.playbackState = "paused" }
    func resume(handle: OpaquePointer) {
        changeToken &+= 1
        resumeCount += 1
        snapshotValue.playbackState = "playing"
    }
    func stop(handle: OpaquePointer) { changeToken &+= 1; snapshotValue.playbackState = "stopped" }
    func setSpeed(handle: OpaquePointer, percent: Int) {
        changeToken &+= 1
        lastSpeed = percent
        snapshotValue.speedPercent = percent
    }
    func setRecordingEnabled(handle: OpaquePointer, enabled: Bool) {
        changeToken &+= 1
        lastEnabled = enabled
        snapshotValue.recordingEnabled = enabled
    }
    func setQuotaMB(handle: OpaquePointer, limitMB: Int) {
        changeToken &+= 1
        lastLimit = limitMB
        snapshotValue.quotaBytes = UInt64(limitMB) * 1_000_000
    }
    func clear(handle: OpaquePointer) {
        changeToken &+= 1
        snapshotValue.entries = []
        snapshotValue.usedBytes = 0
        snapshotValue.currentId = nil
        snapshotValue.playbackState = "stopped"
    }
}

@main
enum VoiceHistoryModelOfflineTests {
    @MainActor
    static func main() {
        let utc = TimeZone(secondsFromGMT: 0)!
        precondition(IOSHistoryClockFormatter.string(startedUnixMs: nil, timeZone: utc) == "--:--:--")
        precondition(IOSHistoryClockFormatter.string(startedUnixMs: 1_000, timeZone: utc) == "00:00:01")

        var settingsOpenCount = 0
        var muteToggleCount = 0
        let openSettings = { settingsOpenCount += 1 }
        let toggleMute = { muteToggleCount += 1 }
        IOSAudioButtonGesturePolicy.perform(.tap, openAudioSettings: openSettings, toggleMute: toggleMute)
        precondition(settingsOpenCount == 1 && muteToggleCount == 0,
                     "Short tap opens Audio Settings once")
        IOSAudioButtonGesturePolicy.perform(.longPress, openAudioSettings: openSettings, toggleMute: toggleMute)
        precondition(settingsOpenCount == 1 && muteToggleCount == 1,
                     "Long press toggles mute once without opening settings")
        IOSAudioButtonGesturePolicy.perform(.cancelled, openAudioSettings: openSettings, toggleMute: toggleMute)
        precondition(settingsOpenCount == 1 && muteToggleCount == 1,
                     "Cancelled gesture performs neither action")
        IOSAudioButtonGesturePolicy.perform(.tap, openAudioSettings: openSettings, toggleMute: toggleMute)
        precondition(settingsOpenCount == 2 && muteToggleCount == 1,
                     "A short tap after cancellation still opens settings")

        let suite = "VoiceHistoryModelOfflineTests.\(UUID().uuidString)"
        let defaults = UserDefaults(suiteName: suite)!
        defaults.set(5, forKey: VoiceHistoryModel.limitKey)
        defaults.set(123, forKey: VoiceHistoryModel.speedKey)
        let model = VoiceHistoryModel(defaults: defaults)
        precondition(model.limitMB == 10 && model.speedPercent == 100 && model.recordingEnabled)

        let entry = VoiceHistoryEntry(id: "turn-1", callsign: "OH2TEST", endpoint: "host:5300",
                                      startedUnixMs: 1_000, durationMs: 2_500, bytes: 400,
                                      direction: "rx", interrupted: false)
        let api = MockVoiceHistoryAPI()
        api.snapshotValue.entries = [entry]
        api.snapshotValue.usedBytes = entry.bytes
        let support = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        defer {
            try? FileManager.default.removeItem(at: support)
            defaults.removePersistentDomain(forName: suite)
        }
        model.configure(api: api, appSupportURL: support)
        precondition(!model.outputMuted && !api.lastOutputMuted)
        model.outputMuted = true
        precondition(api.lastOutputMuted && defaults.bool(forKey: VoiceHistoryModel.outputMutedKey),
                     "Mute preference persists and updates the native live-RX output gate")
        model.stop()
        precondition(model.outputMuted, "Stop must not clear user mute")
        precondition(VoiceHistoryModel(defaults: defaults).outputMuted,
                     "Mute preference must restore from UserDefaults")
        precondition(model.isAvailable && model.snapshot.entries == [entry])
        precondition(model.latestEntryID() == entry.id)
        var selection = VoiceHistorySelectionState()
        selection.activePlaybackChanged(to: "active")
        selection.select("chosen")
        selection.activePlaybackChanged(to: "auto-next")
        precondition(selection.selectedID == "chosen",
                     "Auto-next must not overwrite a deliberate selection")
        precondition(selection.consumePlayTarget(playbackState: "paused", currentID: "auto-next") == "chosen",
                     "Pause→Play must preserve the deliberate selection after auto-next")
        precondition(selection.followsActivePlayback,
                     "Once the deliberate selection is played, selection follows playback again")
        selection.activePlaybackChanged(to: "next-after-chosen")
        precondition(selection.consumePlayTarget(playbackState: "paused", currentID: "next-after-chosen") == "next-after-chosen",
                     "A played selection must follow subsequent auto-next for Pause→Play")

        var selectedActive = VoiceHistorySelectionState()
        selectedActive.activePlaybackChanged(to: "current")
        selectedActive.select("current")
        precondition(selectedActive.consumePlayTarget(playbackState: "playing", currentID: "current") == "current",
                     "Playing the explicitly selected active row must consume the selection")
        selectedActive.activePlaybackChanged(to: "auto-next-current")
        precondition(selectedActive.consumePlayTarget(playbackState: "paused", currentID: "auto-next-current") == "auto-next-current",
                     "Selecting and playing current without an ID change must re-enable auto-next resume")

        var followingSelection = VoiceHistorySelectionState()
        followingSelection.activePlaybackChanged(to: "active")
        followingSelection.activePlaybackChanged(to: "auto-next")
        precondition(followingSelection.consumePlayTarget(playbackState: "paused", currentID: "auto-next") == "auto-next",
                     "Pause→Play must resume auto-next when selection follows playback")
        var stoppedSelection = VoiceHistorySelectionState()
        stoppedSelection.select("chosen")
        precondition(stoppedSelection.consumePlayTarget(playbackState: "stopped", currentID: "auto-next") == "chosen",
                     "Play after Stop must restart the selected recording")
        precondition(api.lastLimit == 10 && api.lastSpeed == 100)
        var snapshotPublications = 0
        let snapshotSubscription = model.$snapshot.sink { _ in snapshotPublications += 1 }
        model.refresh()
        precondition(snapshotPublications == 1, "An identical polled snapshot must not be published")
        let pollsSnapshotCount = api.snapshotCount
        for _ in 0..<100 { model.refresh() }
        precondition(api.snapshotCount == pollsSnapshotCount,
                     "One hundred unchanged polls must not fetch or decode the snapshot")
        let addedEntry = VoiceHistoryEntry(id: "turn-2", callsign: "OH2NEXT", endpoint: "host:5300",
                                           startedUnixMs: 2_000, durationMs: 1_500, bytes: 200,
                                           direction: "rx", interrupted: false)
        api.changeToken &+= 1
        api.snapshotValue.entries.append(addedEntry)
        model.refresh()
        precondition(model.snapshot.entries == [entry, addedEntry], "New entries must invalidate the cache")
        api.changeToken &+= 1
        api.snapshotValue.entries.removeLast()
        model.refresh()
        api.changeToken &+= 1
        api.snapshotValue.currentId = entry.id
        api.snapshotValue.playbackState = "playing"
        model.refresh()
        precondition(model.snapshot.currentId == entry.id && model.snapshot.playbackState == "playing",
                     "Playback state changes must invalidate the snapshot cache")
        api.changeToken &+= 1
        api.snapshotValue.error = "synthetic error"
        model.refresh()
        precondition(model.snapshot.error == "synthetic error", "Error changes must invalidate the cache")
        api.changeToken &+= 1
        api.snapshotValue.quotaBytes = 20_000_000
        model.refresh()
        precondition(model.snapshot.quotaBytes == 20_000_000, "Quota changes must invalidate the cache")
        withExtendedLifetime(snapshotSubscription) {}

        model.limitMB = 2_500
        precondition(model.limitMB == 2_000 && api.lastLimit == 2_000)
        precondition(defaults.integer(forKey: VoiceHistoryModel.limitKey) == 2_000)
        model.recordingEnabled = false
        precondition(!model.recordingEnabled && !api.lastEnabled)
        precondition(defaults.bool(forKey: VoiceHistoryModel.recordingKey) == false)
        model.speedPercent = 150
        precondition(model.speedPercent == 150 && api.lastSpeed == 150)
        precondition(defaults.integer(forKey: VoiceHistoryModel.speedKey) == 150)

        model.stop()
        let playBeforeLatestToolbar = api.playCount
        let latestShortcutBefore = api.playLatestCount
        model.play(id: model.latestEntryID()!)
        precondition(api.playCount == playBeforeLatestToolbar + 1 &&
                     api.playLatestCount == latestShortcutBefore,
                     "History-toolbar latest must use normal history-speed playback, not the 1x shortcut")
        precondition(model.snapshot.currentId == entry.id && model.snapshot.playbackState == "playing")
        let firstPlayCount = api.playCount
        model.play(id: entry.id)
        precondition(api.playCount == firstPlayCount) // Playing the selected current item is a no-op.
        model.pause()
        precondition(model.snapshot.playbackState == "paused")
        model.play(id: entry.id)
        precondition(model.snapshot.playbackState == "playing" && api.resumeCount == 1)
        model.stop()
        precondition(model.snapshot.playbackState == "stopped")
        let beforeRestartCount = api.playCount
        model.play(id: entry.id)
        precondition(api.playCount == beforeRestartCount + 1 && model.snapshot.playbackState == "playing")
        model.stop()
        model.playLatest()
        precondition(model.snapshot.currentId == entry.id && model.snapshot.playbackState == "playing")
        precondition(model.speedPercent == 150)
        api.failSnapshots = true
        api.changeToken &+= 1
        let callsBeforeFailedSnapshot = api.snapshotCount
        model.refresh()
        precondition((2...3).contains(api.snapshotCount - callsBeforeFailedSnapshot))
        precondition(model.snapshot.entries == [entry] && model.snapshot.error == "history.error")
        api.failSnapshots = false
        model.refresh()
        model.clear()
        precondition(model.snapshot.entries.isEmpty && model.snapshot.usedBytes == 0)

        api.failSnapshots = true
        api.changeToken &+= 1
        model.refresh()
        precondition(model.snapshot.error == "history.error")
        api.failSnapshots = false
        model.refresh()
        precondition(model.snapshot.entries.isEmpty)
        print("Voice history model offline tests passed")
    }
}
