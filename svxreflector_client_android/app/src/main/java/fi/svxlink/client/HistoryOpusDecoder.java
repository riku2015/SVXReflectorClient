package fi.svxlink.client;

/** An independent 48 kHz mono Opus decoder for historical audio packets. */
final class HistoryOpusDecoder implements AutoCloseable {
    private long nativeHandle;

    HistoryOpusDecoder() {
        nativeHandle = nativeCreate();
        if (nativeHandle == 0) {
            throw new IllegalStateException("Could not create Opus decoder");
        }
    }

    /** Decodes one packet into output and returns the number of PCM samples. */
    synchronized int decode(byte[] packet, int length, short[] output) {
        if (nativeHandle == 0) {
            throw new IllegalStateException("Decoder is closed");
        }
        if (packet == null || output == null || length < 1 || length > 4000 || length > packet.length) {
            throw new IllegalArgumentException("Invalid Opus packet or output buffer");
        }
        if (output.length < 5760) {
            throw new IllegalArgumentException("Output buffer must contain at least 5760 samples");
        }
        return nativeDecode(nativeHandle, packet, length, output);
    }

    @Override
    public synchronized void close() {
        if (nativeHandle != 0) {
            nativeDestroy(nativeHandle);
            nativeHandle = 0;
        }
    }

    static int packetSamples(byte[] packet, int offset, int length) {
        if (packet == null || offset < 0 || length < 1 || length > 4000 || offset > packet.length - length) {
            throw new IllegalArgumentException("Invalid Opus packet range");
        }
        return nativePacketSamples(packet, offset, length);
    }

    private static native long nativeCreate();
    private static native int nativeDecode(long handle, byte[] packet, int length, short[] output);
    private static native void nativeDestroy(long handle);
    private static native int nativePacketSamples(byte[] packet, int offset, int length);

    static {
        System.loadLibrary("svxclient_android");
    }
}
