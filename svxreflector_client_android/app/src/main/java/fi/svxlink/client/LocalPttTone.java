package fi.svxlink.client;

import android.media.AudioFormat;
import android.media.AudioManager;
import android.media.AudioTrack;

import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicBoolean;

final class LocalPttTone {
    private static final AtomicBoolean PLAYING = new AtomicBoolean();
    private static final int EDGE_SILENCE_MILLIS = 10;

    private LocalPttTone() {
    }

    static void play() {
        if (!PLAYING.compareAndSet(false, true)) return;
        Thread thread = new Thread(new Runnable() {
            @Override
            public void run() {
                try {
                    playOnWorker();
                } finally {
                    PLAYING.set(false);
                }
            }
        }, "svx-local-ptt-tone");
        thread.setDaemon(true);
        try {
            thread.start();
        } catch (RuntimeException failedToStart) {
            PLAYING.set(false);
        }
    }

    private static void playOnWorker() {
        short[] tone = PttTonePcm.create();
        short[] pcm = new short[tone.length + 2 * PttTonePcm.SAMPLE_RATE * EDGE_SILENCE_MILLIS / 1000];
        System.arraycopy(tone, 0, pcm, PttTonePcm.SAMPLE_RATE * EDGE_SILENCE_MILLIS / 1000,
                tone.length);
        AudioTrack track = null;
        try {
            int minimumBufferBytes = AudioTrack.getMinBufferSize(PttTonePcm.SAMPLE_RATE,
                    AudioFormat.CHANNEL_OUT_MONO, AudioFormat.ENCODING_PCM_16BIT);
            if (minimumBufferBytes <= 0) return;
            track = new AudioTrack(AudioManager.STREAM_SYSTEM, PttTonePcm.SAMPLE_RATE,
                    AudioFormat.CHANNEL_OUT_MONO, AudioFormat.ENCODING_PCM_16BIT,
                    Math.max(minimumBufferBytes, pcm.length * 2), AudioTrack.MODE_STATIC);
            int stateBeforeWrite = track.getState();
            if (stateBeforeWrite != AudioTrack.STATE_INITIALIZED &&
                    stateBeforeWrite != AudioTrack.STATE_NO_STATIC_DATA) return;
            int written = track.write(pcm, 0, pcm.length);
            if (written != pcm.length || track.getState() != AudioTrack.STATE_INITIALIZED) return;
            final CountDownLatch drained = new CountDownLatch(1);
            track.setPlaybackPositionUpdateListener(
                    new AudioTrack.OnPlaybackPositionUpdateListener() {
                        @Override
                        public void onMarkerReached(AudioTrack audioTrack) {
                            drained.countDown();
                        }

                        @Override
                        public void onPeriodicNotification(AudioTrack audioTrack) {
                        }
                    });
            if (track.setNotificationMarkerPosition(pcm.length) != AudioTrack.SUCCESS) return;
            track.play();
            try {
                drained.await(PttTonePcm.DURATION_MILLIS + 2L * EDGE_SILENCE_MILLIS + 200L,
                        TimeUnit.MILLISECONDS);
            } catch (InterruptedException interrupted) {
                Thread.currentThread().interrupt();
            }
        } catch (RuntimeException ignored) {
        } finally {
            if (track != null) {
                try {
                    if (track.getPlayState() == AudioTrack.PLAYSTATE_PLAYING) track.stop();
                } catch (RuntimeException ignored) {
                }
                try {
                    track.release();
                } catch (RuntimeException ignored) {
                }
            }
        }
    }
}
