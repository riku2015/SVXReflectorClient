import Foundation

@main
struct IOSPeriodicRefreshPolicyOfflineTests {
    static func main() {
        require(IOSPeriodicRefreshPolicy.mainMeterInterval == 0.1,
                "visible meter retains its 10 Hz update rate")
        require(IOSPeriodicRefreshPolicy.mainHistoryInterval == 1.0,
                "background history summary uses a modest visible refresh cadence")
        require(IOSPeriodicRefreshPolicy.historyViewInterval == 0.15,
                "visible history playback UI retains its responsive cadence")
        require(IOSPeriodicRefreshPolicy.shouldRun(sceneIsActive: true, viewIsVisible: true),
                "visible foreground work should run")
        require(!IOSPeriodicRefreshPolicy.shouldRun(sceneIsActive: false, viewIsVisible: true),
                "background work must be suppressed")
        require(!IOSPeriodicRefreshPolicy.shouldRun(sceneIsActive: true, viewIsVisible: false),
                "covered or otherwise hidden view work must be suppressed")
        require(!IOSPeriodicRefreshPolicy.isDue(now: 9.99, lastRefresh: 9.0,
                                                minimumInterval: IOSPeriodicRefreshPolicy.reconnectCountdownInterval),
                "countdown refresh must respect its cadence")
        require(IOSPeriodicRefreshPolicy.isDue(now: 10.0, lastRefresh: 9.0,
                                               minimumInterval: IOSPeriodicRefreshPolicy.reconnectCountdownInterval),
                "countdown refresh must run at its deadline")
        print("iOS periodic refresh policy offline tests passed")
    }

    private static func require(_ condition: @autoclosure () -> Bool, _ message: String) {
        guard condition() else {
            fputs("FAIL: \(message)\n", stderr)
            exit(1)
        }
    }
}
