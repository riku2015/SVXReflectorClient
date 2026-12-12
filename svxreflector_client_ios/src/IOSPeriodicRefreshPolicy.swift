import Foundation

enum IOSPeriodicRefreshPolicy {
    static let mainMeterInterval: TimeInterval = 0.1
    static let mainHistoryInterval: TimeInterval = 1.0
    static let historyViewInterval: TimeInterval = 0.15
    static let reconnectCountdownInterval: TimeInterval = 1.0
    static func shouldRun(sceneIsActive: Bool, viewIsVisible: Bool) -> Bool {
        sceneIsActive && viewIsVisible
    }

    static func isDue(now: TimeInterval, lastRefresh: TimeInterval,
                      minimumInterval: TimeInterval) -> Bool {
        now - lastRefresh >= minimumInterval
    }
}
