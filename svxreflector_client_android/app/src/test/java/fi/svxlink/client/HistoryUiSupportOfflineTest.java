package fi.svxlink.client;

import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

public final class HistoryUiSupportOfflineTest {
    public static void main(String[] args){
        String label=HistoryUiSupport.formatTurn("N0CALL",0,125000,"RX");
        String localDate = new java.text.SimpleDateFormat("yyyy-MM-dd HH:mm:ss",java.util.Locale.ROOT)
                .format(new java.util.Date(0));
        if(!label.startsWith("N0CALL\n" + localDate)||!label.endsWith("125 s  RX"))throw new AssertionError(label);
        if(!"1.00 MB".equals(HistoryUiSupport.formatBytes(1_000_000)))throw new AssertionError("decimal MB");
        if(!"--:--:--".equals(HistoryUiSupport.formatLatestTime(0)))throw new AssertionError("empty latest time");
        long latestTimestamp = 1_700_000_000_000L;
        String expectedLatest = new java.text.SimpleDateFormat("HH:mm:ss",java.util.Locale.ROOT)
                .format(new java.util.Date(latestTimestamp));
        if(!expectedLatest.equals(HistoryUiSupport.formatLatestTime(latestTimestamp)))
            throw new AssertionError("local latest HH:mm:ss");
        VoiceHistoryStore.Turn original = new VoiceHistoryStore.Turn(
                "id", "Unknown", "host:5300", "path", "RX", 1L, 1000L, 32L, false);
        List<VoiceHistoryStore.Turn> unchanged = Collections.unmodifiableList(
                new ArrayList<VoiceHistoryStore.Turn>(Collections.singletonList(original)));
        VoiceHistoryService.Snapshot first = new VoiceHistoryService.Snapshot(unchanged, null, 100,
                VoiceHistoryService.PlaybackState.STOPPED, "", 32L, 1000L, true);
        VoiceHistoryService.Snapshot poll = new VoiceHistoryService.Snapshot(unchanged, null, 100,
                VoiceHistoryService.PlaybackState.STOPPED, "", 32L, 1000L, true);
        if (first.entries != poll.entries) throw new AssertionError("unchanged history snapshot lost stable list identity");
        VoiceHistoryStore.Turn renamed = new VoiceHistoryStore.Turn(
                "id", "N0CALL", "host:5300", "path", "RX", 1L, 1000L, 32L, false);
        List<VoiceHistoryStore.Turn> changed = Collections.unmodifiableList(
                new ArrayList<VoiceHistoryStore.Turn>(Collections.singletonList(renamed)));
        VoiceHistoryService.Snapshot updated = new VoiceHistoryService.Snapshot(changed, null, 100,
                VoiceHistoryService.PlaybackState.STOPPED, "", 32L, 1000L, true);
        if (updated.entries == first.entries || !"N0CALL".equals(updated.entries.get(0).callsign))
            throw new AssertionError("changed history content was not published as a new visible snapshot");
        System.out.println("HistoryUiSupportOfflineTest: PASS");
    }
}
