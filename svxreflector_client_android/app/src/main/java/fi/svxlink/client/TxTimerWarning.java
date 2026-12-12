package fi.svxlink.client;

/**
 * Schedules the local PTT cue during the final warning window of an active TX
 * timer. The deadline is the exact monotonic deadline owned by TxSafetyTimer,
 * so the warning follows the timer selected by the current transmit mode
 * without duplicating or changing the limit.
 *
 * This mirrors the macOS TxTimerWarning policy: the same local cue is replayed
 * at 10, 8, 6, 4 and 2 seconds before the deadline. Positions equal to or
 * longer than the active limit are not armed, so a very short timer never cues
 * at its start. A delayed poll reports at most one cue and marks every crossed
 * position as emitted, so missed cues are not replayed as a backlog.
 */
final class TxTimerWarning {
    static final int WINDOW_SECONDS = 10;
    static final int INTERVAL_SECONDS = 2;
    static final int[] CUE_SECONDS = {10, 8, 6, 4, 2};

    private static final long NANOS_PER_SECOND = 1_000_000_000L;

    private long startedAtNanos;
    private long deadlineNanos;
    private final boolean[] armed = new boolean[CUE_SECONDS.length];
    private final boolean[] emitted = new boolean[CUE_SECONDS.length];
    private boolean active;

    synchronized void reset() {
        active = false;
        startedAtNanos = 0L;
        deadlineNanos = 0L;
        fill(armed, false);
        fill(emitted, false);
    }

    synchronized void start(long startedAtNanos, long deadlineNanos) {
        this.startedAtNanos = startedAtNanos;
        this.deadlineNanos = deadlineNanos;
        active = deadlineNanos > startedAtNanos;
        fill(emitted, false);
        rearm();
    }

    /**
     * A limit change may only shorten the current deadline. Already emitted cue
     * positions stay emitted so a shortened limit cannot replay them.
     */
    synchronized void updateDeadline(long startedAtNanos, long deadlineNanos) {
        if (!active || startedAtNanos != this.startedAtNanos) {
            return;
        }
        this.deadlineNanos = deadlineNanos;
        if (deadlineNanos <= this.startedAtNanos) {
            active = false;
            return;
        }
        rearm();
    }

    synchronized boolean isActive() {
        return active;
    }

    /**
     * Returns the cue position in whole seconds before the deadline (10, 8, 6,
     * 4 or 2), or 0 when no cue is due.
     */
    synchronized int poll(long nowNanos) {
        if (!active || nowNanos >= deadlineNanos) {
            return 0;
        }
        int due = 0;
        for (int index = 0; index < CUE_SECONDS.length; index++) {
            if (!armed[index]) {
                continue;
            }
            long cueAtNanos = deadlineNanos - CUE_SECONDS[index] * NANOS_PER_SECOND;
            if (nowNanos < cueAtNanos) {
                continue;
            }
            if (!emitted[index]) {
                due = CUE_SECONDS[index];
            }
            emitted[index] = true;
        }
        return due;
    }

    private void rearm() {
        long duration = deadlineNanos - startedAtNanos;
        for (int index = 0; index < CUE_SECONDS.length; index++) {
            armed[index] = CUE_SECONDS[index] * NANOS_PER_SECOND < duration;
        }
    }

    private static void fill(boolean[] values, boolean value) {
        for (int index = 0; index < values.length; index++) {
            values[index] = value;
        }
    }
}