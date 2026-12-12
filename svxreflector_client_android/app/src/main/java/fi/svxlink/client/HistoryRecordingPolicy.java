package fi.svxlink.client;

/** Thread-safe recording gate with an epoch that invalidates data observed while disabled. */
final class HistoryRecordingPolicy {
    private boolean enabled;
    private long epoch;

    HistoryRecordingPolicy(boolean enabled) { this.enabled = enabled; }

    synchronized boolean enabled() { return enabled; }
    synchronized long epoch() { return epoch; }
    synchronized boolean setEnabled(boolean value) {
        if (enabled == value) return false;
        enabled = value;
        epoch++;
        return !value;
    }
    synchronized boolean mayBegin() { return enabled; }
    synchronized boolean mayWrite(boolean active) { return enabled && active; }
    synchronized boolean mayWrite(long eventEpoch) { return enabled && eventEpoch == epoch; }

    static boolean decodedForRecording(int audioRxResult) {
        return audioRxResult == 0 || audioRxResult == 3;
    }

    static long subtractDeletedBytes(long used, long deletedBytes) {
        if (used < 0 || deletedBytes < 0) throw new IllegalArgumentException("Negative history byte count");
        return deletedBytes > used ? 0 : used - deletedBytes;
    }

    static boolean hasRoom(long used, long bytes, long quota) {
        long bounded = Math.max(10_000_000L, Math.min(2_000_000_000L, quota));
        return bytes >= 0 && used >= 0 && bytes <= bounded && used <= bounded - bytes;
    }
}
