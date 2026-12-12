package fi.svxlink.client;

public final class LocalPttCueOfflineTest {
    private static void check(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }

    public static void main(String[] args) {
        // A normal cue may start and continue.
        LocalPttCue normal = new LocalPttCue();
        check(!normal.isCancelled(), "a new cue is not cancelled");
        check(normal.claim(), "an uncancelled cue may start");
        check(normal.keepSounding(), "an uncancelled cue keeps sounding");

        // A delayed worker: TX ends before the worker thread starts. The cue
        // must not start after cancellation, even though it was requested.
        LocalPttCue delayed = new LocalPttCue();
        check(delayed.cancel(), "the first cancel changes the state");
        check(!delayed.cancel(), "a repeated cancel is idempotent");
        check(delayed.isCancelled(), "a cancelled cue reports cancellation");
        check(!delayed.claim(), "a delayed worker may not start a cancelled cue");
        check(!delayed.keepSounding(), "a cancelled cue may not keep sounding");

        // A cue that already claimed the start but is still preparing the
        // track (the window where the worker is slow) must not play either.
        LocalPttCue preparing = new LocalPttCue();
        check(preparing.claim(), "the worker claims the cue before preparing");
        preparing.cancel();
        check(!preparing.claim(), "a cancelled cue stops before the track plays");

        // A cue that is already sounding stops at the next short wait step.
        LocalPttCue sounding = new LocalPttCue();
        check(sounding.claim(), "the sounding cue was claimed");
        check(sounding.keepSounding(), "the sounding cue is active");
        sounding.cancel();
        check(!sounding.keepSounding(), "the sounding cue stops after cancellation");

        // The token is independent per cue: cancelling one does not affect a
        // new cue requested by a later timer position.
        LocalPttCue next = new LocalPttCue();
        check(next.claim(), "a new cue is independent from a cancelled one");

        System.out.println("LocalPttCueOfflineTest: PASS");
    }
}