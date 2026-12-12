import ActivityKit
import Foundation

@available(iOS 16.1, *)
@MainActor
final class RadioLiveActivityController {
    static let shared = RadioLiveActivityController()

    private struct PresentationMetadata {
        var profileName = ""
        var muted = false
        var labels: IOSLiveActivityLabels?
    }

    private var metadata = PresentationMetadata()
    private var runtime: IOSLiveActivityRuntimeSnapshot?
    private var activity: Activity<RadioLiveActivityAttributes>?
    private var pendingFreshness = false
    private var flushTask: Task<Void, Never>?
    private var foreground = false
    private var initialized = false
    private var applying = false
    private var cleaning = false
    private var generation: UInt64 = 0
    private var cleanupID: UInt64 = 0
    private var lifecycle = IOSLiveActivityLifecyclePolicy()

    private init() {}

    func setForeground(_ value: Bool) {
        guard foreground != value else { return }
        foreground = value
        if value {
            if !initialized {
                initialized = true
                cleanUpExistingActivities()
            }
            scheduleFlush()
        }
    }

    func updateMetadata(profileName: String, muted: Bool, labels: IOSLiveActivityLabels) {
        metadata = PresentationMetadata(profileName: profileName, muted: muted, labels: labels)
        scheduleFlush()
    }

    func updateRuntime(_ snapshot: IOSLiveActivityRuntimeSnapshot) {
        runtime = snapshot
        if snapshot.isFreshnessPulse { pendingFreshness = true }
        scheduleFlush()
    }

    private func currentSemanticState() -> IOSLiveActivitySemanticState? {
        guard let runtime, let labels = metadata.labels else { return nil }
        return IOSLiveActivitySemanticState(
            connection: IOSLiveActivityPresentationPolicy.connection(
                isActive: runtime.isActive,
                isUDPRegistered: runtime.isUDPRegistered,
                status: runtime.status),
            profileName: IOSLiveActivityPresentationPolicy.boundedText(metadata.profileName),
            talker: runtime.talker == "NONE" || runtime.talker.isEmpty
                ? nil
                : IOSLiveActivityPresentationPolicy.boundedText(runtime.talker),
            muted: metadata.muted,
            labels: labels)
    }

    private func contentState(_ semantic: IOSLiveActivitySemanticState, now: Date) -> RadioLiveActivityAttributes.ContentState {
        let connection: RadioLiveActivityAttributes.ContentState.Connection
        switch semantic.connection {
        case .disconnected: connection = .disconnected
        case .connecting: connection = .connecting
        case .connected: connection = .connected
        case .retrying: connection = .retrying
        }
        return RadioLiveActivityAttributes.ContentState(
            connection: connection,
            profileName: semantic.profileName,
            labels: semantic.labels,
            talker: semantic.talker,
            muted: semantic.muted,
            updatedAt: now)
    }

    private func scheduleFlush() {
        guard !cleaning, !applying, flushTask == nil else { return }
        guard let state = currentSemanticState() else { return }
        let exists = existingActivity() != nil
        if handleDisconnectTransitionIfNeeded(state, hasActivity: exists) { return }
        let action = lifecycle.decide(state: state,
                                      hasActivity: exists,
                                      foreground: foreground,
                                      freshnessPulse: pendingFreshness,
                                      now: Date())
        if action == .none { return }
        guard exists || (foreground && ActivityAuthorizationInfo().areActivitiesEnabled) else { return }
        flushTask = Task { [weak self] in
            try? await Task.sleep(nanoseconds: 1_000_000_000)
            guard !Task.isCancelled else { return }
            self?.flush()
        }
    }

    private func flush() {
        flushTask = nil
        guard !cleaning, !applying, let semantic = currentSemanticState() else { return }
        let current = Date()
        let activeActivity = existingActivity()
        if handleDisconnectTransitionIfNeeded(semantic, hasActivity: activeActivity != nil) { return }
        let action = lifecycle.decide(state: semantic,
                                      hasActivity: activeActivity != nil,
                                      foreground: foreground,
                                      freshnessPulse: pendingFreshness,
                                      now: current)
        switch action {
        case .none:
            pendingFreshness = false
        case .end:
            endCurrentActivityIfNeeded()
        case .create:
            guard foreground, ActivityAuthorizationInfo().areActivitiesEnabled else { return }
            lifecycle.recordCreateAttempt()
            applying = true
            let requestGeneration = generation
            Task {
                await create(semantic, at: current, generation: requestGeneration)
                applying = false
                pendingFreshness = false
                scheduleFlush()
            }
        case .update:
            guard let activeActivity else {
                lifecycle.recordDismissal()
                pendingFreshness = false
                return
            }
            applying = true
            let updateGeneration = generation
            let identifier = activeActivity.id
            Task {
                await update(activeActivity, semantic: semantic, at: current)
                if updateGeneration == generation,
                   activity?.id == identifier,
                   existingActivity()?.id == identifier {
                    lifecycle.recordPublished(semantic, at: current)
                }
                applying = false
                pendingFreshness = false
                scheduleFlush()
            }
        }
    }

    private func create(_ semantic: IOSLiveActivitySemanticState, at date: Date, generation requestGeneration: UInt64) async {
        guard requestGeneration == generation, foreground, !cleaning else { return }
        do {
            let attributes = RadioLiveActivityAttributes(activityID: "radio")
            let created: Activity<RadioLiveActivityAttributes>
            if #available(iOS 16.2, *) {
                created = try Activity.request(attributes: attributes,
                                               content: ActivityContent(state: contentState(semantic, now: date),
                                                                        staleDate: date.addingTimeInterval(120)),
                                               pushType: nil)
            } else {
                created = try Activity.request(attributes: attributes,
                                               contentState: contentState(semantic, now: date),
                                               pushType: nil)
            }
            guard requestGeneration == generation else {
                await endActivity(created)
                return
            }
            activity = created
            lifecycle.recordPublished(semantic, at: date)
        } catch {
            lifecycle.recordCreateAttempt()
        }
    }

    private func update(_ target: Activity<RadioLiveActivityAttributes>,
                        semantic: IOSLiveActivitySemanticState,
                        at date: Date) async {
        let content = contentState(semantic, now: date)
        if #available(iOS 16.2, *) {
            await target.update(ActivityContent(state: content, staleDate: date.addingTimeInterval(120)))
        } else {
            await target.update(using: content)
        }
    }

    private func handleDisconnectTransitionIfNeeded(_ state: IOSLiveActivitySemanticState,
                                                    hasActivity: Bool) -> Bool {
        guard state.connection == .disconnected else { return false }
        let isFirstDisconnect = lifecycle.handleDisconnectTransition()
        if isFirstDisconnect, hasActivity { endCurrentActivityIfNeeded() }
        return true
    }

    private func existingActivity() -> Activity<RadioLiveActivityAttributes>? {
        if let activity {
            let state = activity.activityState
            if state == .ended || state == .dismissed {
                self.activity = nil
                lifecycle.recordDismissal()
            } else if Activity<RadioLiveActivityAttributes>.activities.contains(where: { $0.id == activity.id }) {
                return activity
            } else {
                self.activity = nil
                lifecycle.recordDismissal()
            }
        }
        if let found = Activity<RadioLiveActivityAttributes>.activities.first(where: {
            $0.activityState != .ended && $0.activityState != .dismissed
        }) {
            activity = found
            return found
        }
        return nil
    }

    private func endCurrentActivityIfNeeded() {
        guard let oldActivity = existingActivity() else { return }
        let oldGeneration = generation
        generation &+= 1
        flushTask?.cancel()
        flushTask = nil
        pendingFreshness = false
        applying = false
        activity = nil
        cleaning = true
        cleanupID &+= 1
        let thisCleanup = cleanupID
        Task {
            await endActivity(oldActivity)
            guard cleanupID == thisCleanup else { return }
            cleaning = false
            if generation == oldGeneration &+ 1 { scheduleFlush() }
        }
    }

    private func cleanUpExistingActivities() {
        let capturedActivities = Activity<RadioLiveActivityAttributes>.activities
        guard !capturedActivities.isEmpty else { return }
        let capturedGeneration = generation
        cleanupID &+= 1
        let thisCleanup = cleanupID
        cleaning = true
        Task {
            for oldActivity in capturedActivities { await endActivity(oldActivity) }
            guard cleanupID == thisCleanup else { return }
            cleaning = false
            if generation == capturedGeneration { scheduleFlush() }
        }
    }

    private func endActivity(_ target: Activity<RadioLiveActivityAttributes>) async {
        if #available(iOS 16.2, *) {
            await target.end(nil, dismissalPolicy: .immediate)
        } else {
            await target.end(using: nil, dismissalPolicy: .immediate)
        }
    }
}
