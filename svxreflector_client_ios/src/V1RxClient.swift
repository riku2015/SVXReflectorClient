import AVFoundation
import Combine
import Darwin
import Foundation
import UIKit

private enum V1ClientError: Error, LocalizedError {
    case message(String)
    case authenticationRejected(String)
    case cancelled

    var errorDescription: String? {
        switch self {
        case .message(let value): return value
        case .authenticationRejected(let value): return value
        case .cancelled: return "Connection cancelled"
        }
    }
}

final class V1RxClient: ObservableObject {
    /// No built-in default host: a fresh install starts with no target and
    /// must not connect until the user enters and saves a valid one.
    /// Stored and legacy server settings are preserved as-is.
    static let serverHost = ""
    static let serverPort: UInt16 = 5300

    @Published private(set) var status = "Disconnected"
    @Published private(set) var isActive = false
    @Published private(set) var isUDPRegistered = false
    @Published private(set) var isPTTRequested = false
    @Published private(set) var isTransmitting = false
    @Published private(set) var callsign = "—"
    @Published private(set) var talker = "NONE"
    @Published private(set) var receivedAudioPackets = 0
    @Published private(set) var rxOutputDiagnostic = "RX output: waiting"
    @Published private(set) var txDiagnostic = "TX: not started"
    @Published private(set) var txRemainingSeconds: Int = -1
    @Published private(set) var isTxTimedOut: Bool = false
    @Published private(set) var txTimeoutCount: UInt64 = 0
    @Published private(set) var rxMeterSourceActive = false
    @Published private(set) var meterEpoch: UInt64 = 0
    @Published private(set) var reconnectWaitSeconds: Int?
    @Published private(set) var lastFailureMessage = ""
    /// Elapsed whole seconds of the current remote talker's turn, or -1 when the
    /// channel is not busy with another station. Driven monotonically from the
    /// receive loop and reset on speaker change/end/disconnect.
    @Published private(set) var channelBusyElapsedSeconds: Int = -1

    private let stateLock = NSLock()
    private var historyHandle: OpaquePointer?
    private var liveActivityObserver: ((IOSLiveActivityRuntimeSnapshot) -> Void)?
    private var meterSourceGeneration: UInt64 = 0
    private let sessionQueue = DispatchQueue(label: "svxreflector.ios.v1-session")
    private var running = false
    private var workerActive = false
    private var tcpSocket: Int32 = -1
    private var udpSocket: Int32 = -1
    private var pttRequestGeneration = 0
    private var pttIntent = false
    private var txRequested = false
    private var txWireActive = false
    private var reconnectController = V1ReconnectController()
    private var restartRequests = V1RestartRequestPolicy()
    private var retryWorkItem: DispatchWorkItem?
    private var reconnectDeadlineUptime: TimeInterval?
    private var sessionConfiguration: (host: String, port: UInt16, username: String, password: String)?
    private var transmitBassPercent = 0
    private var transmitTreblePercent = 0
    private var rxVolumePercent = 100
    private var micGainPercent = 100
    private var pttLockSeconds = 60
    private var pttHoldSeconds = 61
    private var pttLockMode = false
    private var pttPhysicalHeld = false
    private var pttReleaseInhibited = false
    private var interruptionObserver: NSObjectProtocol?
    private let txStartTonePlayer = V1TransmitStartTonePlayer()
    private let txTimerWarningTonePlayer = V1TransmitStartTonePlayer()

    private static let msgHeartbeat: UInt16 = 1
    private static let msgAuthChallenge: UInt16 = 10
    private static let msgAuthOK: UInt16 = 12
    private static let msgError: UInt16 = 13
    private static let msgServerInfo: UInt16 = 100
    private static let msgTalkerStart: UInt16 = 104
    private static let msgTalkerStop: UInt16 = 105
    private static let udpHeartbeat: UInt16 = 1
    private static let udpAudio: UInt16 = 101
    private static let udpFlush: UInt16 = 102
    private static let udpAllFlushed: UInt16 = 103

    init() {
        interruptionObserver = NotificationCenter.default.addObserver(
            forName: AVAudioSession.interruptionNotification,
            object: AVAudioSession.sharedInstance(),
            queue: .main
        ) { [weak self] notification in
            guard let rawValue = notification.userInfo?[AVAudioSessionInterruptionTypeKey] as? UInt,
                  let type = AVAudioSession.InterruptionType(rawValue: rawValue),
                  type == .began else { return }
            self?.setPTTRequested(false)
            self?.publishStatus("Microphone transmission stopped by an audio interruption")
        }
    }

    deinit {
        if let interruptionObserver {
            NotificationCenter.default.removeObserver(interruptionObserver)
        }
    }

    func setHistoryHandle(_ handle: OpaquePointer?) {
        stateLock.lock()
        historyHandle = handle
        stateLock.unlock()
    }

    func setLiveActivityObserver(_ observer: ((IOSLiveActivityRuntimeSnapshot) -> Void)?) {
        liveActivityObserver = observer
        publishLiveActivitySnapshot()
    }

    private func publishLiveActivitySnapshot(freshnessPulse: Bool = false) {
        let publish = { [weak self] in
            guard let self else { return }
            self.liveActivityObserver?(IOSLiveActivityRuntimeSnapshot(
                isActive: self.isActive,
                isUDPRegistered: self.isUDPRegistered,
                status: self.status,
                talker: self.talker,
                isFreshnessPulse: freshnessPulse))
        }
        if Thread.isMainThread { publish() }
        else { DispatchQueue.main.async(execute: publish) }
    }

    private func currentHistoryHandle() -> OpaquePointer? {
        stateLock.lock()
        let handle = historyHandle
        stateLock.unlock()
        return handle
    }

    private func resetRXMeterSource(incrementEpoch: Bool) {
        stateLock.lock()
        meterSourceGeneration &+= 1
        let generation = meterSourceGeneration
        stateLock.unlock()
        DispatchQueue.main.async {
            self.stateLock.lock()
            let isCurrent = self.meterSourceGeneration == generation
            self.stateLock.unlock()
            guard isCurrent else { return }
            self.rxMeterSourceActive = false
            if incrementEpoch { self.meterEpoch &+= 1 }
        }
    }

    private func publishRXMeterSource(_ active: Bool, newTurn: Bool = false) {
        stateLock.lock()
        let generation = meterSourceGeneration
        stateLock.unlock()
        DispatchQueue.main.async {
            self.stateLock.lock()
            let isCurrent = self.meterSourceGeneration == generation
            self.stateLock.unlock()
            guard isCurrent else { return }
            self.rxMeterSourceActive = active
            if newTurn { self.meterEpoch &+= 1 }
        }
    }

    func start(serverHost: String,
               serverPort: UInt16,
               username: String,
               password: String) {
        startInternal(serverHost: serverHost,
                      serverPort: serverPort,
                      username: username,
                      password: password,
                      restartRequest: nil)
    }

    private func startInternal(serverHost: String,
                               serverPort: UInt16,
                               username: String,
                               password: String,
                               restartRequest: UInt64?) {
        stateLock.lock()
        guard restartRequest.map({ restartRequests.isCurrent($0) }) ?? true,
              !workerActive else {
            stateLock.unlock()
            return
        }
        retryWorkItem?.cancel()
        retryWorkItem = nil
        setReconnectDeadlineLocked(nil)
        let generation = reconnectController.startIntent()
        sessionConfiguration = (serverHost, serverPort, username, password)
        workerActive = true
        running = true
        pttRequestGeneration += 1
        pttIntent = false
        txRequested = false
        stateLock.unlock()

        DispatchQueue.main.async {
            self.isActive = true
            self.isUDPRegistered = false
            self.isPTTRequested = false
            self.isTransmitting = false
            self.publishLiveActivitySnapshot()
        }
        let runSession: () -> Void = { [weak self] in
            self?.runSession(serverHost: serverHost,
                             serverPort: serverPort,
                             username: username,
                             password: password,
                             generation: generation)
        }
        if restartRequest == nil {
            sessionQueue.async(execute: runSession)
        } else {
            runSession()
        }
    }

    func restart(serverHost: String,
                 serverPort: UInt16,
                 username: String,
                 password: String) {
        stateLock.lock()
        pttRequestGeneration += 1
        pttIntent = false
        txRequested = false
        running = false
        _ = restartRequests.cancelPending()
        _ = reconnectController.stopIntent()
        retryWorkItem?.cancel()
        retryWorkItem = nil
        setReconnectDeadlineLocked(nil)
        let request = restartRequests.request()
        stateLock.unlock()
        resetRXMeterSource(incrementEpoch: true)
        closeActiveSockets()
        publishStatus("Disconnecting…")
        DispatchQueue.main.async {
            self.isActive = false
            self.isUDPRegistered = false
            self.isPTTRequested = false
            self.isTransmitting = false
            self.publishLiveActivitySnapshot()
        }
        sessionQueue.async { [weak self] in
            self?.startInternal(serverHost: serverHost,
                                serverPort: serverPort,
                                username: username,
                                password: password,
                                restartRequest: request)
        }
    }

    func setRxVolumePercent(_ percent: Int) {
        let value = max(0, min(100, percent))
        stateLock.lock()
        rxVolumePercent = value
        stateLock.unlock()
        svx_audio_rx_set_volume_percent(Int32(value))
    }

    func setMicGainPercent(_ percent: Int) {
        let value = max(0, min(200, percent))
        stateLock.lock()
        micGainPercent = value
        stateLock.unlock()
        svx_audio_tx_set_gain_percent(Int32(value))
    }

    func setAutoReconnectEnabled(_ enabled: Bool) {
        stateLock.lock()
        reconnectController.setAutoReconnectEnabled(enabled)
        if !enabled { setReconnectDeadlineLocked(nil) }
        var cancelledGeneration: UInt64?
        if !enabled && !workerActive && reconnectController.connectionIntent {
            retryWorkItem?.cancel()
            retryWorkItem = nil
            cancelledGeneration = reconnectController.cancelPendingRetry()
        }
        stateLock.unlock()
        if let cancelledGeneration {
            DispatchQueue.main.async {
                self.stateLock.lock()
                let isCurrent = self.reconnectController.generation == cancelledGeneration
                self.stateLock.unlock()
                guard isCurrent else { return }
                self.isActive = false
                self.isUDPRegistered = false
                self.isPTTRequested = false
                self.isTransmitting = false
                self.status = "Disconnected"
                self.publishLiveActivitySnapshot()
            }
        }
    }

    func setTransmitTonePercent(bass: Int, treble: Int) {
        let bassValue = max(0, min(100, bass))
        let trebleValue = max(0, min(100, treble))
        stateLock.lock()
        transmitBassPercent = bassValue
        transmitTreblePercent = trebleValue
        stateLock.unlock()
        svx_audio_tx_set_tone_percent(Int32(bassValue), Int32(trebleValue))
    }

    func setPttTimerSettings(lockSeconds: Int, holdSeconds: Int, lockMode: Bool) {
        let settings = V1TxTimerSettings(lockSeconds: lockSeconds,
                                         holdSeconds: holdSeconds,
                                         lockMode: lockMode)
        stateLock.lock()
        pttLockSeconds = settings.lockSeconds
        pttHoldSeconds = settings.holdSeconds
        pttLockMode = settings.lockMode
        stateLock.unlock()
    }

    func setPTTPhysicalHeld(_ held: Bool) {
        stateLock.lock()
        pttPhysicalHeld = held
        if !held {
            pttReleaseInhibited = false
        }
        stateLock.unlock()
    }

    private func recordTXTimeout() {
        stateLock.lock()
        if pttPhysicalHeld {
            pttReleaseInhibited = true
        }
        stateLock.unlock()
        DispatchQueue.main.async {
            self.txRemainingSeconds = 0
            self.isTxTimedOut = true
            self.txTimeoutCount &+= 1
        }
    }

    func reportError(_ message: String) {
        publishStatus("Failed: \(message)")
    }

    func setPTTRequested(_ requested: Bool) {
        stateLock.lock()
        let inhibited = pttReleaseInhibited
        stateLock.unlock()
        guard !requested || !inhibited else {
            publishStatus("PTT is inhibited until all physical controls are released")
            return
        }
        guard requested else {
            stateLock.lock()
            pttRequestGeneration += 1
            pttIntent = false
            txRequested = false
            stateLock.unlock()
            txTimerWarningTonePlayer.stop()
            DispatchQueue.main.async {
                self.isPTTRequested = false
            }
            return
        }

        guard isActive else {
            publishStatus("Connect to the reflector before using PTT")
            return
        }
        guard isUDPRegistered else {
            publishStatus("PTT is locked until UDP registration is verified")
            return
        }
        guard talker == "NONE" || talker == callsign else {
            publishStatus("Channel busy: \(talker)")
            return
        }

        stateLock.lock()
        pttRequestGeneration += 1
        let generation = pttRequestGeneration
        pttIntent = true
        txRequested = false
        stateLock.unlock()
        isPTTRequested = true

        let audioSession = AVAudioSession.sharedInstance()
        switch audioSession.recordPermission {
        case .granted:
            activatePTTRequest(generation: generation)
        case .denied:
            cancelPTTRequest(generation: generation,
                             status: "Microphone permission is disabled in iOS Settings")
        case .undetermined:
            publishStatus("Waiting for microphone permission…")
            audioSession.requestRecordPermission { [weak self] granted in
                DispatchQueue.main.async {
                    guard let self else { return }
                    if granted {
                        self.activatePTTRequest(generation: generation)
                    } else {
                        self.cancelPTTRequest(
                            generation: generation,
                            status: "Microphone permission was not granted")
                    }
                }
            }
        @unknown default:
            cancelPTTRequest(generation: generation,
                             status: "Microphone permission is unavailable")
        }
    }

    func stop() {
        stateLock.lock()
        pttRequestGeneration += 1
        pttIntent = false
        txRequested = false
        running = false
        let preserveSocketsForTXFlush = txWireActive
        _ = restartRequests.cancelPending()
        _ = reconnectController.stopIntent()
        retryWorkItem?.cancel()
        retryWorkItem = nil
        setReconnectDeadlineLocked(nil)
        stateLock.unlock()
        resetRXMeterSource(incrementEpoch: true)
        txTimerWarningTonePlayer.stop()
        if !preserveSocketsForTXFlush { closeActiveSockets() }
        publishStatus("Disconnecting…")
        DispatchQueue.main.async {
            self.isActive = false
            self.isUDPRegistered = false
            self.isPTTRequested = false
            self.isTransmitting = false
            self.publishLiveActivitySnapshot()
        }
    }

    private var isRunning: Bool {
        stateLock.lock()
        defer { stateLock.unlock() }
        return running
    }

    private var hasPTTRequest: Bool {
        stateLock.lock()
        defer { stateLock.unlock() }
        return txRequested && pttIntent && running
    }

    private func enableCaptureForCurrentPTTRequest(generation: Int) -> Bool {
        stateLock.lock()
        defer { stateLock.unlock() }
        guard running, txRequested, pttIntent,
              pttRequestGeneration == generation else { return false }
        svx_audio_tx_set_capture_enabled(true)
        return true
    }

    private var currentPTTRequestGeneration: Int {
        stateLock.lock()
        defer { stateLock.unlock() }
        return pttRequestGeneration
    }

    private func isCurrentPTTRequest(generation: Int) -> Bool {
        stateLock.lock()
        defer { stateLock.unlock() }
        return V1PTTGenerationPolicy.isCurrent(
            generation,
            current: pttRequestGeneration,
            hasIntent: pttIntent && txRequested,
            isRunning: running)
    }

    private func activatePTTRequest(generation: Int) {
        stateLock.lock()
        guard V1PTTGenerationPolicy.isCurrent(generation,
                                               current: pttRequestGeneration,
                                               hasIntent: pttIntent,
                                               isRunning: running) else {
            stateLock.unlock()
            return
        }
        txRequested = true
        stateLock.unlock()
        publishStatus("Microphone ready; starting transmission…")
    }

    private func cancelPTTRequest(generation: Int, status: String) {
        stateLock.lock()
        guard V1PTTGenerationPolicy.isCurrent(generation,
                                               current: pttRequestGeneration,
                                               hasIntent: pttIntent,
                                               isRunning: running) else {
            stateLock.unlock()
            return
        }
        pttIntent = false
        txRequested = false
        stateLock.unlock()
        DispatchQueue.main.async {
            self.isPTTRequested = false
            self.status = status
        }
    }

    private func clearPTTRequestFromWorker(status: String,
                                            ifGeneration generation: Int? = nil) {
        stateLock.lock()
        if let generation,
           pttRequestGeneration != generation || !pttIntent || !txRequested {
            stateLock.unlock()
            return
        }
        pttRequestGeneration += 1
        pttIntent = false
        txRequested = false
        stateLock.unlock()
        DispatchQueue.main.async {
            self.isPTTRequested = false
            self.status = status
        }
    }

    private func runSession(serverHost: String,
                            serverPort: UInt16,
                            username: String,
                            password: String,
                            generation: UInt64) {
        resetRXMeterSource(incrementEpoch: true)
        publishCallsign("—")
        publishTalker("NONE")
        publishChannelBusyElapsed(-1)
        publishReceivedAudioPackets(0)
        publishRXOutputDiagnostic("RX output: starting")
        publishTXDiagnostic("TX: not started")
        publishUDPRegistered(false)
        var audioIO: AudioIO?
        var audioRxInitialized = false
        var audioTxInitialized = false
        var historyGeneration: UInt64 = 0
        var failure: String?

        defer {
            txStartTonePlayer.stop()
            txTimerWarningTonePlayer.stop()
            if historyGeneration != 0, let history = currentHistoryHandle() {
                svx_history_session_end(history, historyGeneration)
            }
            resetRXMeterSource(incrementEpoch: true)
            svx_audio_tx_set_capture_enabled(false)
            audioIO?.stop()
            svx_audio_tx_wait_capture_idle()
            if audioTxInitialized {
                svx_audio_tx_release()
            }
            if audioRxInitialized {
                svx_audio_rx_release()
            }
            closeActiveSockets()

            stateLock.lock()
            running = false
            workerActive = false
            txWireActive = false
            pttIntent = false
            txRequested = false
            let retry = reconnectController.cleanupAndScheduleRetry()
            if retry == nil { setReconnectDeadlineLocked(nil) }
            let uiGeneration: UInt64
            if retry == nil && reconnectController.connectionIntent {
                uiGeneration = reconnectController.stopIntent()
            } else {
                uiGeneration = reconnectController.generation
            }
            stateLock.unlock()

            if let retry {
                scheduleReconnect(after: retry.delay, generation: retry.generation)
            }
            DispatchQueue.main.async {
                self.stateLock.lock()
                let isCurrent = self.reconnectController.generation == uiGeneration
                self.stateLock.unlock()
                guard isCurrent else { return }
                self.isActive = retry != nil
                self.isUDPRegistered = false
                self.isPTTRequested = false
                self.isTransmitting = false
                self.callsign = "—"
                self.talker = "NONE"
                self.channelBusyElapsedSeconds = -1
                self.receivedAudioPackets = 0
                self.rxOutputDiagnostic = "RX output: stopped"
                if let retry {
                    self.status = "Reconnecting in \(retry.delay)s…"
                } else if let failure {
                    self.status = "Failed: \(failure)"
                } else {
                    self.status = "Disconnected"
                }
                self.lastFailureMessage = failure ?? ""
                self.publishLiveActivitySnapshot()
            }
        }

        do {
            publishStatus("Connecting to \(serverHost):\(serverPort)")
            let resolvedIPv4: String
            do {
                resolvedIPv4 = try V1IPv4EndpointResolver.resolve(host: serverHost) {
                    Self.lookupIPv4(host: $0)
                }
            } catch V1IPv4EndpointResolver.ResolutionError.invalidIPv4 {
                throw V1ClientError.message("Server must be IPv4")
            } catch {
                throw V1ClientError.message("Could not resolve server name to IPv4")
            }
            let session = try connectAndAuthenticate(serverHost: resolvedIPv4,
                                                      serverPort: serverPort,
                                                      username: username,
                                                      password: password)
            publishCallsign(session.callsign)
            guard isRunning else { throw V1ClientError.cancelled }

            guard svx_audio_rx_initialize() else {
                throw V1ClientError.message("Could not initialize the OPUS RX decoder")
            }
            audioRxInitialized = true
            guard svx_audio_tx_initialize() else {
                throw V1ClientError.message("Could not initialize the OPUS TX encoder")
            }
            audioTxInitialized = true
            historyGeneration = currentHistoryHandle().map { history in
                let endpoint = "\(serverHost):\(serverPort)"
                return session.callsign.withCString { callsign in
                    endpoint.withCString { endpoint in
                        svx_history_session_begin(history, callsign, endpoint)
                    }
                }
            } ?? 0
            stateLock.lock()
            let cachedRXVolume = rxVolumePercent
            let cachedMicGain = micGainPercent
            let cachedBass = transmitBassPercent
            let cachedTreble = transmitTreblePercent
            stateLock.unlock()
            svx_audio_rx_set_volume_percent(Int32(cachedRXVolume))
            svx_audio_tx_set_gain_percent(Int32(cachedMicGain))
            svx_audio_tx_set_tone_percent(Int32(cachedBass), Int32(cachedTreble))

            let output = AudioIO()
            audioIO = output
            try output.start()

            let udp = try createUDPSocket()
            guard registerSocket(udp, isTCP: false) else {
                throw V1ClientError.cancelled
            }
            try connectSocket(udp, host: resolvedIPv4, port: serverPort)

            var nextSequence: UInt16 = 0
            try sendUDPHeartbeat(socket: udp, clientID: session.clientID,
                                 sequence: nextSequence)
            nextSequence &+= 1
            publishStatus("Registering UDP as \(session.callsign)")
            try runReceiveLoop(session: session, udpSocket: udp,
                               nextSequence: nextSequence, audioIO: output,
                               historyGeneration: historyGeneration)
        } catch V1ClientError.cancelled {
        } catch {
            if isRunning {
                failure = error.localizedDescription
            }
        }
    }

    private func scheduleReconnect(after delay: TimeInterval, generation: UInt64) {
        let work = DispatchWorkItem { [weak self] in
            guard let self else { return }
            self.stateLock.lock()
            guard self.reconnectController.isCurrent(generation),
                  self.reconnectController.autoReconnectEnabled,
                  !self.workerActive,
                  let configuration = self.sessionConfiguration else {
                self.stateLock.unlock()
                return
            }
            self.retryWorkItem = nil
            self.setReconnectDeadlineLocked(nil)
            self.workerActive = true
            self.running = true
            self.stateLock.unlock()

            self.runSession(serverHost: configuration.host,
                            serverPort: configuration.port,
                            username: configuration.username,
                            password: configuration.password,
                            generation: generation)
        }
        stateLock.lock()
        guard reconnectController.isCurrent(generation) else {
            stateLock.unlock()
            return
        }
        retryWorkItem?.cancel()
        retryWorkItem = work
        setReconnectDeadlineLocked(ProcessInfo.processInfo.systemUptime + delay)
        stateLock.unlock()
        sessionQueue.asyncAfter(deadline: .now() + delay, execute: work)
    }

    private struct LoginSession {
        let tcpSocket: Int32
        let clientID: UInt16
        let callsign: String
    }

    private func connectAndAuthenticate(serverHost: String,
                                        serverPort: UInt16,
                                        username: String,
                                        password: String) throws -> LoginSession {
        let loginDeadline = ProcessInfo.processInfo.systemUptime + 15
        let callsign = IOSCallsign.uppercase(username)
            .trimmingCharacters(in: .whitespacesAndNewlines)
        let host = serverHost.trimmingCharacters(in: .whitespacesAndNewlines)
        // No fallback identity or address: an explicit, valid host and username and a non-zero port are required before any socket use.
        guard !host.isEmpty, serverPort != 0, !callsign.isEmpty else {
            throw V1ClientError.message("Server address, port and username are required")
        }
        do {
            guard isRunning else { throw V1ClientError.cancelled }
            publishStatus("Connecting as \(callsign)")

            let socket = try createTCPSocket()
            guard registerSocket(socket, isTCP: true) else {
                throw V1ClientError.cancelled
            }

            do {
                try connectTCPSocket(socket, host: host, port: serverPort,
                                     loginDeadline: loginDeadline)
                guard ProcessInfo.processInfo.systemUptime < loginDeadline else {
                    throw V1ClientError.message("V1 login timed out after 15 seconds")
                }
                try sendFrame(try Self.makeVersionMessage(), socket: socket,
                              deadline: loginDeadline)

                let challengeFrame = try readFrame(socket: socket, deadline: loginDeadline)
                let challengeType = try Self.messageType(challengeFrame)
                if challengeType == Self.msgError {
                    throw V1ClientError.authenticationRejected(
                        try Self.readError(challengeFrame))
                }
                guard challengeType == Self.msgAuthChallenge else {
                    throw V1ClientError.message(
                        "Expected V1 authentication challenge, got type \(challengeType)")
                }

                var challengeReader = try MessageReader(challengeFrame)
                let challenge = try challengeReader.readByteVector()
                guard challengeReader.isAtEnd, challenge.count == 20 else {
                    throw V1ClientError.message("Reflector sent a malformed V1 challenge")
                }
                let digest = try Self.hmacSHA1(password: password, challenge: challenge)
                let authResponse = try Self.makeAuthResponse(
                    callsign: callsign, digest: digest)
                try sendFrame(authResponse, socket: socket, deadline: loginDeadline)

                var authenticated = false
                while isRunning {
                    guard ProcessInfo.processInfo.systemUptime < loginDeadline else {
                        throw V1ClientError.message("V1 login timed out after 15 seconds")
                    }
                    let payload = try readFrame(socket: socket, deadline: loginDeadline)
                    let type = try Self.messageType(payload)
                    if type == Self.msgError {
                        let reason = try Self.readError(payload)
                        if authenticated {
                            throw V1ClientError.message(
                                "Reflector closed the session: \(reason)")
                        }
                        throw V1ClientError.authenticationRejected(reason)
                    }
                    if type == Self.msgAuthOK {
                        guard payload.count == 2, !authenticated else {
                            throw V1ClientError.message("Malformed or duplicate V1 AuthOk")
                        }
                        authenticated = true
                    } else if type == Self.msgServerInfo {
                        guard authenticated else {
                            throw V1ClientError.message("Received ServerInfo before AuthOk")
                        }
                        let info = try Self.parseServerInfo(payload)
                        guard info.clientID != 0 else {
                            throw V1ClientError.message("Reflector assigned an invalid client ID")
                        }
                        guard info.codecs.first == "OPUS" else {
                            let codec = info.codecs.first ?? "none"
                            throw V1ClientError.message(
                                "This iOS client supports OPUS only; reflector selected \(codec)")
                        }
                        return LoginSession(tcpSocket: socket,
                                            clientID: info.clientID,
                                            callsign: callsign)
                    } else if type == Self.msgHeartbeat, payload.count != 2 {
                        throw V1ClientError.message("Malformed TCP heartbeat during login")
                    }
                }
                throw V1ClientError.cancelled
            } catch V1ClientError.authenticationRejected(let reason) {
                closeRegisteredSocket(socket, isTCP: true)
                throw V1ClientError.message("V1 login failed for \(callsign): \(reason)")
            } catch {
                closeRegisteredSocket(socket, isTCP: true)
                throw error
            }
        }
    }

    private func runReceiveLoop(session: LoginSession,
                                udpSocket: Int32,
                                nextSequence initialSequence: UInt16,
                                audioIO: AudioIO,
                                historyGeneration: UInt64) throws {
        var nextSequence = initialSequence
        var nextUDPHeartbeat = ProcessInfo.processInfo.systemUptime + 15
        var nextTCPHeartbeat = ProcessInfo.processInfo.systemUptime + 10
        var lastUDPReceive = ProcessInfo.processInfo.systemUptime
        var lastTCPReceive = lastUDPReceive
        var nextActivityFreshness = lastUDPReceive + 60
        var receivedUDPHeartbeat = false
        var haveSequence = false
        var lastSequence: UInt16 = 0
        var receivedAudioPackets = 0
        var activeTalker = "NONE"
        var rxSourceActive = false
        var talkerTurnStartUptime: TimeInterval?
        var lastPublishedChannelBusyElapsed = -1
        var lastRXAudioTime: TimeInterval = 0
        let history = currentHistoryHandle()
        var txActive = false
        var txFlushPending = false
        var padFinalFrame = false
        var txAudioPacketsSent = 0
        var txHistoryStarted = false
        var txHistoryInterrupted = false
        var pendingToneStart: V1ToneCaptureStartPolicy?
        var pendingToneToken: V1TransmitStartTonePlayer.Token?
        var pendingTonePTTGeneration: Int?
        var micReadyForTX = false
        var txFirstAudioFrame = V1TXFirstAudioFramePolicy()
        var txTurnOwnership = V1TXTurnOwnershipPolicy()
        var silenceFramePacing = V1TXSilenceFramePacingPolicy()
        var txDeadline = V1MonotonicTXDeadline()
        var txTimerWarning = V1TxTimerWarningPolicy()
        var lastPublishedTXRemaining = -1
        var nextTXDiagnostic = 0.0
        var nextRXDiagnostic = 0.0
        var encodedFrame = [UInt8](repeating: 0, count: 1275)
        var packet = [UInt8](repeating: 0, count: 1283)

        func endActiveTXForInterruption(interrupted: Bool) throws {
            guard txActive else { return }
            txHistoryInterrupted = txHistoryInterrupted || interrupted
            svx_audio_tx_set_capture_enabled(false)
            try audioIO.stopCapture()
            svx_audio_tx_wait_capture_idle()
            _ = svx_audio_tx_drain_capture_samples()
            txActive = false
            txFlushPending = true
            padFinalFrame = true
            micReadyForTX = false
            txTimerWarning.reset()
            txTimerWarningTonePlayer.stop()
            publishTransmitting(false)
        }

        while isRunning || txActive || txFlushPending || pendingToneStart != nil {
            if !isRunning {
                if var toneStart = pendingToneStart,
                   let toneToken = pendingToneToken {
                    let phaseBeforeCancel = toneStart.phase
                    toneStart.cancel()
                    txStartTonePlayer.cancel(toneToken)
                    if phaseBeforeCancel == .captureStarting || phaseBeforeCancel == .captureReady {
                        svx_audio_tx_set_capture_enabled(false)
                        try audioIO.stopCapture()
                        svx_audio_tx_wait_capture_idle()
                    }
                    svx_audio_tx_discard_pending()
                    pendingToneStart = nil
                    pendingToneToken = nil
                    pendingTonePTTGeneration = nil
                }
                try endActiveTXForInterruption(interrupted: true)
                if padFinalFrame {
                    _ = svx_audio_tx_drain_capture_samples()
                    txAudioPacketsSent += try sendAvailableAudio(
                        clientID: session.clientID, socket: udpSocket,
                        history: history, historyGeneration: historyGeneration,
                        historyCallsign: session.callsign,
                        historyStarted: &txHistoryStarted,
                        nextSequence: &nextSequence,
                        encodedFrame: &encodedFrame, packet: &packet,
                        padPartialFrame: true, maximumFrames: 1)
                    padFinalFrame = false
                }
                if txFlushPending {
                    try sendUDPFlush(socket: udpSocket, clientID: session.clientID,
                                     sequence: nextSequence)
                    nextSequence &+= 1
                    if let history {
                        if txHistoryStarted {
                            svx_history_tx_end(history, historyGeneration, txHistoryInterrupted)
                        }
                        svx_history_set_live_gate(history, rxSourceActive, false)
                    }
                    txHistoryStarted = false
                    txHistoryInterrupted = false
                    txFlushPending = false
                    txDeadline.clear()
                    txTimerWarning.reset()
                    txTimerWarningTonePlayer.stop()
                    txTurnOwnership.end()
                    silenceFramePacing.reset()
                    stateLock.lock()
                    txWireActive = false
                    stateLock.unlock()
                }
                continue
            }
            let now = ProcessInfo.processInfo.systemUptime
            if now >= nextActivityFreshness {
                publishLiveActivitySnapshot(freshnessPulse: true)
                nextActivityFreshness = now + 60
            }
            if now >= nextTCPHeartbeat {
                try sendFrame(Data([0, UInt8(Self.msgHeartbeat)]),
                              socket: session.tcpSocket)
                nextTCPHeartbeat = now + 10
            }
            if now >= nextUDPHeartbeat {
                try sendUDPHeartbeat(socket: udpSocket, clientID: session.clientID,
                                     sequence: nextSequence)
                nextSequence &+= 1
                nextUDPHeartbeat = now + 15
            }
            if now - lastTCPReceive > 30 {
                throw V1ClientError.message("TCP heartbeat timeout")
            }
            if now - lastUDPReceive > 125 {
                throw V1ClientError.message("UDP heartbeat timeout")
            }

            var descriptors = [
                pollfd(fd: session.tcpSocket, events: Int16(POLLIN), revents: 0),
                pollfd(fd: udpSocket, events: Int16(POLLIN), revents: 0)
            ]
            let ready = descriptors.withUnsafeMutableBufferPointer { buffer in
                Darwin.poll(buffer.baseAddress, nfds_t(buffer.count), 10)
            }
            if ready < 0 {
                if errno == EINTR { continue }
                if !isRunning { throw V1ClientError.cancelled }
                throw socketError("poll")
            }
            guard isRunning else { throw V1ClientError.cancelled }

            if ready > 0 && descriptors[0].revents & Int16(POLLIN | POLLHUP | POLLERR) != 0 {
                let payload = try readFrame(socket: session.tcpSocket)
                let type = try Self.messageType(payload)
                lastTCPReceive = ProcessInfo.processInfo.systemUptime
                if type == Self.msgError {
                    throw V1ClientError.message(
                        "Reflector closed the session: \(try Self.readError(payload))")
                }
                if type == Self.msgHeartbeat {
                    guard payload.count == 2 else {
                        throw V1ClientError.message("Malformed TCP heartbeat")
                    }
                } else if type == Self.msgTalkerStart || type == Self.msgTalkerStop {
                    var reader = try MessageReader(payload)
                    let announcedTalker = try reader.readString()
                    guard reader.isAtEnd else {
                        throw V1ClientError.message("Malformed V1 talker event")
                    }
                    let normalizedTalker = announcedTalker.isEmpty ? "UNKNOWN" : announcedTalker
                    if type == Self.msgTalkerStart {
                        if V1ChannelBusyDisplayPolicy.talkerStartBeginsNewTurn(
                            previousTalker: activeTalker, announcedTalker: normalizedTalker) {
                            talkerTurnStartUptime = ProcessInfo.processInfo.systemUptime
                        }
                        activeTalker = normalizedTalker
                        if let history {
                            activeTalker.withCString { svx_history_rx_talker_start(history, historyGeneration, $0) }
                        }
                        publishTalker(activeTalker)
                        publishStatus("Talker active: \(activeTalker)")
                    } else if activeTalker == normalizedTalker {
                        if let history {
                            let monotonicMs = Int64(ProcessInfo.processInfo.systemUptime * 1000)
                            activeTalker.withCString { cStr in
                                svx_history_rx_talker_stop(history, historyGeneration, cStr, monotonicMs)
                            }
                            svx_history_set_live_gate(history, false, txActive || pendingToneStart != nil)
                        }
                        rxSourceActive = false
                        publishRXMeterSource(false)
                        activeTalker = "NONE"
                        talkerTurnStartUptime = nil
                        publishTalker("NONE")
                        publishStatus("Online as \(session.callsign); RX ready")
                    }
                }
            }

            if ready > 0 && descriptors[1].revents & Int16(POLLIN | POLLHUP | POLLERR) != 0 {
                var datagram = [UInt8](repeating: 0, count: 8192)
                let length = datagram.withUnsafeMutableBytes { buffer in
                    Darwin.recv(udpSocket, buffer.baseAddress, buffer.count, 0)
                }
                if length < 0 {
                    if errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK {
                        continue
                    }
                    if !isRunning { throw V1ClientError.cancelled }
                    throw socketError("UDP receive")
                }
                guard length >= 6 else { continue }

                let type = Self.readU16(datagram, at: 0)
                let clientID = Self.readU16(datagram, at: 2)
                let sequence = Self.readU16(datagram, at: 4)
                if clientID != session.clientID ||
                    (haveSequence && !svx_is_forward_sequence16(sequence, lastSequence)) {
                    continue
                }
                lastSequence = sequence
                haveSequence = true
                lastUDPReceive = ProcessInfo.processInfo.systemUptime

                if type == Self.udpHeartbeat {
                    if length == 6 && !receivedUDPHeartbeat {
                        receivedUDPHeartbeat = true
                        stateLock.lock()
                        reconnectController.markUDPRegistered()
                        setReconnectDeadlineLocked(nil)
                        stateLock.unlock()
                        publishUDPRegistered(true)
                        publishStatus("Online as \(session.callsign); waiting for RX audio")
                        DispatchQueue.main.async { self.lastFailureMessage = "" }
                    }
                } else if type == Self.udpAudio {
                    guard length >= 8 else { continue }
                    let encodedLength = Int(Self.readU16(datagram, at: 6))
                    guard encodedLength > 0, encodedLength <= 4000,
                          length == 8 + encodedLength else { continue }
                    if let history {
                        svx_history_set_live_gate(history, true, txActive || pendingToneStart != nil)
                    }
                    let result = datagram.withUnsafeBufferPointer { buffer in
                        svx_audio_rx_queue_opus(buffer.baseAddress!.advanced(by: 8),
                                                encodedLength)
                    }
                    let receivedAt = ProcessInfo.processInfo.systemUptime
                    if result == 0 || result == 3, let history {
                        let observed = activeTalker == "NONE" ? "" : activeTalker
                        observed.withCString {
                            svx_history_rx_packet(history, historyGeneration,
                                datagram.withUnsafeBufferPointer { $0.baseAddress!.advanced(by: 8) },
                                encodedLength, $0,
                                Int64(receivedAt * 1000))
                        }
                    }
                    if result == 0 {
                        lastRXAudioTime = receivedAt
                        if !rxSourceActive {
                            rxSourceActive = true
                            publishRXMeterSource(true, newTurn: true)
                        }
                    }
                    if result == 0 && receivedAudioPackets == 0 {
                        publishStatus(activeTalker == "NONE"
                            ? "Receiving OPUS RX as \(session.callsign)"
                            : "Receiving OPUS RX from \(activeTalker)")
                    }
                    if result == 0 {
                        receivedAudioPackets += 1
                        if receivedAudioPackets == 1 || receivedAudioPackets % 25 == 0 {
                            publishReceivedAudioPackets(receivedAudioPackets)
                        }
                    }
                } else if type == Self.udpFlush || type == Self.udpAllFlushed {
                    guard length == 6 else { continue }
                    if type == Self.udpFlush, let history {
                        svx_history_rx_flush(history, historyGeneration,
                            Int64(ProcessInfo.processInfo.systemUptime * 1000))
                    }
                }
            }

            if let history {
                let monotonicMs = Int64(now * 1000)
                svx_history_poll_idle(history, historyGeneration, monotonicMs)
                if rxSourceActive && now - lastRXAudioTime > 0.7 {
                    rxSourceActive = false
                    publishRXMeterSource(false)
                    svx_history_set_live_gate(history, false, txActive || pendingToneStart != nil)
                }
            }
            let remoteBusy = activeTalker != "NONE" && activeTalker != session.callsign
            let channelBusyElapsed = V1ChannelBusyDisplayPolicy.elapsedSeconds(
                activeTalker: activeTalker, callsign: session.callsign,
                talkerTurnStartUptime: talkerTurnStartUptime, now: now)
            if channelBusyElapsed != lastPublishedChannelBusyElapsed {
                lastPublishedChannelBusyElapsed = channelBusyElapsed
                publishChannelBusyElapsed(channelBusyElapsed)
            }
            let txRemaining = txDeadline.remaining(
                at: ProcessInfo.processInfo.systemUptime)
            if txRemaining != lastPublishedTXRemaining {
                lastPublishedTXRemaining = txRemaining
                DispatchQueue.main.async { self.txRemainingSeconds = txRemaining }
            }
            if txActive, hasPTTRequest, txTimerWarning.isActive,
               txTimerWarning.poll(now: now) != 0 {
                let cueToken = txTimerWarningTonePlayer.start()
                if !hasPTTRequest { txTimerWarningTonePlayer.cancel(cueToken) }
            }
            let deadlineExpired = (txActive || padFinalFrame) && txDeadline.didTimeout
            if deadlineExpired {
                let timeoutOwnerGeneration = txTurnOwnership.ownerGeneration
                if txActive {
                    txHistoryInterrupted = true
                    svx_audio_tx_set_capture_enabled(false)
                    try audioIO.stopCapture()
                    svx_audio_tx_wait_capture_idle()
                    txActive = false
                    publishTransmitting(false)
                }
                svx_audio_tx_discard_pending()
                txFlushPending = true
                padFinalFrame = false
                lastPublishedTXRemaining = 0
                if let timeoutOwnerGeneration {
                    clearPTTRequestFromWorker(
                        status: "TX stopped: timer expired",
                        ifGeneration: timeoutOwnerGeneration)
                }
                recordTXTimeout()
                txTimerWarning.reset()
                txTimerWarningTonePlayer.stop()
            }
            let hasPendingDrain = padFinalFrame || txFlushPending
            if V1TXBusyDrainPolicy.shouldDiscard(remoteBusy: remoteBusy,
                                                 txActive: txActive,
                                                 hasPTTRequest: hasPTTRequest,
                                                 hasPendingDrain: hasPendingDrain) {
                if txActive {
                    txHistoryInterrupted = true
                    svx_audio_tx_set_capture_enabled(false)
                    try audioIO.stopCapture()
                    svx_audio_tx_discard_pending()
                    txActive = false
                    txFlushPending = true
                    txTimerWarning.reset()
                    txTimerWarningTonePlayer.stop()
                    publishTransmitting(false)
                    clearPTTRequestFromWorker(
                        status: "TX stopped: channel busy (\(activeTalker))")
                } else {
                    if hasPendingDrain {
                        svx_audio_tx_discard_pending()
                        padFinalFrame = false
                    }
                    if hasPTTRequest {
                        clearPTTRequestFromWorker(status: "Channel busy: \(activeTalker)")
                    }
                }
            }

            if txActive, txTurnOwnership.ownerGeneration != nil,
               txTurnOwnership.mustEndForGeneration(currentPTTRequestGeneration) {
                try endActiveTXForInterruption(interrupted: false)
                publishStatus("Finishing TX audio…")
            } else if txActive && !hasPTTRequest {
                try endActiveTXForInterruption(interrupted: false)
                publishStatus("Finishing TX audio…")
            }

            if var toneStart = pendingToneStart,
               let toneToken = pendingToneToken,
               let requestGeneration = pendingTonePTTGeneration {
                let phaseBeforeAdvance = toneStart.phase
                let playback = txStartTonePlayer.snapshot(for: toneToken)
                let audioSession = AVAudioSession.sharedInstance()
                let outputTail = max(0, audioSession.outputLatency + audioSession.ioBufferDuration)
                    + V1ToneCaptureStartPolicy.captureTail
                let decision = toneStart.advance(
                    now: ProcessInfo.processInfo.systemUptime,
                    requestGeneration: currentPTTRequestGeneration,
                    toneToken: toneToken,
                    hasPTTRequest: hasPTTRequest,
                    isRunning: isRunning,
                    isUDPReady: receivedUDPHeartbeat,
                    isBusy: remoteBusy,
                    playback: playback,
                    outputTail: outputTail)

                switch decision {
                case .wait:
                    pendingToneStart = toneStart
                case .cancel:
                    txStartTonePlayer.cancel(toneToken)
                    if phaseBeforeAdvance == .captureStarting || phaseBeforeAdvance == .captureReady {
                        svx_audio_tx_set_capture_enabled(false)
                        try audioIO.stopCapture()
                        svx_audio_tx_wait_capture_idle()
                    }
                    try endActiveTXForInterruption(interrupted: false)
                    svx_audio_tx_discard_pending()
                    pendingToneStart = nil
                    pendingToneToken = nil
                    pendingTonePTTGeneration = nil
                    clearPTTRequestFromWorker(status: "TX start cancelled",
                                               ifGeneration: requestGeneration)
                    if let history { svx_history_set_live_gate(history, rxSourceActive, txActive) }
                case .fail:
                    txStartTonePlayer.cancel(toneToken)
                    if phaseBeforeAdvance == .captureStarting || phaseBeforeAdvance == .captureReady {
                        svx_audio_tx_set_capture_enabled(false)
                        try audioIO.stopCapture()
                        svx_audio_tx_wait_capture_idle()
                    }
                    try endActiveTXForInterruption(interrupted: true)
                    svx_audio_tx_discard_pending()
                    pendingToneStart = nil
                    pendingToneToken = nil
                    pendingTonePTTGeneration = nil
                    if let history { svx_history_set_live_gate(history, rxSourceActive, txActive) }
                    publishTXDiagnostic("TX failed: local start-tone playback did not finish successfully")
                    clearPTTRequestFromWorker(
                        status: "Microphone TX failed: local start-tone playback failed",
                        ifGeneration: requestGeneration)
                case .startCapture:
                    guard isRunning, receivedUDPHeartbeat, !remoteBusy,
                          hasPTTRequest,
                          currentPTTRequestGeneration == requestGeneration else {
                        try endActiveTXForInterruption(interrupted: false)
                        toneStart.cancel()
                        txStartTonePlayer.cancel(toneToken)
                        pendingToneStart = nil
                        pendingToneToken = nil
                        pendingTonePTTGeneration = nil
                        svx_audio_tx_discard_pending()
                        if let history { svx_history_set_live_gate(history, rxSourceActive, txActive) }
                        continue
                    }
                    do {
                        try audioIO.startCapture()
                    } catch {
                        svx_audio_tx_set_capture_enabled(false)
                        try? audioIO.stopCapture()
                        svx_audio_tx_wait_capture_idle()
                        try endActiveTXForInterruption(interrupted: true)
                        svx_audio_tx_discard_pending()
                        toneStart.cancel()
                        txStartTonePlayer.cancel(toneToken)
                        pendingToneStart = nil
                        pendingToneToken = nil
                        pendingTonePTTGeneration = nil
                        if let history { svx_history_set_live_gate(history, rxSourceActive, txActive) }
                        publishTXDiagnostic("TX failed: microphone capture could not start: \(error.localizedDescription)")
                        clearPTTRequestFromWorker(
                            status: "Microphone TX failed: \(error.localizedDescription)",
                            ifGeneration: requestGeneration)
                        continue
                    }
                    guard isRunning, receivedUDPHeartbeat, !remoteBusy,
                          hasPTTRequest,
                          currentPTTRequestGeneration == requestGeneration else {
                        svx_audio_tx_set_capture_enabled(false)
                        try audioIO.stopCapture()
                        svx_audio_tx_wait_capture_idle()
                        try endActiveTXForInterruption(interrupted: false)
                        svx_audio_tx_discard_pending()
                        toneStart.cancel()
                        txStartTonePlayer.cancel(toneToken)
                        pendingToneStart = nil
                        pendingToneToken = nil
                        pendingTonePTTGeneration = nil
                        if let history { svx_history_set_live_gate(history, rxSourceActive, txActive) }
                        continue
                    }
                    toneStart.captureDidStart()
                    pendingToneStart = toneStart
                case .openCapture:
                    guard enableCaptureForCurrentPTTRequest(generation: requestGeneration) else {
                        svx_audio_tx_set_capture_enabled(false)
                        try audioIO.stopCapture()
                        svx_audio_tx_wait_capture_idle()
                        try endActiveTXForInterruption(interrupted: false)
                        svx_audio_tx_discard_pending()
                        toneStart.cancel()
                        pendingToneStart = nil
                        pendingToneToken = nil
                        pendingTonePTTGeneration = nil
                        if let history { svx_history_set_live_gate(history, rxSourceActive, txActive) }
                        continue
                    }
                    pendingToneStart = nil
                    pendingToneToken = nil
                    pendingTonePTTGeneration = nil
                    micReadyForTX = true
                    publishTXDiagnostic("TX: microphone ready; audio is now live")
                }
            }

            if !txActive && !padFinalFrame && !txFlushPending
                && pendingToneStart == nil && hasPTTRequest
                && receivedUDPHeartbeat && !remoteBusy {
                let requestGeneration = currentPTTRequestGeneration
                guard isRunning, receivedUDPHeartbeat, !remoteBusy,
                      hasPTTRequest,
                      currentPTTRequestGeneration == requestGeneration else { continue }
                if let history { svx_history_set_live_gate(history, rxSourceActive, true) }
                svx_audio_tx_prepare_capture()
                svx_audio_tx_queue_silence_frame()
                txAudioPacketsSent = 0
                txHistoryStarted = false
                txHistoryInterrupted = false
                micReadyForTX = false
                txFirstAudioFrame.reset()
                stateLock.lock()
                let maySendFirstFrame = V1PTTGenerationPolicy.isCurrent(
                    requestGeneration,
                    current: pttRequestGeneration,
                    hasIntent: pttIntent && txRequested,
                    isRunning: running)
                if maySendFirstFrame { txWireActive = true }
                stateLock.unlock()
                guard maySendFirstFrame else {
                    svx_audio_tx_discard_pending()
                    if let history { svx_history_set_live_gate(history, rxSourceActive, false) }
                    continue
                }
                let sentFirstFrame = try sendAvailableAudio(
                    clientID: session.clientID,
                    socket: udpSocket,
                    history: history,
                    historyGeneration: historyGeneration,
                    historyCallsign: session.callsign,
                    historyStarted: &txHistoryStarted,
                    nextSequence: &nextSequence,
                    encodedFrame: &encodedFrame,
                    packet: &packet,
                    padPartialFrame: false,
                    maximumFrames: 1,
                    beforeFirstFrameSend: { self.isCurrentPTTRequest(generation: requestGeneration) })
                guard sentFirstFrame == 1 else {
                    svx_audio_tx_discard_pending()
                    if let history { svx_history_set_live_gate(history, rxSourceActive, false) }
                    stateLock.lock()
                    txWireActive = false
                    stateLock.unlock()
                    continue
                }
                txAudioPacketsSent += sentFirstFrame
                let claimedFirstFrame = txFirstAudioFrame.firstFrameSent()
                let claimedOwner = txTurnOwnership.begin(generation: requestGeneration)
                txActive = true
                guard claimedFirstFrame && claimedOwner else {
                    try endActiveTXForInterruption(interrupted: true)
                    continue
                }
                stateLock.lock()
                let requestStillCurrent = V1PTTGenerationPolicy.isCurrent(
                    requestGeneration,
                    current: pttRequestGeneration,
                    hasIntent: pttIntent && txRequested,
                    isRunning: running)
                stateLock.unlock()
                if !requestStillCurrent {
                    try endActiveTXForInterruption(interrupted: false)
                    continue
                }
                stateLock.lock()
                let duration = pttLockMode ? pttLockSeconds : pttHoldSeconds
                stateLock.unlock()
                let startedAt = ProcessInfo.processInfo.systemUptime
                txDeadline.begin(at: startedAt, duration: duration)
                if let deadline = txDeadline.absoluteDeadline {
                    txTimerWarning.start(startedAt: startedAt, deadline: deadline)
                }
                lastPublishedTXRemaining = duration
                nextTXDiagnostic = ProcessInfo.processInfo.systemUptime + 1.0
                silenceFramePacing.begin(after: ProcessInfo.processInfo.systemUptime)
                DispatchQueue.main.async {
                    self.stateLock.lock()
                    let isCurrent = V1PTTGenerationPolicy.isCurrent(
                        requestGeneration,
                        current: self.pttRequestGeneration,
                        hasIntent: self.pttIntent && self.txRequested,
                        isRunning: self.running)
                    self.stateLock.unlock()
                    guard isCurrent else { return }
                    self.txRemainingSeconds = duration
                    self.isTxTimedOut = false
                }
                publishTransmitting(true, forPTTGeneration: requestGeneration)
                publishTXDiagnostic("TX: transmitting; microphone preparation continues")
                publishStatus("Transmitting as \(session.callsign) — release PTT to stop",
                              forPTTGeneration: requestGeneration)

                let toneToken = txStartTonePlayer.start()
                guard isRunning, hasPTTRequest,
                      currentPTTRequestGeneration == requestGeneration else {
                    txStartTonePlayer.cancel(toneToken)
                    try endActiveTXForInterruption(interrupted: false)
                    continue
                }
                var toneStart = V1ToneCaptureStartPolicy()
                toneStart.begin(requestGeneration: requestGeneration,
                                toneToken: toneToken)
                pendingToneStart = toneStart
                pendingToneToken = toneToken
                pendingTonePTTGeneration = requestGeneration
            }

            if txActive || pendingToneStart != nil || padFinalFrame {
                if txActive && micReadyForTX {
                    _ = svx_audio_tx_drain_capture_samples()
                } else if pendingToneStart != nil,
                          silenceFramePacing.shouldQueue(
                            at: ProcessInfo.processInfo.systemUptime) {
                    svx_audio_tx_queue_silence_frame()
                }
                if txActive || padFinalFrame {
                    txAudioPacketsSent += try sendAvailableAudio(
                        clientID: session.clientID,
                        socket: udpSocket,
                        history: history,
                        historyGeneration: historyGeneration,
                        historyCallsign: session.callsign,
                        historyStarted: &txHistoryStarted,
                        nextSequence: &nextSequence,
                        encodedFrame: &encodedFrame,
                        packet: &packet,
                        padPartialFrame: false,
                        notAfter: txDeadline.absoluteDeadline)
                }
                if padFinalFrame {
                    txAudioPacketsSent += try sendAvailableAudio(
                        clientID: session.clientID,
                        socket: udpSocket,
                        history: history,
                        historyGeneration: historyGeneration,
                        historyCallsign: session.callsign,
                        historyStarted: &txHistoryStarted,
                        nextSequence: &nextSequence,
                        encodedFrame: &encodedFrame,
                        packet: &packet,
                        padPartialFrame: true,
                        maximumFrames: 1,
                        notAfter: txDeadline.absoluteDeadline)
                    padFinalFrame = false
                }
            }

            if txActive && now >= nextTXDiagnostic {
                publishTXDiagnostic(
                    makeTXDiagnostic(packetCount: txAudioPacketsSent))
                nextTXDiagnostic = now + 1.0
            }

            if now >= nextRXDiagnostic {
                var metrics = SvxAudioRxRenderMetrics()
                svx_audio_rx_get_render_metrics(&metrics)
                let peakPercent = String(
                    format: "%.1f", Double(metrics.peak_milli) / 10.0)
                let renderState = metrics.callback_count == 0
                    ? "no render callbacks"
                    : "render \(metrics.callback_count) callbacks/s, " +
                        "\(metrics.rendered_samples) samples total"
                publishRXOutputDiagnostic(
                    "RX out: \(audioIO.outputRouteDescription); " +
                    "\(renderState); peak \(peakPercent)% (1s)")
                nextRXDiagnostic = now + 1.0
            }

            if txFlushPending, let deadline = txDeadline.absoluteDeadline,
               ProcessInfo.processInfo.systemUptime >= deadline,
               !txDeadline.didTimeout {
                _ = txDeadline.remaining(at: ProcessInfo.processInfo.systemUptime)
                svx_audio_tx_discard_pending()
                padFinalFrame = false
                if let timeoutOwnerGeneration = txTurnOwnership.ownerGeneration {
                    clearPTTRequestFromWorker(
                        status: "TX stopped: timer expired",
                        ifGeneration: timeoutOwnerGeneration)
                }
                recordTXTimeout()
            }

            if txFlushPending {
                try sendUDPFlush(socket: udpSocket, clientID: session.clientID,
                                 sequence: nextSequence)
                nextSequence &+= 1
                if let history {
                    if txHistoryStarted { svx_history_tx_end(history, historyGeneration, txHistoryInterrupted) }
                    svx_history_set_live_gate(history, rxSourceActive, false)
                }
                txHistoryStarted = false
                txHistoryInterrupted = false
                txFlushPending = false
                txDeadline.clear()
                txTimerWarning.reset()
                txTimerWarningTonePlayer.stop()
                txTurnOwnership.end()
                silenceFramePacing.reset()
                stateLock.lock()
                txWireActive = false
                stateLock.unlock()
                lastPublishedTXRemaining = -1
                DispatchQueue.main.async { self.txRemainingSeconds = -1 }
                publishTXDiagnostic(
                    makeTXDiagnostic(packetCount: txAudioPacketsSent))
                publishStatus(remoteBusy
                    ? "Channel busy: \(activeTalker)"
                    : "Online as \(session.callsign); RX ready")
            }
        }
    }

    private func sendAvailableAudio(clientID: UInt16,
                                    socket: Int32,
                                    history: OpaquePointer?,
                                    historyGeneration: UInt64,
                                    historyCallsign: String,
                                    historyStarted: inout Bool,
                                    nextSequence: inout UInt16,
                                    encodedFrame: inout [UInt8],
                                    packet: inout [UInt8],
                                    padPartialFrame: Bool,
                                    maximumFrames: Int = Int.max,
                                    notAfter deadline: TimeInterval? = nil,
                                    beforeFirstFrameSend: (() -> Bool)? = nil) throws -> Int {
        var framesSent = 0
        while framesSent < maximumFrames {
            if let deadline, ProcessInfo.processInfo.systemUptime >= deadline {
                return framesSent
            }
            var encodedLength = 0
            let result = encodedFrame.withUnsafeMutableBufferPointer { buffer in
                svx_audio_tx_encode_next_frame(buffer.baseAddress, buffer.count,
                                               &encodedLength, padPartialFrame)
            }
            if result == 0 { return framesSent }
            guard result > 0, encodedLength > 0, encodedLength <= encodedFrame.count else {
                throw V1ClientError.message("The OPUS TX encoder failed")
            }
            if let deadline, ProcessInfo.processInfo.systemUptime >= deadline {
                return framesSent
            }
            let packetLength = packet.withUnsafeMutableBufferPointer { packetBuffer in
                encodedFrame.withUnsafeBufferPointer { encodedBuffer in
                    svx_build_v1_udp_audio(clientID, nextSequence,
                                           encodedBuffer.baseAddress,
                                           encodedLength,
                                           packetBuffer.baseAddress,
                                           packetBuffer.count)
                }
            }
            guard packetLength == 8 + encodedLength else {
                throw V1ClientError.message("Could not build V1 UDP audio packet")
            }
            if let deadline, ProcessInfo.processInfo.systemUptime >= deadline {
                return framesSent
            }
            if framesSent == 0, let beforeFirstFrameSend,
               !beforeFirstFrameSend() {
                return framesSent
            }
            try sendUDP(packet, length: packetLength, socket: socket)
            if let history {
                if !historyStarted {
                    historyCallsign.withCString { svx_history_tx_begin(history, historyGeneration, $0) }
                    historyStarted = true
                }
                encodedFrame.withUnsafeBufferPointer {
                    svx_history_tx_packet_sent(history, historyGeneration, $0.baseAddress, encodedLength)
                }
            }
            nextSequence &+= 1
            framesSent += 1
        }
        return framesSent
    }

    private static func lookupIPv4(host: String) -> String? {
        var hints = addrinfo()
        hints.ai_family = AF_INET
        hints.ai_socktype = SOCK_STREAM
        hints.ai_protocol = IPPROTO_TCP
        var result: UnsafeMutablePointer<addrinfo>?
        guard getaddrinfo(host, nil, &hints, &result) == 0, let first = result else { return nil }
        defer { freeaddrinfo(first) }
        guard first.pointee.ai_family == AF_INET,
              let address = first.pointee.ai_addr?.withMemoryRebound(to: sockaddr_in.self, capacity: 1, { $0.pointee }) else {
            return nil
        }
        var addressCopy = address.sin_addr
        var buffer = [CChar](repeating: 0, count: Int(INET_ADDRSTRLEN))
        guard inet_ntop(AF_INET, &addressCopy, &buffer, socklen_t(buffer.count)) != nil else { return nil }
        return String(cString: buffer)
    }

    private func createTCPSocket() throws -> Int32 {
        let socket = Darwin.socket(AF_INET, SOCK_STREAM, 0)
        guard socket >= 0 else { throw socketError("TCP socket") }
        var noSignal: Int32 = 1
        _ = withUnsafePointer(to: &noSignal) {
            Darwin.setsockopt(socket, SOL_SOCKET, SO_NOSIGPIPE, $0,
                              socklen_t(MemoryLayout<Int32>.size))
        }
        var timeout = timeval(tv_sec: 15, tv_usec: 0)
        _ = withUnsafePointer(to: &timeout) {
            Darwin.setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, $0,
                              socklen_t(MemoryLayout<timeval>.size))
        }
        return socket
    }

    private func createUDPSocket() throws -> Int32 {
        let socket = Darwin.socket(AF_INET, SOCK_DGRAM, 0)
        guard socket >= 0 else { throw socketError("UDP socket") }
        return socket
    }

    private func connectTCPSocket(_ socket: Int32,
                                  host: String,
                                  port: UInt16,
                                  loginDeadline: TimeInterval) throws {
        var address = sockaddr_in()
        address.sin_len = UInt8(MemoryLayout<sockaddr_in>.size)
        address.sin_family = sa_family_t(AF_INET)
        address.sin_port = port.bigEndian
        let parsed = host.withCString { inet_pton(AF_INET, $0, &address.sin_addr) }
        guard parsed == 1 else {
            throw V1ClientError.message("Server must be a valid IPv4 address")
        }

        let originalFlags = Darwin.fcntl(socket, F_GETFL, 0)
        guard originalFlags >= 0,
              Darwin.fcntl(socket, F_SETFL, originalFlags | O_NONBLOCK) == 0 else {
            throw socketError("Set nonblocking TCP connect")
        }
        defer { _ = Darwin.fcntl(socket, F_SETFL, originalFlags) }

        let result = withUnsafePointer(to: &address) { pointer in
            pointer.withMemoryRebound(to: sockaddr.self, capacity: 1) {
                Darwin.connect(socket, $0, socklen_t(MemoryLayout<sockaddr_in>.size))
            }
        }
        if result == 0 { return }
        guard errno == EINPROGRESS else {
            if !isRunning { throw V1ClientError.cancelled }
            throw socketError("Connect to \(host):\(port)")
        }

        let connectDeadline = min(loginDeadline,
                                  ProcessInfo.processInfo.systemUptime + 5)
        while true {
            guard isRunning else { throw V1ClientError.cancelled }
            let remaining = connectDeadline - ProcessInfo.processInfo.systemUptime
            guard remaining > 0 else {
                throw V1ClientError.message("TCP connect timed out after 5 seconds")
            }
            var descriptor = pollfd(fd: socket, events: Int16(POLLOUT), revents: 0)
            let timeoutMilliseconds = max(1, Int32(ceil(remaining * 1_000)))
            let ready = Darwin.poll(&descriptor, 1, timeoutMilliseconds)
            if ready < 0 {
                if errno == EINTR { continue }
                if !isRunning { throw V1ClientError.cancelled }
                throw socketError("TCP connect poll")
            }
            guard ready > 0 else {
                throw V1ClientError.message("TCP connect timed out after 5 seconds")
            }
            var pendingError: Int32 = 0
            var errorLength = socklen_t(MemoryLayout<Int32>.size)
            let optionResult = withUnsafeMutablePointer(to: &pendingError) { pointer in
                Darwin.getsockopt(socket, SOL_SOCKET, SO_ERROR, pointer, &errorLength)
            }
            guard optionResult == 0 else { throw socketError("TCP connect status") }
            guard pendingError == 0 else {
                errno = pendingError
                throw socketError("Connect to \(host):\(port)")
            }
            return
        }
    }

    private func connectSocket(_ socket: Int32, host: String, port: UInt16) throws {
        var address = sockaddr_in()
        address.sin_len = UInt8(MemoryLayout<sockaddr_in>.size)
        address.sin_family = sa_family_t(AF_INET)
        address.sin_port = port.bigEndian
        let parsed = host.withCString {
            inet_pton(AF_INET, $0, &address.sin_addr)
        }
        guard parsed == 1 else {
            throw V1ClientError.message("Server must be a valid IPv4 address")
        }
        let result = withUnsafePointer(to: &address) { pointer in
            pointer.withMemoryRebound(to: sockaddr.self, capacity: 1) {
                Darwin.connect(socket, $0, socklen_t(MemoryLayout<sockaddr_in>.size))
            }
        }
        guard result == 0 else {
            if !isRunning { throw V1ClientError.cancelled }
            throw socketError("Connect to \(host):\(port)")
        }
    }

    private func registerSocket(_ socket: Int32, isTCP: Bool) -> Bool {
        stateLock.lock()
        guard running else {
            stateLock.unlock()
            Darwin.close(socket)
            return false
        }
        if isTCP {
            tcpSocket = socket
        } else {
            udpSocket = socket
        }
        stateLock.unlock()
        return true
    }

    private func closeRegisteredSocket(_ socket: Int32, isTCP: Bool) {
        stateLock.lock()
        let isCurrent = isTCP ? tcpSocket == socket : udpSocket == socket
        if isCurrent {
            if isTCP { tcpSocket = -1 } else { udpSocket = -1 }
        }
        stateLock.unlock()
        if isCurrent {
            _ = Darwin.shutdown(socket, SHUT_RDWR)
            Darwin.close(socket)
        }
    }

    private func closeActiveSockets() {
        stateLock.lock()
        let tcp = tcpSocket
        let udp = udpSocket
        tcpSocket = -1
        udpSocket = -1
        stateLock.unlock()
        for socket in [tcp, udp] where socket >= 0 {
            _ = Darwin.shutdown(socket, SHUT_RDWR)
            Darwin.close(socket)
        }
    }

    private func sendUDPHeartbeat(socket: Int32,
                                  clientID: UInt16,
                                  sequence: UInt16) throws {
        var bytes = [UInt8](repeating: 0, count: 6)
        let length = bytes.withUnsafeMutableBufferPointer { buffer in
            svx_build_v1_udp_heartbeat(clientID, sequence,
                                       buffer.baseAddress, buffer.count)
        }
        guard length == 6 else {
            throw V1ClientError.message("Could not build V1 UDP heartbeat")
        }
        try sendUDP(bytes, length: length, socket: socket)
    }

    private func sendUDPFlush(socket: Int32,
                              clientID: UInt16,
                              sequence: UInt16) throws {
        var bytes = [UInt8](repeating: 0, count: 6)
        let length = bytes.withUnsafeMutableBufferPointer { buffer in
            svx_build_v1_udp_flush(clientID, sequence, buffer.baseAddress,
                                   buffer.count)
        }
        guard length == 6 else {
            throw V1ClientError.message("Could not build V1 UDP flush packet")
        }
        try sendUDP(bytes, length: length, socket: socket)
    }

    private func sendUDP(_ bytes: [UInt8], length: Int, socket: Int32) throws {
        let sent = bytes.withUnsafeBytes { buffer in
            Darwin.send(socket, buffer.baseAddress, length, 0)
        }
        guard sent == length else {
            if !isRunning { throw V1ClientError.cancelled }
            throw socketError("UDP send")
        }
    }

    private func sendFrame(_ payload: Data,
                           socket: Int32,
                           deadline: TimeInterval? = nil) throws {
        guard payload.count >= 2, payload.count <= 65536 else {
            throw V1ClientError.message("Invalid outgoing V1 frame size")
        }
        var bytes = [UInt8](repeating: 0, count: 4 + payload.count)
        let size = UInt32(payload.count).bigEndian
        withUnsafeBytes(of: size) { prefix in
            bytes.replaceSubrange(0..<4, with: prefix)
        }
        bytes.replaceSubrange(4..<bytes.count, with: payload)
        try sendAll(bytes, socket: socket, deadline: deadline)
    }

    private func sendAll(_ bytes: [UInt8],
                         socket: Int32,
                         deadline: TimeInterval? = nil) throws {
        var offset = 0
        while offset < bytes.count {
            guard isRunning else { throw V1ClientError.cancelled }
            if let deadline {
                let remaining = deadline - ProcessInfo.processInfo.systemUptime
                guard remaining > 0 else {
                    throw V1ClientError.message("V1 login timed out after 15 seconds")
                }
                var descriptor = pollfd(fd: socket, events: Int16(POLLOUT), revents: 0)
                let ready = Darwin.poll(&descriptor, 1, max(1, Int32(ceil(remaining * 1_000))))
                if ready < 0 {
                    if errno == EINTR { continue }
                    if !isRunning { throw V1ClientError.cancelled }
                    throw socketError("TCP login send poll")
                }
                guard ready > 0 else {
                    throw V1ClientError.message("V1 login timed out after 15 seconds")
                }
            }
            let sent = bytes.withUnsafeBytes { buffer in
                Darwin.send(socket, buffer.baseAddress!.advanced(by: offset),
                            bytes.count - offset, 0)
            }
            if sent < 0 {
                if errno == EINTR { continue }
                if !isRunning { throw V1ClientError.cancelled }
                throw socketError("TCP send")
            }
            guard sent > 0 else {
                throw V1ClientError.message("TCP connection closed while sending")
            }
            offset += sent
        }
    }

    private func readFrame(socket: Int32,
                           deadline: TimeInterval? = nil) throws -> Data {
        let prefix = try readExactly(4, socket: socket, deadline: deadline)
        let size = (UInt32(prefix[0]) << 24) |
            (UInt32(prefix[1]) << 16) |
            (UInt32(prefix[2]) << 8) |
            UInt32(prefix[3])
        guard size >= 2, size <= 65536 else {
            throw V1ClientError.message("Reflector sent an invalid TCP frame length")
        }
        return Data(try readExactly(Int(size), socket: socket, deadline: deadline))
    }

    private func readExactly(_ count: Int,
                             socket: Int32,
                             deadline: TimeInterval? = nil) throws -> [UInt8] {
        var bytes = [UInt8](repeating: 0, count: count)
        var offset = 0
        while offset < count {
            guard isRunning else { throw V1ClientError.cancelled }
            if let deadline {
                let remaining = deadline - ProcessInfo.processInfo.systemUptime
                guard remaining > 0 else {
                    throw V1ClientError.message("V1 login timed out after 15 seconds")
                }
                var descriptor = pollfd(fd: socket, events: Int16(POLLIN), revents: 0)
                let milliseconds = max(1, Int32(ceil(remaining * 1_000)))
                let ready = Darwin.poll(&descriptor, 1, milliseconds)
                if ready < 0 {
                    if errno == EINTR { continue }
                    if !isRunning { throw V1ClientError.cancelled }
                    throw socketError("TCP login poll")
                }
                guard ready > 0 else {
                    throw V1ClientError.message("V1 login timed out after 15 seconds")
                }
            }
            let received = bytes.withUnsafeMutableBytes { buffer in
                Darwin.recv(socket, buffer.baseAddress!.advanced(by: offset),
                            count - offset, 0)
            }
            if received == 0 {
                throw V1ClientError.message("Reflector closed the TCP connection")
            }
            if received < 0 {
                if errno == EINTR { continue }
                if !isRunning { throw V1ClientError.cancelled }
                throw socketError("TCP receive")
            }
            offset += received
        }
        return bytes
    }

    private func setReconnectDeadlineLocked(_ deadline: TimeInterval?) {
        reconnectDeadlineUptime = deadline
        DispatchQueue.main.async { self.refreshReconnectCountdown() }
    }

    func refreshReconnectCountdown() {
        stateLock.lock()
        let seconds = V1ReconnectCountdownPolicy.remainingSeconds(
            deadline: reconnectDeadlineUptime,
            now: ProcessInfo.processInfo.systemUptime)
        stateLock.unlock()
        if reconnectWaitSeconds != seconds { reconnectWaitSeconds = seconds }
    }

    private func publishStatus(_ value: String, forPTTGeneration pttGeneration: Int? = nil) {
        stateLock.lock()
        let generation = reconnectController.generation
        let discardWorkerStatus = workerActive && !running
        let pttIsCurrent = pttGeneration.map {
            V1PTTGenerationPolicy.isCurrent(
                $0, current: pttRequestGeneration,
                hasIntent: pttIntent && txRequested, isRunning: running)
        } ?? true
        stateLock.unlock()
        guard !discardWorkerStatus, pttIsCurrent else { return }
        DispatchQueue.main.async {
            self.stateLock.lock()
            let isCurrent = self.reconnectController.generation == generation
            let pttIsCurrent = pttGeneration.map {
                V1PTTGenerationPolicy.isCurrent(
                    $0, current: self.pttRequestGeneration,
                    hasIntent: self.pttIntent && self.txRequested,
                    isRunning: self.running)
            } ?? true
            self.stateLock.unlock()
            guard isCurrent, pttIsCurrent else { return }
            self.status = value
            self.publishLiveActivitySnapshot()
        }
    }

    private func publishRXOutputDiagnostic(_ value: String) {
        DispatchQueue.main.async {
            self.rxOutputDiagnostic = value
        }
    }

    private func publishTXDiagnostic(_ value: String) {
        DispatchQueue.main.async {
            self.txDiagnostic = value
        }
    }

    private func makeTXDiagnostic(packetCount: Int) -> String {
        var metrics = SvxAudioTxCaptureMetrics()
        svx_audio_tx_get_capture_metrics(&metrics)
        let peakPercent = String(format: "%.1f", Double(metrics.peak_milli) / 10.0)
        return "TX mic \(metrics.callback_count) buffers, " +
            "\(metrics.valid_input_frames) frames @\(metrics.sample_rate_hz)Hz, " +
            "peak \(peakPercent)%, PCM \(metrics.resampled_samples), " +
            "OPUS sent \(packetCount)"
    }

    private func publishCallsign(_ value: String) {
        DispatchQueue.main.async {
            self.callsign = value
        }
    }

    private func publishTalker(_ value: String) {
        DispatchQueue.main.async {
            self.talker = value
            self.publishLiveActivitySnapshot()
        }
    }

    private func publishChannelBusyElapsed(_ value: Int) {
        DispatchQueue.main.async {
            self.channelBusyElapsedSeconds = value
        }
    }

    private func publishReceivedAudioPackets(_ value: Int) {
        DispatchQueue.main.async {
            self.receivedAudioPackets = value
        }
    }

    private func publishUDPRegistered(_ value: Bool) {
        DispatchQueue.main.async {
            self.isUDPRegistered = value
            self.publishLiveActivitySnapshot()
        }
    }

    private func publishTransmitting(_ value: Bool, forPTTGeneration generation: Int? = nil) {
        DispatchQueue.main.async {
            if let generation {
                self.stateLock.lock()
                let isCurrent = V1PTTGenerationPolicy.isCurrent(
                    generation,
                    current: self.pttRequestGeneration,
                    hasIntent: self.pttIntent && self.txRequested,
                    isRunning: self.running)
                self.stateLock.unlock()
                guard isCurrent else { return }
            }
            self.isTransmitting = value
        }
    }

    private func socketError(_ operation: String) -> V1ClientError {
        let reason = String(cString: strerror(errno))
        return .message("\(operation) failed: \(reason)")
    }

    private static func makeVersionMessage() throws -> Data {
        var output = [UInt8](repeating: 0, count: 8)
        let length = output.withUnsafeMutableBufferPointer { buffer in
            svx_build_v1_version(buffer.baseAddress, buffer.count)
        }
        guard length > 0 else {
            throw V1ClientError.message("Could not build V1 protocol version message")
        }
        return Data(output.prefix(length))
    }

    private static func makeAuthResponse(callsign: String,
                                         digest: [UInt8]) throws -> Data {
        var output = [UInt8](repeating: 0, count: callsign.utf8.count + digest.count + 16)
        let length = callsign.withCString { name in
            digest.withUnsafeBufferPointer { digestBuffer in
                output.withUnsafeMutableBufferPointer { outputBuffer in
                    svx_build_v1_auth_response(name, digestBuffer.baseAddress,
                                               digestBuffer.count,
                                               outputBuffer.baseAddress,
                                               outputBuffer.count)
                }
            }
        }
        guard length > 0 else {
            throw V1ClientError.message("Could not build V1 authentication response")
        }
        return Data(output.prefix(length))
    }

    private static func hmacSHA1(password: String,
                                 challenge: [UInt8]) throws -> [UInt8] {
        let key = Array(password.utf8)
        var digest = [UInt8](repeating: 0, count: 20)
        let succeeded = key.withUnsafeBufferPointer { keyBuffer in
            challenge.withUnsafeBufferPointer { messageBuffer in
                digest.withUnsafeMutableBufferPointer { digestBuffer in
                    svx_hmac_sha1(keyBuffer.baseAddress, keyBuffer.count,
                                  messageBuffer.baseAddress, messageBuffer.count,
                                  digestBuffer.baseAddress!)
                }
            }
        }
        guard succeeded else {
            throw V1ClientError.message("Could not calculate V1 HMAC-SHA1 response")
        }
        return digest
    }

    private struct ServerInfo {
        let clientID: UInt16
        let codecs: [String]
    }

    private static func parseServerInfo(_ payload: Data) throws -> ServerInfo {
        guard try messageType(payload) == msgServerInfo else {
            throw V1ClientError.message("Malformed ServerInfo message")
        }
        var reader = try MessageReader(payload)
        _ = try reader.readU16()
        let clientID = try reader.readU16()
        _ = try reader.readStringVector()
        let codecs = try reader.readStringVector()
        guard reader.isAtEnd else {
            throw V1ClientError.message("Reflector sent trailing bytes in ServerInfo")
        }
        return ServerInfo(clientID: clientID, codecs: codecs)
    }

    private static func readError(_ payload: Data) throws -> String {
        guard try messageType(payload) == msgError else {
            throw V1ClientError.message("Malformed reflector error message")
        }
        var reader = try MessageReader(payload)
        let reason = try reader.readString()
        guard reader.isAtEnd else {
            throw V1ClientError.message("Malformed reflector error message")
        }
        return reason
    }

    private static func messageType(_ payload: Data) throws -> UInt16 {
        guard payload.count >= 2 else {
            throw V1ClientError.message("Reflector sent a truncated message type")
        }
        return readU16(payload, at: 0)
    }

    private static func readU16(_ bytes: [UInt8], at offset: Int) -> UInt16 {
        (UInt16(bytes[offset]) << 8) | UInt16(bytes[offset + 1])
    }

    private static func readU16(_ data: Data, at offset: Int) -> UInt16 {
        (UInt16(data[offset]) << 8) | UInt16(data[offset + 1])
    }
}

private struct MessageReader {
    private let payload: Data
    private var offset = 2

    init(_ payload: Data) throws {
        guard payload.count >= 2 else {
            throw V1ClientError.message("Reflector sent a truncated message")
        }
        self.payload = payload
    }

    var isAtEnd: Bool { offset == payload.count }

    mutating func readU16() throws -> UInt16 {
        try require(2)
        let value = (UInt16(payload[offset]) << 8) | UInt16(payload[offset + 1])
        offset += 2
        return value
    }

    mutating func readByteVector() throws -> [UInt8] {
        let length = Int(try readU16())
        try require(length)
        let value = Array(payload[offset..<(offset + length)])
        offset += length
        return value
    }

    mutating func readString() throws -> String {
        let bytes = try readByteVector()
        guard let value = String(bytes: bytes, encoding: .utf8) else {
            throw V1ClientError.message("Reflector sent an invalid UTF-8 string")
        }
        return value
    }

    mutating func readStringVector() throws -> [String] {
        let count = Int(try readU16())
        guard count <= 4096 else {
            throw V1ClientError.message("Reflector sent an unreasonable list size")
        }
        var values: [String] = []
        values.reserveCapacity(count)
        for _ in 0..<count {
            values.append(try readString())
        }
        return values
    }

    private func require(_ count: Int) throws {
        guard count >= 0, offset <= payload.count,
              count <= payload.count - offset else {
            throw V1ClientError.message("Reflector sent a truncated message")
        }
    }
}

private final class AudioIO {
    private var engine = AVAudioEngine()
    private var sourceNode: AVAudioSourceNode?
    private var inputTapInstalled = false
    private var engineShouldRun = false

    var outputRouteDescription: String {
        let session = AVAudioSession.sharedInstance()
        let outputs = session.currentRoute.outputs.map {
            "\($0.portName) (\($0.portType.rawValue))"
        }
        let route = outputs.isEmpty ? "no output route" : outputs.joined(separator: ", ")
        let engineState = engine.isRunning ? "engine running" : "engine stopped"
        return "\(route) @\(Int(session.sampleRate))Hz, \(engineState)"
    }

    func start() throws {
        let session = AVAudioSession.sharedInstance()
        try session.setCategory(.playAndRecord,
                                mode: .default,
                                options: [.defaultToSpeaker, .allowBluetoothHFP])
        try? session.setPreferredSampleRate(48_000)
        try? session.setPreferredIOBufferDuration(0.02)
        try session.setActive(true)
        try? selectMicrophoneInputIfNeeded(session, force: false)

        let graph = try makeEngine(includeMicrophone: false, session: session)
        engine = graph.engine
        sourceNode = graph.sourceNode
        engineShouldRun = true
    }

    func startCapture() throws {
        if inputTapInstalled {
            if engineShouldRun && !engine.isRunning {
                engine.prepare()
                try engine.start()
            }
            return
        }

        let session = AVAudioSession.sharedInstance()
        try session.setActive(true)
        try selectMicrophoneInputIfNeeded(session, force: false)

        let sampleRate = session.sampleRate
        let channelCount = session.inputNumberOfChannels
        guard sampleRate > 0, channelCount > 0 else {
            throw V1ClientError.message(
                microphoneInputDiagnostic(session: session,
                                          sampleRate: sampleRate,
                                          channelCount: channelCount))
        }

        let previousEngine = engine
        previousEngine.stop()
        do {
            let graph = try makeEngine(includeMicrophone: true, session: session)
            engine = graph.engine
            sourceNode = graph.sourceNode
            inputTapInstalled = true
        } catch {
            let captureFailure = error.localizedDescription
            if engineShouldRun {
                previousEngine.prepare()
                do {
                    try previousEngine.start()
                } catch {
                    throw V1ClientError.message(
                        "\(captureFailure); RX engine recovery failed: " +
                        error.localizedDescription)
                }
            }
            throw error
        }
    }

    private func makeEngine(includeMicrophone: Bool,
                            session: AVAudioSession)
        throws -> (engine: AVAudioEngine, sourceNode: AVAudioSourceNode) {
        let graph = AVAudioEngine()
        var inputNode: AVAudioInputNode?
        if includeMicrophone {
            let input = graph.inputNode
            let inputFormat = input.outputFormat(forBus: 0)
            guard inputFormat.sampleRate.isFinite,
                  inputFormat.sampleRate > 0,
                  inputFormat.channelCount > 0 else {
                throw V1ClientError.message(
                    microphoneInputDiagnostic(session: session,
                                              sampleRate: session.sampleRate,
                                              channelCount: session.inputNumberOfChannels,
                                              inputBusFormat: inputFormat))
            }
            input.installTap(onBus: 0,
                             bufferSize: 1024,
                             format: nil) { buffer, _ in
                let channels = UInt32(buffer.format.channelCount)
                let count = UInt32(buffer.frameLength)
                let rate = buffer.format.sampleRate
                if let floatChannels = buffer.floatChannelData {
                    let second = channels > 1 ? floatChannels[1] : nil
                    svx_audio_tx_capture_float(floatChannels[0], second,
                                               channels, count, rate)
                } else if let int16Channels = buffer.int16ChannelData {
                    let second = channels > 1 ? int16Channels[1] : nil
                    svx_audio_tx_capture_int16(int16Channels[0], second,
                                               channels, count, rate)
                }
            }
            inputNode = input
        }

        guard let format = AVAudioFormat(standardFormatWithSampleRate: 48_000,
                                         channels: 1) else {
            throw V1ClientError.message("Could not create 48 kHz mono audio format")
        }
        let node = AVAudioSourceNode(format: format) { _, _, frameCount, buffers in
            let audioBuffers = UnsafeMutableAudioBufferListPointer(buffers)
            guard let output = audioBuffers.first?.mData else { return noErr }
            svx_audio_rx_render_float(output.assumingMemoryBound(to: Float.self),
                                      Int(frameCount))
            return noErr
        }
        graph.attach(node)
        graph.connect(node, to: graph.mainMixerNode, format: format)
        graph.prepare()
        do {
            try graph.start()
        } catch {
            graph.stop()
            inputNode?.removeTap(onBus: 0)
            throw V1ClientError.message(
                audioEngineStartDiagnostic(error, engine: graph, session: session))
        }
        return (graph, node)
    }

    private func audioEngineStartDiagnostic(_ error: Error,
                                            engine: AVAudioEngine,
                                            session: AVAudioSession) -> String {
        let audioError = error as NSError
        let inputFormat = engine.inputNode.outputFormat(forBus: 0)
        let currentInputs = session.currentRoute.inputs
            .map { "\($0.portName) (\($0.portType.rawValue))" }
            .joined(separator: ", ")
        let route = currentInputs.isEmpty ? "none" : currentInputs
        return "AVAudioEngine.start failed " +
            "(\(audioError.domain) \(audioError.code)): " +
            "\(audioError.localizedDescription); input bus " +
            "\(Int(inputFormat.sampleRate))Hz/\(inputFormat.channelCount)ch; " +
            "session \(Int(session.sampleRate))Hz/\(session.inputNumberOfChannels)ch; " +
            "input route \(route)"
    }

    private func microphoneInputDiagnostic(session: AVAudioSession,
                                           sampleRate: Double,
                                           channelCount: Int,
                                           inputBusFormat: AVAudioFormat? = nil) -> String {
        let currentInputs = session.currentRoute.inputs
            .map { "\($0.portName) (\($0.portType.rawValue))" }
            .joined(separator: ", ")
        let availableInputs = (session.availableInputs ?? [])
            .map { "\($0.portName) (\($0.portType.rawValue))" }
            .joined(separator: ", ")
        let busDescription = inputBusFormat.map {
            ", engine input bus: \(Int($0.sampleRate)) Hz/\($0.channelCount) channels"
        } ?? ""
        return "Microphone session input unavailable " +
            "(\(sampleRate) Hz, \(channelCount) channels; " +
            "current: \(currentInputs.isEmpty ? "none" : currentInputs); " +
            "available: \(availableInputs.isEmpty ? "none" : availableInputs)" +
            "\(busDescription))"
    }

    private func selectMicrophoneInputIfNeeded(_ session: AVAudioSession,
                                               force: Bool) throws {
        if !force && !session.currentRoute.inputs.isEmpty {
            return
        }
        let availableInputs = session.availableInputs ?? []
        let preferredTypes: [AVAudioSession.Port] = [
            .builtInMic, .headsetMic, .bluetoothHFP
        ]
        let selectedInput = preferredTypes.lazy
            .compactMap { portType in
                availableInputs.first { $0.portType == portType }
            }
            .first ?? availableInputs.first
        if let selectedInput {
            try session.setPreferredInput(selectedInput)
        }
    }

    func stopCapture() throws {
        svx_audio_tx_set_capture_enabled(false)
        svx_audio_tx_wait_capture_idle()
        guard inputTapInstalled else {
            if engineShouldRun && !engine.isRunning {
                engine.prepare()
                try engine.start()
            }
            return
        }

        let captureEngine = engine
        captureEngine.stop()
        captureEngine.inputNode.removeTap(onBus: 0)
        inputTapInstalled = false
        do {
            let graph = try makeEngine(includeMicrophone: false,
                                       session: AVAudioSession.sharedInstance())
            engine = graph.engine
            sourceNode = graph.sourceNode
        } catch {
            let outputFailure = error.localizedDescription
            if engineShouldRun {
                captureEngine.prepare()
                do {
                    try captureEngine.start()
                } catch {
                    throw V1ClientError.message(
                        "\(outputFailure); RX engine recovery failed: " +
                        error.localizedDescription)
                }
            }
            throw error
        }
    }

    func stop() {
        svx_audio_tx_set_capture_enabled(false)
        engineShouldRun = false
        engine.stop()
        if inputTapInstalled {
            engine.inputNode.removeTap(onBus: 0)
            inputTapInstalled = false
        }
        svx_audio_tx_wait_capture_idle()
        if let sourceNode {
            engine.detach(sourceNode)
            self.sourceNode = nil
        }
        try? AVAudioSession.sharedInstance().setActive(
            false, options: .notifyOthersOnDeactivation)
    }
}
