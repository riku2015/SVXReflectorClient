package fi.svxlink.client;

public final class TalkerTurnTimerOfflineTest {
    private static final long SECOND = 1_000_000_000L;

    private static void check(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }

    public static void main(String[] args) {
        TalkerTurnTimer timer = new TalkerTurnTimer();

        // No turn yet: seconds stay 0 regardless of clock.
        check(!timer.isRunning(), "timer is idle before any talker start");
        check(timer.seconds(0L) == 0L, "idle timer reports 0 seconds");
        check(timer.seconds(10 * SECOND) == 0L, "idle timer stays 0 as clock advances");

        // Turn start at t=100s.
        long start = 100 * SECOND;
        timer.onTalkerStart(start);
        check(timer.isRunning(), "timer runs after talker start");
        check(timer.seconds(start) == 0L, "turn shows 0 seconds at start instant");
        check(timer.seconds(start + 4 * SECOND) == 4L, "turn counts whole elapsed seconds");
        check(timer.seconds(start + 59 * SECOND) == 59L, "turn counts up to 59 seconds");

        // Talker change resets to a new turn (start again at 0).
        long change = start + 120 * SECOND;
        timer.onTalkerStart(change);
        check(timer.seconds(change) == 0L, "talker change restarts the counter at 0");
        check(timer.seconds(change + 7 * SECOND) == 7L, "new turn counts from its own start");

        // Talker stop clears the turn.
        timer.onTalkerStop();
        check(!timer.isRunning(), "timer stops after talker stop");
        check(timer.seconds(change + 999 * SECOND) == 0L, "stopped timer reports 0");

        // Connection drop reset clears a running turn.
        timer.onTalkerStart(start);
        check(timer.isRunning(), "timer runs again for a new turn");
        timer.reset();
        check(!timer.isRunning(), "connection drop reset clears the running turn");
        check(timer.seconds(start + 30 * SECOND) == 0L, "reset timer reports 0");

        // A clock that jumps backwards never yields negative seconds.
        timer.onTalkerStart(start);
        check(timer.seconds(start - 5 * SECOND) == 0L, "backward clock clamps to 0");

        System.out.println("TalkerTurnTimerOfflineTest: PASS");
    }
}