import Foundation

@main
enum VoiceHistoryDayGroupingOfflineTests {
    static func main() {
        let timeZone = TimeZone(identifier: "America/Los_Angeles")!
        var calendar = Calendar(identifier: .gregorian)
        calendar.timeZone = timeZone
        let formatter = ISO8601DateFormatter()
        func entry(_ id: String, _ timestamp: String) -> VoiceHistoryEntry {
            VoiceHistoryEntry(id: id, callsign: "TEST", endpoint: "host:5300",
                              startedUnixMs: Int64(formatter.date(from: timestamp)!.timeIntervalSince1970 * 1_000),
                              durationMs: 1_000, bytes: 1, direction: "rx", interrupted: false)
        }

        let entries = [
            entry("feb-1-late", "2026-02-02T07:30:00Z"),
            entry("jan-31-late", "2026-02-01T07:30:00Z"),
            entry("jan-31-evening", "2026-02-01T06:30:00Z"),
            entry("feb-1-early", "2026-02-01T08:30:00Z"),
            entry("jan-30", "2026-01-31T07:30:00Z")
        ]
        let groups = VoiceHistoryDayGroup.grouped(entries, calendar: calendar, timeZone: timeZone)

        precondition(groups.map(\.id) == ["2026-02-01", "2026-01-31", "2026-01-30"],
                     "Groups must use local calendar days in newest-to-oldest order")
        precondition(groups[0].entries.map(\.id) == ["feb-1-early", "feb-1-late"],
                     "Entries within a local day must be oldest-to-newest")
        precondition(groups[1].entries.map(\.id) == ["jan-31-evening", "jan-31-late"],
                     "UTC timestamps on one UTC date must stay grouped by the same local day")

        // Summed surviving-recording duration shown on the day header, formatted as M:SS MIN.
        func entryWithDuration(_ id: String, _ durationMs: Int64) -> VoiceHistoryEntry {
            VoiceHistoryEntry(id: id, callsign: "TEST", endpoint: "host:5300",
                              startedUnixMs: 0, durationMs: durationMs, bytes: 1,
                              direction: "rx", interrupted: false)
        }
        precondition(VoiceHistoryDayGroup.dayDurationText(for: []) == "0:00 MIN",
                     "empty day duration is 0:00 MIN")
        precondition(VoiceHistoryDayGroup.dayDurationText(for: [entryWithDuration("a", 0)]) == "0:00 MIN",
                     "zero duration is 0:00 MIN")
        precondition(VoiceHistoryDayGroup.dayDurationText(for: [entryWithDuration("a", 59_000)]) == "0:59 MIN",
                     "59 seconds is 0:59 MIN")
        precondition(VoiceHistoryDayGroup.dayDurationText(for: [entryWithDuration("a", 60_000)]) == "1:00 MIN",
                     "60 seconds is 1:00 MIN")
        precondition(VoiceHistoryDayGroup.dayDurationText(
            for: [entryWithDuration("a", 61_000), entryWithDuration("b", 2_000), entryWithDuration("c", 33_000)]) == "1:36 MIN",
                     "durations sum across the day's surviving recordings")
        precondition(VoiceHistoryDayGroup.dayDurationText(
            for: [entryWithDuration("a", 3_634_000)]) == "60:34 MIN",
                     "over an hour keeps total minutes")
        print("Voice history day grouping offline tests passed")
    }
}
