package fi.svxlink.client;

/** Monotonic deadline for displaying the pending automatic reconnect delay. */
final class ReconnectCountdown {
    private volatile long deadlineElapsedRealtime;

    void start(long nowElapsedRealtime, long delayMillis) {
        long boundedDelay = Math.max(0L, delayMillis);
        deadlineElapsedRealtime = nowElapsedRealtime + boundedDelay;
    }

    void clear() { deadlineElapsedRealtime = 0L; }

    int secondsRemaining(long nowElapsedRealtime) {
        long remaining = deadlineElapsedRealtime - nowElapsedRealtime;
        if (remaining <= 0L) return 0;
        long seconds = (remaining + 999L) / 1000L;
        return (int) Math.min(Integer.MAX_VALUE, seconds);
    }
}
