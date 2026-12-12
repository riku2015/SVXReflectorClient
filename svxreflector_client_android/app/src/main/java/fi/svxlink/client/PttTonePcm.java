package fi.svxlink.client;

final class PttTonePcm {
    static final int SAMPLE_RATE = 48000;
    static final int FREQUENCY_HZ = 300;
    static final int DURATION_MILLIS = 50;
    static final int EDGE_FADE_MILLIS = 5;
    static final double AMPLITUDE = 0.23;
    static final int SAMPLE_COUNT = SAMPLE_RATE * DURATION_MILLIS / 1000;

    private PttTonePcm() {
    }

    static short[] create() {
        short[] pcm = new short[SAMPLE_COUNT];
        int fadeSamples = SAMPLE_RATE * EDGE_FADE_MILLIS / 1000;
        for (int index = 0; index < pcm.length; index++) {
            double envelope = Math.min(1.0, Math.min(
                    (index + 1.0) / fadeSamples,
                    (pcm.length - 1.0 - index) / fadeSamples));
            double sample = Math.sin(2.0 * Math.PI * FREQUENCY_HZ * index / SAMPLE_RATE)
                    * AMPLITUDE * envelope;
            pcm[index] = (short) Math.round(sample * Short.MAX_VALUE);
        }
        return pcm;
    }
}
