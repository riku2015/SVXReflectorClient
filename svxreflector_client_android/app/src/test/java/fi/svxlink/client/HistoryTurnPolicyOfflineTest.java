package fi.svxlink.client;

/** Turn-boundary regression tests without Android runtime or audio. */
public final class HistoryTurnPolicyOfflineTest {
    private static void require(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    public static void main(String[] args) {
        HistoryTurnPolicy policy = new HistoryTurnPolicy();
        HistoryTurnPolicy.Decision audio = policy.onAudio();
        require(audio.begin && !audio.endPrevious && "UNKNOWN".equals(audio.speaker), "audio-first fallback begins unknown turn");
        long unknownGeneration = audio.generation;
        HistoryTurnPolicy.Decision lateStart = policy.onTalkerStart("N0CALL");
        require(lateStart.rename && !lateStart.begin && lateStart.generation == unknownGeneration, "late start renames same unknown turn");

        HistoryTurnPolicy.Decision sameStart = policy.onTalkerStart("N0CALL");
        require(sameStart.endPrevious && sameStart.begin && !sameStart.rename, "every known start splits even same callsign");
        long second = sameStart.generation;
        HistoryTurnPolicy.Decision wrongStop = policy.onTalkerStop("OTHER");
        require(!wrongStop.end && policy.active() && policy.generation() == second, "mismatched stop ignored");
        HistoryTurnPolicy.Decision stopNone = policy.onTalkerStop("NONE");
        require(stopNone.end && policy.active(), "NONE stop schedules the final tail, preserving the turn meanwhile");
        require(policy.onAudio().generation == second, "tail packets append to the same turn");
        require(policy.onIdleEnd().end && !policy.active(), "idle timer closes the turn after the tail");
        require(!policy.onIdleEnd().end, "stale idle callback ignored after turn ended");

        HistoryTurnPolicy.Decision start = policy.onTalkerStart("N0CALL");
        require(start.begin, "talker start without audio can begin, but recorder drops empty turn");
        HistoryTurnPolicy.Decision next = policy.onTalkerStart("W1ABC");
        require(next.endPrevious && next.begin && "W1ABC".equals(next.speaker), "rapid different speaker starts a new turn");
        HistoryTurnPolicy.Decision session = policy.endSession();
        require(session.end && !policy.active(), "session teardown closes its turn");
        require(!policy.onTalkerStop("W1ABC").end, "late stop after teardown is stale");
        System.out.println("HistoryTurnPolicyOfflineTest: PASS");
    }
}
