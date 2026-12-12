package fi.svxlink.client;

/** Fake playback-head and production-queue tests; no AudioTrack or native Opus runtime. */
public final class HistoryPlaybackPolicyOfflineTest {
    private static void require(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }

    private static final class FixedCapacitySink {
        final int capacityFrames;
        int queuedFrames;
        boolean playing;
        FixedCapacitySink(int capacityFrames) { this.capacityFrames = capacityFrames; }
        int writeRequest(int request, int threshold) {
            int bounded = HistoryPlaybackPolicy.writeRequestBeforePrimed(
                    request, queuedFrames, threshold, playing);
            require(bounded <= capacityFrames - queuedFrames,
                    "production request policy must fit a fixed-capacity sink");
            queuedFrames += bounded;
            if (HistoryPlaybackPolicy.shouldStartOutput(queuedFrames, threshold)) playing = true;
            return bounded;
        }
    }

    public static void main(String[] args) throws Exception {
        require(HistoryPlaybackPolicy.effectiveSpeed(200, true) == 100, "latest remains 1x");
        require(HistoryPlaybackPolicy.effectiveSpeed(150, false) == 150, "selected speed");
        require(!HistoryPlaybackPolicy.validSpeed(125), "reject unsupported speed");
        for (int head = 0; head < 1920; head += 120) require(!HistoryPlaybackPolicy.eosConsumed(head, 1920), "not consumed before EOS");
        require(HistoryPlaybackPolicy.eosConsumed(1920, 1920), "EOS consumed");
        require(!HistoryPlaybackPolicy.shouldStartOutput(1, 8192), "positive write below threshold does not start output");
        require(HistoryPlaybackPolicy.shouldStartOutput(8192, 8192), "output starts at priming threshold");
        require(HistoryPlaybackPolicy.eosWithoutOutput(true, 0), "empty valid EOS completes naturally");
        require(!HistoryPlaybackPolicy.eosWithoutOutput(false, 0), "non-EOS empty output is not natural");
        require(!HistoryPlaybackPolicy.eosWithoutOutput(true, 1), "short audio must drain output");
        final int threshold = 8192;
        final int realShortFrames = 480;
        int queuedOutputFrames = realShortFrames;
        int head = 0;
        boolean playing = HistoryPlaybackPolicy.shouldStartOutput(queuedOutputFrames, threshold);
        require(!playing && head == 0, "fake head cannot advance before priming threshold");
        int padding = HistoryPlaybackPolicy.primingPaddingFrames(queuedOutputFrames, threshold);
        require(padding == threshold - realShortFrames, "bounded local zero padding fills start threshold");
        queuedOutputFrames += padding;
        playing = HistoryPlaybackPolicy.shouldStartOutput(queuedOutputFrames, threshold);
        require(playing, "output starts once short stream is primed");
        if (playing) head = queuedOutputFrames;
        require(head == threshold, "fake output drains real audio and priming zeros");
        require(HistoryPlaybackPolicy.eosRealFrameTarget(realShortFrames) == realShortFrames,
                "EOS target excludes synthetic priming frames");
        require(realShortFrames == 480, "priming does not alter real-audio duration target");

        FixedCapacitySink sink = new FixedCapacitySink(threshold);
        int realWritten = 0;
        for (int i = 0; i < 9; ++i) {
            int remaining = 960;
            while (remaining > 0) {
                int accepted = sink.writeRequest(remaining, threshold);
                require(accepted > 0, "fixed-capacity fake never blocks before priming");
                remaining -= accepted;
                realWritten += accepted;
                if (sink.playing) sink.queuedFrames = Math.max(0, sink.queuedFrames - 960);
            }
        }
        require(sink.playing, "fixed-capacity fake starts when priming threshold is reached");
        require(realWritten == 8640, "fixed-capacity fake writes all real frames");
        HistoryPlaybackPolicy.ProgressGuard guard = new HistoryPlaybackPolicy.ProgressGuard();
        require(!guard.timedOut(0, true, 0), "initial output grace");
        require(!guard.timedOut(0, true, 4_999_000_000L), "under stall threshold");
        require(guard.timedOut(0, true, 5_000_000_000L), "stalled output timeout");
        require(!guard.timedOut(1, true, 20_000_000_000L), "ongoing progress may exceed five seconds");
        require(!guard.timedOut(1, false, 40_000_000_000L), "pause suspends timeout");
        require(!guard.timedOut(1, true, 100_000_000_000L), "resume restarts timeout window");
        require(guard.timedOut(1, true, 105_000_000_000L), "stalled after resumed interval");
        int deferred = HistoryPlaybackPolicy.terminalDisposition(true, false, true, false,
                false, false, 7, 7, 7, 7);
        require(deferred == HistoryPlaybackPolicy.TERMINAL_DEFER, "natural EOS while paused is deferred");
        require(HistoryPlaybackPolicy.resumePendingCompletion(true, true, false, 7, 7, 7, 7),
                "deferred EOS is handled on Resume without resuming the ended player");
        require(HistoryPlaybackPolicy.terminalDisposition(true, false, false, false,
                false, false, 7, 7, 7, 7) == HistoryPlaybackPolicy.TERMINAL_ADVANCE,
                "natural EOS advances normally");
        require(HistoryPlaybackPolicy.terminalDisposition(false, true, true, false,
                false, false, 7, 7, 7, 7) == HistoryPlaybackPolicy.TERMINAL_STOP_ERROR,
                "error while paused stops rather than deferring or advancing");
        require(HistoryPlaybackPolicy.terminalDisposition(false, true, false, false,
                false, false, 6, 7, 6, 7) == HistoryPlaybackPolicy.TERMINAL_IGNORE,
                "late error from old player token is ignored");
        require(HistoryPlaybackPolicy.terminalDisposition(true, false, false, false,
                false, false, 7, 7, 6, 7) == HistoryPlaybackPolicy.TERMINAL_IGNORE,
                "terminal event from old playback sequence is ignored");
        require(HistoryPlaybackPolicy.terminalDisposition(true, false, false, false,
                false, true, 7, 7, 7, 7) == HistoryPlaybackPolicy.TERMINAL_IGNORE,
                "cancelled terminal callback is ignored");
        require(HistoryPlaybackPolicy.terminalDisposition(true, false, false, false,
                true, false, 7, 7, 7, 7) == HistoryPlaybackPolicy.TERMINAL_IGNORE,
                "live terminal callback is ignored");
        require(!HistoryPlaybackPolicy.resumePendingCompletion(true, true, false, 6, 7, 6, 7),
                "stale deferred completion cannot resume");

        HistoryPlaybackPolicy.HeadCounter counter = new HistoryPlaybackPolicy.HeadCounter();
        require(counter.update(0xfffffff0) == 0xfffffff0L, "head before wrap");
        require(counter.update(0x10) == 0x100000010L, "head wrap");
        long firstTurnFrames = 960;
        long secondTurnFrames = 1920;
        require(HistoryPlaybackPolicy.eosConsumed(0, firstTurnFrames) == false, "fresh player starts at zero");
        HistoryPlaybackPolicy.HeadCounter second = new HistoryPlaybackPolicy.HeadCounter();
        require(!HistoryPlaybackPolicy.eosConsumed(second.update(0), secondTurnFrames), "second stream does not inherit prior count");
        require(HistoryPlaybackPolicy.eosConsumed(second.update((int) secondTurnFrames), secondTurnFrames), "second stream reaches its own EOS");

        HistoryPlaybackPolicy.EventQueue<String> queue = new HistoryPlaybackPolicy.EventQueue<String>(1);
        require(queue.offer("packet-a", true), "first packet accepted");
        require(!queue.offer("packet-b", true), "bounded data queue rejects overflow");
        require(queue.offer("END", false), "control accepted while packet queue is full");
        queue.removePackets();
        require("END".equals(queue.take()), "OFF removes data without discarding control");
        require(queue.offer("old-begin", false), "old begin queued");
        require(queue.offer("new-begin", false), "new begin is never lost");
        require("old-begin".equals(queue.take()) && "new-begin".equals(queue.take()), "control FIFO order");
        System.out.println("HistoryPlaybackPolicyOfflineTest: PASS");
    }
}
