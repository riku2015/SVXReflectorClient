package fi.svxlink.client;

/** Per-client RX turn boundaries, shared by runtime handling and offline regression tests. */
final class HistoryTurnPolicy {
    static final class Decision {
        final boolean endPrevious, begin, rename, end;
        final String speaker;
        final long generation;
        Decision(boolean endPrevious, boolean begin, boolean rename, boolean end,
                 String speaker, long generation) {
            this.endPrevious = endPrevious; this.begin = begin; this.rename = rename;
            this.end = end; this.speaker = speaker; this.generation = generation;
        }
    }

    private long generation;
    private boolean active;
    private String speaker = "";

    synchronized Decision onAudio() { return onAudio("UNKNOWN"); }

    synchronized Decision onAudio(String knownSpeaker) {
        if (active) return decision(false, false, false, false);
        active = true;
        speaker = normalize(knownSpeaker);
        generation++;
        return decision(false, true, false, false);
    }

    synchronized Decision onTalkerStart(String callsign) {
        String name = normalize(callsign);
        if (active && "UNKNOWN".equals(speaker)) {
            speaker = name;
            return decision(false, false, true, false);
        }
        boolean endPrevious = active;
        active = true;
        speaker = name;
        generation++;
        return decision(endPrevious, true, false, false);
    }

    synchronized Decision onTalkerStop(String callsign) {
        String name = normalize(callsign);
        if (!active || (!"NONE".equals(name) && !"UNKNOWN".equals(speaker) && !speaker.equals(name))) {
            return decision(false, false, false, false);
        }
        return decision(false, false, false, true);
    }

    synchronized Decision onIdleEnd() {
        if (!active) return decision(false, false, false, false);
        active = false;
        generation++;
        return decision(false, false, false, true);
    }

    synchronized Decision endSession() {
        boolean end = active;
        active = false;
        speaker = "";
        generation++;
        return decision(false, false, false, end);
    }

    synchronized boolean active() { return active; }
    synchronized String speaker() { return speaker; }
    synchronized long generation() { return generation; }

    private Decision decision(boolean endPrevious, boolean begin, boolean rename, boolean end) {
        return new Decision(endPrevious, begin, rename, end, speaker, generation);
    }

    private static String normalize(String callsign) {
        if (callsign == null || callsign.trim().isEmpty()) return "UNKNOWN";
        return callsign.trim();
    }
}
