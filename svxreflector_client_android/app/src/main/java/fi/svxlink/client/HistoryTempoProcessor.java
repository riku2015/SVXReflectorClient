package fi.svxlink.client;

/** Worker-thread-only JNI adapter for one history playback generation. */
final class HistoryTempoProcessor implements AutoCloseable {
    private long handle;

    HistoryTempoProcessor() {
        handle = nativeCreate();
        if (handle == 0) throw new IllegalStateException("Could not create history tempo processor");
    }

    boolean reset(double speed) {
        ensureOpen();
        nativeReset(handle);
        return nativeSetSpeed(handle, speed);
    }

    boolean setSpeed(double speed) {
        ensureOpen();
        return nativeSetSpeed(handle, speed);
    }

    boolean push(short[] samples, int offset, int count) {
        ensureOpen();
        if (samples == null || offset < 0 || count < 0 || offset > samples.length - count)
            throw new IllegalArgumentException("Invalid history PCM range");
        return nativePush(handle, samples, offset, count);
    }

    int available() { ensureOpen(); return nativeAvailable(handle); }

    int read(short[] output, int offset, int capacity) {
        ensureOpen();
        if (output == null || offset < 0 || capacity < 0 || offset > output.length - capacity)
            throw new IllegalArgumentException("Invalid history output range");
        return nativeRead(handle, output, offset, capacity);
    }

    boolean finish() { ensureOpen(); return nativeFinish(handle); }
    boolean hasError() { ensureOpen(); return nativeError(handle); }
    void stop() { if (handle != 0) nativeStop(handle); }

    @Override public void close() {
        if (handle != 0) {
            nativeDestroy(handle);
            handle = 0;
        }
    }

    private void ensureOpen() {
        if (handle == 0) throw new IllegalStateException("History tempo processor is closed");
    }

    private static native long nativeCreate();
    private static native void nativeDestroy(long handle);
    private static native void nativeReset(long handle);
    private static native void nativeStop(long handle);
    private static native boolean nativeSetSpeed(long handle, double speed);
    private static native boolean nativePush(long handle, short[] pcm, int offset, int count);
    private static native int nativeAvailable(long handle);
    private static native int nativeRead(long handle, short[] output, int offset, int capacity);
    private static native boolean nativeFinish(long handle);
    private static native boolean nativeError(long handle);

    static { System.loadLibrary("svxclient_android"); }
}
