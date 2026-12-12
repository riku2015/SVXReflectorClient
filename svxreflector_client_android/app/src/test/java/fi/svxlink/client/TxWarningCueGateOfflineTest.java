package fi.svxlink.client;

public final class TxWarningCueGateOfflineTest {
    private static void check(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }

    public static void main(String[] args) {
        TxWarningCueGate gate = new TxWarningCueGate();

        // No cue may be claimed outside an active allowed TX window.
        check(gate.claim() == null, "an idle gate does not produce a cue");
        check(gate.disarm() == null, "disarming an idle gate returns no cue");

        // Normal TX: allow, cue, then disarm returns the same cue.
        gate.allow();
        LocalPttCue cue = gate.claim();
        check(cue != null, "an allowed gate produces a cue");
        check(gate.disarm() == cue, "disarm returns the current cue for cancellation");
        check(gate.claim() == null, "a disarmed gate produces no new cue");
        check(gate.disarm() == null, "a second disarm returns no cue");

        // Delayed-worker race: the worker claims after TX stopped. The gate must
        // not hand out a cue, so a late thread cannot start sounding.
        gate.allow();
        LocalPttCue first = gate.claim();
        check(first != null, "the first cue is claimed");
        LocalPttCue detached = gate.disarm();
        check(detached == first, "the claimed cue is detached on TX end");
        detached.cancel();
        check(gate.claim() == null, "a delayed worker gets no cue after TX ended");
        check(first.isCancelled(), "the detached cue is cancelled");

        // A later TX re-allows cues and does not inherit the cancelled token.
        gate.allow();
        LocalPttCue second = gate.claim();
        check(second != null, "a new TX may claim a new cue");
        check(second != first, "the new cue is a fresh token");
        check(!second.isCancelled(), "the new cue is not cancelled by the old TX");
        gate.disarm();

        System.out.println("TxWarningCueGateOfflineTest: PASS");
    }
}