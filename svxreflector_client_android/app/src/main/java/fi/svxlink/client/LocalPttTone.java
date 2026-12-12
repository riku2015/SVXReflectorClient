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
    // Cancellation is observed in short wait steps so a timer-warning cue that
    // is no longer wanted cannot keep sounding after TX has ended.
    private static final long CANCEL_POLL_MILLIS = 10L;

    private LocalPttTone() {
    }

    static void play() {
        playInternal(null);
    }

    /**
     * Plays the same local cue with a cancellation token. If the token is
     * cancelled before the worker thread starts (or while it is preparing the
     * track), the cue is not played at all; if it is cancelled while sounding,
     * the track is stopped at the next short wait step.
     */
    static void play(LocalPttCue cue) {
        if (cue != null && cue.isCancelled()) return;
        playInternal(cue);
    }

    private static void playInternal(final LocalPttCue cue) {
        if (cue != null && !cue.claim()) return;
        if (!PLAYING.compareAndSet(false, true)) return;
        Thread thread = new Thread(new Runnable() {
            @Override
            public void run() {
                try {
                    playOnWorker(cue);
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

    private static void playOnWorker(LocalPttCue cue) {
        if (cue != null && !cue.claim()) return;
        short[] tone = PttTonePcm.create();
        short[] pcm = new short[tone.length + 2 * PttTonePcm.SAMPLE_RATE * EDGE_SILENCE_MILLIS / 1000];
        System.arraycopy(tone, 0, pcm, PttTonePcm.SAMPLE_RATE * EDGE_SILENCE_MILLIS / 1000,
                tone.length);
        AudioTrack track = null;
        try {
            if (cue != null && !cue.claim()) return;
            int minimumBufferBytes = AudioTrack.getMinBufferSize(PttTonePcm.SAMPLE_RATE,
                    AudioFormat.CHANNEL_OUT_MONO, AudioFormat.ENCODING_PCM_16BIT);
            if (minimumBufferBytes <= 0) return;
            track = new AudioTrack(AudioManager.STREAM_SYSTEM, PttTonePcm.SAMPLE_RATE,
                    AudioFormat.CHANNEL_OUT_MONO, AudioFormat.ENCODING_PCM_16BIT,
                    Math.max(minimumBufferBytes, pcm.length * 2), AudioTrack.MODE_STATIC);
            if (cue != null && !cue.claim()) return;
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
            // A delayed worker may not start a cue that TX already ended.
            if (cue != null && !cue.claim()) return;
            track.play();
            if (cue != null && !cue.keepSounding()) return;
            if (cue == null) {
                try {
                    drained.await(PttTonePcm.DURATION_MILLIS + 2L * EDGE_SILENCE_MILLIS + 200L,
                            TimeUnit.MILLISECONDS);
                } catch (InterruptedException interrupted) {
                    Thread.currentThread().interrupt();
                }
            } else {
                awaitDrainOrCancel(drained, cue);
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

    private static void awaitDrainOrCancel(CountDownLatch drained, LocalPttCue cue) {
        long deadlineNanos = System.nanoTime() +
                (PttTonePcm.DURATION_MILLIS + 2L * EDGE_SILENCE_MILLIS + 200L) * 1_000_000L;
        while (true) {
            try {
                if (drained.await(CANCEL_POLL_MILLIS, TimeUnit.MILLISECONDS)) return;
            } catch (InterruptedException interrupted) {
                Thread.currentThread().interrupt();
                return;
            }
            if (!cue.keepSounding()) return;
            if (System.nanoTime() >= deadlineNanos) return;
        }
    }
}