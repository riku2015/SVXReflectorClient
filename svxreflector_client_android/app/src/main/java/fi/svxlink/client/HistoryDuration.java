package fi.svxlink.client;

import java.io.File;
import java.io.IOException;

/** Sample-accurate duration conversion and whole-second history presentation. */
final class HistoryDuration {
    private HistoryDuration() {}

    static long millisFromSamples(long samples) {
        if (samples <= 0) return 0;
        return samples / 48L;
    }

    static final class Accumulator {
        private long samples;

        void add(int packetSamples) {
            if (packetSamples <= 0 || Long.MAX_VALUE - samples < packetSamples) {
                throw new IllegalArgumentException("Invalid Opus sample count");
            }
            samples += packetSamples;
        }

        long millis() { return millisFromSamples(samples); }
    }

    static long repairedMillis(File recording, long existingMillis) {
        try {
            long verified = millisFromSamples(HistoryOggOpus.verifiedEosSamples(recording));
            return verified > 0 ? verified : existingMillis;
        } catch (IOException invalidRecording) {
            return existingMillis;
        }
    }

    static long displaySeconds(long durationMillis) {
        if (durationMillis <= 0) return 0;
        return durationMillis / 1000L + (durationMillis % 1000L == 0 ? 0 : 1);
    }

    static String formatSeconds(long durationMillis) {
        return displaySeconds(durationMillis) + " s";
    }

    /** Summed surviving-recording duration for a history day header, formatted as M:SS MIN (matches macOS). */
    static String formatDayDuration(long durationMillis) {
        long seconds = durationMillis > 0 ? durationMillis / 1000L : 0L;
        long remainder = seconds % 60L;
        return (seconds / 60L) + ":" + (remainder < 10 ? "0" : "") + remainder + " MIN";
    }
}
