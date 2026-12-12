package fi.svxlink.client;

import android.content.Context;

import java.io.File;
import java.io.IOException;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;
import java.util.concurrent.atomic.AtomicLong;

/** Process-lifetime history service. All store, recorder, decoder and playback state is worker-owned. */
final class VoiceHistoryService implements AutoCloseable, StreamingHistoryAudioTrackPlayer.Listener {
    enum PlaybackState { STOPPED, PLAYING, PAUSED }
    interface PlaybackStateListener { void onPlaybackStateChanged(PlaybackState state, boolean outputPriority); }

    static final class Snapshot {
        final List<VoiceHistoryStore.Turn> entries;
        final String currentId, error;
        final int selectedSpeed;
        final PlaybackState playState;
        final long usedBytes, limitBytes;
        final boolean recordingEnabled;
        Snapshot(List<VoiceHistoryStore.Turn> entries, String currentId, int selectedSpeed,
                 PlaybackState playState, String error, long usedBytes, long limitBytes, boolean recordingEnabled) {
            this.entries = entries;
            this.currentId = currentId; this.selectedSpeed = selectedSpeed; this.playState = playState;
            this.error = error; this.usedBytes = usedBytes; this.limitBytes = limitBytes;
            this.recordingEnabled = recordingEnabled;
        }
    }

    private static final int PACKET_CAPACITY = 128;
    private static final long SNAPSHOT_INTERVAL_MS = 125;
    private static final int BEGIN = 1, PACKET = 2, END = 3, RENAME = 4, CLEAR = 5,
            PLAY = 6, STOP = 7, PAUSE = 8, RESUME = 9, SPEED = 10, LIVE = 11,
            OFF = 12, CLOSE = 13, NEXT = 14, QUOTA = 15;

    private static final class Event {
        final int kind;
        final byte[] packet;
        final int length;
        final String a, b;
        final long time, turnToken, recordingEpoch, playbackToken;
        final boolean flag;
        Event(int kind, byte[] packet, int length, String a, String b, long time,
              long turnToken, long recordingEpoch, long playbackToken, boolean flag) {
            this.kind = kind; this.packet = packet; this.length = length; this.a = a; this.b = b;
            this.time = time; this.turnToken = turnToken; this.recordingEpoch = recordingEpoch;
            this.playbackToken = playbackToken; this.flag = flag;
        }
        boolean isPacket() { return kind == PACKET; }
    }

    private final AppPreferences prefs;
    private final VoiceHistoryStore store;
    private final HistoryRecordingPolicy gate;
    private final HistoryPlaybackPolicy.EventQueue<Event> queue = new HistoryPlaybackPolicy.EventQueue<Event>(PACKET_CAPACITY);
    private final HistoryLiveOwner liveOwner = new HistoryLiveOwner();
    private final HistoryOutputPriority outputPriority = new HistoryOutputPriority();
    private final AtomicLong turnSequence = new AtomicLong();
    private final AtomicLong playbackSequence = new AtomicLong();
    private final AtomicLong transmitSequence = new AtomicLong();
    private final AtomicLong expectedPlayerToken = new AtomicLong(-1);
    private final AtomicLong producerTurnToken = new AtomicLong();
    private final AtomicLong producerMetadataToken = new AtomicLong();
    private final AtomicLong producerRecordingEpoch = new AtomicLong();
    private final AtomicLong producerPlaybackToken = new AtomicLong();
    private final Object recordingIngressLock = new Object();
    private final Object playbackControlLock = new Object();
    private final Thread worker;
    private final StreamingHistoryAudioTrackPlayer player;
    private volatile Snapshot snapshot;
    private volatile boolean closing;
    private volatile boolean liveRequested;
    private volatile boolean playbackMuted;
    private volatile PlaybackStateListener playbackStateListener;
    private PlaybackState lastNotifiedPlaybackState = PlaybackState.STOPPED;
    private boolean lastNotifiedOutputPriority;
    private long transmitLiveOwnerToken, transmitActivityToken;

    // The fields below are only accessed on the service worker.
    private VoiceHistoryRecorder recorder;
    private String activeId, lastRecordingId, currentId, error = "";
    private long activeTurnToken, lastTurnToken, usedBytes, publishedAt;
    private volatile long limitBytes;
    private int selectedSpeed;
    private PlaybackState playState = PlaybackState.STOPPED;
    private boolean playbackLatest, live, durationRepairChecked, playbackCompletionPending;
    private long pendingCompletionToken = -1, pendingCompletionSequence = -1;
    private List<VoiceHistoryStore.Turn> cachedEntries = Collections.emptyList();

    VoiceHistoryService(Context context) {
        prefs = new AppPreferences(context);
        store = new VoiceHistoryStore(context);
        gate = new HistoryRecordingPolicy(prefs.getHistoryRecordingEnabled());
        selectedSpeed = prefs.getHistoryPlaybackSpeedPercent();
        playbackMuted = prefs.getPlaybackMuted();
        limitBytes = (long) prefs.getHistoryLimitMb() * 1_000_000L;
        player = new StreamingHistoryAudioTrackPlayer(this);

        worker = new Thread(this::run, "voice-history-service");
        worker.setDaemon(true);
        worker.start();
    }

    Snapshot snapshot() { return snapshot; }
    void setPlaybackStateListener(PlaybackStateListener listener) { playbackStateListener = listener; }

    boolean isOutputPriority() { return outputPriority.isOwned(); }

    boolean isPlaybackMuted() { return playbackMuted; }

    void setPlaybackMuted(boolean muted) {
        playbackMuted = muted;
        prefs.savePlaybackMuted(muted);

    }

    long claimLiveOwner() {
        synchronized (playbackControlLock) {
            long token = liveOwner.claim();
            outputPriority.clearTransmitOwner();
            transmitLiveOwnerToken = 0;
            transmitActivityToken = 0;
            return token;
        }
    }

    long beginTransmitActivity(long liveOwnerToken) {
        if (!liveOwner.owns(liveOwnerToken)) return 0;
        synchronized (playbackControlLock) {
            if (!liveOwner.owns(liveOwnerToken)) return 0;
            if (transmitActivityToken != 0)
                return transmitLiveOwnerToken == liveOwnerToken ? transmitActivityToken : 0;
            long txToken = transmitSequence.incrementAndGet();
            if (!outputPriority.beginTransmit(txToken)) return 0;
            transmitLiveOwnerToken = liveOwnerToken;
            transmitActivityToken = txToken;
            long playbackToken = playbackSequence.incrementAndGet();
            producerPlaybackToken.set(playbackToken);
            expectedPlayerToken.set(-1);
            player.stop();
            offerControl(new Event(STOP, null, 0, null, null, 0, 0, 0, playbackToken, false));
            return txToken;
        }
    }

    boolean endTransmitActivity(long liveOwnerToken, long txToken) {
        if (!liveOwner.owns(liveOwnerToken) || txToken <= 0) return false;
        synchronized (playbackControlLock) {
            if (!liveOwner.owns(liveOwnerToken) ||
                    transmitLiveOwnerToken != liveOwnerToken || transmitActivityToken != txToken ||
                    !outputPriority.endTransmit(txToken)) return false;
            transmitLiveOwnerToken = 0;
            transmitActivityToken = 0;
            return true;
        }
    }

    long begin(String direction, long wallMillis, String endpoint) {
        synchronized (recordingIngressLock) {
            long token = turnSequence.incrementAndGet();
            producerTurnToken.set(token);
            producerMetadataToken.set(token);
            long epoch = gate.epoch();
            offerControl(new Event(BEGIN, null, 0, direction, endpoint, wallMillis, token, epoch, 0, false));
            return token;
        }
    }

    void append(byte[] opus, int length) { append(opus, length, producerTurnToken.get()); }

    void append(byte[] opus, int length, long turnToken) {
        if (opus == null || length < 1 || length > opus.length || length > 4000 || turnToken <= 0) return;
        synchronized (recordingIngressLock) {
            long epoch = gate.epoch();
            if (turnToken != producerTurnToken.get() || !gate.mayWrite(epoch)) return;
            Event event = new Event(PACKET, java.util.Arrays.copyOf(opus, length), length, null, null,
                    0, turnToken, epoch, 0, false);
            if (!queue.offer(event, true)) updateErrorFromCaller("History recording queue full; packet omitted");
        }
    }

    void end(boolean interrupted) { end(interrupted, producerTurnToken.get()); }

    void end(boolean interrupted, long turnToken) {
        synchronized (recordingIngressLock) {
            if (turnToken <= 0) return;
            if (producerTurnToken.compareAndSet(turnToken, 0)) {
                offerControl(new Event(END, null, 0, null, null, 0, turnToken, gate.epoch(), 0, interrupted));
            }
        }
    }

    void renameUnknown(String callsign, String endpoint) { renameUnknown(callsign, endpoint, producerMetadataToken.get()); }

    void renameUnknown(String callsign, String endpoint, long turnToken) {
        synchronized (recordingIngressLock) {
            if (turnToken <= 0) return;
            offerControl(new Event(RENAME, null, 0, callsign, endpoint, 0, turnToken, gate.epoch(), 0, false));
        }
    }

    void setRecordingEnabled(boolean enabled) {
        synchronized (recordingIngressLock) {
            boolean disabling = gate.setEnabled(enabled);
            prefs.saveHistoryRecordingEnabled(enabled);
            if (disabling) {
                producerTurnToken.set(0);
                queue.removePackets();
                offerControl(new Event(OFF, null, 0, null, null, 0, producerTurnToken.get(), gate.epoch(), 0, false));
            }
        }
    }

    void setLimitMegabytes(int mb) {
        int bounded = Math.max(10, Math.min(2000, mb));
        prefs.saveHistoryLimitMb(bounded);
        limitBytes = (long) bounded * 1_000_000L;
        offerControl(new Event(QUOTA, null, 0, null, null, 0, 0, gate.epoch(), 0, false));
    }

    void setPlaybackSpeed(int percent) {
        if (!HistoryPlaybackPolicy.validSpeed(percent)) return;
        offerControl(new Event(SPEED, null, 0, null, null, percent, 0, 0, 0, false));
    }

    void play(String id) {
        synchronized (playbackControlLock) {
            if (outputPriority.isTransmitting()) return;
            long token = playbackSequence.incrementAndGet();
            if (outputPriority.requestPlayback(token))
                offerControl(new Event(PLAY, null, 0, id, null, 0, 0, 0, token, false));
        }
    }
    void playLatest() {
        synchronized (playbackControlLock) {
            if (outputPriority.isTransmitting()) return;
            long token = playbackSequence.incrementAndGet();
            if (outputPriority.requestPlayback(token))
                offerControl(new Event(PLAY, null, 0, "", null, 0, 0, 0, token, true));
        }
    }
    void pause() {
        synchronized (playbackControlLock) {
            offerControl(new Event(PAUSE, null, 0, null, null, 0, 0, 0, playbackSequence.get(), false));
        }
    }
    void resume() {
        synchronized (playbackControlLock) {
            long token = playbackSequence.get();
            if (outputPriority.canResume(token))
                offerControl(new Event(RESUME, null, 0, null, null, 0, 0, 0, token, false));
        }
    }

    void stopPlayback() {
        long token = playbackSequence.incrementAndGet();
        producerPlaybackToken.set(token);
        expectedPlayerToken.set(-1);
        outputPriority.cancelPlaybackRequests();
        synchronized (playbackControlLock) { player.stop(); }
        offerControl(new Event(STOP, null, 0, null, null, 0, 0, 0, token, false));
    }

    void setLiveActivity(long ownerToken, boolean active) {
        if (!liveOwner.owns(ownerToken)) return;
        liveRequested = active;
        offerControl(new Event(LIVE, null, 0, null, null, 0, ownerToken, 0, playbackSequence.get(), active));
    }

    void clear() {
        long token = playbackSequence.incrementAndGet();
        producerPlaybackToken.set(token);
        expectedPlayerToken.set(-1);
        outputPriority.cancelPlaybackRequests();
        synchronized (playbackControlLock) { player.stop(); }
        synchronized (recordingIngressLock) {
            producerTurnToken.set(0);
            offerControl(new Event(CLEAR, null, 0, null, null, 0, turnSequence.incrementAndGet(), gate.epoch(), token, false));
        }
    }

    private void offerControl(Event event) {
        if (!closing) queue.offer(event, false);
    }

    private void updateErrorFromCaller(String message) {
        Event errorEvent = new Event(SPEED, null, 0, null, message, 0, 0, 0, 0, false);
        offerControl(errorEvent);
    }

    private void run() {
        try {
            store.recoverParts();
            refreshIndexAndBytes();
            publish();
            while (!closing) {
                Event event = queue.take();
                try {
                    process(event);
                } catch (Throwable failure) {
                    error = failure.getMessage() == null ? failure.getClass().getSimpleName() : failure.getMessage();
                    if (event.isPacket() && recorder != null) finishRecorder(true);
                    publish();
                }
                if (event.isPacket()) publishAtInterval();
            }
        } catch (InterruptedException ignored) {
            Thread.currentThread().interrupt();
        } finally {
            clearPendingCompletion();
            finishRecorder(true);
            player.stop();
            store.close();
        }
    }

    private void process(Event event) throws IOException {
        switch (event.kind) {
            case BEGIN:
                if (recorder != null) finishRecorder(true);
                if (event.turnToken <= 0 || !gate.mayWrite(event.recordingEpoch)) break;
                activeTurnToken = event.turnToken;
                recorder = new VoiceHistoryRecorder(store, gate, event.a, event.time, limitBytes, "SvxReflector Android");
                recorder.updateMetadata(null, event.b);
                activeId = recorder.id();
                usedBytes += new File(store.directory(), activeId + ".opus.part").length();
                break;
            case PACKET:
                if (recorder != null && event.turnToken == activeTurnToken && gate.mayWrite(event.recordingEpoch)) {
                    int samples = HistoryOpusDecoder.packetSamples(event.packet, 0, event.length);
                    long newUsedBytes = recorder.packet(event.packet, event.length, samples, usedBytes);
                    if (newUsedBytes < 0) finishRecorder(true);
                    else usedBytes = newUsedBytes;
                }
                break;
            case END:
                if (recorder != null && event.turnToken == activeTurnToken) finishRecorder(event.flag);
                break;
            case RENAME:
                if (recorder != null && event.turnToken == activeTurnToken && "Unknown".equalsIgnoreCase(currentCallsign())) {
                    recorder.updateMetadata(event.a, event.b);
                } else if (event.turnToken == lastTurnToken && lastRecordingId != null) {
                    List<VoiceHistoryStore.Turn> turns = store.entries();
                    for (int i = 0; i < turns.size(); i++) {
                        VoiceHistoryStore.Turn turn = turns.get(i);
                        if (turn.id.equals(lastRecordingId) && "Unknown".equalsIgnoreCase(turn.callsign) &&
                                event.a != null && !event.a.trim().isEmpty()) {
                            String endpoint = event.b == null || event.b.trim().isEmpty() ? turn.endpoint : event.b;
                            store.updateMetadata(turn.id, event.a, endpoint);
                            ArrayList<VoiceHistoryStore.Turn> updated = new ArrayList<>(cachedEntries);
                            for (int j = 0; j < updated.size(); j++) if (updated.get(j).id.equals(turn.id)) {
                                updated.set(j, new VoiceHistoryStore.Turn(turn.id, event.a, endpoint, turn.path,
                                        turn.direction, turn.timestamp, turn.duration, turn.bytes, turn.interrupted));
                                cachedEntries = Collections.unmodifiableList(updated);
                                break;
                            }
                            break;
                        }
                    }
                }
                break;
            case OFF:
                if (recorder != null) finishRecorder(true);
                break;
            case CLEAR:
                stopOnWorker();
                abortRecorder();
                store.deleteAll();
                lastRecordingId = null; lastTurnToken = 0; currentId = null; error = "";
                refreshIndexAndBytes();
                break;
            case QUOTA:
                limitBytes = (long) prefs.getHistoryLimitMb() * 1_000_000L;
                if (recorder != null) {
                    try { recorder.setQuota(limitBytes); }
                    catch (IOException e) { finishRecorder(true); error = e.getMessage(); }
                }
                store.makeRoom(0, limitBytes);
                refreshIndexAndBytes();
                break;
            case PLAY:
                if (event.playbackToken == playbackSequence.get()) startPlayback(event.a, event.flag, event.playbackToken);
                break;
            case NEXT:
                handlePlaybackTerminal(event);
                break;
            case STOP:
                if (event.playbackToken == playbackSequence.get()) stopOnWorker();
                break;
            case PAUSE:
                synchronized (playbackControlLock) {
                    if (event.playbackToken == playbackSequence.get() &&
                            !outputPriority.isTransmitting() && playState == PlaybackState.PLAYING && player.pause())
                        playState = PlaybackState.PAUSED;
                }
                break;
            case RESUME:
                synchronized (playbackControlLock) {
                    if (event.playbackToken == playbackSequence.get() &&
                            outputPriority.canResume(event.playbackToken) && playState == PlaybackState.PAUSED) {
                        if (HistoryPlaybackPolicy.resumePendingCompletion(playbackCompletionPending,
                                playState == PlaybackState.PAUSED, outputPriority.isTransmitting(),
                                pendingCompletionToken, expectedPlayerToken.get(),
                                pendingCompletionSequence, playbackSequence.get())) {
                            long completedToken = pendingCompletionToken;
                            clearPendingCompletion();
                            playState = PlaybackState.PLAYING;
                            playNext(completedToken);
                        } else if (!playbackCompletionPending && player.setSpeed(playbackLatest ? 100 : selectedSpeed) && player.resume()) {
                            playState = PlaybackState.PLAYING;
                        }
                    }
                }
                break;
            case SPEED:
                if (event.b != null) {
                    if (event.playbackToken == 0 ||
                            (event.playbackToken == expectedPlayerToken.get() && event.playbackToken == playbackSequence.get()))
                        error = event.b;
                } else {
                    selectedSpeed = (int) event.time;
                    prefs.saveHistoryPlaybackSpeedPercent(selectedSpeed);
                    if ((playState == PlaybackState.PLAYING || playState == PlaybackState.PAUSED) &&
                            !playbackLatest && !playbackCompletionPending && !player.setSpeed(selectedSpeed))
                        error = "Could not change history playback speed";
                }
                break;
            case LIVE:
                if (liveOwner.owns(event.turnToken)) live = event.flag;
                break;
            case CLOSE:
                clearPendingCompletion();
                closing = true;
                break;
        }
        if (event.kind != PACKET) publish();
    }

    private String currentCallsign() {
        if (recorder == null) return "";
        return recorder.isUnknown() ? "Unknown" : "Known";
    }

    private void startPlayback(String id, boolean latest, long token) {
        synchronized (playbackControlLock) {
            if (token != playbackSequence.get() || !outputPriority.beginPlayback(token)) return;
            clearPendingCompletion();
            expectedPlayerToken.set(-1);
            player.stop();
            playState = PlaybackState.STOPPED;
            List<VoiceHistoryStore.Turn> entries = cachedEntries;
            VoiceHistoryStore.Turn target = null;
            if (latest) { if (!entries.isEmpty()) target = entries.get(entries.size() - 1); }
            else for (VoiceHistoryStore.Turn turn : entries) if (turn.id.equals(id)) { target = turn; break; }
            if (target == null) { outputPriority.cancelPlaybackRequest(token); return; }
            File file = store.playbackFile(target);
            if (file == null) { outputPriority.cancelPlaybackRequest(token); error = "History file is unavailable"; return; }
            currentId = target.id;
            playbackLatest = latest;
            playState = PlaybackState.PLAYING;
            expectedPlayerToken.set(token);
            if (latest) player.play(file, 100, token);
            else player.play(file, selectedSpeed, token);
        }
    }

    private void handlePlaybackTerminal(Event event) {
        long currentSequence = playbackSequence.get();
        int disposition = HistoryPlaybackPolicy.terminalDisposition(event.flag, event.b != null,
                playState == PlaybackState.PAUSED, playState == PlaybackState.STOPPED,
                outputPriority.isTransmitting(), closing, event.playbackToken, expectedPlayerToken.get(),
                event.time, currentSequence);
        if (disposition == HistoryPlaybackPolicy.TERMINAL_STOP_ERROR) {
            clearPendingCompletion();
            error = event.b == null || event.b.isEmpty() ? "History playback ended unexpectedly" : event.b;
            stopOnWorker();
        } else if (disposition == HistoryPlaybackPolicy.TERMINAL_DEFER) {
            playbackCompletionPending = true;
            pendingCompletionToken = event.playbackToken;
            pendingCompletionSequence = event.time;
        } else if (disposition == HistoryPlaybackPolicy.TERMINAL_ADVANCE) {
            playNext(event.playbackToken);
        }
    }

    private void clearPendingCompletion() {
        playbackCompletionPending = false;
        pendingCompletionToken = -1;
        pendingCompletionSequence = -1;
    }

    private void playNext(long token) {
        for (int i = 0; i < cachedEntries.size(); i++) if (cachedEntries.get(i).id.equals(currentId)) {
            if (i + 1 < cachedEntries.size()) startPlayback(cachedEntries.get(i + 1).id, false, token);
            else stopOnWorker();
            return;
        }
        stopOnWorker();
    }

    private void stopOnWorker() {
        clearPendingCompletion();
        long stoppedToken = expectedPlayerToken.getAndSet(-1);
        player.stop();
        playState = PlaybackState.STOPPED;
        if (stoppedToken > 0) outputPriority.stopActivePlayback(stoppedToken);
        else outputPriority.publishPlaybackState(PlaybackState.STOPPED, -1);
        // Preserve selection so Play on the selected entry restarts from its beginning.
    }

    private void finishRecorder(boolean interrupted) {
        if (recorder == null) return;
        VoiceHistoryRecorder ending = recorder;
        String id = activeId;
        try {
            ending.finish(null, null, interrupted);
            if (ending.durationMillis() > 0) { lastRecordingId = id; lastTurnToken = activeTurnToken; }
        } catch (IOException | RuntimeException e) {
            error = e.getMessage() == null ? "History finalization failed" : e.getMessage();
            try { ending.abort(); } catch (IOException ignored) { }
        }
        recorder = null; activeId = null; activeTurnToken = 0;
        refreshIndexAndBytes();
    }

    private void abortRecorder() {
        if (recorder != null) try { recorder.abort(); } catch (IOException ignored) { }
        recorder = null; activeId = null; activeTurnToken = 0;
        refreshIndexAndBytes();
    }

    private void refreshIndexAndBytes() {
        cachedEntries = store.entries();
        if (!durationRepairChecked) {
            durationRepairChecked = true;
            for (int i = 0; i < cachedEntries.size(); i++) {
                VoiceHistoryStore.Turn turn = cachedEntries.get(i);
                File file = store.playbackFile(turn);
                if (file == null) continue;
                long duration = HistoryDuration.repairedMillis(file, turn.duration);
                if (duration > 0 && duration != turn.duration) {
                    store.updateDuration(turn.id, duration);
                    cachedEntries.set(i, new VoiceHistoryStore.Turn(turn.id, turn.callsign, turn.endpoint,
                            turn.path, turn.direction, turn.timestamp, duration, turn.bytes, turn.interrupted));
                }
            }
        }
        cachedEntries = Collections.unmodifiableList(new ArrayList<VoiceHistoryStore.Turn>(cachedEntries));
        usedBytes = store.totalBytes();
    }

    private void publishAtInterval() {
        long now = android.os.SystemClock.uptimeMillis();
        if (now - publishedAt >= SNAPSHOT_INTERVAL_MS) publish();
    }

    private void publish() {
        snapshot = new Snapshot(cachedEntries, currentId, selectedSpeed, playState, error, usedBytes, limitBytes, gate.enabled());
        outputPriority.publishPlaybackState(playState, expectedPlayerToken.get());
        boolean priority = outputPriority.isOwned();
        if (playState != lastNotifiedPlaybackState || priority != lastNotifiedOutputPriority) {
            lastNotifiedPlaybackState = playState;
            lastNotifiedOutputPriority = priority;
            PlaybackStateListener listener = playbackStateListener;
            if (listener != null) listener.onPlaybackStateChanged(playState, priority);
        }
        publishedAt = android.os.SystemClock.uptimeMillis();
    }

    @Override public void onEnded(long token, boolean natural, String message) {
        offerControl(new Event(NEXT, null, 0, null, message, token, 0, 0, token, natural));
    }

    @Override public void close() {
        if (closing) return;
        long token = playbackSequence.incrementAndGet();
        producerPlaybackToken.set(token);
        outputPriority.cancelPlaybackRequests();
        offerControl(new Event(CLOSE, null, 0, null, null, 0, 0, 0, token, false));
        closing = true;
        queue.signal();
        synchronized (playbackControlLock) { player.stop(); }
        worker.interrupt();
        if (worker != Thread.currentThread()) {
            boolean interrupted = false;
            while (worker.isAlive()) {
                try { worker.join(); } catch (InterruptedException e) { interrupted = true; }
            }
            if (interrupted) Thread.currentThread().interrupt();
        }
    }
}
