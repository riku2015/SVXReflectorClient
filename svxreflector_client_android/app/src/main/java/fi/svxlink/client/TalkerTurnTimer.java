package fi.svxlink.client;

/**
 * Tracks the elapsed time of the current remote talker turn so the PTT area can
 * show how long the busy channel has been held. The timer is reset on talker
 * start (new turn), talker stop, and connection drop; it never touches TX/PTT.
 */
final class TalkerTurnTimer {
    private long startNanos;

    /** Begin a new remote turn at the given monotonic time. */
    void onTalkerStart(long nowNanos) {
        startNanos = nowNanos;
    }

    /** The current turn ended (talker stop). */
    void onTalkerStop() {
        startNanos = 0L;
    }

    /** Connection dropped or session restarted: no active turn. */
    void reset() {
        startNanos = 0L;
    }

    boolean isRunning() {
        return startNanos != 0L;
    }

    /** Whole elapsed seconds since the turn started; 0 when no turn is active. */
    long seconds(long nowNanos) {
        if (startNanos == 0L) {
            return 0L;
        }
        long elapsed = (nowNanos - startNanos) / 1_000_000_000L;
        return elapsed < 0L ? 0L : elapsed;
    }
}