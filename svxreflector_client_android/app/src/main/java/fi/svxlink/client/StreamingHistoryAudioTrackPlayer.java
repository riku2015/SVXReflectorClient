package fi.svxlink.client;

import android.media.AudioFormat;
import android.media.AudioManager;
import android.media.AudioTrack;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;

/** Streaming Ogg/Opus player isolated from live RX and microphone audio. */
final class StreamingHistoryAudioTrackPlayer {
    interface Listener { void onEnded(long generation, boolean natural, String error); }

    private final Listener listener;
    private volatile long sequence;
    private Thread worker;
    private volatile AudioTrack track;
    private volatile boolean paused, stopped, outputStarted;
    private long queuedOutputFrames;
    private int primingThresholdFrames;
    private int requestedSpeed = 100;
    private long speedRevision;

    private static final class SpeedRequest {
        final int percent;
        final long revision;
        SpeedRequest(int percent, long revision) { this.percent = percent; this.revision = revision; }
    }

    StreamingHistoryAudioTrackPlayer(Listener listener) { this.listener = listener; }


    long play(File file, int percent) { return play(file, percent, sequence + 1); }

    long play(File file, int percent, long callbackToken) {
        stop();
        synchronized (this) {
            final long stream = ++sequence;
            requestedSpeed = HistoryPlaybackPolicy.effectiveSpeed(percent, false);
            speedRevision++;
            paused = false;
            stopped = false;
            outputStarted = false;
            queuedOutputFrames = 0;
            primingThresholdFrames = 0;
            final String path = file.getAbsolutePath();
            Thread next = new Thread(() -> run(stream, callbackToken, path), "voice-history-player-" + stream);
            worker = next;
            next.start();
            return callbackToken;
        }
    }

    private void run(long stream, long callbackToken, String path) {
        String error = null;
        boolean natural = false;
        HistoryOpusDecoder decoder = null;
        HistoryTempoProcessor tempo = null;
        final HistoryOutputOwner<AudioTrack> outputOwner = new HistoryOutputOwner<>(output -> {
            try { output.pause(); } catch (Exception ignored) { }
            try { output.flush(); } catch (Exception ignored) { }
            try { output.stop(); } catch (Exception ignored) { }
            try { output.release(); } catch (Exception ignored) { }
        });
        long writtenFrames = 0;
        long outputFramesTarget = 0;
        long appliedSpeedRevision = -1;
        HistoryPlaybackPolicy.HeadCounter headCounter = new HistoryPlaybackPolicy.HeadCounter();
        HistoryPlaybackPolicy.ProgressGuard progressGuard = new HistoryPlaybackPolicy.ProgressGuard();
        try (FileInputStream input = new FileInputStream(path); HistoryOggOpus.Reader reader = new HistoryOggOpus.Reader(input)) {
            decoder = new HistoryOpusDecoder();
            tempo = new HistoryTempoProcessor();
            SpeedRequest initialSpeed = speedSnapshot();
            if (!tempo.reset(initialSpeed.percent / 100.0)) throw new IOException("Could not initialize history tempo");
            appliedSpeedRevision = initialSpeed.revision;
            short[] pcm = new short[5760];
            short[] rendered = new short[8192];
            byte[] packet;
            while ((packet = reader.nextPacket()) != null) {
                if (!isCurrent(stream)) break;
                awaitResume(stream, null, 0);
                if (!isCurrent(stream)) break;
                appliedSpeedRevision = applySpeed(tempo, appliedSpeedRevision);
                if (isHeader(packet)) continue;
                int frames = decoder.decode(packet, packet.length, pcm);
                if (frames <= 0 || frames > pcm.length) throw new IOException("Invalid decoded Opus frame count");
                if (!tempo.push(pcm, 0, frames)) throw new IOException("History tempo input failed");
                writtenFrames += drainTempo(stream, tempo, rendered, outputOwner, progressGuard);
                if (tempo.hasError()) throw new IOException("History tempo processing failed");
            }
            if (isCurrent(stream)) {
                if (!tempo.finish()) throw new IOException("Could not finish history tempo stream");
                while (isCurrent(stream) && tempo.available() > 0) {
                    awaitResume(stream, null, 0);
                    if (!isCurrent(stream)) break;
                    appliedSpeedRevision = applySpeed(tempo, appliedSpeedRevision);
                    writtenFrames += drainTempo(stream, tempo, rendered, outputOwner, progressGuard);
                }
                if (tempo.hasError()) throw new IOException("History tempo processing failed");
            }
            AudioTrack output = outputOwner.get();
            if (isCurrent(stream) && output != null) primeOutputAtEos(stream, output, progressGuard);
            outputFramesTarget = HistoryPlaybackPolicy.eosRealFrameTarget(writtenFrames);
            if (output == null) {
                natural = isCurrent(stream) && HistoryPlaybackPolicy.eosWithoutOutput(true, writtenFrames);
            }
            while (isCurrent(stream) && output != null) {
                awaitResume(stream, progressGuard, headCounter.update(output.getPlaybackHeadPosition()));
                if (!isCurrent(stream)) break;
                long played = headCounter.update(output.getPlaybackHeadPosition());
                if (HistoryPlaybackPolicy.eosConsumed(played, outputFramesTarget)) { natural = true; break; }
                if (progressGuard.timedOut(played, !paused && !stopped, System.nanoTime()))
                    throw new IOException("History playback output made no progress for 5000 ms");
                Thread.sleep(10);
            }
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        } catch (Throwable t) {
            if (isCurrent(stream)) error = t.getMessage() == null ? t.getClass().getSimpleName() : t.getMessage();
        } finally {
            AudioTrack ownedOutput = outputOwner.get();
            try {
                outputOwner.closeAfterUnpublish(() -> {
                    synchronized (this) {
                        if (track == ownedOutput) track = null;
                        if (worker == Thread.currentThread()) {
                            worker = null;
                            outputStarted = false;
                            queuedOutputFrames = 0;
                            primingThresholdFrames = 0;
                        }
                    }
                });
            } catch (RuntimeException ignored) { }
            if (tempo != null) {
                try { tempo.stop(); } catch (RuntimeException ignored) { }
                try { tempo.close(); } catch (RuntimeException ignored) { }
            }
            if (decoder != null) {
                try { decoder.close(); } catch (RuntimeException ignored) { }
            }
            if (isCurrent(stream)) listener.onEnded(callbackToken, natural, error);
        }
    }

    private long drainTempo(long stream, HistoryTempoProcessor tempo, short[] rendered,
                            HistoryOutputOwner<AudioTrack> outputOwner,
                            HistoryPlaybackPolicy.ProgressGuard progressGuard)
            throws IOException, InterruptedException {
        long total = 0;
        while (isCurrent(stream) && tempo.available() > 0) {
            awaitResume(stream, null, 0);
            if (!isCurrent(stream)) break;
            int count = Math.min(tempo.available(), rendered.length);
            int read = tempo.read(rendered, 0, count);
            if (read <= 0) throw new IOException("History tempo output made no progress");
            AudioTrack output = ensureTrack(outputOwner, stream, rendered.length);
            int offset = 0;
            while (offset < read && isCurrent(stream)) {
                awaitResume(stream, progressGuard, total);
                if (!isCurrent(stream)) break;
                int request = HistoryPlaybackPolicy.writeRequestBeforePrimed(
                        read - offset, queuedOutputFrames, primingThresholdFrames, outputStarted);
                int written = output.write(rendered, offset, request);
                if (written < 0) throw new IOException("AudioTrack write failed: " + written);
                if (written == 0) {
                    if (progressGuard.timedOut(queuedOutputFrames, !paused && !stopped, System.nanoTime()))
                        throw new IOException("AudioTrack write made no progress for 5000 ms");
                    Thread.sleep(5);
                    continue;
                }
                offset += written;
                total += written;
                queuedOutputFrames += written;
                progressGuard.timedOut(queuedOutputFrames, true, System.nanoTime());
                maybeStartOutput(stream, output);
            }
        }
        return total;
    }

    private AudioTrack ensureTrack(HistoryOutputOwner<AudioTrack> outputOwner, long stream,
                                   int bufferSamples) throws IOException {
        AudioTrack current = outputOwner.get();
        if (current != null) return current;
        int minimum = AudioTrack.getMinBufferSize(48000, AudioFormat.CHANNEL_OUT_MONO, AudioFormat.ENCODING_PCM_16BIT);
        if (minimum <= 0) throw new IOException("AudioTrack buffer size unavailable: " + minimum);
        int bufferBytes = Math.max(minimum, bufferSamples * 2);
        AudioTrack created = new AudioTrack(AudioManager.STREAM_MUSIC, 48000, AudioFormat.CHANNEL_OUT_MONO,
                AudioFormat.ENCODING_PCM_16BIT, bufferBytes, AudioTrack.MODE_STREAM);
        if (created.getState() != AudioTrack.STATE_INITIALIZED) {
            created.release();
            throw new IOException("AudioTrack initialization failed");
        }
        synchronized (this) {
            if (!isCurrent(stream)) {
                created.release();
                throw new IOException("Playback stopped");
            }
            outputOwner.adopt(created);
            track = created;
            queuedOutputFrames = 0;
            primingThresholdFrames = Math.max(1, bufferBytes / 2);
        }
        return created;
    }

    private void maybeStartOutput(long stream, AudioTrack output) throws IOException {
        synchronized (this) {
            if (!outputStarted && HistoryPlaybackPolicy.shouldStartOutput(
                    (int) Math.min(Integer.MAX_VALUE, queuedOutputFrames), primingThresholdFrames) &&
                    !paused && isCurrent(stream)) {
                output.play();
                outputStarted = true;
            }
        }
    }

    private void primeOutputAtEos(long stream, AudioTrack output,
                                  HistoryPlaybackPolicy.ProgressGuard progressGuard)
            throws IOException, InterruptedException {
        short[] silence = new short[8192];
        while (isCurrent(stream)) {
            int padding = HistoryPlaybackPolicy.primingPaddingFrames(queuedOutputFrames, primingThresholdFrames);
            if (padding == 0) break;
            awaitResume(stream, progressGuard, queuedOutputFrames);
            if (!isCurrent(stream)) return;
            int request = Math.min(padding, silence.length);
            int written = output.write(silence, 0, request);
            if (written < 0) throw new IOException("AudioTrack priming write failed: " + written);
            if (written == 0) {
                if (progressGuard.timedOut(queuedOutputFrames, !paused && !stopped, System.nanoTime()))
                    throw new IOException("AudioTrack priming made no progress for 5000 ms");
                Thread.sleep(5);
                continue;
            }
            queuedOutputFrames += written;
            progressGuard.timedOut(queuedOutputFrames, true, System.nanoTime());
            maybeStartOutput(stream, output);
        }
    }

    private synchronized SpeedRequest speedSnapshot() {
        return new SpeedRequest(requestedSpeed, speedRevision);
    }

    private long applySpeed(HistoryTempoProcessor tempo, long appliedRevision) throws IOException {
        SpeedRequest request = speedSnapshot();
        if (request.revision != appliedRevision) {
            if (!tempo.setSpeed(request.percent / 100.0)) throw new IOException("History tempo speed rejected");
            return request.revision;
        }
        return appliedRevision;
    }

    private static boolean isHeader(byte[] packet) {
        if (packet.length < 8) return false;
        boolean head = packet[0] == 'O' && packet[1] == 'p' && packet[2] == 'u' && packet[3] == 's' && packet[4] == 'H' && packet[5] == 'e' && packet[6] == 'a' && packet[7] == 'd';
        boolean tags = packet[0] == 'O' && packet[1] == 'p' && packet[2] == 'u' && packet[3] == 's' && packet[4] == 'T' && packet[5] == 'a' && packet[6] == 'g' && packet[7] == 's';
        return head || tags;
    }

    private void awaitResume(long stream, HistoryPlaybackPolicy.ProgressGuard guard, long progress)
            throws InterruptedException {
        while (paused && isCurrent(stream)) {
            if (guard != null) guard.timedOut(progress, false, System.nanoTime());
            Thread.sleep(20);
        }
    }

    private boolean isCurrent(long stream) { return sequence == stream && !stopped; }

    synchronized boolean pause() {
        if (worker == null || stopped) return false;
        paused = true;
        AudioTrack current = track;
        if (current != null) try { current.pause(); } catch (Exception ignored) { }
        return true;
    }

    synchronized boolean resume() {
        if (worker == null || stopped) return false;
        paused = false;
        AudioTrack current = track;
        if (current != null && outputStarted) try { current.play(); } catch (Exception ignored) { }
        return true;
    }

    synchronized boolean setSpeed(int percent) {
        if (!HistoryPlaybackPolicy.validSpeed(percent) || worker == null || stopped) return false;
        requestedSpeed = percent;
        speedRevision++;
        return true;
    }

    void stop() {
        final Thread old;
        synchronized (this) {
            old = worker;
            if (old == null) return;
            stopped = true;
            paused = false;
            sequence++;
            AudioTrack current = track;
            if (current != null) {
                try { current.pause(); } catch (Exception ignored) { }
                try { current.flush(); } catch (Exception ignored) { }
                try { current.stop(); } catch (Exception ignored) { }
            }
        }
        old.interrupt();
        if (old != Thread.currentThread()) {
            boolean interrupted = false;
            while (old.isAlive()) {
                try { old.join(); } catch (InterruptedException e) { interrupted = true; old.interrupt(); }
            }
            if (interrupted) Thread.currentThread().interrupt();
        }
        synchronized (this) {
            if (worker == old) worker = null;
            track = null;
            outputStarted = false;
            queuedOutputFrames = 0;
            primingThresholdFrames = 0;
        }
    }

    synchronized boolean isPlaying() { return worker != null && !stopped; }
}
