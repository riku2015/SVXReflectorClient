package fi.svxlink.client;

public final class PlaybackMutePolicyOfflineTest {
    private static void check(boolean actual, boolean expected, String label) {
        if (actual != expected) throw new AssertionError(label);
    }

    public static void main(String[] args) {
        PlaybackMutePolicy owner = new PlaybackMutePolicy(false);
        check(owner.isMuted(), false, "default playback audible");
        check(owner.isMuted(true, false), false, "owner default overrides local copy");
        check(PlaybackMutePolicy.combine(false, false), false, "default playback audible");
        check(PlaybackMutePolicy.combine(true, false), true, "user mute persists without priority");
        check(PlaybackMutePolicy.combine(false, true), true, "history priority mutes live output");
        check(PlaybackMutePolicy.combine(true, true), true, "mute reasons compose with OR");
        owner.setUserMuted(true);
        owner.setHistoryOutputPriority(true);
        check(owner.isMuted(), true, "user mute and history owner combine");
        owner.setHistoryOutputPriority(false);
        check(owner.isMuted(), true, "priority release preserves user preference");

        PlaybackMutePolicy detachedActivityClient = new PlaybackMutePolicy(false);
        check(detachedActivityClient.isMuted(true, true), true,
                "owner toggle mutes live client without client setter");
        check(detachedActivityClient.isMuted(true, false), false,
                "owner unmute overrides stale client copy");
        PlaybackMutePolicy replacementClient = new PlaybackMutePolicy(false);
        check(replacementClient.isMuted(true, true), true, "new client restores owner mute");
        check(replacementClient.isMuted(true, false), false, "new client restores owner unmute");
        check(PlaybackMutePolicy.combine(false, false), false, "unmute after priority ends");
        System.out.println("PlaybackMutePolicyOfflineTest: PASS");
    }
}
