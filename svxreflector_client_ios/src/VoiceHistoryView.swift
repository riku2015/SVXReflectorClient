import Combine
import SwiftUI

private enum HistoryTimestampFormatter {
    private static var cache: [String: DateFormatter] = [:]

    static func invalidate() { cache.removeAll(keepingCapacity: true) }

    static func formatter(language: String) -> DateFormatter {
        let localeID = language == "fi" ? "fi_FI" : "en_US"
        let key = "\(localeID)|\(TimeZone.current.identifier)"
        if let formatter = cache[key] { return formatter }
        let formatter = DateFormatter()
        formatter.locale = Locale(identifier: localeID)
        formatter.timeZone = .current
        formatter.dateStyle = .short
        formatter.timeStyle = .short
        if cache.count >= 4 { cache.removeAll(keepingCapacity: true) }
        cache[key] = formatter
        return formatter
    }
}

private struct HistoryScrollOffsetKey: PreferenceKey {
    static var defaultValue: CGFloat = 0
    static func reduce(value: inout CGFloat, nextValue: () -> CGFloat) { value = nextValue() }
}

private struct HistoryContentHeightKey: PreferenceKey {
    static var defaultValue: CGFloat = 0
    static func reduce(value: inout CGFloat, nextValue: () -> CGFloat) { value = nextValue() }
}

struct VoiceHistoryView: View {
    @ObservedObject var model: VoiceHistoryModel
    let language: String
    @Environment(\.dismiss) private var dismiss
    @Environment(\.scenePhase) private var scenePhase
    @State private var selectionState = VoiceHistorySelectionState()
    @State private var latestScrollRequest: String?
    @State private var expandedDays: Set<String> = []
    @State private var hasInitializedDayDisclosure = false
    @State private var lastPlaybackDayID: String?
    @State private var isConfirmingClear = false
    @State private var historyScrollOffset: CGFloat = 0
    @State private var historyContentHeight: CGFloat = 0
    @State private var scrollbarDragStart: CGFloat?
    @State private var dayGroups: [VoiceHistoryDayGroup] = []
    @State private var scrollTargetIDs: [String] = []
    private var historyPoll: AnyPublisher<Date, Never> {
        guard IOSPeriodicRefreshPolicy.shouldRun(
            sceneIsActive: scenePhase == .active,
            viewIsVisible: true) else {
            return Empty(completeImmediately: false).eraseToAnyPublisher()
        }
        return Timer.publish(every: IOSPeriodicRefreshPolicy.historyViewInterval, on: .main, in: .common)
            .autoconnect().eraseToAnyPublisher()
    }

    private func dayID(for entryID: String?) -> String? {
        guard let entryID, let entry = model.snapshot.entries.first(where: { $0.id == entryID }) else { return nil }
        return dayGroups.first(where: { $0.entries.contains(where: { $0.id == entry.id }) })?.id
    }

    private func todayGroupID() -> String {
        let formatter = DateFormatter()
        formatter.locale = Locale(identifier: "en_US_POSIX")
        formatter.calendar = Calendar(identifier: .gregorian)
        formatter.timeZone = .current
        formatter.dateFormat = "yyyy-MM-dd"
        return formatter.string(from: Calendar.current.startOfDay(for: Date()))
    }

    private func rebuildHistoryPresentation() {
        dayGroups = VoiceHistoryDayGroup.grouped(model.snapshot.entries)
        rebuildScrollTargets()
    }

    private func rebuildScrollTargets() {
        scrollTargetIDs = dayGroups.flatMap { group in
            ["history-day-\(group.id)"] +
                (expandedDays.contains(group.id) ? group.entries.map(\.id) : [])
        }
    }

    private func synchronizeDayDisclosure() {
        guard !dayGroups.isEmpty else { return }
        if !hasInitializedDayDisclosure {
            expandedDays.insert(dayGroups[0].id)
            hasInitializedDayDisclosure = true
        }
        let currentDayID = dayID(for: model.snapshot.currentId)
        if let currentDayID, let lastPlaybackDayID, currentDayID != lastPlaybackDayID {
            expandedDays.insert(currentDayID)
            rebuildScrollTargets()
        }
        lastPlaybackDayID = currentDayID
    }

    private func text(_ key: String) -> String { IOSLocalization.text(key, language: language) }

    var body: some View {
        NavigationView {
            VStack(spacing: 0) {
                controls
                if let error = model.snapshot.error {
                    Text(text(error))
                        .font(.footnote)
                        .foregroundColor(.orange)
                        .padding(.horizontal)
                }
                if model.snapshot.entries.isEmpty {
                    Text(text(model.isAvailable ? "history.empty" : "history.unavailable"))
                        .foregroundColor(RadioPalette.muted)
                        .frame(maxWidth: .infinity, maxHeight: .infinity)
                } else {
                    GeometryReader { viewport in
                        ScrollViewReader { proxy in
                            ScrollView(.vertical, showsIndicators: false) {
                                LazyVStack(alignment: .leading, spacing: 0) {
                                    GeometryReader { marker in
                                        Color.clear.preference(
                                            key: HistoryScrollOffsetKey.self,
                                            value: marker.frame(in: .named("history-scroll")).minY)
                                    }
                                    .frame(height: 0)
                                    ForEach(dayGroups) { group in
                                        VStack(alignment: .leading, spacing: 0) {
                                            Button {
                                                toggleDay(group.id)
                                            } label: {
                                                HStack {
                                                    Text("\(group.id) (\(group.entries.count))  \(VoiceHistoryDayGroup.dayDurationText(for: group.entries))")
                                                    Spacer()
                                                    Image(systemName: expandedDays.contains(group.id) ? "chevron.down" : "chevron.right")
                                                }
                                                .contentShape(Rectangle())
                                                .padding(.horizontal, 14)
                                                .padding(.vertical, 11)
                                            }
                                            .buttonStyle(.plain)
                                            .foregroundColor(RadioPalette.muted)
                                            .accessibilityAddTraits(.isButton)
                                            .id("history-day-\(group.id)")
                                            if expandedDays.contains(group.id) {
                                                ForEach(group.entries) { entry in
                                                    entryRow(entry)
                                                        .id(entry.id)
                                                        .padding(.horizontal, 14)
                                                        .padding(.vertical, 11)
                                                        .frame(maxWidth: .infinity, alignment: .leading)
                                                        .background(rowBackground(entry))
                                                    Rectangle()
                                                        .fill(RadioPalette.muted.opacity(0.18))
                                                        .frame(height: 1)
                                                        .padding(.leading, 14)
                                                }
                                            }
                                        }
                                    }
                                }
                                .background(GeometryReader { content in
                                    Color.clear.preference(
                                        key: HistoryContentHeightKey.self,
                                        value: content.size.height)
                                })
                            }
                            .coordinateSpace(name: "history-scroll")
                            .overlay(alignment: .trailing) {
                                historyScrollbar(proxy: proxy,
                                                viewportHeight: viewport.size.height)
                            }
                            .onPreferenceChange(HistoryScrollOffsetKey.self) { value in
                                historyScrollOffset = max(0, -value)
                            }
                            .onPreferenceChange(HistoryContentHeightKey.self) { historyContentHeight = $0 }
                            .onChange(of: latestScrollRequest) { id in
                                guard let id else { return }
                                DispatchQueue.main.async {
                                    withAnimation { proxy.scrollTo(id, anchor: .center) }
                                }
                            }
                            .onChange(of: model.snapshot.currentId) { currentID in
                                synchronizeDayDisclosure()
                                selectionState.activePlaybackChanged(to: currentID)
                                guard let currentID else { return }
                                DispatchQueue.main.async {
                                    withAnimation { proxy.scrollTo(currentID, anchor: .center) }
                                }
                            }
                            .onChange(of: model.snapshot.entries) { _ in
                                rebuildHistoryPresentation()
                                synchronizeDayDisclosure()
                                rebuildScrollTargets()
                            }
                        }
                    }
                }
                HStack {
                    Text("\(text("history.limit")): \(model.snapshot.usedBytes) / \(model.snapshot.quotaBytes) bytes")
                        .font(.system(size: 11, weight: .medium, design: .monospaced))
                        .foregroundColor(RadioPalette.muted)
                    Spacer()
                    Button(text("history.clear"), role: .destructive) { isConfirmingClear = true }
                        .font(.system(size: 11, weight: .bold, design: .monospaced))
                }
                .padding(.horizontal)
                .padding(.vertical, 10)
            }
            .background(RadioPalette.background)
            .navigationTitle(text("history.title"))
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .navigationBarLeading) {
                    Button(text("ios.settings.done")) { dismiss() }
                        .foregroundColor(RadioPalette.accent)
                }
            }
            .alert(text("history.clear_confirm"), isPresented: $isConfirmingClear) {
                Button(text("history.clear"), role: .destructive) { model.clear() }
                Button(text("settings.cancel"), role: .cancel) { }
            }
        }
        .navigationViewStyle(StackNavigationViewStyle())
        .preferredColorScheme(.dark)
        .onAppear {
                    model.refresh()
                    rebuildHistoryPresentation()
                    synchronizeDayDisclosure()
                    rebuildScrollTargets()
                }
        .onReceive(historyPoll) { _ in model.refresh() }
        .onChange(of: language) { _ in HistoryTimestampFormatter.invalidate() }
        .onReceive(NotificationCenter.default.publisher(for: Notification.Name.NSSystemTimeZoneDidChange)) { _ in
            HistoryTimestampFormatter.invalidate()
            rebuildHistoryPresentation()
        }
        .onDisappear { model.stop() }
    }

    private var controls: some View {
        VStack(spacing: 8) {
            HStack(spacing: 8) {
                controlButton(model.snapshot.playbackState == "playing" ? "history.pause" : "history.play",
                              symbol: model.snapshot.playbackState == "playing" ? "pause.fill" : "play.fill") {
                    if model.snapshot.playbackState == "playing" {
                        model.pause()
                    } else {
                        guard let id = selectionState.consumePlayTarget(
                            playbackState: model.snapshot.playbackState,
                            currentID: model.snapshot.currentId) else { return }
                        model.play(id: id)
                    }
                }
                controlButton("history.stop", symbol: "stop.fill") { model.stop() }
                Spacer(minLength: 0)
                Picker(text("history.speed"), selection: $model.speedPercent) {
                    Text("0.75×").tag(75)
                    Text("1×").tag(100)
                    Text("1.5×").tag(150)
                    Text("2×").tag(200)
                }
                .pickerStyle(MenuPickerStyle())
                .fixedSize()
            }
            HStack(spacing: 8) {
                controlButton("history.collapse_all", symbol: "rectangle.compress.vertical") {
                    expandedDays.removeAll()
                    hasInitializedDayDisclosure = true
                    rebuildScrollTargets()
                }
                controlButton("history.play_today", symbol: "calendar") {
                    let todayID = todayGroupID()
                    guard let group = dayGroups.first(where: { $0.id == todayID }),
                          let earliest = group.entries.first else { return }
                    expandedDays = [todayID]
                    hasInitializedDayDisclosure = true
                    rebuildScrollTargets()
                    selectionState.followActive(earliest.id)
                    model.playFromStart(id: earliest.id)
                    latestScrollRequest = earliest.id
                }
                controlButton("history.jump_latest", symbol: "backward.end.fill") {
                    guard let latestID = model.latestEntryID() else { return }
                    let latestDay = dayID(for: latestID)
                    if let latestDay {
                        expandedDays = [latestDay]
                        rebuildScrollTargets()
                    }
                    selectionState.followActive(latestID)
                    model.play(id: latestID)
                    latestScrollRequest = latestID
                }
                Spacer(minLength: 0)
            }
        }
        .font(.system(size: 11, weight: .bold, design: .monospaced))
        .buttonStyle(.bordered)
        .tint(RadioPalette.accent)
        .padding(.horizontal, 12)
        .padding(.vertical, 8)
    }


    private func controlButton(_ key: String, symbol: String, action: @escaping () -> Void) -> some View {
        Button(action: action) {
            Label(text(key), systemImage: symbol)
                .labelStyle(.titleAndIcon)
                .lineLimit(1)
                .minimumScaleFactor(0.75)
        }
        .accessibilityLabel(text(key))
        .accessibilityHint(text(key + "_hint"))
    }

    private func toggleDay(_ id: String) {
        if expandedDays.contains(id) { expandedDays.remove(id) }
        else { expandedDays.insert(id) }
        rebuildScrollTargets()
    }

    private func historyScrollbar(proxy: ScrollViewProxy,
                                  viewportHeight: CGFloat) -> some View {
        let trackHeight = max(0, viewportHeight - 16)
        let maxScroll = max(1, historyContentHeight - viewportHeight)
        let thumbHeight = min(trackHeight, max(34, trackHeight * viewportHeight / max(historyContentHeight, 1)))
        let thumbTravel = max(1, trackHeight - thumbHeight)
        let progress = min(1, max(0, historyScrollOffset / maxScroll))

        return Group {
            if historyContentHeight > viewportHeight + 1, trackHeight > 0 {
                GeometryReader { geometry in
                    ZStack(alignment: .top) {
                        Capsule()
                            .fill(Color.white.opacity(0.35))
                            .frame(width: 5, height: trackHeight)
                            .offset(y: 8)
                        Capsule()
                            .fill(RadioPalette.accent)
                            .frame(width: 10, height: thumbHeight)
                            .shadow(color: .black.opacity(0.65), radius: 2, x: 0, y: 1)
                            .offset(y: 8 + progress * thumbTravel)
                    }
                    .frame(width: geometry.size.width, height: geometry.size.height)
                    .contentShape(Rectangle())
                    .gesture(DragGesture(minimumDistance: 0)
                        .onChanged { value in
                            if scrollbarDragStart == nil { scrollbarDragStart = progress }
                            guard !scrollTargetIDs.isEmpty else { return }
                            let targetProgress = min(1, max(0,
                                (scrollbarDragStart ?? progress) + value.translation.height / thumbTravel))
                            let index = min(scrollTargetIDs.count - 1,
                                            max(0, Int((targetProgress * CGFloat(scrollTargetIDs.count - 1)).rounded())))
                            proxy.scrollTo(scrollTargetIDs[index], anchor: .top)
                        }
                        .onEnded { _ in scrollbarDragStart = nil })
                    .accessibilityElement()
                    .accessibilityLabel(text("history.title"))
                    .accessibilityValue("\(Int(progress * 100))%")
                }
                .frame(width: 24)
                .padding(.trailing, 2)
            }
        }
    }

    private func entryRow(_ entry: VoiceHistoryEntry) -> some View {
        Button {
            selectionState.select(entry.id)
        } label: {
            HStack(alignment: .center, spacing: 10) {
                VStack(alignment: .leading, spacing: 5) {
                    Text(entry.callsign.isEmpty ? entry.endpoint : entry.callsign)
                        .font(.system(size: 15, weight: .semibold, design: .monospaced))
                        .foregroundColor(RadioPalette.text)
                    Text("\(timestamp(entry.startedUnixMs)) · \(duration(entry.durationMs)) · \(entry.direction.uppercased())")
                        .font(.system(size: 11, weight: .medium, design: .monospaced))
                        .foregroundColor(RadioPalette.muted)
                }
                Spacer()
                if entry.id == model.snapshot.currentId {
                    Image(systemName: model.snapshot.playbackState == "playing" ? "speaker.wave.2.fill" : "waveform")
                        .foregroundColor(RadioPalette.accent)
                }
                if selectionState.selectedID == entry.id {
                    Image(systemName: "checkmark.circle.fill").foregroundColor(RadioPalette.blue)
                }
            }
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .simultaneousGesture(TapGesture(count: 2).onEnded { model.play(id: entry.id) })
        .accessibilityHint(text("history.play"))
    }

    private func rowBackground(_ entry: VoiceHistoryEntry) -> Color {
        selectionState.selectedID == entry.id ? RadioPalette.blue.opacity(0.18) :
            (entry.id == model.snapshot.currentId ? RadioPalette.accent.opacity(0.12) : RadioPalette.panel)
    }

    private func timestamp(_ milliseconds: Int64) -> String {
        let date = Date(timeIntervalSince1970: Double(milliseconds) / 1_000)
        return HistoryTimestampFormatter.formatter(language: language).string(from: date)
    }

    private func duration(_ milliseconds: Int64) -> String {
        let seconds = max(0, milliseconds / 1_000)
        return String(format: "%d:%02d", seconds / 60, seconds % 60)
    }
}
