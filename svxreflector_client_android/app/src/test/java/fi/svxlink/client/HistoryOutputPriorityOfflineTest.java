package fi.svxlink.client;

/** Exercises the same output arbitration state machine used by VoiceHistoryService. */
public final class HistoryOutputPriorityOfflineTest {
    private static void require(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }

    public static void main(String[] args) {
        HistoryOutputPriority priority = new HistoryOutputPriority();

        require(priority.requestPlayback(41), "Play request claims output before worker handles it");
        priority.publishPlaybackState(VoiceHistoryService.PlaybackState.STOPPED, -1);
        require(priority.isOwned(), "STOPPED publish preserves a queued Play claim");
        require(priority.canStartPlayback(41), "queued Play remains eligible after STOPPED publish");
        require(priority.beginPlayback(41), "worker starts the pending Play");
        priority.publishPlaybackState(VoiceHistoryService.PlaybackState.PAUSED, 41);
        require(priority.isOwned() && priority.canResume(41), "PAUSED keeps history ownership and enables Resume");
        priority.publishPlaybackState(VoiceHistoryService.PlaybackState.PLAYING, 41);
        require(priority.beginPlayback(41), "auto-next continues under the active playback generation");
        priority.stopActivePlayback(41);
        priority.publishPlaybackState(VoiceHistoryService.PlaybackState.STOPPED, -1);
        require(!priority.isOwned(), "Stop releases active history output when no Play is pending");

        require(priority.requestPlayback(51), "a paused-history fixture can start outside TX");
        require(priority.beginPlayback(51), "paused-history fixture enters playback");
        priority.publishPlaybackState(VoiceHistoryService.PlaybackState.PAUSED, 51);
        require(priority.canResume(51), "Resume is available before TX begins");
        require(priority.beginTransmit(7), "current TX owner activates the TX exclusion gate");
        require(priority.isTransmitting(), "TX state remains independent of live RX");
        require(!priority.isOwned(), "TX entry clears active playback output ownership");
        require(!priority.canStartPlayback(51), "worker cannot auto-next during TX");
        require(!priority.canResume(51), "Resume is rejected during TX");
        require(!priority.requestPlayback(52), "public Play is rejected during TX");
        require(!priority.endTransmit(8), "stale TX owner cannot release current TX exclusion");
        require(!priority.beginTransmit(8), "stale TX owner cannot replace current TX owner");
        require(priority.isTransmitting(), "current TX exclusion survives stale owner operations");
        require(priority.endTransmit(7), "current TX owner releases exclusion on TX end");
        require(!priority.isTransmitting() && !priority.isOwned(), "TX end does not resurrect cancelled playback");
        require(priority.requestPlayback(54), "Play is allowed again after TX ends");

        HistoryRecordingPolicy recording = new HistoryRecordingPolicy(true);
        long recordingEpoch = recording.epoch();
        require(priority.beginTransmit(9), "TX activity is independently owned while recording is enabled");
        require(recording.mayWrite(recordingEpoch), "TX output arbitration does not disable RX history recording");
        require(priority.endTransmit(9), "TX output gate ends after recorder-backed TX flush");

        HistoryRecordingPolicy recordingOff = new HistoryRecordingPolicy(false);
        long disabledRecordingEpoch = recordingOff.epoch();
        require(priority.beginTransmit(10), "TX output gate begins even with RECORD HISTORY off");
        require(!recordingOff.mayWrite(disabledRecordingEpoch), "disabled recording does not create a recorder turn");
        require(priority.isTransmitting(), "TX output gate remains active without a recorder turn");
        require(priority.endTransmit(10), "TX output gate is released independently of recorder activity");
        require(!priority.isTransmitting(), "Play is no longer blocked after unrecorded TX ends");
        System.out.println("HistoryOutputPriorityOfflineTest: PASS");
    }
}
