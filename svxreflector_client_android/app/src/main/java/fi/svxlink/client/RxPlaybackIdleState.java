package fi.svxlink.client;

final class RxPlaybackIdleState {
    static final long IDLE_GRACE_NANOS = 750_000_000L;
    private long lastAudioNanos;
    private long revision;
    private boolean hasAudio;
    private boolean stopped = true;

    synchronized void startSession() {
        stopped = false;
        hasAudio = false;
        lastAudioNanos = 0L;
        revision++;
        notifyAll();
    }

    synchronized void onAudio(long nowNanos) {
        if (!stopped) {
            lastAudioNanos = nowNanos;
            hasAudio = true;
            revision++;
            notifyAll();
        }
    }

    synchronized boolean shouldStart() {
        return !stopped && hasAudio;
    }

    static boolean hasDrainedAudio(long playbackHeadPosition, long realAudioEndPosition) {
        return (int) (playbackHeadPosition - (realAudioEndPosition & 0xffffffffL)) >= 0;
    }

    synchronized long revision() {
        return revision;
    }

    synchronized boolean tryRelease(long nowNanos, boolean queueEmpty,
                                    boolean trackDrained, long observedRevision) {
        if (revision != observedRevision || stopped || !hasAudio || !queueEmpty
                || !trackDrained
                || nowNanos - lastAudioNanos < IDLE_GRACE_NANOS) {
            return false;
        }
        hasAudio = false;
        lastAudioNanos = 0L;
        revision++;
        notifyAll();
        return true;
    }

    synchronized long nanosUntilIdle(long nowNanos) {
        if (stopped || !hasAudio) {
            return Long.MAX_VALUE;
        }
        return Math.max(0L, IDLE_GRACE_NANOS - (nowNanos - lastAudioNanos));
    }

    synchronized boolean awaitChange(long observedRevision, long timeoutMillis)
            throws InterruptedException {
        long remainingNanos = timeoutMillis * 1_000_000L;
        long deadline = System.nanoTime() + remainingNanos;
        while (revision == observedRevision && !stopped && remainingNanos > 0L) {
            long millis = remainingNanos / 1_000_000L;
            int nanos = (int) (remainingNanos % 1_000_000L);
            wait(millis, nanos);
            remainingNanos = deadline - System.nanoTime();
        }
        return revision != observedRevision || stopped;
    }

    synchronized void stopSession() {
        stopped = true;
        hasAudio = false;
        lastAudioNanos = 0L;
        revision++;
        notifyAll();
    }
}
