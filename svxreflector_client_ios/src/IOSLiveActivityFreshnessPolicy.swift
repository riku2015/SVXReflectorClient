import Foundation

enum IOSLiveActivityFreshnessPolicy {
    static func isStale(updatedAt: Date, now: Date) -> Bool {
        now.timeIntervalSince(updatedAt) > 120
    }
}
