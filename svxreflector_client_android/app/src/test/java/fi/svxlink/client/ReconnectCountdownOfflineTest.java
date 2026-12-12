package fi.svxlink.client;

/** Deadline display regression checks using injected monotonic timestamps. */
public final class ReconnectCountdownOfflineTest {
    private static void require(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }

    public static void main(String[] args) {
        ReconnectCountdown countdown = new ReconnectCountdown();
        countdown.start(10_000L, 2_500L);
        require(countdown.secondsRemaining(10_000L) == 3, "initial 2.5s wait rounds up");
        require(countdown.secondsRemaining(10_001L) == 3, "remaining time stays ceil-rounded");
        require(countdown.secondsRemaining(10_500L) == 2, "display updates at second boundary");
        require(countdown.secondsRemaining(12_499L) == 1, "last partial second remains visible");
        require(countdown.secondsRemaining(12_500L) == 0, "deadline expires at scheduled attempt");
        countdown.start(20_000L, 10_000L);
        countdown.clear();
        require(countdown.secondsRemaining(20_100L) == 0, "manual cancellation clears countdown");
        countdown.start(30_000L, 2_500L);
        countdown.start(30_100L, 10_000L);
        require(countdown.secondsRemaining(30_100L) == 10, "new retry deadline replaces previous wait");
        require(countdown.secondsRemaining(40_100L) == 0, "stale UI read reports an expired prior deadline");
        require(countdown.secondsRemaining(30_100L) == 10,
                "expired countdown read does not clear a concurrently replaced deadline");
        System.out.println("ReconnectCountdownOfflineTest: PASS");
    }
}
