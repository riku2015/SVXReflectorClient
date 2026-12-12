import AVFoundation
import Foundation

final class V1TransmitStartTonePlayer: NSObject, AVAudioPlayerDelegate {
    typealias Token = UInt64

    private let stateLock = NSLock()
    private var nextToken: Token = 0
    private var currentToken: Token?
    private var playbackState: V1TonePlaybackState = .cancelled
    private var playbackFinishedAt: TimeInterval?
    private var playerTokens: [ObjectIdentifier: Token] = [:]
    private var activePlayerID: ObjectIdentifier?

    private var player: AVAudioPlayer?
    private var playerToken: Token?

    func start() -> Token {
        stateLock.lock()
        nextToken &+= 1
        let token = nextToken
        currentToken = token
        playbackState = .starting
        playbackFinishedAt = nil
        stateLock.unlock()

        DispatchQueue.main.async { [weak self] in
            self?.startOnMain(for: token)
        }
        return token
    }

    func snapshot(for token: Token) -> V1TonePlaybackSnapshot {
        stateLock.lock()
        defer { stateLock.unlock() }
        guard currentToken == token else {
            return V1TonePlaybackSnapshot(state: .stale, finishedAt: nil)
        }
        return V1TonePlaybackSnapshot(state: playbackState,
                                      finishedAt: playbackFinishedAt)
    }

    func cancel(_ token: Token) {
        stateLock.lock()
        guard currentToken == token else {
            stateLock.unlock()
            return
        }
        playbackState = .cancelled
        playbackFinishedAt = nil
        stateLock.unlock()

        DispatchQueue.main.async { [weak self] in
            self?.stopOnMain(for: token)
        }
    }

    func stop() {
        stateLock.lock()
        let token = currentToken
        stateLock.unlock()
        if let token { cancel(token) }
    }

    func audioPlayerDidFinishPlaying(_ finishedPlayer: AVAudioPlayer,
                                     successfully flag: Bool) {
        updateFromDelegate(finishedPlayer,
                           state: flag ? .finished : .failed,
                           finishedAt: flag ? ProcessInfo.processInfo.systemUptime : nil)
        releaseAfterDelegate(finishedPlayer)
    }

    func audioPlayerDecodeErrorDidOccur(_ failedPlayer: AVAudioPlayer, error: Error?) {
        updateFromDelegate(failedPlayer, state: .failed, finishedAt: nil)
        releaseAfterDelegate(failedPlayer)
    }

    private func startOnMain(for token: Token) {
        stateLock.lock()
        let isCurrent = currentToken == token && playbackState == .starting
        stateLock.unlock()
        guard isCurrent else { return }

        stopCurrentPlayerOnMain()
        do {
            let nextPlayer = try AVAudioPlayer(data: V1TransmitStartTonePCM.wavData())
            nextPlayer.numberOfLoops = 0
            nextPlayer.delegate = self
            player = nextPlayer
            playerToken = token
            let identifier = ObjectIdentifier(nextPlayer)
            stateLock.lock()
            guard currentToken == token && playbackState == .starting else {
                stateLock.unlock()
                nextPlayer.delegate = nil
                nextPlayer.stop()
                player = nil
                playerToken = nil
                return
            }
            playerTokens[identifier] = token
            activePlayerID = identifier
            stateLock.unlock()

            guard nextPlayer.prepareToPlay(), nextPlayer.play() else {
                finishStart(token: token, player: nextPlayer, success: false)
                return
            }
            finishStart(token: token, player: nextPlayer, success: true)
        } catch {
            markFailed(token: token)
            stopCurrentPlayerOnMain()
        }
    }

    private func finishStart(token: Token, player startedPlayer: AVAudioPlayer,
                             success: Bool) {
        let identifier = ObjectIdentifier(startedPlayer)
        stateLock.lock()
        guard currentToken == token,
              activePlayerID == identifier,
              playbackState == .starting else {
            let shouldStop = activePlayerID != identifier
            stateLock.unlock()
            if shouldStop {
                startedPlayer.delegate = nil
                startedPlayer.stop()
            }
            return
        }
        playbackState = success ? .playing : .failed
        stateLock.unlock()
        if !success { stopOnMain(for: token) }
    }

    private func updateFromDelegate(_ callbackPlayer: AVAudioPlayer,
                                    state: V1TonePlaybackState,
                                    finishedAt: TimeInterval?) {
        let identifier = ObjectIdentifier(callbackPlayer)
        stateLock.lock()
        guard let token = playerTokens[identifier],
              currentToken == token,
              activePlayerID == identifier,
              playbackState == .playing || playbackState == .starting else {
            stateLock.unlock()
            return
        }
        playbackState = state
        playbackFinishedAt = finishedAt
        stateLock.unlock()
    }

    private func releaseAfterDelegate(_ callbackPlayer: AVAudioPlayer) {
        let identifier = ObjectIdentifier(callbackPlayer)
        DispatchQueue.main.async { [weak self] in
            guard let self else { return }
            self.stateLock.lock()
            let isCurrentPlayer = self.activePlayerID == identifier
            if isCurrentPlayer {
                self.playerTokens.removeValue(forKey: identifier)
                self.activePlayerID = nil
            }
            self.stateLock.unlock()
            guard isCurrentPlayer else { return }
            callbackPlayer.delegate = nil
            self.player = nil
            self.playerToken = nil
        }
    }

    private func markFailed(token: Token) {
        stateLock.lock()
        if currentToken == token {
            playbackState = .failed
            playbackFinishedAt = nil
        }
        stateLock.unlock()
    }

    private func stopOnMain(for token: Token) {
        guard playerToken == token else { return }
        stopCurrentPlayerOnMain()
    }

    private func stopCurrentPlayerOnMain() {
        guard let player else { return }
        player.delegate = nil
        player.stop()
        self.player = nil
        playerToken = nil
        let identifier = ObjectIdentifier(player)
        stateLock.lock()
        playerTokens.removeValue(forKey: identifier)
        if activePlayerID == identifier { activePlayerID = nil }
        stateLock.unlock()
    }
}
