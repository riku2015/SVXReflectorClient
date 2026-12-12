package fi.svxlink.client;

import android.media.AudioFormat;
import android.media.AudioRecord;
import android.media.MediaRecorder;
import android.os.Process;

import java.io.IOException;
import java.util.Arrays;

final class V1AudioTx {
    static final int SAMPLE_RATE = 48000;
    static final int FRAME_SAMPLES = 960;
    static final int MAX_ENCODED_BYTES = 1275;

    private volatile boolean captureRunning;
    private volatile boolean flushPartialFrame;
    private volatile String captureFailure;
    private int microphoneGainPercent = AppPreferences.DEFAULT_MIC_GAIN_PERCENT;
    private int bassPercent = AppPreferences.DEFAULT_TX_BASS_PERCENT;
    private int treblePercent = AppPreferences.DEFAULT_TX_TREBLE_PERCENT;
    private boolean nativeInitialized;
    private volatile AudioRecord audioRecord;
    private volatile Thread captureThread;

    private static native boolean nativeInitializeAudioTx();
    private static native boolean nativePrepareAudioTx();
    private static native boolean nativeQueueCapturedPcm(short[] pcm);
    private static native int nativeEncodeNextAudioFrame(byte[] output);
    private static native void nativeSetMicrophoneGainPercent(int gainPercent);
    private static native void nativeSetTonePercent(int bassPercent, int treblePercent);
    private static native void nativeReleaseAudioTx();

    synchronized boolean initialize() {
        if (!nativeInitializeAudioTx()) {
            return false;
        }
        nativeInitialized = true;
        nativeSetMicrophoneGainPercent(microphoneGainPercent);
        nativeSetTonePercent(bassPercent, treblePercent);
        return true;
    }

    void prepareForCapture() throws IOException {
        captureFailure = null;
        if (!nativePrepareAudioTx()) {
            throw new IOException("Could not prepare the OPUS TX encoder");
        }
    }

    void discardPendingAudio() {
        if (!nativePrepareAudioTx()) {
            throw new IllegalStateException("Could not discard pending OPUS TX audio");
        }
    }

    synchronized void setMicrophoneGainPercent(int gainPercent) {
        microphoneGainPercent = Math.max(0,
                Math.min(AppPreferences.MAX_MIC_GAIN_PERCENT, gainPercent));
        if (nativeInitialized) {
            nativeSetMicrophoneGainPercent(microphoneGainPercent);
        }
    }

    synchronized void setTransmitTonePercent(int bass, int treble) {
        bassPercent = Math.max(0, Math.min(100, bass));
        treblePercent = Math.max(0, Math.min(100, treble));
        if (nativeInitialized) {
            nativeSetTonePercent(bassPercent, treblePercent);
        }
    }

    void startCapture() throws IOException {
        if (captureRunning || audioRecord != null) {
            return;
        }

        int minimumBufferBytes = AudioRecord.getMinBufferSize(
                SAMPLE_RATE,
                AudioFormat.CHANNEL_IN_MONO,
                AudioFormat.ENCODING_PCM_16BIT);
        if (minimumBufferBytes <= 0) {
            throw new IOException("Android could not select 48 kHz mono microphone input");
        }

        int bufferBytes = Math.max(minimumBufferBytes, FRAME_SAMPLES * 2 * 4);
        AudioRecord recorder = new AudioRecord(
                MediaRecorder.AudioSource.VOICE_COMMUNICATION,
                SAMPLE_RATE,
                AudioFormat.CHANNEL_IN_MONO,
                AudioFormat.ENCODING_PCM_16BIT,
                bufferBytes);
        if (recorder.getState() != AudioRecord.STATE_INITIALIZED) {
            recorder.release();
            throw new IOException("Could not initialize the Android microphone");
        }

        try {
            recorder.startRecording();
        } catch (IllegalStateException error) {
            recorder.release();
            throw new IOException("Could not start the Android microphone", error);
        }
        if (recorder.getRecordingState() != AudioRecord.RECORDSTATE_RECORDING) {
            recorder.release();
            throw new IOException("Android microphone did not enter recording state");
        }

        captureFailure = null;
        flushPartialFrame = false;
        audioRecord = recorder;
        captureRunning = true;
        Thread thread = new Thread(new Runnable() {
            @Override
            public void run() {
                captureLoop(recorder);
            }
        }, "svx-opus-tx-capture");
        captureThread = thread;
        thread.start();
    }

    void stopCapture(boolean includePartialFrame) {
        Thread thread = captureThread;
        AudioRecord recorder = audioRecord;
        flushPartialFrame = includePartialFrame;
        captureRunning = false;

        if (recorder != null) {
            try {
                if (recorder.getRecordingState() == AudioRecord.RECORDSTATE_RECORDING) {
                    recorder.stop();
                }
            } catch (IllegalStateException ignored) {
            }
        }
        joinThread(thread, 1500);

        if (recorder != null) {
            recorder.release();
        }
        audioRecord = null;
        captureThread = null;
    }

    String captureFailure() {
        return captureFailure;
    }

    int encodeNextFrame(byte[] output) {
        return nativeEncodeNextAudioFrame(output);
    }

    synchronized void release() {
        stopCapture(false);
        if (nativeInitialized) {
            nativeReleaseAudioTx();
            nativeInitialized = false;
        }
    }

    private void captureLoop(AudioRecord recorder) {
        Process.setThreadPriority(Process.THREAD_PRIORITY_AUDIO);
        short[] frame = new short[FRAME_SAMPLES];
        int samplesInFrame = 0;
        try {
            while (captureRunning) {
                int samplesRead = recorder.read(
                        frame, samplesInFrame, FRAME_SAMPLES - samplesInFrame);
                if (samplesRead > 0) {
                    samplesInFrame += samplesRead;
                    if (samplesInFrame == FRAME_SAMPLES) {
                        if (!nativeQueueCapturedPcm(frame)) {
                            captureFailure = "Could not queue microphone audio";
                            captureRunning = false;
                            break;
                        }
                        samplesInFrame = 0;
                    }
                } else if (samplesRead < 0 && captureRunning) {
                    captureFailure = "Android microphone read failed (" + samplesRead + ")";
                    captureRunning = false;
                } else if (samplesRead == 0) {
                    Thread.yield();
                }
            }
        } catch (RuntimeException error) {
            if (captureRunning) {
                String message = error.getMessage();
                captureFailure = message == null || message.isEmpty()
                        ? "Android microphone capture failed"
                        : message;
                captureRunning = false;
            }
        }

        if (flushPartialFrame && samplesInFrame > 0 && captureFailure == null) {
            Arrays.fill(frame, samplesInFrame, FRAME_SAMPLES, (short) 0);
            if (!nativeQueueCapturedPcm(frame)) {
                captureFailure = "Could not queue the final microphone audio frame";
            }
        }
    }


    private static void joinThread(Thread thread, long timeoutMs) {
        if (thread == null || thread == Thread.currentThread()) {
            return;
        }
        try {
            thread.join(timeoutMs);
        } catch (InterruptedException interrupted) {
            Thread.currentThread().interrupt();
        }
    }
}
