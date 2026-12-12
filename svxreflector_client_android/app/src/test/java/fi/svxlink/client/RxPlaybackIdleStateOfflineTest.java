package fi.svxlink.client;

final class RxPlaybackIdleStateOfflineTest {
    private RxPlaybackIdleStateOfflineTest() {
    }

    public static void main(String[] arguments) throws Exception {
        testFirstAudioCannotBeLostBeforeWait();
        testAudioCannotBeClearedByStaleIdleRelease();
        testContinuousAudioAndGraceDeadline();
        testShortAudioDrainUsesRealAudioEnd();
        testSessionStopAndRestart();
        System.out.println("RxPlaybackIdleStateOfflineTest: OK");
    }

    private static void testFirstAudioCannotBeLostBeforeWait() throws Exception {
        RxPlaybackIdleState state = new RxPlaybackIdleState();
        state.startSession();
        long beforeWait = state.revision();
        state.onAudio(1_000_000_000L);
        check(state.awaitChange(beforeWait, 1000L),
                "audio arriving before wait satisfies its predicate");
        check(state.shouldStart(), "first audio remains armed after early notification");
    }

    private static void testAudioCannotBeClearedByStaleIdleRelease() {
        RxPlaybackIdleState state = new RxPlaybackIdleState();
        state.startSession();
        long firstAudio = 1_000_000_000L;
        state.onAudio(firstAudio);
        long releaseDecision = state.revision();
        state.onAudio(firstAudio + RxPlaybackIdleState.IDLE_GRACE_NANOS);
        check(!state.tryRelease(firstAudio + 2 * RxPlaybackIdleState.IDLE_GRACE_NANOS,
                true, true, releaseDecision), "new audio invalidates an old release decision");
        check(state.shouldStart(), "audio between release check and release is retained");
    }

    private static void testContinuousAudioAndGraceDeadline() {
        RxPlaybackIdleState state = new RxPlaybackIdleState();
        state.startSession();
        long first = 2_000_000_000L;
        state.onAudio(first);
        long second = first + RxPlaybackIdleState.IDLE_GRACE_NANOS / 2;
        state.onAudio(second);
        long revision = state.revision();
        check(!state.tryRelease(second + RxPlaybackIdleState.IDLE_GRACE_NANOS - 1,
                true, true, revision), "continuous reception restarts the grace interval");
        check(state.tryRelease(second + RxPlaybackIdleState.IDLE_GRACE_NANOS,
                true, true, revision), "idle releases once queue and track are drained");
    }

    private static void testShortAudioDrainUsesRealAudioEnd() {
        long realAudioEnd = 960L;
        long zeroPaddedTrackWriteEnd = 1920L;
        check(!RxPlaybackIdleState.hasDrainedAudio(959L, realAudioEnd),
                "short frame remains pending until its actual end is played");
        check(RxPlaybackIdleState.hasDrainedAudio(realAudioEnd, realAudioEnd),
                "short frame drains without waiting for zero-padding write end");
        check(RxPlaybackIdleState.hasDrainedAudio(zeroPaddedTrackWriteEnd, realAudioEnd),
                "bounded zero fill can advance playback beyond real audio end");
        check(RxPlaybackIdleState.hasDrainedAudio(10L, 0x1_0000_000aL),
                "playback-head wrap is handled for the real-audio endpoint");
    }

    private static void testSessionStopAndRestart() {
        RxPlaybackIdleState state = new RxPlaybackIdleState();
        state.startSession();
        state.onAudio(3_000_000_000L);
        state.stopSession();
        check(!state.shouldStart(), "session stop clears pending playback start");
        state.onAudio(4_000_000_000L);
        check(!state.shouldStart(), "late old-session callback cannot rearm stopped playback");
        state.startSession();
        check(!state.shouldStart(), "new session starts idle");
        state.onAudio(5_000_000_000L);
        check(state.shouldStart(), "new session can start on its first decoded audio");
    }

    private static void check(boolean condition, String description) {
        if (!condition) {
            throw new AssertionError(description);
        }
    }
}
