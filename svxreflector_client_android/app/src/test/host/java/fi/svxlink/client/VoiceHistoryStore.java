package fi.svxlink.client;

import java.io.File;
import java.io.IOException;

/** Host-only quota/store double; Android SQLite behavior is tested separately. */
final class VoiceHistoryStore {
    static final class Turn {
        final String id, callsign, endpoint, path, direction;
        final long timestamp, duration, bytes;
        final boolean interrupted;
        Turn(String id, String callsign, String endpoint, String path, String direction,
             long timestamp, long duration, long bytes, boolean interrupted) {
            this.id = id; this.callsign = callsign; this.endpoint = endpoint; this.path = path;
            this.direction = direction; this.timestamp = timestamp; this.duration = duration;
            this.bytes = bytes; this.interrupted = interrupted;
        }
    }

    private final File directory;
    boolean rejectPackets;
    Turn stored;
    VoiceHistoryStore(File directory) { this.directory = directory; }
    File directory() { return directory; }
    boolean makeRoom(long incoming, long quota) { return true; }
    long makeRoomWithLedger(long incoming, long quota, long used) {
        return rejectPackets ? -1 : used;
    }
    void put(Turn turn) { stored = turn; }
    static long clampQuota(long quota) { return Math.max(10_000_000L, Math.min(2_000_000_000L, quota)); }
}
