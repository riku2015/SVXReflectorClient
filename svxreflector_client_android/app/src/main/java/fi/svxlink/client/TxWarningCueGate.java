package fi.svxlink.client;

/**
 * Coordinates the cancellable timer-warning cue with the active TX window.
 *
 * The same thread that polls the TX timer claims a cue and a stop path disarms
 * it. Both operations are synchronized, so a worker that is slow to start can
 * never publish an uncancelled cue after TX has ended: a claim after {@link
 * #disarm()} returns {@code null}, and a claim before it is returned by {@link
 * #disarm()} for cancellation.
 */
final class TxWarningCueGate {
    private boolean allowed;
    private LocalPttCue cue;

    synchronized void allow() {
        allowed = true;
    }

    /** A new cue to play, or null when warnings are not allowed. */
    synchronized LocalPttCue claim() {
        if (!allowed) {
            return null;
        }
        LocalPttCue next = new LocalPttCue();
        cue = next;
        return next;
    }

    /** Disallows new cues and returns the current one for cancellation. */
    synchronized LocalPttCue disarm() {
        allowed = false;
        LocalPttCue current = cue;
        cue = null;
        return current;
    }
}