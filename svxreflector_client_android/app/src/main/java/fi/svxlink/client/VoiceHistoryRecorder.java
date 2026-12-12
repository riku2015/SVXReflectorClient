package fi.svxlink.client;

import java.io.BufferedOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;

/** One RX/TX turn writer. Called only by the history worker. */
final class VoiceHistoryRecorder implements AutoCloseable {
    private static final long EOS_AND_INDEX_RESERVE = 4096;
    private final VoiceHistoryStore store;
    private final HistoryRecordingPolicy gate;
    private final long timestamp;
    private final String id, direction;
    private final File part;
    private final FileOutputStream fileOutput;
    private final BufferedOutputStream output;
    private final HistoryOggOpus.Writer ogg;
    private final HistoryDuration.Accumulator duration = new HistoryDuration.Accumulator();
    private long quota;
    private String callsign = "Unknown", endpoint = "";
    private boolean done;

    VoiceHistoryRecorder(VoiceHistoryStore store, HistoryRecordingPolicy gate, String direction,
                         long timestamp, long quota, String vendor) throws IOException {
        if (!gate.mayBegin()) throw new IOException("History recording disabled");
        this.store = store; this.gate = gate; this.direction = direction; this.timestamp = timestamp;
        this.quota = VoiceHistoryStore.clampQuota(quota);
        id = java.util.UUID.randomUUID().toString();
        part = new File(store.directory(), id + ".opus.part");
        if (!store.makeRoom(EOS_AND_INDEX_RESERVE, this.quota)) throw new IOException("History quota full");
        fileOutput = new FileOutputStream(part);
        output = new BufferedOutputStream(fileOutput);
        ogg = new HistoryOggOpus.Writer(output, timestamp, vendor);
        output.flush();
    }

    String id() { return id; }
    long durationMillis() { return duration.millis(); }
    synchronized boolean isUnknown() { return "Unknown".equalsIgnoreCase(callsign); }
    void setQuota(long bytes) throws IOException {
        quota = VoiceHistoryStore.clampQuota(bytes);
        flushAndPrune(0);
    }

    synchronized void updateMetadata(String callsign, String endpoint) {
        if (callsign != null && !callsign.trim().isEmpty() &&
                ("Unknown".equals(this.callsign) || this.callsign.equals(callsign))) this.callsign = callsign;
        if (endpoint != null && !endpoint.trim().isEmpty()) this.endpoint = endpoint;
    }

    synchronized long packet(byte[] packet, int length, int samples, long usedBytes) throws IOException {
        if (done || !gate.enabled()) return -1;
        long pageBytes = (long) length + 27L + (length / 255) + 1L;
        long reserved = store.makeRoomWithLedger(pageBytes + EOS_AND_INDEX_RESERVE, quota, usedBytes);
        if (reserved < 0) throw new IOException("History quota full");
        ogg.packet(packet, length, samples);
        duration.add(samples);
        return reserved + pageBytes;
    }

    private void flushAndPrune(long incoming) throws IOException {
        output.flush();
        fileOutput.getFD().sync();
        if (!store.makeRoom(incoming, quota)) throw new IOException("History quota full");
    }

    synchronized void finish(String callsign, String endpoint, boolean interrupted) throws IOException {
        if (done) return;
        done = true;
        if (callsign != null && !callsign.trim().isEmpty()) updateMetadata(callsign, null);
        if (endpoint != null && !endpoint.trim().isEmpty()) updateMetadata(null, endpoint);
        IOException failure = null;
        try {
            if (duration.millis() > 0) ogg.close();
            output.flush();
            fileOutput.getFD().sync();
        } catch (IOException e) { failure = e; }
        try { output.close(); } catch (IOException e) { if (failure == null) failure = e; }
        if (failure != null) { part.delete(); throw failure; }
        long durationMillis = durationMillis();
        if (durationMillis <= 0) { part.delete(); return; }
        if (!store.makeRoom(EOS_AND_INDEX_RESERVE, quota)) { part.delete(); throw new IOException("History quota full while finalizing"); }
        File target = new File(store.directory(), id + ".opus");
        if (!part.renameTo(target)) { part.delete(); throw new IOException("Could not finalize history recording"); }
        try {
            store.put(new VoiceHistoryStore.Turn(id, this.callsign, this.endpoint, target.getName(), direction,
                    timestamp, durationMillis, target.length(), interrupted));
        } catch (RuntimeException e) {
            target.delete();
            throw e;
        }
    }

    synchronized void abort() throws IOException {
        if (done) return;
        done = true;
        output.close();
        part.delete();
    }

    @Override public void close() throws IOException { finish(null, null, true); }
}
