package fi.svxlink.client;

/** Exercises the real history JNI adapter and DSP without AudioTrack or physical audio. */
public final class HistoryTempoProcessorOfflineTest {
    private static int render(HistoryTempoProcessor processor, int speed) {
        if (!processor.reset(speed / 100.0)) throw new AssertionError("speed reset rejected");
        short[] pcm = new short[48000];
        for (int i = 0; i < pcm.length; i++) pcm[i] = (short) ((i * 97) & 0x3fff);
        if (!processor.push(pcm, 0, pcm.length)) throw new AssertionError("PCM push failed");
        if (!processor.finish() || !processor.finish()) throw new AssertionError("finish must be idempotent");
        short[] output = new short[4096];
        int total = 0;
        for (;;) {
            int ready = processor.available();
            if (ready == 0) break;
            int count = processor.read(output, 0, Math.min(output.length, ready));
            if (count <= 0) throw new AssertionError("available PCM did not drain");
            total += count;
        }
        if (processor.hasError()) throw new AssertionError("tempo processor reported an error");
        return total;
    }

    private static int renderTransition(HistoryTempoProcessor processor, int initialSpeed,
                                        int nextSpeed, boolean switchAfterFinish) {
        if (!processor.reset(initialSpeed / 100.0)) throw new AssertionError("transition reset rejected");
        short[] half = new short[24000];
        for (int i = 0; i < half.length; i++) half[i] = (short) ((i * 73) & 0x3fff);
        if (!processor.push(half, 0, half.length)) throw new AssertionError("first transition push failed");
        if (switchAfterFinish) {
            if (!processor.finish() || !processor.setSpeed(nextSpeed / 100.0))
                throw new AssertionError("speed change at EOF rejected");
        } else {
            if (!processor.setSpeed(nextSpeed / 100.0) || !processor.push(half, 0, half.length))
                throw new AssertionError("midstream speed transition failed");
            if (!processor.finish()) throw new AssertionError("transition finish failed");
        }
        short[] output = new short[4096];
        int total = 0;
        for (;;) {
            int ready = processor.available();
            if (ready == 0) break;
            int count = processor.read(output, 0, Math.min(output.length, ready));
            if (count <= 0) throw new AssertionError("transition output did not drain");
            total += count;
        }
        if (processor.hasError()) throw new AssertionError("transition reported a DSP error");
        return total;
    }

    public static void main(String[] args) {
        try (HistoryTempoProcessor processor = new HistoryTempoProcessor()) {
            int slow = render(processor, 75);
            int normal = render(processor, 100);
            int fast = render(processor, 150);
            if (!(slow > normal * 1.2 && normal > fast * 1.2))
                throw new AssertionError("tempo did not change duration: " + slow + "," + normal + "," + fast);
            int fastToNormal = renderTransition(processor, 200, 100, false);
            if (fastToNormal < 28000 || fastToNormal > 44000)
                throw new AssertionError("2x-to-1x transition lost/reordered pending PCM: " + fastToNormal);
            int slowToNormal = renderTransition(processor, 75, 100, false);
            if (slowToNormal < 44000 || slowToNormal > 68000)
                throw new AssertionError("0.75x-to-1x transition lost/reordered pending PCM: " + slowToNormal);
            int eofSpeed = renderTransition(processor, 200, 100, true);
            if (eofSpeed <= 0) throw new AssertionError("EOF speed change lost the output tail");
            processor.stop();
            if (!processor.reset(1.0)) throw new AssertionError("reset after stop failed");
            boolean rejected = false;
            try { processor.push(new short[4], 3, 2); }
            catch (IllegalArgumentException expected) { rejected = true; }
            if (!rejected) throw new AssertionError("invalid PCM range accepted");
            int resetOutput = render(processor, 100);
            if (Math.abs(resetOutput - normal) > normal / 10)
                throw new AssertionError("reset retained prior stream PCM/state");
        }
        System.out.println("HistoryTempoProcessorOfflineTest: PASS");
    }
}
