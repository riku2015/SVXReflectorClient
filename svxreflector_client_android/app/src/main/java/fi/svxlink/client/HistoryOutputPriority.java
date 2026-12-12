package fi.svxlink.client;

/** Output arbitration for pending/active history playback and owner-token-scoped TX. */
final class HistoryOutputPriority {
    private long pendingPlaybackToken;
    private long activePlaybackToken;
    private long transmitOwnerToken;
    private boolean outputOwned;

    synchronized boolean requestPlayback(long token) {
        if (token <= 0 || transmitOwnerToken != 0) return false;
        pendingPlaybackToken = token;
        outputOwned = true;
        return true;
    }

    synchronized boolean canStartPlayback(long token) {
        return token > 0 && transmitOwnerToken == 0 &&
                (pendingPlaybackToken == token || activePlaybackToken == token);
    }

    synchronized boolean beginPlayback(long token) {
        if (!canStartPlayback(token)) return false;
        pendingPlaybackToken = 0;
        activePlaybackToken = token;
        outputOwned = true;
        return true;
    }

    synchronized boolean canResume(long token) {
        return token > 0 && transmitOwnerToken == 0 && activePlaybackToken == token;
    }

    synchronized void publishPlaybackState(VoiceHistoryService.PlaybackState state, long token) {
        boolean active = state == VoiceHistoryService.PlaybackState.PLAYING ||
                state == VoiceHistoryService.PlaybackState.PAUSED;
        if (active) {
            if (transmitOwnerToken == 0 && token > 0 &&
                    (activePlaybackToken == token || pendingPlaybackToken == token)) {
                if (pendingPlaybackToken == token) pendingPlaybackToken = 0;
                activePlaybackToken = token;
                outputOwned = true;
            }
        } else {
            activePlaybackToken = 0;
            outputOwned = pendingPlaybackToken != 0 && transmitOwnerToken == 0;
        }
    }

    synchronized void cancelPlaybackRequests() {
        pendingPlaybackToken = 0;
        activePlaybackToken = 0;
        outputOwned = false;
    }

    synchronized void stopActivePlayback(long token) {
        if (activePlaybackToken == token) activePlaybackToken = 0;
        outputOwned = pendingPlaybackToken != 0 && transmitOwnerToken == 0;
    }

    synchronized void cancelPlaybackRequest(long token) {
        if (pendingPlaybackToken == token) pendingPlaybackToken = 0;
        if (activePlaybackToken == token) activePlaybackToken = 0;
        outputOwned = pendingPlaybackToken != 0 || activePlaybackToken != 0;
    }

    synchronized boolean beginTransmit(long ownerToken) {
        if (ownerToken <= 0 ||
                (transmitOwnerToken != 0 && transmitOwnerToken != ownerToken)) return false;
        transmitOwnerToken = ownerToken;
        pendingPlaybackToken = 0;
        activePlaybackToken = 0;
        outputOwned = false;
        return true;
    }

    synchronized boolean endTransmit(long ownerToken) {
        if (ownerToken <= 0 || transmitOwnerToken != ownerToken) return false;
        transmitOwnerToken = 0;
        return true;
    }

    synchronized void clearTransmitOwner() { transmitOwnerToken = 0; }
    synchronized boolean isTransmitting() { return transmitOwnerToken != 0; }
    synchronized boolean isOwned() { return outputOwned; }
}
