import Foundation

@main
struct IOSLiveActivityPresentationOfflineTests {
    static func main() {
        require(IOSLiveActivityPresentationPolicy.connection(
            isActive: false, isUDPRegistered: false, status: "Disconnected") == .disconnected,
            "stopped sessions must be disconnected")
        require(IOSLiveActivityPresentationPolicy.connection(
            isActive: false, isUDPRegistered: false, status: "Disconnecting…") == .disconnected,
            "manual stop must end the activity")
        require(IOSLiveActivityPresentationPolicy.connection(
            isActive: true, isUDPRegistered: false, status: "Connecting to reflector") == .connecting,
            "TCP/authentication phase must not be shown as registered")
        require(IOSLiveActivityPresentationPolicy.connection(
            isActive: true, isUDPRegistered: true, status: "Talker active: OH1ABC") == .connected,
            "only UDP-registered sessions are connected")
        require(IOSLiveActivityPresentationPolicy.connection(
            isActive: true, isUDPRegistered: false, status: "Reconnecting in 10s…") == .retrying,
            "retry state must remain distinct from initial connect")

        let now = Date(timeIntervalSince1970: 10_000)
        require(!IOSLiveActivityFreshnessPolicy.isStale(
            updatedAt: now.addingTimeInterval(-120), now: now),
            "freshness boundary is inclusive")
        require(IOSLiveActivityFreshnessPolicy.isStale(
            updatedAt: now.addingTimeInterval(-121), now: now),
            "old activity snapshots must be visibly stale")
        let labels = IOSLiveActivityLabels(connected: "Connected", connecting: "Connecting",
                                           disconnected: "Disconnected", retrying: "Retrying",
                                           stale: "Stale", speakingPrefix: "Speaking",
                                           muted: "Muted", audioEnabled: "Audio enabled")
        let active = IOSLiveActivitySemanticState(connection: .connected,
                                                  profileName: "Test profile",
                                                  talker: nil,
                                                  muted: false,
                                                  labels: labels)
        var lifecycle = IOSLiveActivityLifecyclePolicy()
        require(lifecycle.decide(state: active, hasActivity: false, foreground: false,
                                 freshnessPulse: false, now: now) == .none,
                "background must not create an activity")
        require(lifecycle.decide(state: active, hasActivity: false, foreground: true,
                                 freshnessPulse: false, now: now) == .create,
                "foreground may create an activity")
        lifecycle.recordCreateAttempt()
        lifecycle.recordPublished(active, at: now)
        require(lifecycle.decide(state: active, hasActivity: true, foreground: false,
                                 freshnessPulse: false, now: now.addingTimeInterval(1)) == .none,
                "semantic duplicate must be suppressed regardless of timestamp")
        require(lifecycle.decide(state: active, hasActivity: true, foreground: false,
                                 freshnessPulse: true, now: now.addingTimeInterval(30)) == .none,
                "freshness pulses before cadence must be suppressed")
        require(lifecycle.decide(state: active, hasActivity: true, foreground: false,
                                 freshnessPulse: true, now: now.addingTimeInterval(60)) == .update,
                "an existing activity may receive a background freshness update")
        let changed = IOSLiveActivitySemanticState(connection: .retrying,
                                                   profileName: active.profileName,
                                                   talker: nil, muted: false, labels: labels)
        require(lifecycle.decide(state: changed, hasActivity: true, foreground: false,
                                 freshnessPulse: false, now: now.addingTimeInterval(2)) == .update,
                "real semantic changes update an existing background activity")
        let disconnected = IOSLiveActivitySemanticState(connection: .disconnected,
                                                        profileName: active.profileName,
                                                        talker: nil, muted: false, labels: labels)
        require(lifecycle.decide(state: disconnected, hasActivity: true, foreground: false,
                                 freshnessPulse: false, now: now) == .end,
                "disconnect ends the existing activity")
        lifecycle.resetForDisconnect()
        require(lifecycle.decide(state: active, hasActivity: false, foreground: true,
                                 freshnessPulse: false, now: now.addingTimeInterval(1)) == .create,
                "a quick new session after disconnect may create again")
        lifecycle.recordDismissal()
        require(lifecycle.decide(state: active, hasActivity: false, foreground: true,
                                 freshnessPulse: false, now: now.addingTimeInterval(2)) == .none,
                "system dismissal must not cause a recreation loop")
        require(lifecycle.handleDisconnectTransition(),
                "disconnect after a dismissed or failed request must reset the session policy")
        require(!lifecycle.handleDisconnectTransition(),
                "repeated disconnected snapshots must not reset the policy repeatedly")
        require(lifecycle.decide(state: active, hasActivity: false, foreground: true,
                                 freshnessPulse: false, now: now.addingTimeInterval(3)) == .create,
                "a new foreground session after no-activity disconnect may create")
        let oversizedName = String(repeating: "P", count: 80)
        let boundedName = IOSLiveActivityPresentationPolicy.boundedText(oversizedName)
        require(boundedName.count == 64 && oversizedName.hasPrefix(boundedName),
                "activity presentation text must be bounded without mutating source data")
        print("iOS Live Activity presentation offline tests passed")
    }

    private static func require(_ condition: @autoclosure () -> Bool, _ message: String) {
        guard condition() else {
            fputs("FAIL: \(message)\n", stderr)
            exit(1)
        }
    }
}
