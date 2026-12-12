import Foundation

@main
enum V1RuntimePoliciesOfflineTests {
    static func main() {
        let testDNS: (String) -> String? = { host in
            host == "reflector.test" ? "192.0.2.42" : nil
        }
        precondition(try! V1IPv4EndpointResolver.resolve(host: "reflector.test", lookup: testDNS) == "192.0.2.42")
        precondition(try! V1IPv4EndpointResolver.resolve(host: "192.0.2.9", lookup: { _ in nil }) == "192.0.2.9")
        do {
            _ = try V1IPv4EndpointResolver.resolve(host: "2001:db8::1", lookup: testDNS)
            preconditionFailure("IPv6 literal was accepted")
        } catch V1IPv4EndpointResolver.ResolutionError.invalidIPv4 {
        } catch {
            preconditionFailure("Unexpected IPv6 resolution error")
        }
        do {
            _ = try V1IPv4EndpointResolver.resolve(host: "missing.test", lookup: testDNS)
            preconditionFailure("DNS failure was accepted")
        } catch V1IPv4EndpointResolver.ResolutionError.lookupFailed {
        } catch {
            preconditionFailure("Unexpected DNS resolution error")
        }
        do {
            _ = try V1IPv4EndpointResolver.resolve(host: "reflector.test", lookup: { _ in "2001:db8::1" })
            preconditionFailure("Non-IPv4 lookup result was accepted")
        } catch V1IPv4EndpointResolver.ResolutionError.invalidIPv4 {
        } catch {
            preconditionFailure("Unexpected non-IPv4 resolution error")
        }

        let activeStatusCases = [
            "Online as OH2TEST; RX ready",
            "Waiting for microphone permission…",
            "Microphone ready; starting transmission…",
            "Transmitting as OH2TEST — release PTT to stop",
            "Finishing TX audio…",
            "Receiving OPUS RX from OH2TEST",
            "Talker active: OH2TEST",
            "TX stopped: channel busy (OH2TEST)",
            "PTT is locked until UDP registration is verified"
        ]
        for status in activeStatusCases {
            precondition(IOSServerStatusPresentation.message(status: status,
                                                               isActive: true,
                                                               isUDPRegistered: true) == "Online",
                         "Connected PTT/RX status must stay the same non-empty text: \(status)")
        }
        precondition(IOSServerStatusPresentation.message(status: "PTT is locked until UDP registration is verified",
                                                          isActive: true,
                                                          isUDPRegistered: false) == "Connecting")
        for status in ["Failed: Authentication rejected", "Microphone TX failed: input unavailable",
                       "Microphone permission is disabled in iOS Settings",
                       "Microphone permission was not granted",
                       "Microphone transmission stopped by an audio interruption"] {
            precondition(IOSServerStatusPresentation.message(status: status,
                                                              isActive: true,
                                                              isUDPRegistered: true) == status,
                         "A real microphone/TX error must remain visible: \(status)")
        }
        for retryStatus in ["Connecting to reflector.test:5300", "Registering UDP as OH2TEST",
                                    "Reconnecting in 2.5s…"] {
            precondition(IOSServerStatusPresentation.message(status: retryStatus,
                                                              isActive: true,
                                                              isUDPRegistered: false) == retryStatus,
                         "Connection/retry status must remain visible")
        }

        let defaults = V1TxTimerSettings()
        precondition(defaults.lockSeconds == 60 && defaults.holdSeconds == 61)
        let low = V1TxTimerSettings(lockSeconds: 0, holdSeconds: -3)
        precondition(low.lockSeconds == 1 && low.holdSeconds == 1)
        let high = V1TxTimerSettings(lockSeconds: 99, holdSeconds: 999)
        precondition(high.lockSeconds == 60 && high.holdSeconds == 300)

        precondition(V1ReconnectCountdownPolicy.remainingSeconds(deadline: nil, now: 1) == nil)
        precondition(V1ReconnectCountdownPolicy.remainingSeconds(deadline: 12.5, now: 10) == 3)
        precondition(V1ReconnectCountdownPolicy.remainingSeconds(deadline: 12.5, now: 11.5) == 1)
        precondition(V1ReconnectCountdownPolicy.remainingSeconds(deadline: 12.5, now: 12.5) == 0)

        var deadline = V1MonotonicTXDeadline()
        precondition(deadline.remaining(at: 10) == -1)
        deadline.begin(at: 10, duration: 2)
        precondition(deadline.remaining(at: 10) == 2)
        precondition(deadline.remaining(at: 11.1) == 1)
        precondition(deadline.remaining(at: 12) == 0 && deadline.didTimeout)
        deadline.clear()
        precondition(deadline.remaining(at: 12) == -1 && !deadline.didTimeout)
        deadline.begin(at: 20, duration: 1)
        precondition(deadline.remaining(at: 21) == 0 && deadline.didTimeout)

        let playing = V1TonePlaybackSnapshot(state: .playing, finishedAt: nil)
        var firstFrameGate = V1TXFirstAudioFramePolicy()
        let actualFinish = V1TonePlaybackSnapshot(state: .finished, finishedAt: 10.400)
        var toneStart = V1ToneCaptureStartPolicy()
        toneStart.begin(requestGeneration: 1, toneToken: 100)
        var fakeTapStarted = false
        var fakeCaptureEnabled = false
        func advanceTone(_ policy: inout V1ToneCaptureStartPolicy,
                         now: TimeInterval,
                         request: Int = 1,
                         token: UInt64 = 100,
                         hasRequest: Bool = true,
                         running: Bool = true,
                         udpReady: Bool = true,
                         busy: Bool = false,
                         playback: V1TonePlaybackSnapshot = playing) -> V1ToneCaptureStartPolicy.Decision {
            policy.advance(now: now, requestGeneration: request, toneToken: token,
                           hasPTTRequest: hasRequest, isRunning: running,
                           isUDPReady: udpReady, isBusy: busy,
                           playback: playback, outputTail: 0.150)
        }
        precondition(advanceTone(&toneStart, now: 10.050) == .wait)
        precondition(firstFrameGate.firstFrameSent(),
                     "a sent first audio frame activates TX while tone/capture policy still waits")
        precondition(!fakeTapStarted, "play() acceptance at 50 ms must not start the tap")
        precondition(advanceTone(&toneStart, now: 10.400, playback: actualFinish) == .wait)
        precondition(advanceTone(&toneStart, now: 10.549, playback: actualFinish) == .wait)
        precondition(!fakeTapStarted, "tap stays absent before actual finish plus tail")
        precondition(advanceTone(&toneStart, now: 10.550, playback: actualFinish) == .startCapture)
        fakeTapStarted = true
        precondition(!fakeCaptureEnabled, "tap startup remains encoder-gated")
        toneStart.captureDidStart()
        precondition(advanceTone(&toneStart, now: 10.560, playback: actualFinish) == .openCapture)
        fakeCaptureEnabled = true
        precondition(fakeTapStarted && fakeCaptureEnabled,
                     "capture opens only after completed tone, tail and tap-start validation")

        for invalid in [
            (false, true, true, false),
            (true, false, true, false),
            (true, true, false, false),
            (true, true, true, true)
        ] {
            var cancelledTone = V1ToneCaptureStartPolicy()
            cancelledTone.begin(requestGeneration: 4, toneToken: 400)
            precondition(cancelledTone.advance(
                now: 30, requestGeneration: 4, toneToken: 400,
                hasPTTRequest: invalid.0, isRunning: invalid.1,
                isUDPReady: invalid.2, isBusy: invalid.3,
                playback: actualFinish, outputTail: 0) == .cancel)
        }
        var failedTone = V1ToneCaptureStartPolicy()
        failedTone.begin(requestGeneration: 5, toneToken: 500)
        let partialPlaybackFailure = V1TonePlaybackSnapshot(state: .failed, finishedAt: nil)
        precondition(failedTone.advance(
            now: 40, requestGeneration: 5, toneToken: 500,
            hasPTTRequest: true, isRunning: true, isUDPReady: true, isBusy: false,
            playback: partialPlaybackFailure, outputTail: 0.150) == .fail)
        var cancelledPlayback = V1ToneCaptureStartPolicy()
        cancelledPlayback.begin(requestGeneration: 6, toneToken: 600)
        let cancelledPlaybackState = V1TonePlaybackSnapshot(state: .cancelled, finishedAt: nil)
        precondition(cancelledPlayback.advance(
            now: 49, requestGeneration: 6, toneToken: 600,
            hasPTTRequest: true, isRunning: true, isUDPReady: true, isBusy: false,
            playback: cancelledPlaybackState, outputTail: 0) == .cancel)
        var staleCallback = V1ToneCaptureStartPolicy()
        staleCallback.begin(requestGeneration: 7, toneToken: 700)
        let stalePlayback = V1TonePlaybackSnapshot(state: .stale, finishedAt: nil)
        precondition(staleCallback.advance(
            now: 50, requestGeneration: 6, toneToken: 599,
            hasPTTRequest: true, isRunning: true, isUDPReady: true, isBusy: false,
            playback: stalePlayback, outputTail: 0) == .cancel)
        var releasedTone = V1ToneCaptureStartPolicy()
        releasedTone.begin(requestGeneration: 7, toneToken: 700)
        precondition(releasedTone.advance(
            now: 51, requestGeneration: 8, toneToken: 700,
            hasPTTRequest: true, isRunning: true, isUDPReady: true, isBusy: false,
            playback: actualFinish, outputTail: 0) == .cancel)
        var startupConnect = V1StartupConnectPolicy()
        precondition(!startupConnect.claim(validConfiguration: false))
        precondition(!startupConnect.claim(validConfiguration: true))
        var validStartupConnect = V1StartupConnectPolicy()
        precondition(validStartupConnect.claim(validConfiguration: true))
        precondition(!validStartupConnect.claim(validConfiguration: true))

        let tone = V1TransmitStartTonePCM.samples()
        precondition(tone.count == 2_400)
        precondition(tone.first == 0 && tone.last == 0)
        precondition(tone.map { abs(Int($0)) }.max()! <= Int(Double(Int16.max) * 0.16) + 1)
        let wav = V1TransmitStartTonePCM.wavData()
        precondition(Array(wav.prefix(4)) == Array("RIFF".utf8))
        precondition(Array(wav[8..<12]) == Array("WAVE".utf8))
        precondition(wav.count == 44 + tone.count * 2)

        var release = V1PhysicalPTTReleasePolicy()
        release.setPhysicalHeld(true)
        release.timedOut()
        precondition(!release.permitsPTTRequest)
        release.setPhysicalHeld(false)
        precondition(release.permitsPTTRequest && !release.physicalHeld)
        release.setPhysicalHeld(true)
        precondition(release.permitsPTTRequest)

        var retry = V1ReconnectPolicy()
        precondition(retry.nextDelay() == 2.5)
        precondition(retry.nextDelay() == 2.5)
        precondition(retry.nextDelay() == 10)
        precondition(retry.nextDelay() == 10)
        retry.resetAfterSuccess()
        precondition(retry.nextDelay() == 2.5)

        var controller = V1ReconnectController()
        controller.setAutoReconnectEnabled(true)
        let initialGeneration = controller.startIntent()
        precondition(controller.cleanupAndScheduleRetry() == nil)
        controller.markUDPRegistered()
        let firstRetry = controller.cleanupAndScheduleRetry()
        precondition(firstRetry?.generation == initialGeneration && firstRetry?.delay == 2.5)
        precondition(controller.isCurrent(initialGeneration))
        let stoppedGeneration = controller.stopIntent()
        precondition(stoppedGeneration != initialGeneration)
        precondition(!controller.isCurrent(initialGeneration))
        precondition(controller.autoReconnectEnabled)
        let restartedGeneration = controller.startIntent()
        precondition(restartedGeneration != stoppedGeneration)
        controller.markUDPRegistered()
        precondition(controller.cleanupAndScheduleRetry()?.delay == 2.5)
        precondition(controller.cleanupAndScheduleRetry()?.delay == 2.5)
        precondition(controller.cleanupAndScheduleRetry()?.delay == 10)
        precondition(controller.cleanupAndScheduleRetry()?.delay == 10)
        controller.markUDPRegistered()
        precondition(controller.cleanupAndScheduleRetry()?.delay == 2.5)
        let pendingGeneration = controller.generation
        controller.setAutoReconnectEnabled(false)
        precondition(controller.cleanupAndScheduleRetry() == nil)
        let autoOffGeneration = controller.cancelPendingRetry()
        precondition(autoOffGeneration != pendingGeneration)
        precondition(!controller.isCurrent(pendingGeneration))
        precondition(!controller.autoReconnectEnabled)

        var restartRequests = V1RestartRequestPolicy()
        let obsoleteRestart = restartRequests.request()
        let latestRestart = restartRequests.request()
        precondition(!restartRequests.isCurrent(obsoleteRestart))
        precondition(restartRequests.isCurrent(latestRestart))
        let stoppedRestart = restartRequests.cancelPending()
        precondition(!restartRequests.isCurrent(latestRestart))
        precondition(stoppedRestart != latestRestart)

        precondition(firstFrameGate.didStart,
                     "TX is active before capture opens")
        precondition(!firstFrameGate.firstFrameSent(),
                     "later frames must not restart the PTT timer")
        firstFrameGate.reset()
        precondition(firstFrameGate.firstFrameSent(),
                     "a later PTT generation receives a fresh first-frame gate")

        precondition(V1TXBusyDrainPolicy.shouldDiscard(remoteBusy: true,
                                                       txActive: false,
                                                       hasPTTRequest: false,
                                                       hasPendingDrain: true))
        precondition(!V1TXBusyDrainPolicy.shouldDiscard(remoteBusy: false,
                                                        txActive: false,
                                                        hasPTTRequest: false,
                                                        hasPendingDrain: true))

        var turnOwner = V1TXTurnOwnershipPolicy()
        precondition(turnOwner.begin(generation: 71))
        precondition(turnOwner.mustEndForGeneration(72))
        precondition(!turnOwner.begin(generation: 72),
                     "new PTT generation waits while old TX awaits flush")
        turnOwner.end()
        precondition(turnOwner.begin(generation: 72),
                     "new TX begins after old generation flush completes")
        precondition(!turnOwner.mustEndForGeneration(72))

        var silencePacing = V1TXSilenceFramePacingPolicy()
        silencePacing.begin(after: 100.0)
        precondition(!silencePacing.shouldQueue(at: 100.019))
        precondition(silencePacing.shouldQueue(at: 100.020))
        precondition(!silencePacing.shouldQueue(at: 100.021),
                     "one late loop iteration cannot create a silence-frame burst")
        precondition(silencePacing.shouldQueue(at: 100.100))
        precondition(!silencePacing.shouldQueue(at: 100.101),
                     "late pacing reanchors rather than catching up in a burst")
        precondition(V1PTTGenerationPolicy.isCurrent(5, current: 5,
                                                    hasIntent: true, isRunning: true))
        precondition(!V1PTTGenerationPolicy.isCurrent(5, current: 6,
                                                     hasIntent: true, isRunning: true))
        precondition(!V1PTTGenerationPolicy.isCurrent(5, current: 5,
                                                     hasIntent: false, isRunning: true))

        var intent = V1SessionIntentPolicy()
        intent.setAutoReconnectEnabled(true)
        intent.unexpectedDisconnect()
        precondition(intent.shouldReconnect)
        intent.manualStop()
        precondition(!intent.shouldReconnect && intent.autoReconnectEnabled)
        intent.unexpectedDisconnect()
        precondition(intent.shouldReconnect)
        intent.lifecycleCancel()
        precondition(!intent.shouldReconnect && intent.autoReconnectEnabled)
        intent.setAutoReconnectEnabled(false)
        intent.unexpectedDisconnect()
        precondition(!intent.shouldReconnect)

        // Channel-busy display: only a real remote talker turn shows the counter,
        // and it resets only on a new turn (speaker change / end / disconnect).
        let busyCallsign = "OH2TEST"
        // Announced talker turn advances monotonically (floored, never negative).
        precondition(V1ChannelBusyDisplayPolicy.elapsedSeconds(
            activeTalker: "OH1REMOTE", callsign: busyCallsign,
            talkerTurnStartUptime: 100.0, now: 105.5) == 5)
        precondition(V1ChannelBusyDisplayPolicy.elapsedSeconds(
            activeTalker: "OH1REMOTE", callsign: busyCallsign,
            talkerTurnStartUptime: 100.0, now: 99.0) == 0,
                     "a stale now must clamp to zero, never go negative")
        // A repeated TalkerStart for the same talker keeps the running counter;
        // only a different talker (or the first after a gap) begins a new turn.
        precondition(!V1ChannelBusyDisplayPolicy.talkerStartBeginsNewTurn(
            previousTalker: "OH1REMOTE", announcedTalker: "OH1REMOTE"),
                     "a repeated start for the same talker must not reset the counter")
        precondition(V1ChannelBusyDisplayPolicy.talkerStartBeginsNewTurn(
            previousTalker: "OH1REMOTE", announcedTalker: "OH3OTHER"),
                     "a different talker must begin a new turn")
        precondition(V1ChannelBusyDisplayPolicy.talkerStartBeginsNewTurn(
            previousTalker: "NONE", announcedTalker: "OH1REMOTE"),
                     "the first talker after a gap must begin a new turn")
        // No remote talker (idle / disconnected / audio without TalkerStart) is
        // not busy: no counter is shown.
        precondition(V1ChannelBusyDisplayPolicy.elapsedSeconds(
            activeTalker: "NONE", callsign: busyCallsign,
            talkerTurnStartUptime: nil, now: 210.0) == -1,
                     "audio without TalkerStart must not show a busy counter")
        // Our own callsign as talker is not a busy channel.
        precondition(V1ChannelBusyDisplayPolicy.elapsedSeconds(
            activeTalker: busyCallsign, callsign: busyCallsign,
            talkerTurnStartUptime: 100.0, now: 110.0) == -1)
        print("V1RuntimePolicies offline tests passed")
    }
}
