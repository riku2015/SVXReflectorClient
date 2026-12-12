package fi.svxlink.client;

final class AutoReconnectPolicy {
    static final long FIRST_DELAY_MILLIS = 2500L;
    static final long SECOND_DELAY_MILLIS = 2500L;
    static final long STEADY_DELAY_MILLIS = 10000L;

    private int failureCount;

    void onAttemptStarted() {
    }

    static boolean shouldRetryAfterSession(boolean sessionActive, boolean enabled,
                                           boolean manuallyStopped,
                                           boolean previouslyConnected) {
        return !sessionActive && shouldRetry(enabled, manuallyStopped, previouslyConnected);
    }

    static boolean shouldRetry(boolean enabled, boolean manuallyStopped,
                               boolean previouslyConnected) {
        return enabled && !manuallyStopped && previouslyConnected;
    }

    void onConnected() {
        failureCount = 0;
    }

    long nextDelayMillis() {
        long delay = failureCount == 0 ? FIRST_DELAY_MILLIS
                : failureCount == 1 ? SECOND_DELAY_MILLIS : STEADY_DELAY_MILLIS;
        if (failureCount < 2) failureCount++;
        return delay;
    }

    void reset() {
        failureCount = 0;
    }
}
