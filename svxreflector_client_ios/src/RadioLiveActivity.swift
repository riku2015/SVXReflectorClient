import ActivityKit
import Foundation

@available(iOS 16.1, *)
struct RadioLiveActivityAttributes: ActivityAttributes {
    struct ContentState: Codable, Hashable {
        var connection: Connection
        var profileName: String
        var labels: IOSLiveActivityLabels
        var talker: String?
        var muted: Bool
        var updatedAt: Date

        var isStaleFallback: Bool {
            IOSLiveActivityFreshnessPolicy.isStale(updatedAt: updatedAt, now: Date())
        }

        enum Connection: String, Codable, Hashable {
            case disconnected
            case connecting
            case connected
            case retrying
        }
    }

    var activityID: String
}
