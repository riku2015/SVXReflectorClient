import ActivityKit
import SwiftUI
import WidgetKit

@available(iOS 16.1, *)
struct SvxReflectorLiveActivityWidget: Widget {
    var body: some WidgetConfiguration {
        ActivityConfiguration(for: RadioLiveActivityAttributes.self) { context in
            ActivityLockScreenView(state: context.state, stale: activityIsStale(context))
        } dynamicIsland: { context in
            let stale = activityIsStale(context)
            return DynamicIsland {
                DynamicIslandExpandedRegion(.leading) {
                    Image(systemName: "antenna.radiowaves.left.and.right")
                        .foregroundStyle(connectionColor(context.state.connection, stale: stale))
                }
                DynamicIslandExpandedRegion(.trailing) { muteView(context.state) }
                DynamicIslandExpandedRegion(.bottom) {
                    VStack(alignment: .leading, spacing: 4) {
                        Text(context.state.profileName).font(.headline).lineLimit(1)
                        Text(statusText(context.state, stale: stale))
                            .font(.caption).foregroundStyle(.secondary)
                        if !stale, let talker = context.state.talker {
                            Text("\(context.state.labels.speakingPrefix): \(talker)")
                                .font(.caption2).lineLimit(1)
                        }
                    }
                }
            } compactLeading: {
                Image(systemName: "antenna.radiowaves.left.and.right")
                    .foregroundStyle(connectionColor(context.state.connection, stale: stale))
            } compactTrailing: {
                muteView(context.state)
            } minimal: {
                Image(systemName: context.state.muted ? "speaker.slash.fill" : "antenna.radiowaves.left.and.right")
                    .foregroundStyle(context.state.muted ? .red : connectionColor(context.state.connection, stale: stale))
            }
            .widgetURL(URL(string: "svxreflector://radio"))
        }
    }
}

@available(iOS 16.1, *)
private struct ActivityLockScreenView: View {
    let state: RadioLiveActivityAttributes.ContentState
    let stale: Bool

    var body: some View {
        HStack(spacing: 12) {
            Image(systemName: "antenna.radiowaves.left.and.right")
                .font(.title2).foregroundStyle(connectionColor(state.connection, stale: stale))
            VStack(alignment: .leading, spacing: 3) {
                Text(state.profileName).font(.headline).lineLimit(1)
                Text(statusText(state, stale: stale)).font(.caption).foregroundStyle(.secondary)
                if !stale, let talker = state.talker {
                    Text("\(state.labels.speakingPrefix): \(talker)").font(.caption2).lineLimit(1)
                }
            }
            Spacer(minLength: 4)
            muteView(state)
        }
        .padding(.vertical, 4)
        .widgetURL(URL(string: "svxreflector://radio"))
    }
}

@available(iOS 16.1, *)
private func activityIsStale(_ context: ActivityViewContext<RadioLiveActivityAttributes>) -> Bool {
    if #available(iOS 16.2, *) { return context.isStale }
    return true
}

@available(iOS 16.1, *)
private func statusText(_ state: RadioLiveActivityAttributes.ContentState, stale: Bool) -> String {
    if stale { return state.labels.stale }
    switch state.connection {
    case .disconnected: return state.labels.disconnected
    case .connecting: return state.labels.connecting
    case .connected: return state.labels.connected
    case .retrying: return state.labels.retrying
    }
}

@available(iOS 16.1, *)
private func connectionColor(_ connection: RadioLiveActivityAttributes.ContentState.Connection, stale: Bool) -> Color {
    if stale { return .gray }
    return connection == .connected ? .green : .orange
}

@available(iOS 16.1, *)
private func muteView(_ state: RadioLiveActivityAttributes.ContentState) -> some View {
    Image(systemName: state.muted ? "speaker.slash.fill" : "speaker.wave.2.fill")
        .foregroundStyle(state.muted ? .red : .primary)
        .accessibilityLabel(state.muted ? state.labels.muted : state.labels.audioEnabled)
}

@available(iOSApplicationExtension 16.1, *)
@main
struct SvxReflectorWidgetBundle: WidgetBundle {
    var body: some Widget { SvxReflectorLiveActivityWidget() }
}
