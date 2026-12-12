package fi.svxlink.client;

/**
 * Cancellation token for the asynchronous local PTT cue. The timer-warning cue
 * uses it so a cue whose worker thread was delayed cannot start after TX has
 * already ended, and a cue that is still sounding stops promptly. The plain
 * initial PTT cue does not use a token and keeps its previous behaviour.
 */
final class LocalPttCue {
    private volatile boolean cancelled;

    /** Returns true when this call changed the state to cancelled. */
    boolean cancel() {
        boolean alreadyCancelled = cancelled;
        cancelled = true;
        return !alreadyCancelled;
    }

    boolean isCancelled() {
        return cancelled;
    }

    /**
     * A worker may start the cue only if it was not cancelled while the thread
     * was waiting to run. Checked again before the track is played.
     */
    boolean claim() {
        return !cancelled;
    }

    /**
     * A sounding cue stops at the next short wait step after cancellation.
     */
    boolean keepSounding() {
        return !cancelled;
    }
}