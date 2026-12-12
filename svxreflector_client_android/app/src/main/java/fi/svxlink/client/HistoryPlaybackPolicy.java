package fi.svxlink.client;

/** Pure playback guards and per-stream unsigned playback-head accounting. */
final class HistoryPlaybackPolicy {
    private HistoryPlaybackPolicy() { }

    static boolean validSpeed(int percent) { return percent == 75 || percent == 100 || percent == 150 || percent == 200; }
    static int effectiveSpeed(int selected, boolean latest) { return latest ? 100 : (validSpeed(selected) ? selected : 100); }
    static final int TERMINAL_IGNORE = 0, TERMINAL_STOP_ERROR = 1,
            TERMINAL_DEFER = 2, TERMINAL_ADVANCE = 3;
    static int terminalDisposition(boolean natural, boolean hasError, boolean paused,
                                   boolean stopped, boolean live, boolean cancelled,
                                   long token, long expectedToken, long eventSequence,
                                   long currentSequence) {
        if (cancelled || stopped || live || token != expectedToken || eventSequence != currentSequence)
            return TERMINAL_IGNORE;
        if (!natural || hasError) return TERMINAL_STOP_ERROR;
        return paused ? TERMINAL_DEFER : TERMINAL_ADVANCE;
    }
    static boolean resumePendingCompletion(boolean pending, boolean paused, boolean live,
                                           long token, long expectedToken,
                                           long eventSequence, long currentSequence) {
        return pending && paused && !live && token == expectedToken && eventSequence == currentSequence;
    }
    static boolean eosConsumed(long playbackHeadFrames, long totalFrames) { return totalFrames >= 0 && playbackHeadFrames >= totalFrames; }
    static int primingPaddingFrames(long queuedOutputFrames, int primingThresholdFrames) {
        if (primingThresholdFrames <= 0 || queuedOutputFrames >= primingThresholdFrames) return 0;
        return (int) (primingThresholdFrames - queuedOutputFrames);
    }
    static boolean shouldStartOutput(int queuedOutputFrames, int primingThresholdFrames) {
        return primingThresholdFrames > 0 && queuedOutputFrames >= primingThresholdFrames;
    }
    static int writeRequestBeforePrimed(int requestedFrames, long queuedOutputFrames,
                                        int primingThresholdFrames, boolean outputStarted) {
        if (outputStarted || primingThresholdFrames <= 0) return requestedFrames;
        return Math.min(requestedFrames, primingPaddingFrames(queuedOutputFrames, primingThresholdFrames));
    }
    static long eosRealFrameTarget(long realAudioFrames) { return realAudioFrames; }
    static boolean eosWithoutOutput(boolean eos, long realAudioFrames) { return eos && realAudioFrames == 0; }

    /** Monotonic, stream-local no-progress guard; paused intervals do not count. */
    static final class ProgressGuard {
        static final long STALL_NANOS = 5_000_000_000L;
        private long progress;
        private long changedAt;
        private boolean started;
        boolean timedOut(long value, boolean active, long nowNanos) {
            if (!active) { started = false; return false; }
            if (!started || value != progress) {
                progress = value;
                changedAt = nowNanos;
                started = true;
                return false;
            }
            return nowNanos - changedAt >= STALL_NANOS;
        }
    }

    /** Extends AudioTrack's wrapping unsigned 32-bit head into a stream-local frame count. */
    static final class HeadCounter {
        private long wraps;
        private long previous = -1;
        long update(int rawHead) {
            long value = rawHead & 0xffffffffL;
            if (previous >= 0 && value < previous && previous - value > 0x80000000L) wraps++;
            previous = value;
            return (wraps << 32) | value;
        }
    }

    /** Production queue used by the service: packets may be refused, controls are never discarded. */
    static final class EventQueue<E> {
        private static final class Item<T> {
            final T value;
            final boolean packet;
            Item(T value, boolean packet) { this.value = value; this.packet = packet; }
        }
        private final java.util.ArrayDeque<Item<E>> events = new java.util.ArrayDeque<Item<E>>();
        private final int packetCapacity;
        private int packets;
        EventQueue(int packetCapacity) { this.packetCapacity = packetCapacity; }
        synchronized boolean offer(E event, boolean packet) {
            if (packet && packets >= packetCapacity) return false;
            events.addLast(new Item<E>(event, packet));
            if (packet) packets++;
            notifyAll();
            return true;
        }
        synchronized E take() throws InterruptedException {
            while (events.isEmpty()) wait();
            Item<E> item = events.removeFirst();
            if (item.packet) packets--;
            return item.value;
        }
        synchronized void removePackets() {
            java.util.Iterator<Item<E>> iterator = events.iterator();
            while (iterator.hasNext()) {
                if (iterator.next().packet) { iterator.remove(); packets--; }
            }
        }
        synchronized void signal() { notifyAll(); }
    }
}
