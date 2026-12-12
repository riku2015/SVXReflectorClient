package fi.svxlink.client;

import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Date;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;

/** Produces a lightweight flattened view of history days, retaining entry identity. */
final class HistoryDayGroups {
    static final class Row {
        final String day;
        final int dayCount;
        final long dayDurationMs;
        final VoiceHistoryStore.Turn turn;
        final boolean expanded;
        private Row(String day, int dayCount, long dayDurationMs, VoiceHistoryStore.Turn turn, boolean expanded) {
            this.day=day; this.dayCount=dayCount; this.dayDurationMs=dayDurationMs; this.turn=turn; this.expanded=expanded;
        }
        boolean isHeader() { return turn == null; }
    }

    private HistoryDayGroups() { }

    static List<Row> flatten(List<VoiceHistoryStore.Turn> entries, Set<String> expandedDays) {
        Map<String, List<VoiceHistoryStore.Turn>> byDay = new LinkedHashMap<String, List<VoiceHistoryStore.Turn>>();
        SimpleDateFormat format = new SimpleDateFormat("yyyy-MM-dd", Locale.ROOT);
        for (VoiceHistoryStore.Turn turn : entries) {
            String day = format.format(new Date(turn.timestamp));
            List<VoiceHistoryStore.Turn> dayEntries = byDay.get(day);
            if (dayEntries == null) { dayEntries = new ArrayList<VoiceHistoryStore.Turn>(); byDay.put(day, dayEntries); }
            dayEntries.add(turn);
        }
        ArrayList<String> days = new ArrayList<String>(byDay.keySet());
        Collections.reverse(days);
        ArrayList<Row> rows = new ArrayList<Row>();
        for (String day : days) {
            List<VoiceHistoryStore.Turn> dayEntries = byDay.get(day);
            boolean expanded = expandedDays.contains(day);
            long dayDurationMs = 0L;
            for (VoiceHistoryStore.Turn turn : dayEntries) {
                if (turn.duration > 0) dayDurationMs += turn.duration;
            }
            rows.add(new Row(day, dayEntries.size(), dayDurationMs, null, expanded));
            if (expanded) for (VoiceHistoryStore.Turn turn : dayEntries) rows.add(new Row(day, dayEntries.size(), 0L, turn, true));
        }
        return rows;
    }

    static int rowForId(List<Row> rows, String id) {
        if (id == null) return -1;
        for (int i=0; i<rows.size(); i++) {
            VoiceHistoryStore.Turn turn=rows.get(i).turn;
            if (turn != null && id.equals(turn.id)) return i;
        }
        return -1;
    }

    static boolean shouldOpenForPlaybackChange(List<VoiceHistoryStore.Turn> entries, String previousId, String currentId) {
        String currentDay = dayForId(entries, currentId);
        if (currentDay == null) return false;
        String previousDay = dayForId(entries, previousId);
        return previousDay == null || !currentDay.equals(previousDay);
    }

    static boolean openDayForId(List<VoiceHistoryStore.Turn> entries, Set<String> expandedDays, String id) {
        String day = dayForId(entries, id);
        return day != null && expandedDays.add(day);
    }

    static String dayForId(List<VoiceHistoryStore.Turn> entries, String id) {
        if (id == null) return null;
        SimpleDateFormat format = new SimpleDateFormat("yyyy-MM-dd", Locale.ROOT);
        for (VoiceHistoryStore.Turn turn : entries) if (id.equals(turn.id)) return format.format(new Date(turn.timestamp));
        return null;
    }
}
