package fi.svxlink.client;

/** Keeps the user's persistent mute independent from temporary history output priority. */
final class PlaybackMutePolicy {
    private boolean userMuted;
    private boolean historyOutputPriority;

    PlaybackMutePolicy(boolean userMuted) { this.userMuted = userMuted; }

    synchronized void setUserMuted(boolean muted) { userMuted = muted; }
    synchronized void setHistoryOutputPriority(boolean priority) { historyOutputPriority = priority; }
    synchronized boolean isMuted() { return userMuted || historyOutputPriority; }
    synchronized boolean isMuted(boolean hasOwner, boolean ownerUserMuted) {
        return (hasOwner ? ownerUserMuted : userMuted) || historyOutputPriority;
    }
    synchronized boolean isUserMuted() { return userMuted; }

    static boolean combine(boolean userMuted, boolean historyOutputPriority) {
        return userMuted || historyOutputPriority;
    }
}
