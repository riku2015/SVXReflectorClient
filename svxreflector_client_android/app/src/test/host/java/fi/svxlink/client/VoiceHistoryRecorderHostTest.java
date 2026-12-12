package fi.svxlink.client;

import java.io.File;
import java.io.FileInputStream;
import java.nio.file.Files;

public final class VoiceHistoryRecorderHostTest {
    public static void main(String[] args) throws Exception {
        File dir = Files.createTempDirectory("voice-history-host-").toFile();
        try {
            HistoryRecordingPolicy gate = new HistoryRecordingPolicy(true);
            VoiceHistoryStore store = new VoiceHistoryStore(dir);
            VoiceHistoryRecorder recorder = new VoiceHistoryRecorder(store, gate, "RX", 1234,
                    VoiceHistoryStore.clampQuota(10_000_000), "host-test");
            File part = new File(dir, recorder.id() + ".opus.part");
            long headerLength = part.length();
            byte[] opus = new byte[16];
            for (int i = 0; i < 150; i++) recorder.packet(opus, opus.length, 960, 0);
            if (part.length() != headerLength) throw new AssertionError("packet writes flushed the buffered stream");
            recorder.finish("N0CALL", "host:5300", false);
            File finalFile = new File(dir, recorder.id() + ".opus");
            if (!finalFile.isFile() || part.exists()) throw new AssertionError("finish did not atomically finalize recording");
            if (HistoryOggOpus.verifiedEosSamples(finalFile) != 150L * 960L)
                throw new AssertionError("final EOS granule does not include all packets");
            int packets = 0;
            try (HistoryOggOpus.Reader reader = new HistoryOggOpus.Reader(new FileInputStream(finalFile))) {
                while (reader.nextPacket() != null) packets++;
            }
            if (packets != 152) throw new AssertionError("expected two headers and 150 Opus packets; got " + packets);
            if (store.stored == null || store.stored.bytes != finalFile.length() || store.stored.duration != 3000)
                throw new AssertionError("finalized index metadata mismatch");

            VoiceHistoryStore rejectingStore = new VoiceHistoryStore(dir);
            rejectingStore.rejectPackets = true;
            VoiceHistoryRecorder rejected = new VoiceHistoryRecorder(rejectingStore, gate, "RX", 2345,
                    VoiceHistoryStore.clampQuota(10_000_000), "host-test");
            try {
                rejected.packet(opus, opus.length, 960, 0);
                throw new AssertionError("quota rejection was not reported");
            } catch (java.io.IOException expected) {
                if (!expected.getMessage().contains("quota")) throw expected;
            }
            File rejectedPart = new File(dir, rejected.id() + ".opus.part");
            rejected.abort();
            if (rejectedPart.exists()) throw new AssertionError("abort left a partial recording");
            System.out.println("VoiceHistoryRecorderHostTest passed");
        } finally {
            File[] leftovers = dir.listFiles();
            if (leftovers != null) for (File file : leftovers) Files.deleteIfExists(file.toPath());
            Files.deleteIfExists(dir.toPath());
        }
    }
}
