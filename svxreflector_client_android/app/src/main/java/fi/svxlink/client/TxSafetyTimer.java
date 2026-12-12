package fi.svxlink.client;

final class TxSafetyTimer {
    static final int DEFAULT_PTT_LOCK_TIMER_SECONDS = 60;
    static final int DEFAULT_TX_TIMER_SECONDS = 61;

    private static final long NANOS_PER_SECOND = 1_000_000_000L;

    private long startedAtNanos;
    private int deadlineSeconds;
    private boolean active;

    static int clampLockSeconds(int seconds) {
        return Math.max(1, Math.min(60, seconds));
    }

    static int clampTxSeconds(int seconds) {
        return Math.max(1, Math.min(300, seconds));
    }

    synchronized void start(long nowNanos, int lockSeconds, int txSeconds, boolean lockMode) {
        if (active) {
            return;
        }
        startedAtNanos = nowNanos;
        deadlineSeconds = selectedLimit(lockSeconds, txSeconds, lockMode);
        active = true;
    }

    synchronized void updateLimits(int lockSeconds, int txSeconds, boolean lockMode) {
        if (active) {
            deadlineSeconds = Math.min(deadlineSeconds,
                    selectedLimit(lockSeconds, txSeconds, lockMode));
        }
    }

    synchronized boolean isActive() {
        return active;
    }

    synchronized boolean isExpired(long nowNanos) {
        return active && elapsedNanos(nowNanos) >= deadlineSeconds * NANOS_PER_SECOND;
    }

    synchronized int remainingSeconds(long nowNanos) {
        if (!active) {
            return -1;
        }
        long remainingNanos = deadlineSeconds * NANOS_PER_SECOND - elapsedNanos(nowNanos);
        if (remainingNanos <= 0) {
            return 0;
        }
        return (int) ((remainingNanos + NANOS_PER_SECOND - 1L) / NANOS_PER_SECOND);
    }

    synchronized void stop() {
        active = false;
    }

    synchronized long startedAtNanos() {
        return startedAtNanos;
    }

    synchronized long deadlineNanos() {
        return active ? startedAtNanos + deadlineSeconds * NANOS_PER_SECOND : 0L;
    }

    private long elapsedNanos(long nowNanos) {
        return Math.max(0L, nowNanos - startedAtNanos);
    }

    private static int selectedLimit(int lockSeconds, int txSeconds, boolean lockMode) {
        return lockMode ? clampLockSeconds(lockSeconds) : clampTxSeconds(txSeconds);
    }
}

final class PttRequestGate {
    private boolean inputDown;
    private boolean inhibitedUntilRelease;

    boolean onPress(boolean available) {
        if (inputDown) {
            return false;
        }
        inputDown = true;
        return !inhibitedUntilRelease && available;
    }

    void onRelease() {
        inputDown = false;
        inhibitedUntilRelease = false;
    }

    void inhibitUntilRelease() {
        if (inputDown) {
            inhibitedUntilRelease = true;
        }
    }
}
