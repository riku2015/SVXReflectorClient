package fi.svxlink.client;

public final class TxTimerWarningOfflineTest {
    private static final long SECOND = 1_000_000_000L;

    private static void check(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }

    public static void main(String[] args) {
        // The cue positions match the macOS policy.
        check(TxTimerWarning.WINDOW_SECONDS == 10, "warning window is 10 s");
        check(TxTimerWarning.INTERVAL_SECONDS == 2, "warning interval is 2 s");
        check(TxTimerWarning.CUE_SECONDS.length == 5, "five cue positions");
        check(TxTimerWarning.CUE_SECONDS[0] == 10, "first cue at 10 s");
        check(TxTimerWarning.CUE_SECONDS[1] == 8, "second cue at 8 s");
        check(TxTimerWarning.CUE_SECONDS[2] == 6, "third cue at 6 s");
        check(TxTimerWarning.CUE_SECONDS[3] == 4, "fourth cue at 4 s");
        check(TxTimerWarning.CUE_SECONDS[4] == 2, "fifth cue at 2 s");

        TxTimerWarning warning = new TxTimerWarning();
        check(!warning.isActive(), "warning is idle by default");
        check(warning.poll(0L) == 0, "idle warning does not cue");
        warning.updateDeadline(0L, 10 * SECOND);
        check(!warning.isActive(), "update before start keeps warning idle");
        check(warning.poll(9 * SECOND) == 0, "inactive warning stays silent");
        warning.reset();
        check(warning.poll(0L) == 0, "reset warning stays silent");

        // The 61 s hold limit cues at 10, 8, 6, 4 and 2 seconds before the
        // exact monotonic deadline.
        long start = 0L;
        warning.start(start, start + 61 * SECOND);
        check(warning.isActive(), "warning is active after start");
        check(warning.poll(start) == 0, "no cue at the TX start");
        check(warning.poll(start + 50 * SECOND) == 0, "no cue before the window");
        check(warning.poll(start + 50 * SECOND + 999_000_000L) == 0,
                "no cue just before 10 s remaining");
        check(warning.poll(start + 51 * SECOND) == 10, "cue at 10 s remaining");
        check(warning.poll(start + 51 * SECOND + 1_000_000L) == 0,
                "a cue is not repeated by the next poll");
        check(warning.poll(start + 53 * SECOND) == 8, "cue at 8 s remaining");
        check(warning.poll(start + 55 * SECOND) == 6, "cue at 6 s remaining");
        check(warning.poll(start + 57 * SECOND) == 4, "cue at 4 s remaining");
        check(warning.poll(start + 59 * SECOND) == 2, "cue at 2 s remaining");
        check(warning.poll(start + 60 * SECOND) == 0, "no cue at the deadline minus 1");
        check(warning.poll(start + 61 * SECOND) == 0, "no cue at the deadline");

        // A delayed loop reports one cue only, even when several positions have
        // already been crossed.
        warning.reset();
        warning.start(start, start + 61 * SECOND);
        check(warning.poll(start + 60 * SECOND) == 2,
                "a delayed poll reports a single cue");
        check(warning.poll(start + 60 * SECOND) == 0, "crossed cues are not replayed");
        check(warning.poll(start + 60 * SECOND + 500_000_000L) == 0,
                "no backlog after a delayed poll");

        // Reset on interruption/end prevents a stale cue from a later poll.
        warning.reset();
        warning.start(start, start + 61 * SECOND);
        check(warning.poll(start + 51 * SECOND) == 10, "cue before reset");
        warning.reset();
        check(!warning.isActive(), "reset deactivates the warning");
        check(warning.poll(start + 59 * SECOND) == 0, "reset suppresses stale cues");

        // A 10 s limit does not cue at its start; the remaining positions still
        // follow the two-second spacing.
        warning.reset();
        warning.start(start, start + 10 * SECOND);
        check(warning.poll(start) == 0, "10 s limit does not cue at start");
        check(warning.poll(start + 2 * SECOND) == 8, "10 s limit cues at 8 s");
        check(warning.poll(start + 4 * SECOND) == 6, "10 s limit cues at 6 s");
        check(warning.poll(start + 6 * SECOND) == 4, "10 s limit cues at 4 s");
        check(warning.poll(start + 8 * SECOND) == 2, "10 s limit cues at 2 s");

        // Shorter limits only cue for positions strictly inside the limit.
        warning.reset();
        warning.start(start, start + 6 * SECOND);
        check(warning.poll(start) == 0, "6 s limit does not cue at start");
        check(warning.poll(start + 1 * SECOND) == 0, "6 s limit is silent at 1 s");
        check(warning.poll(start + 2 * SECOND) == 4, "6 s limit cues at 4 s");
        check(warning.poll(start + 4 * SECOND) == 2, "6 s limit cues at 2 s");

        warning.reset();
        warning.start(start, start + 2 * SECOND);
        check(warning.poll(start) == 0, "2 s limit does not cue at start");
        check(warning.poll(start + 1 * SECOND) == 0, "2 s limit is silent at 1 s");
        check(warning.poll(start + 2 * SECOND) == 0, "2 s limit never cues");

        warning.reset();
        warning.start(start, start + 1 * SECOND);
        check(warning.poll(start) == 0, "1 s limit does not cue at start");
        check(warning.poll(start + 1 * SECOND) == 0, "1 s limit never cues");

        // An 11 s limit cues at 10 seconds before the deadline, i.e. one second
        // after the start.
        warning.reset();
        warning.start(start, start + 11 * SECOND);
        check(warning.poll(start) == 0, "no cue at start of an 11 s limit");
        check(warning.poll(start + 1 * SECOND) == 10, "11 s limit cues at 10 s");
        check(warning.poll(start + 3 * SECOND) == 8, "11 s limit cues at 8 s");

        // Shortening the deadline mid-cycle keeps emitted positions suppressed
        // and skips over cue positions that were crossed by the change.
        warning.reset();
        warning.start(start, start + 61 * SECOND);
        check(warning.poll(start + 51 * SECOND) == 10, "cue before deadline change");
        warning.updateDeadline(start, start + 58 * SECOND);
        check(warning.poll(start + 52 * SECOND) == 6,
                "shortened deadline reports the newly crossed cue once");
        check(warning.poll(start + 53 * SECOND) == 0, "shortened deadline skips");
        check(warning.poll(start + 55 * SECOND) == 4, "shortened deadline cues at 4 s");
        check(warning.poll(start + 57 * SECOND) == 2, "shortened deadline cues at 2 s");

        // A limit change from another start instant is ignored.
        warning.reset();
        warning.start(start, start + 61 * SECOND);
        warning.updateDeadline(start + 5 * SECOND, start + 10 * SECOND);
        check(warning.poll(start + 59 * SECOND) == 2,
                "a mismatched start does not move the deadline");

        // Re-arming for a 10 s limit excludes the 10 s position even when the
        // new deadline is still in the future.
        warning.reset();
        warning.start(start, start + 61 * SECOND);
        check(warning.poll(start + 1 * SECOND) == 0, "no cue at the start");
        warning.updateDeadline(start, start + 10 * SECOND);
        check(warning.poll(start + 1 * SECOND) == 0,
                "10 s prefill excludes the 10 s position");
        check(warning.poll(start + 2 * SECOND) == 8, "re-armed limit cues at 8 s");

        // The deadline accessors expose the same deadline the warning uses.
        TxSafetyTimer timer = new TxSafetyTimer();
        long timerStart = 100 * SECOND;
        timer.start(timerStart, 60, 61, true);
        check(timer.startedAtNanos() == timerStart, "safety timer start is exposed");
        check(timer.deadlineNanos() == timerStart + 60 * SECOND,
                "lock-mode deadline is exposed");
        timer.stop();
        check(timer.deadlineNanos() == 0L, "stopped timer has no deadline");

        System.out.println("TxTimerWarningOfflineTest: PASS");
    }
}