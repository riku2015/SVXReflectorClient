package fi.svxlink.client;

public final class HistoryRecordingPolicyOfflineTest {
    public static void main(String[] args) {
        if (!HistoryRecordingPolicy.decodedForRecording(0)) {
            throw new AssertionError("queued decoded frame must be recordable");
        }
        if (!HistoryRecordingPolicy.decodedForRecording(3)) {
            throw new AssertionError("decoded frame rejected only by full output ring must be recordable");
        }
        if (HistoryRecordingPolicy.decodedForRecording(1) ||
                HistoryRecordingPolicy.decodedForRecording(2) ||
                HistoryRecordingPolicy.decodedForRecording(-1)) {
            throw new AssertionError("invalid/failed decode must not be recordable");
        }
        long used = 9_500_000L;
        used = HistoryRecordingPolicy.subtractDeletedBytes(used, 3_000_000L);
        used = HistoryRecordingPolicy.subtractDeletedBytes(used, 2_000_000L);
        if (used != 4_500_000L || !HistoryRecordingPolicy.hasRoom(used, 5_500_000L, 10_000_000L) ||
                HistoryRecordingPolicy.hasRoom(used, 5_500_001L, 10_000_000L)) {
            throw new AssertionError("multiple oldest-file deletions did not restore exact quota boundary");
        }
        if (HistoryRecordingPolicy.subtractDeletedBytes(1, 2) != 0) {
            throw new AssertionError("stale byte count underflowed after deletion");
        }
        System.out.println("HistoryRecordingPolicyOfflineTest passed");
    }
}
