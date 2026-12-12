import Foundation

enum IOSLiveActivityConnection: Equatable {
    case disconnected
    case connecting
    case connected
    case retrying
}

enum IOSLiveActivityPresentationPolicy {
    static func boundedText(_ value: String, limit: Int = 64) -> String {
        String(value.prefix(max(0, limit)))
    }

    static func connection(isActive: Bool, isUDPRegistered: Bool, status: String) -> IOSLiveActivityConnection {
        if isUDPRegistered { return .connected }
        if !isActive && (status == "Disconnected" || status == "Disconnecting…" || status.hasPrefix("Failed:")) {
            return .disconnected
        }
        if status.hasPrefix("Reconnecting") { return .retrying }
        return .connecting
    }
}

struct IOSLiveActivityRuntimeSnapshot: Equatable {
    let isActive: Bool
    let isUDPRegistered: Bool
    let status: String
    let talker: String
    let isFreshnessPulse: Bool
}

struct IOSLiveActivityLabels: Codable, Equatable, Hashable {
    let connected: String
    let connecting: String
    let disconnected: String
    let retrying: String
    let stale: String
    let speakingPrefix: String
    let muted: String
    let audioEnabled: String
}

struct IOSLiveActivitySemanticState: Equatable {
    let connection: IOSLiveActivityConnection
    let profileName: String
    let talker: String?
    let muted: Bool
    let labels: IOSLiveActivityLabels
}

enum IOSLiveActivityAction: Equatable {
    case none
    case create
    case update
    case end
}

struct IOSLiveActivityLifecyclePolicy {
    private(set) var requestAttempted = false
    private(set) var lastPublished: IOSLiveActivitySemanticState?
    private(set) var lastFreshnessDate: Date?
    private var disconnectHandled = false

    mutating func handleDisconnectTransition() -> Bool {
        guard !disconnectHandled else { return false }
        disconnectHandled = true
        requestAttempted = false
        lastPublished = nil
        lastFreshnessDate = nil
        return true
    }

    mutating func decide(state: IOSLiveActivitySemanticState,
                         hasActivity: Bool,
                         foreground: Bool,
                         freshnessPulse: Bool,
                         now: Date) -> IOSLiveActivityAction {
        if state.connection == .disconnected {
            return hasActivity ? .end : .none
        }
        disconnectHandled = false
        if hasActivity {
            if state != lastPublished { return .update }
            if freshnessPulse,
               lastFreshnessDate.map({ now.timeIntervalSince($0) >= 60 }) ?? true {
                return .update
            }
            return .none
        }
        return foreground && !requestAttempted ? .create : .none
    }

    mutating func recordCreateAttempt() { requestAttempted = true }

    mutating func recordPublished(_ state: IOSLiveActivitySemanticState, at date: Date) {
        requestAttempted = true
        lastPublished = state
        lastFreshnessDate = date
    }

    mutating func recordDismissal() {
        requestAttempted = true
        lastPublished = nil
    }

    mutating func resetForDisconnect() {
        _ = handleDisconnectTransition()
    }
}

struct IOSServerStatusPresentation {
    static func message(status: String, isActive: Bool, isUDPRegistered: Bool) -> String? {
        let pttGuidance = [
            "Connect to the reflector before using PTT",
            "PTT is locked until UDP registration is verified",
            "PTT is inhibited until all physical controls are released"
        ]
        guard isActive && isUDPRegistered else {
            if pttGuidance.contains(status) { return isActive ? "Connecting" : "Disconnected" }
            return status
        }
        if pttGuidance.contains(status)
            || status == "Waiting for microphone permission…"
            || status == "Microphone ready; starting transmission…"
            || status == "Finishing TX audio…" {
            return "Online"
        }
        let changingOperation = [
            "Online as ", "Talker active: ", "Channel busy: ",
            "Receiving OPUS RX as ", "Receiving OPUS RX from ",
            "Transmitting as ", "TX stopped: channel busy ("
        ]
        if changingOperation.contains(where: status.hasPrefix) { return "Online" }
        return status
    }
}

struct V1IPv4EndpointResolver {
    enum ResolutionError: Error, Equatable {
        case invalidIPv4
        case lookupFailed
    }

    static func resolve(host: String, lookup: (String) -> String?) throws -> String {
        if isIPv4Literal(host) { return host }
        guard !host.contains(":") else { throw ResolutionError.invalidIPv4 }
        guard !host.isEmpty, let resolved = lookup(host) else {
            throw ResolutionError.lookupFailed
        }
        guard isIPv4Literal(resolved) else { throw ResolutionError.invalidIPv4 }
        return resolved
    }

    private static func isIPv4Literal(_ value: String) -> Bool {
        let octets = value.split(separator: ".", omittingEmptySubsequences: false)
        return octets.count == 4 && octets.allSatisfy { octet in
            guard !octet.isEmpty, let number = UInt8(octet), String(number) == octet else { return false }
            return true
        }
    }
}

enum V1ConnectionErrorKind: Equatable {
    case none, dns, timeout, tcp, authenticationDenied, invalidCallsign, serverRejected, closed, other
}

enum V1ConnectionErrorClassifier {
    static let loginRejectedMarker = "V1 login failed for "

    static func hasServerErrorContext(_ message: String) -> Bool {
        message.contains(loginRejectedMarker)
    }

    static func serverErrorReason(_ message: String) -> String {
        guard let range = message.range(of: loginRejectedMarker) else { return "" }
        let rest = message[range.upperBound...]
        guard let separator = rest.range(of: ": ", options: .backwards) else { return "" }
        return String(rest[separator.upperBound...])
    }

    static func classify(_ message: String) -> V1ConnectionErrorKind {
        if message.isEmpty { return .none }
        if hasServerErrorContext(message) {
            switch serverErrorReason(message) {
            case "Access denied": return .authenticationDenied
            case "Invalid callsign": return .invalidCallsign
            default: return .serverRejected
            }
        }
        if message.contains("Could not resolve server name to IPv4") { return .dns }
        if message.contains("timed out") || message.contains("timeout") { return .timeout }
        if message.contains("Reflector closed") || message.contains("TCP connection closed") { return .closed }
        if message.contains("Connection refused") || message.contains("No route to host")
            || message.contains("Network is down") || message.contains("Network is unreachable")
            || (message.hasPrefix("Connect to ") && message.contains(" failed:")) { return .tcp }
        return .other
    }

    static func statusKey(_ kind: V1ConnectionErrorKind) -> String? {
        switch kind {
        case .dns: return "status.error_dns"
        case .timeout: return "status.error_timeout"
        case .tcp: return "status.error_tcp"
        case .authenticationDenied: return "status.error_auth_denied"
        case .invalidCallsign: return "status.error_callsign"
        case .serverRejected: return "status.error_server"
        case .closed: return "status.error_closed"
        case .none, .other: return nil
        }
    }

    static func specificStatusKey(for message: String) -> String? { statusKey(classify(message)) }
}

struct V1TxTimerWarningPolicy {
    static let windowSeconds = 10
    static let intervalSeconds = 2
    static let cueSeconds = [10, 8, 6, 4, 2]
    private var active = false
    private var startedAt: TimeInterval = 0
    private var deadline: TimeInterval = 0
    private var armed = [Bool](repeating: false, count: 5)
    private var emitted = [Bool](repeating: false, count: 5)
    var isActive: Bool { active }

    mutating func reset() {
        active = false
        startedAt = 0
        deadline = 0
        armed = [Bool](repeating: false, count: 5)
        emitted = [Bool](repeating: false, count: 5)
    }

    mutating func start(startedAt: TimeInterval, deadline: TimeInterval) {
        self.startedAt = startedAt
        self.deadline = deadline
        active = deadline > startedAt
        emitted = [Bool](repeating: false, count: 5)
        rearm()
    }

    mutating func updateDeadline(startedAt: TimeInterval, deadline: TimeInterval) {
        guard active, startedAt == self.startedAt else { return }
        self.deadline = deadline
        guard deadline > self.startedAt else { active = false; return }
        rearm()
    }

    mutating func poll(now: TimeInterval) -> Int {
        guard active, now < deadline else { return 0 }
        var due = 0
        for index in Self.cueSeconds.indices where armed[index] {
            if now < deadline - TimeInterval(Self.cueSeconds[index]) { continue }
            if !emitted[index] { due = Self.cueSeconds[index] }
            emitted[index] = true
        }
        return due
    }

    private mutating func rearm() {
        let duration = deadline - startedAt
        for index in Self.cueSeconds.indices {
            armed[index] = TimeInterval(Self.cueSeconds[index]) < duration
        }
    }
}

struct V1TxTimerSettings: Equatable {
    let lockSeconds: Int
    let holdSeconds: Int
    let lockMode: Bool

    init(lockSeconds: Int = 60, holdSeconds: Int = 61, lockMode: Bool = false) {
        self.lockSeconds = min(60, max(1, lockSeconds))
        self.holdSeconds = min(300, max(1, holdSeconds))
        self.lockMode = lockMode
    }
}

struct V1MonotonicTXDeadline {
    private(set) var deadline: TimeInterval?
    private(set) var didTimeout = false

    mutating func begin(at monotonicNow: TimeInterval, duration: Int) {
        deadline = monotonicNow + TimeInterval(max(1, duration))
        didTimeout = false
    }

    mutating func clear() {
        deadline = nil
        didTimeout = false
    }

    var absoluteDeadline: TimeInterval? { deadline }

    mutating func remaining(at monotonicNow: TimeInterval) -> Int {
        guard let deadline else { return -1 }
        let remaining = deadline - monotonicNow
        guard remaining > 0 else {
            didTimeout = true
            return 0
        }
        return Int(ceil(remaining))
    }
}

struct V1ReconnectCountdownPolicy {
    static func remainingSeconds(deadline: TimeInterval?, now: TimeInterval) -> Int? {
        guard let deadline else { return nil }
        return max(0, Int(ceil(deadline - now)))
    }
}

struct V1ChannelBusyDisplayPolicy {
    /// Elapsed whole seconds to show for the current remote talker's turn, or -1
    /// when the channel is not busy with another station. A repeated TalkerStart
    /// for the same talker must not restart the counter — only a new turn does.
    static func elapsedSeconds(activeTalker: String,
                               callsign: String,
                               talkerTurnStartUptime: TimeInterval?,
                               now: TimeInterval) -> Int {
        guard activeTalker != "NONE", activeTalker != callsign,
              let talkerTurnStartUptime else { return -1 }
        return max(0, Int(now - talkerTurnStartUptime))
    }

    /// A TalkerStart begins a new turn only when the talker actually changes; a
    /// repeated start for the same talker keeps the running counter.
    static func talkerStartBeginsNewTurn(previousTalker: String,
                                         announcedTalker: String) -> Bool {
        previousTalker != announcedTalker
    }
}

struct V1ReconnectPolicy {
    private(set) var attempt = 0

    mutating func nextDelay() -> TimeInterval {
        defer { attempt += 1 }
        return attempt < 2 ? 2.5 : 10
    }

    mutating func resetAfterSuccess() { attempt = 0 }
}

struct V1ReconnectController {
    private(set) var generation: UInt64 = 0
    private(set) var connectionIntent = false
    private(set) var autoReconnectEnabled = false
    private var hasRegisteredSuccessfully = false
    private var retryAttempt = 0

    mutating func setAutoReconnectEnabled(_ enabled: Bool) {
        autoReconnectEnabled = enabled
    }

    mutating func startIntent() -> UInt64 {
        generation &+= 1
        connectionIntent = true
        hasRegisteredSuccessfully = false
        retryAttempt = 0
        return generation
    }

    mutating func stopIntent() -> UInt64 {
        generation &+= 1
        connectionIntent = false
        hasRegisteredSuccessfully = false
        retryAttempt = 0
        return generation
    }

    mutating func markUDPRegistered() {
        hasRegisteredSuccessfully = true
        retryAttempt = 0
    }

    mutating func cleanupAndScheduleRetry() -> (generation: UInt64, delay: TimeInterval)? {
        guard connectionIntent, autoReconnectEnabled, hasRegisteredSuccessfully else { return nil }
        let delay: TimeInterval = retryAttempt < 2 ? 2.5 : 10
        retryAttempt += 1
        return (generation, delay)
    }

    mutating func cancelPendingRetry() -> UInt64 {
        stopIntent()
    }

    func isCurrent(_ candidate: UInt64) -> Bool {
        connectionIntent && generation == candidate
    }
}

struct V1RestartRequestPolicy {
    private(set) var generation: UInt64 = 0

    mutating func request() -> UInt64 {
        generation &+= 1
        return generation
    }

    mutating func cancelPending() -> UInt64 {
        generation &+= 1
        return generation
    }

    func isCurrent(_ candidate: UInt64) -> Bool { generation == candidate }
}

enum V1TonePlaybackState: Equatable {
    case starting
    case playing
    case finished
    case failed
    case cancelled
    case stale
}

struct V1TonePlaybackSnapshot: Equatable {
    let state: V1TonePlaybackState
    let finishedAt: TimeInterval?
}

struct V1ToneCaptureStartPolicy {
    static let captureTail: TimeInterval = 0.100

    enum Phase: Equatable {
        case idle
        case waitingForTone
        case waitingForTail
        case captureStarting
        case captureReady
        case started
        case cancelled
        case failed
    }

    enum Decision: Equatable { case wait, startCapture, openCapture, cancel, fail }

    private(set) var phase: Phase = .idle
    private(set) var requestGeneration: Int?
    private(set) var toneToken: UInt64?
    private var captureDeadline: TimeInterval?

    mutating func begin(requestGeneration: Int, toneToken: UInt64) {
        self.requestGeneration = requestGeneration
        self.toneToken = toneToken
        captureDeadline = nil
        phase = .waitingForTone
    }

    mutating func advance(now: TimeInterval,
                          requestGeneration currentRequestGeneration: Int,
                          toneToken currentToneToken: UInt64,
                          hasPTTRequest: Bool,
                          isRunning: Bool,
                          isUDPReady: Bool,
                          isBusy: Bool,
                          playback: V1TonePlaybackSnapshot,
                          outputTail: TimeInterval) -> Decision {
        guard requestGeneration == currentRequestGeneration,
              toneToken == currentToneToken,
              hasPTTRequest, isRunning, isUDPReady, !isBusy else {
            phase = .cancelled
            return .cancel
        }
        if phase == .waitingForTail || phase == .captureStarting || phase == .captureReady,
           playback.state != .finished || playback.finishedAt == nil {
            phase = playback.state == .failed ? .failed : .cancelled
            return playback.state == .failed ? .fail : .cancel
        }

        switch phase {
        case .waitingForTone:
            switch playback.state {
            case .starting, .playing:
                return .wait
            case .finished:
                guard let finishedAt = playback.finishedAt else {
                    phase = .failed
                    return .fail
                }
                captureDeadline = finishedAt + max(0, outputTail)
                phase = .waitingForTail
                return advanceTail(now: now)
            case .failed:
                phase = .failed
                return .fail
            case .cancelled, .stale:
                phase = .cancelled
                return .cancel
            }
        case .waitingForTail:
            guard playback.state == .finished, playback.finishedAt != nil else {
                phase = playback.state == .failed ? .failed : .cancelled
                return playback.state == .failed ? .fail : .cancel
            }
            return advanceTail(now: now)
        case .captureStarting:
            return .wait
        case .captureReady:
            phase = .started
            return .openCapture
        case .started:
            return .wait
        case .idle, .cancelled:
            return .cancel
        case .failed:
            return .fail
        }
    }

    mutating func captureDidStart() {
        guard phase == .captureStarting else { return }
        phase = .captureReady
    }

    mutating func cancel() {
        phase = .cancelled
        captureDeadline = nil
    }

    private mutating func advanceTail(now: TimeInterval) -> Decision {
        guard let captureDeadline else {
            phase = .failed
            return .fail
        }
        guard now >= captureDeadline else { return .wait }
        phase = .captureStarting
        return .startCapture
    }
}

struct V1StartupConnectPolicy {
    private(set) var didAttempt = false

    mutating func claim(validConfiguration: Bool) -> Bool {
        guard !didAttempt else { return false }
        didAttempt = true
        return validConfiguration
    }
}

struct V1PTTGenerationPolicy {
    static func isCurrent(_ request: Int,
                          current: Int,
                          hasIntent: Bool,
                          isRunning: Bool) -> Bool {
        request == current && hasIntent && isRunning
    }
}

struct V1TXFirstAudioFramePolicy {
    private(set) var didStart = false

    mutating func firstFrameSent() -> Bool {
        guard !didStart else { return false }
        didStart = true
        return true
    }

    mutating func reset() { didStart = false }
}

struct V1TXTurnOwnershipPolicy {
    private(set) var ownerGeneration: Int?

    mutating func begin(generation: Int) -> Bool {
        guard ownerGeneration == nil else { return false }
        ownerGeneration = generation
        return true
    }

    func mustEndForGeneration(_ generation: Int) -> Bool {
        ownerGeneration != nil && ownerGeneration != generation
    }

    mutating func end() { ownerGeneration = nil }
}

struct V1TXSilenceFramePacingPolicy {
    static let interval: TimeInterval = 0.020
    private(set) var nextFrameAt: TimeInterval?

    mutating func begin(after firstFrameAt: TimeInterval) {
        nextFrameAt = firstFrameAt + Self.interval
    }

    mutating func shouldQueue(at monotonicNow: TimeInterval) -> Bool {
        guard let nextFrameAt, monotonicNow >= nextFrameAt else { return false }
        self.nextFrameAt = monotonicNow + Self.interval
        return true
    }

    mutating func reset() { nextFrameAt = nil }
}

struct V1TXBusyDrainPolicy {
    static func shouldDiscard(remoteBusy: Bool,
                              txActive: Bool,
                              hasPTTRequest: Bool,
                              hasPendingDrain: Bool) -> Bool {
        remoteBusy && (txActive || hasPTTRequest || hasPendingDrain)
    }
}

struct V1SessionIntentPolicy {
    private(set) var autoReconnectEnabled = false
    private(set) var shouldReconnect = false

    mutating func setAutoReconnectEnabled(_ enabled: Bool) {
        autoReconnectEnabled = enabled
    }

    mutating func unexpectedDisconnect() {
        shouldReconnect = autoReconnectEnabled
    }

    mutating func manualStop() {
        shouldReconnect = false
    }

    mutating func lifecycleCancel() {
        shouldReconnect = false
    }

    mutating func connectionSucceeded() {
        shouldReconnect = false
    }
}

enum V1TransmitStartTonePCM {
    static func samples(sampleRate: Int = 48_000) -> [Int16] {
        let count = sampleRate / 20
        let fade = max(1, sampleRate * 3 / 1_000)
        return (0..<count).map { index in
            let fadeIn = min(1.0, Double(index) / Double(fade))
            let fadeOut = min(1.0, Double(count - 1 - index) / Double(fade))
            let envelope = min(fadeIn, fadeOut)
            let wave = sin(2.0 * .pi * 300.0 * Double(index) / Double(sampleRate))
            return Int16((wave * envelope * 0.16 * Double(Int16.max)).rounded())
        }
    }

    static func wavData(sampleRate: Int = 48_000) -> Data {
        let pcm = samples(sampleRate: sampleRate)
        let dataBytes = pcm.count * MemoryLayout<Int16>.size
        var data = Data()
        func appendASCII(_ value: String) { data.append(contentsOf: value.utf8) }
        func appendLE16(_ value: UInt16) {
            data.append(UInt8(value & 0xff)); data.append(UInt8(value >> 8))
        }
        func appendLE32(_ value: UInt32) {
            appendLE16(UInt16(value & 0xffff)); appendLE16(UInt16(value >> 16))
        }
        appendASCII("RIFF"); appendLE32(UInt32(36 + dataBytes)); appendASCII("WAVEfmt ")
        appendLE32(16); appendLE16(1); appendLE16(1); appendLE32(UInt32(sampleRate))
        appendLE32(UInt32(sampleRate * 2)); appendLE16(2); appendLE16(16)
        appendASCII("data"); appendLE32(UInt32(dataBytes))
        for sample in pcm { appendLE16(UInt16(bitPattern: sample)) }
        return data
    }
}

struct V1PhysicalPTTReleasePolicy {
    private(set) var physicalHeld = false
    private(set) var releaseInhibited = false

    mutating func setPhysicalHeld(_ held: Bool) {
        physicalHeld = held
        if !held { releaseInhibited = false }
    }

    mutating func timedOut() {
        if physicalHeld { releaseInhibited = true }
    }

    var permitsPTTRequest: Bool { !releaseInhibited }
}
