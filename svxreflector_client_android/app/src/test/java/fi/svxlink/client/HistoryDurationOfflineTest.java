package fi.svxlink.client;

import java.io.File;
import java.io.FileOutputStream;
import java.io.RandomAccessFile;

public final class HistoryDurationOfflineTest {
    public static void main(String[] args) throws Exception {
        check(HistoryDuration.millisFromSamples(480) == 10, "short sample duration");

        HistoryDuration.Accumulator accumulator = new HistoryDuration.Accumulator();
        for (int i = 0; i < 400; i++) accumulator.add(120); // valid 2.5 ms Opus frames
        check(accumulator.millis() == 1000, "400 packet fractions must total one second");
        check(400L * (120 * 1000L / 48000L) == 800,
                "regression reproduces the old per-packet truncation");

        long mixedFrames = 120L + 240L + 480L + 960L + 2880L; // 2.5, 5, 10, 20, 60 ms
        check(HistoryDuration.millisFromSamples(mixedFrames) == 97,
                "mixed Opus frame durations");

        long overMinute = 61L * 48000L + 120L;
        check(HistoryDuration.millisFromSamples(overMinute) == 61002, "over-minute metadata duration");
        check("62 s".equals(HistoryDuration.formatSeconds(61002)), "whole-second display rounds up");
        check("1 s".equals(HistoryDuration.formatSeconds(10)), "sub-second metadata display");
        check("0 s".equals(HistoryDuration.formatSeconds(0)), "zero metadata display");
        check("0:00 MIN".equals(HistoryDuration.formatDayDuration(0)), "zero day duration");
        check("0:59 MIN".equals(HistoryDuration.formatDayDuration(59000)), "59 s day duration");
        check("1:00 MIN".equals(HistoryDuration.formatDayDuration(60000)), "60 s day duration");
        check("1:36 MIN".equals(HistoryDuration.formatDayDuration(96000)), "96 s day duration");
        check("60:34 MIN".equals(HistoryDuration.formatDayDuration(3634000)), "over-hour day duration keeps total minutes");
        String row = HistoryUiSupport.formatTurn("N0CALL", 0, 61002, "RX");
        check(row.contains("62 s") && row.contains(" RX"), "production history row formatting");

        File recording = File.createTempFile("history-duration", ".opus");
        try {
            writeRecording(recording, 400, 120);
            check(HistoryOggOpus.verifiedEosSamples(recording) == 48000,
                    "file EOS granule contains all Opus packet samples");
            check(HistoryDuration.repairedMillis(recording, 800) == 1000,
                    "verified file duration repairs under-reported legacy metadata");

            try (RandomAccessFile corrupt = new RandomAccessFile(recording, "rw")) {
                long crcPosition = corrupt.length() - 5;
                corrupt.seek(crcPosition);
                int value = corrupt.read();
                corrupt.seek(crcPosition);
                corrupt.write(value ^ 0x01);
            }
            check(HistoryDuration.repairedMillis(recording, 800) == 800,
                    "corrupt EOS metadata is left unchanged");
        } finally {
            recording.delete();
        }
        System.out.println("History duration offline regression passed.");
    }

    private static void writeRecording(File file, int packetCount, int packetSamples) throws Exception {
        try (FileOutputStream output = new FileOutputStream(file)) {
            HistoryOggOpus.Writer writer = new HistoryOggOpus.Writer(output, 1, "offline-test");
            byte[] packet = new byte[]{1};
            for (int i = 0; i < packetCount; i++) writer.packet(packet, packet.length, packetSamples);
            writer.close();
        }
    }

    private static void check(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }
}
