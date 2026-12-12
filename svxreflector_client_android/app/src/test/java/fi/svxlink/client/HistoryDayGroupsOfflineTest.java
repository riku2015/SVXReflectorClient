package fi.svxlink.client;

import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Set;

public final class HistoryDayGroupsOfflineTest {
    private static VoiceHistoryStore.Turn turn(String id, long timestamp) {
        return new VoiceHistoryStore.Turn(id, "CALL", "", "", "RX", timestamp, 1000, 0, false);
    }
    private static void require(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }
    public static void main(String[] args) {
        ArrayList<VoiceHistoryStore.Turn> chronological = new ArrayList<VoiceHistoryStore.Turn>();
        chronological.add(turn("early", 1_700_000_000_000L));
        chronological.add(turn("old-day-late", 1_700_000_060_000L));
        chronological.add(turn("new-day-first", 1_700_086_400_000L));
        chronological.add(turn("new-day-late", 1_700_086_460_000L));
        Set<String> expanded = new HashSet<String>();
        expanded.add(HistoryDayGroups.dayForId(chronological, "new-day-first"));
        List<HistoryDayGroups.Row> rows = HistoryDayGroups.flatten(chronological, expanded);
        require(rows.get(0).isHeader() && rows.get(0).expanded && rows.get(0).dayCount == 2, "latest day header first and initially expanded");
        require("new-day-first".equals(rows.get(1).turn.id) && "new-day-late".equals(rows.get(2).turn.id), "within-day chronology remains oldest-first");
        require(rows.get(3).isHeader() && !rows.get(3).expanded && rows.get(3).dayCount == 2, "older day remains collapsed");
        require(HistoryDayGroups.rowForId(rows, "new-day-late") == 2, "visible item resolves by stable ID");
        require(!HistoryDayGroups.shouldOpenForPlaybackChange(chronological, "new-day-first", "new-day-late"),
                "same-day auto-next does not reopen a user-collapsed day");
        require(HistoryDayGroups.shouldOpenForPlaybackChange(chronological, "old-day-late", "new-day-first"),
                "cross-day auto-next opens the destination day");
        require(HistoryDayGroups.shouldOpenForPlaybackChange(chronological, null, "old-day-late"),
                "first playback can open its destination day");
        require(HistoryDayGroups.openDayForId(chronological, expanded, "old-day-late"), "auto-next opens its target day");
        require(!HistoryDayGroups.openDayForId(chronological, expanded, "old-day-late"), "snapshot refresh does not reopen a user-collapsed day");
        rows = HistoryDayGroups.flatten(chronological, expanded);
        require(HistoryDayGroups.rowForId(rows, "new-day-late") == 2 && HistoryDayGroups.rowForId(rows, "old-day-late") == 5,
                "row coordinates follow IDs after expanding another day");
        require("old-day-late".equals(rows.get(5).turn.id) && "new-day-late".equals(rows.get(2).turn.id), "expanded row mapping retains item identity");

        // Day header carries the summed surviving-recording duration (old recordings included).
        ArrayList<VoiceHistoryStore.Turn> timed = new ArrayList<VoiceHistoryStore.Turn>();
        timed.add(new VoiceHistoryStore.Turn("a", "CALL", "", "", "RX", 1_700_000_000_000L, 61_000L, 0, false));
        timed.add(new VoiceHistoryStore.Turn("b", "CALL", "", "", "RX", 1_700_000_060_000L, 2_000L, 0, false));
        timed.add(new VoiceHistoryStore.Turn("c", "CALL", "", "", "RX", 1_700_000_120_000L, 33_000L, 0, false));
        List<HistoryDayGroups.Row> timedRows = HistoryDayGroups.flatten(timed, new HashSet<String>());
        require(timedRows.size() == 1 && timedRows.get(0).isHeader(), "single day collapses to one header");
        require(timedRows.get(0).dayDurationMs == 96_000L, "day header sums surviving durations");
        require(timedRows.get(0).dayCount == 3, "day header keeps the recording count");
        System.out.println("HistoryDayGroupsOfflineTest: PASS");
    }
}
