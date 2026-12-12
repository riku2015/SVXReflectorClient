package fi.svxlink.client;

import android.media.AudioFormat;
import android.media.AudioManager;
import android.media.AudioTrack;
import android.os.Process;
import android.os.SystemClock;
import android.os.Handler;
import android.os.Looper;

import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.EOFException;
import java.io.IOException;
import java.net.DatagramPacket;
import java.net.DatagramSocket;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.net.SocketTimeoutException;
import java.nio.charset.StandardCharsets;
import java.security.GeneralSecurityException;
import java.util.ArrayList;
import java.util.List;


import javax.crypto.Mac;
import javax.crypto.spec.SecretKeySpec;

final class V1RxClient {
    private static final long HISTORY_RECORDING_IDLE_END_MS = 1000L;
    interface Listener {
        void onStatus(String status);
        void onStateChanged();
    }

    // No default host: an unset configuration must never attempt a connection.
    // Explicit local test endpoints are entered/saved by the user in Server
    // Settings (or supplied by an explicit test harness); they are not shipped
    // as an implicit GUI/runtime default.
    static final int SERVER_PORT = 5300;

    private static final int MSG_HEARTBEAT = 1;
    private static final int MSG_AUTH_CHALLENGE = 10;
    private static final int MSG_AUTH_OK = 12;
    private static final int MSG_ERROR = 13;
    private static final int MSG_SERVER_INFO = 100;
    private static final int MSG_TALKER_START = 104;
    private static final int MSG_TALKER_STOP = 105;
    private static final int UDP_HEARTBEAT = 1;
    private static final int UDP_AUDIO = 101;
    private static final int UDP_FLUSH = 102;
    private static final int UDP_ALL_FLUSHED = 103;
    private static final int SAMPLE_RATE = 48000;
    private static final int FRAME_SAMPLES = 960;

    private static final NativeSessionGate NATIVE_SESSION_GATE = new NativeSessionGate();
    private volatile Listener listener;
    private final String serverHost;
    private final int serverPort;
    private final String requestedCallsign;
    private final String password;
    private volatile boolean running;
    private final SessionRunGate sessionRunGate = new SessionRunGate();
    private volatile boolean userRequestedStop;
    private volatile boolean autoReconnectEnabled = true;
    private final PlaybackMutePolicy playbackMutePolicy = new PlaybackMutePolicy(false);

    private volatile boolean hasEverBeenOnline;
    private final AutoReconnectPolicy reconnectPolicy = new AutoReconnectPolicy();
    private final ReconnectCountdown reconnectCountdown = new ReconnectCountdown();
    private volatile String failureMessage;
    private volatile ConnectionErrorClassifier.Kind lastFailureKind =
            ConnectionErrorClassifier.Kind.NONE;
    private volatile long lastTcpRxNanos;
    private volatile String activeTalker = "NONE";
    private final TalkerTurnTimer talkerTurnTimer = new TalkerTurnTimer();
    private volatile String callsign = "";
    private volatile boolean udpReady;
    private volatile boolean pttRequested;
    private final Object pttRequestLock = new Object();
    private final PttRequestGate pttRequestGate = new PttRequestGate();
    private volatile int pttLockTimerSeconds = AppPreferences.DEFAULT_PTT_LOCK_TIMER_SECONDS;
    private volatile int txTimerSeconds = AppPreferences.DEFAULT_TX_TIMER_SECONDS;
    private volatile boolean lockMode;
    private volatile boolean transmitting;
    private volatile int txRemainingSeconds = -1;
    private volatile boolean txTimedOut;
    private volatile long txTimeoutCount;
    private volatile long receivedAudioPackets;
    private volatile VoiceHistoryService historyService;
    private volatile long rxAudioActiveUntilNanos;
    private volatile long meterEpoch;
    private volatile long historyOwnerToken;
    private final Object historyLock = new Object();
    private final HistoryTurnPolicy historyRxPolicy = new HistoryTurnPolicy();
    private volatile long historyRxToken, historyTxToken, historyTxActivityToken;
    private long historyClientGeneration;
    private volatile boolean historyTxActive;
    private volatile boolean historyRxTurnActive;
    private final Handler historyHandler = new Handler(Looper.getMainLooper());
    private Runnable pendingHistoryEnd;
    private Runnable pendingLiveRelease;
    private volatile Socket tcpSocket;
    private volatile DatagramSocket udpSocket;
    private volatile AudioTrack audioTrack;
    private volatile boolean playbackRunning;
    private final RxPlaybackIdleState playbackIdleState = new RxPlaybackIdleState();
    private final Object audioTrackLock = new Object();

    private volatile Thread tcpReaderThread;
    private volatile Thread playbackThread;
    private Thread workerThread;
    private DataOutputStream tcpOutput;
    private final V1AudioTx audioTx = new V1AudioTx();
    private final TxSafetyTimer txSafetyTimer = new TxSafetyTimer();
    private final TxTimerWarning txTimerWarning = new TxTimerWarning();
    private final TxWarningCueGate txWarningGate = new TxWarningCueGate();
    private boolean audioRxInitialized;
    private boolean audioTxInitialized;

    private static native byte[] nativeBuildVersionMessage();
    private static native byte[] nativeBuildAuthResponse(String callsign, byte[] digest);
    private static native byte[] nativeBuildUdpHeartbeat(int clientId, int sequence);
    private static native boolean nativeIsForwardSequence16(int sequence, int previousSequence);
    private static native boolean nativeInitializeAudioRx();
    private static native int nativeQueueAudio(byte[] encoded, int offset, int length);
    private static native int nativeRenderPcm(short[] output);
    private static native void nativeSetAudioRxVolumePercent(int volumePercent);
    private static native int[] nativeAudioRxMeterSnapshot();
    private static native void nativeReleaseAudioRx();
    private static native int[] nativeAudioTxMeterSnapshot();

    V1RxClient(Listener listener, String serverHost, int serverPort,
               String requestedCallsign, String password) {
        this.listener = listener;
        this.serverHost = serverHost;
        this.serverPort = serverPort;
        this.requestedCallsign = AppPreferences.normalizeCallsign(
                requestedCallsign == null ? "" : requestedCallsign.trim());
        this.password = password == null ? "" : password;
    }

    synchronized boolean isBusy() {
        return sessionRunGate.isBusy();
    }

    boolean isPttAvailable() {
        if (!running || !udpReady) {
            return false;
        }
        String talker = activeTalker;
        return "NONE".equals(talker) || callsign.equals(talker);
    }

    boolean isConnected() {
        Socket socket = tcpSocket;
        return running && socket != null && socket.isConnected() && !socket.isClosed();
    }

    boolean isChannelBusy() {
        String talker = activeTalker;
        return !"NONE".equals(talker) && !callsign.equals(talker);
    }

    String getCallsign() {
        return callsign;
    }

    String getActiveTalker() {
        return activeTalker;
    }

    /** Whole seconds the current remote talker has held the channel; 0 when clear. */
    long getChannelBusySeconds() {
        return talkerTurnTimer.seconds(System.nanoTime());
    }

    void setListener(Listener listener) { this.listener = listener; }

    void setHistoryService(VoiceHistoryService service) {
        historyService = service;
        applyCurrentLiveOutputMute();
    }

    void setPlaybackMuted(boolean muted) {
        playbackMutePolicy.setUserMuted(muted);
        applyCurrentLiveOutputMute();
    }

    private void applyCurrentLiveOutputMute() {
        synchronized (audioTrackLock) {
            AudioTrack track = audioTrack;
            if (track == null) return;
            VoiceHistoryService history = historyService;
            playbackMutePolicy.setHistoryOutputPriority(history != null && history.isOutputPriority());
            boolean muted = playbackMutePolicy.isMuted(history != null,
                    history != null && history.isPlaybackMuted());
            track.setVolume(muted ? 0.0f : 1.0f);
        }
    }

    void finishHistoryForLifecycle() {
        synchronized (historyLock) {
            historyClientGeneration++;
            cancelPendingHistoryEndLocked();
            VoiceHistoryService history = historyService;
            if (history != null) {
                historyRxPolicy.endSession();
                if (historyRxToken > 0) history.end(true, historyRxToken);
                if (historyTxToken > 0) history.end(true, historyTxToken);
                historyRxToken = 0;
                historyTxToken = 0;
                historyRxTurnActive = false;
                historyTxActive = false;
                long txActivityToken = historyTxActivityToken;
                historyTxActivityToken = 0;
                if (txActivityToken > 0)
                    history.endTransmitActivity(historyOwnerToken, txActivityToken);
                history.setLiveActivity(historyOwnerToken, false);
            }
            if (pendingLiveRelease != null) historyHandler.removeCallbacks(pendingLiveRelease);
            pendingLiveRelease = null;
        }
    }

    boolean isRxSourceActive() {
        return running && (System.nanoTime() < rxAudioActiveUntilNanos || playbackIdleState.shouldStart());
    }

    long getMeterEpoch() { return meterEpoch; }

    private void cancelPendingHistoryEndLocked() {
        if (pendingHistoryEnd != null) historyHandler.removeCallbacks(pendingHistoryEnd);
        pendingHistoryEnd = null;
    }

    private void scheduleLiveRelease(final VoiceHistoryService history, final long clientGeneration) {
        synchronized (historyLock) {
            if (pendingLiveRelease != null) historyHandler.removeCallbacks(pendingLiveRelease);
            pendingLiveRelease = new Runnable() {
                @Override public void run() {
                    synchronized (historyLock) {
                        if (clientGeneration != historyClientGeneration) return;
                        if (transmitting || System.nanoTime() < rxAudioActiveUntilNanos || playbackIdleState.shouldStart()) {
                            historyHandler.postDelayed(this, 60L);
                            return;
                        }
                        pendingLiveRelease = null;
                        history.setLiveActivity(historyOwnerToken, false);
                    }
                }
            };
            historyHandler.postDelayed(pendingLiveRelease, 760L);
        }
    }

    private void beginHistoryRxLocked(VoiceHistoryService history, String speaker) {
        historyRxToken = history.begin("RX", System.currentTimeMillis(), serverHost + ":" + serverPort);
        historyRxTurnActive = historyRxToken > 0;
        if (historyRxTurnActive && speaker != null && !speaker.isEmpty() && !"UNKNOWN".equals(speaker)) {
            history.renameUnknown(speaker, serverHost + ":" + serverPort, historyRxToken);
        }
    }

    private void endHistoryRxLocked(VoiceHistoryService history, boolean interrupted, long token) {
        historyRxPolicy.onIdleEnd();
        if (token > 0) history.end(interrupted, token);
        if (historyRxToken == token) historyRxToken = 0;
        historyRxTurnActive = historyRxToken > 0;
        if (!transmitting && !isRxSourceActive()) history.setLiveActivity(historyOwnerToken, false);
    }

    private void scheduleHistoryEnd(final VoiceHistoryService history, final long serviceToken,
                                   final long turnGeneration, final long clientGeneration, final long delay) {
        synchronized (historyLock) {
            cancelPendingHistoryEndLocked();
            pendingHistoryEnd = new Runnable() {
                @Override public void run() {
                    synchronized (historyLock) {
                        if (clientGeneration != historyClientGeneration ||
                                turnGeneration != historyRxPolicy.generation() || serviceToken != historyRxToken ||
                                historyOwnerToken <= 0) return;
                        pendingHistoryEnd = null;
                        endHistoryRxLocked(history, false, serviceToken);
                    }
                }
            };
            historyHandler.postDelayed(pendingHistoryEnd, delay);
        }
    }

    private void handleTalkerStart(String talker) {
        synchronized (historyLock) {
            VoiceHistoryService history = historyService;
            if (callsign.equals(talker) || transmitting) {
                cancelPendingHistoryEndLocked();
                historyRxPolicy.endSession();
                if (history != null && historyRxToken > 0) history.end(false, historyRxToken);
                historyRxToken = 0;
                historyRxTurnActive = false;
                return;
            }
            HistoryTurnPolicy.Decision decision = historyRxPolicy.onTalkerStart(talker);
            cancelPendingHistoryEndLocked();
            if ((decision.endPrevious || decision.begin) && history != null && historyRxToken > 0) {
                history.end(false, historyRxToken);
                historyRxToken = 0;
                historyRxTurnActive = false;
            }
            if (decision.begin && history != null) beginHistoryRxLocked(history, decision.speaker);
            if (decision.rename && history != null && historyRxToken > 0) {
                history.renameUnknown(decision.speaker, serverHost + ":" + serverPort, historyRxToken);
            }
        }
    }

    private void handleTalkerStop(String talker) {
        synchronized (historyLock) {
            HistoryTurnPolicy.Decision decision = historyRxPolicy.onTalkerStop(talker);
            if (!decision.end) return;
            VoiceHistoryService history = historyService;
            long serviceToken = historyRxToken;
            if (history != null && serviceToken > 0) scheduleHistoryEnd(history, serviceToken, decision.generation, historyClientGeneration, 250L);
        }
    }

    long getReceivedAudioPackets() {
        return receivedAudioPackets;
    }

    boolean isTransmitting() {
        return transmitting;
    }

    int getTxRemainingSeconds() {
        return txRemainingSeconds;
    }

    boolean isTxTimedOut() {
        return txTimedOut;
    }

    long getTxTimeoutCount() {
        return txTimeoutCount;
    }

    ConnectionErrorClassifier.Kind getLastFailureKind() {
        return lastFailureKind;
    }

    PcmMeterSnapshot getRxMeterSnapshot() {
        return PcmMeterSnapshot.fromNative(nativeAudioRxMeterSnapshot());
    }

    PcmMeterSnapshot getTxMeterSnapshot() {
        return PcmMeterSnapshot.fromNative(nativeAudioTxMeterSnapshot());
    }

    synchronized void setAutoReconnectEnabled(boolean enabled) {
        autoReconnectEnabled = enabled;
        if (!enabled) {
            reconnectPolicy.reset();
            reconnectCountdown.clear();
            notifyStateChanged();
        }
    }

    int getReconnectWaitSeconds() {
        return reconnectCountdown.secondsRemaining(SystemClock.elapsedRealtime());
    }

    void requestPtt(boolean pressed) {
        synchronized (pttRequestLock) {
            if (!pressed) {
                pttRequestGate.onRelease();
                pttRequested = false;
                return;
            }
            if (pttRequestGate.onPress(isPttAvailable())) {
                pttRequested = true;
            }
        }
    }

    void setTransmitTonePercent(int bass, int treble) {
        audioTx.setTransmitTonePercent(bass, treble);
    }

    void setPttTimerSettings(int lockSeconds, int holdSeconds, boolean lockMode) {
        synchronized (txSafetyTimer) {
            pttLockTimerSeconds = TxSafetyTimer.clampLockSeconds(lockSeconds);
            txTimerSeconds = TxSafetyTimer.clampTxSeconds(holdSeconds);
            this.lockMode = lockMode;
            txSafetyTimer.updateLimits(pttLockTimerSeconds, txTimerSeconds, lockMode);
            if (txSafetyTimer.isActive()) {
                txTimerWarning.updateDeadline(txSafetyTimer.startedAtNanos(),
                        txSafetyTimer.deadlineNanos());
            }
        }
    }

    void setPlaybackVolumePercent(int volumePercent) {
        nativeSetAudioRxVolumePercent(Math.max(0, Math.min(100, volumePercent)));
    }

    void setMicrophoneGainPercent(int gainPercent) {
        audioTx.setMicrophoneGainPercent(gainPercent);
    }

    synchronized void start() {
        if (!sessionRunGate.tryStart()) {
            return;
        }
        running = true;
        userRequestedStop = false;
        reconnectCountdown.clear();
        hasEverBeenOnline = false;
        failureMessage = null;
        lastFailureKind = ConnectionErrorClassifier.Kind.NONE;
        reconnectPolicy.reset();
        udpReady = false;
        synchronized (pttRequestLock) {
            pttRequested = false;
            pttRequestGate.inhibitUntilRelease();
        }
        stopTxSafetyTimer();
        transmitting = false;
        txRemainingSeconds = -1;
        txTimedOut = false;
        receivedAudioPackets = 0;
        callsign = "";
        activeTalker = "NONE";
        talkerTurnTimer.reset();
        workerThread = new Thread(new Runnable() {
            @Override
            public void run() {
                runSession();
            }
        }, "svx-v1-rx-session");
        workerThread.start();
    }

    synchronized void stop() {
        finishHistoryForLifecycle();
        reconnectCountdown.clear();
        userRequestedStop = true;
        running = false;
        udpReady = false;
        synchronized (pttRequestLock) {
            pttRequested = false;
            pttRequestGate.inhibitUntilRelease();
        }
        stopTxSafetyTimer();
        transmitting = false;
        txRemainingSeconds = txTimedOut ? 0 : -1;
        Thread thread = workerThread;
        if (thread != null) thread.interrupt();
        notifyStatus("Disconnecting");
        closeSockets();
    }

    private void runSession() {
        boolean nativeSessionLockHeld = false;
        try {
            NATIVE_SESSION_GATE.acquireInterruptibly();
            nativeSessionLockHeld = true;
            if (userRequestedStop || Thread.currentThread().isInterrupted()) return;
            VoiceHistoryService history = historyService;
            if (history != null) historyOwnerToken = history.claimLiveOwner();
            synchronized (historyLock) {
                historyClientGeneration++;
                historyRxPolicy.endSession();
                historyRxToken = 0;
                historyTxToken = 0;
                historyRxTurnActive = false;
                historyTxActive = false;
            }
            while (true) {
                reconnectPolicy.onAttemptStarted();
                failureMessage = null;
                runSingleSession();
                if (!AutoReconnectPolicy.shouldRetryAfterSession(running,
                        autoReconnectEnabled, userRequestedStop, hasEverBeenOnline) ||
                        Thread.currentThread().isInterrupted()) break;
                long delayMs = reconnectPolicy.nextDelayMillis();
                if (!beginRetryWait(delayMs)) break;
                notifyStatus("Connection lost; retrying in " + (delayMs / 1000.0) + " s");
                try {
                    Thread.sleep(delayMs);
                } catch (InterruptedException interrupted) {
                    Thread.currentThread().interrupt();
                    break;
                }
                if (!beginRetryAttempt()) break;
            }
        } catch (InterruptedException interrupted) {
            Thread.currentThread().interrupt();
        } finally {
            reconnectCountdown.clear();
            running = false;
            if (nativeSessionLockHeld) NATIVE_SESSION_GATE.release();
            sessionRunGate.finish();
            notifyStateChanged();
        }
    }

    private synchronized boolean beginRetryWait(long delayMillis) {
        if (!autoReconnectEnabled || userRequestedStop ||
                Thread.currentThread().isInterrupted()) return false;
        reconnectCountdown.start(SystemClock.elapsedRealtime(), delayMillis);
        return true;
    }

    private synchronized boolean beginRetryAttempt() {
        if (!autoReconnectEnabled || userRequestedStop ||
                Thread.currentThread().isInterrupted()) return false;
        reconnectCountdown.clear();
        failureMessage = null;
        running = true;
        return true;
    }

    private void runSingleSession() {
        lastFailureKind = ConnectionErrorClassifier.Kind.NONE;
        try {
            notifyStatus("Connecting to " + serverHost + ":" + serverPort);
            LoginSession session = connectAndAuthenticate();
            if (!running) {
                return;
            }

            tcpSocket = session.socket;
            tcpOutput = session.output;
            lastTcpRxNanos = System.nanoTime();
            callsign = session.callsign;
            activeTalker = "NONE";
            talkerTurnTimer.reset();
            rxAudioActiveUntilNanos = 0;
            meterEpoch++;
            notifyStatus("Authenticated as " + session.callsign + "; starting RX");

            if (!nativeInitializeAudioRx()) {
                throw new IOException("Could not initialize the OPUS RX decoder");
            }
            audioRxInitialized = true;
            if (!audioTx.initialize()) {
                throw new IOException("Could not initialize the OPUS TX encoder");
            }
            audioTxInitialized = true;
            startAudioPlayback();

            InetAddress peerAddress = session.socket.getInetAddress();
            if (!Ipv4TcpConnector.isIpv4(peerAddress)) {
                throw new IOException("Connected server peer is not IPv4");
            }
            DatagramSocket udp = new DatagramSocket(null);
            udpSocket = udp;
            if (!running || userRequestedStop || Thread.currentThread().isInterrupted()) {
                throw new IOException("Connection cancelled");
            }
            udp.bind(new InetSocketAddress(InetAddress.getByAddress(new byte[4]), 0));
            udp.connect(new InetSocketAddress(peerAddress, serverPort));
            udp.setSoTimeout(20);

            int nextUdpSequence = 0;
            sendUdpHeartbeat(udp, session.clientId, nextUdpSequence++);
            notifyStatus("Registering UDP as " + session.callsign);
            startTcpReader(session.input, session.callsign);
            runUdpLoop(udp, session.clientId, session.callsign, nextUdpSequence);
        } catch (Exception error) {
            if (running) {
                failureMessage = readableError(error);
                lastFailureKind = ConnectionErrorClassifier.classify(error);
                running = false;
            }
        } finally {
            running = false;
            udpReady = false;
            synchronized (pttRequestLock) {
                pttRequested = false;
                pttRequestGate.inhibitUntilRelease();
            }
            stopTxSafetyTimer();
            transmitting = false;
            txRemainingSeconds = txTimedOut ? 0 : -1;
            closeSockets();
            finishHistoryForLifecycle();
            audioTx.stopCapture(false);
            joinThread(tcpReaderThread, 1500);
            stopAudioPlayback();
            if (audioTxInitialized) {
                audioTx.release();
                audioTxInitialized = false;
            }
            if (audioRxInitialized) {
                nativeReleaseAudioRx();
                audioRxInitialized = false;
            }
            if (userRequestedStop) {
                notifyStatus("Disconnected");
            } else if (failureMessage != null) {
                notifyStatus("Failed: " + failureMessage);
            } else {
                notifyStatus("Disconnected");
            }
        }
    }

    private LoginSession connectAndAuthenticate() throws IOException, GeneralSecurityException {
        if (!RadioSessionLifecycle.hasValidLaunchConfiguration(serverHost, serverPort, requestedCallsign)) {
            throw new IOException("Server address, port and callsign are required");
        }
        String callsign = requestedCallsign;
        if (!running) {
            throw new IOException("Connection cancelled");
        }
        notifyStatus("Connecting as " + callsign);
        Socket socket = Ipv4TcpConnector.createDefault().connect(serverHost, serverPort,
                SessionTimeouts.TCP_CONNECT_MILLIS, new Ipv4TcpConnector.Control() {
                    @Override public boolean isCancelled() {
                        return !running || userRequestedStop || Thread.currentThread().isInterrupted();
                    }
                    @Override public void publish(Socket pendingSocket) {
                        tcpSocket = pendingSocket;
                    }
                    @Override public void clear(Socket pendingSocket) {
                        if (tcpSocket == pendingSocket) tcpSocket = null;
                    }
                }).socket;
        try {
            socket.setTcpNoDelay(true);
            socket.setSoTimeout(15000);
            long loginDeadlineNanos = System.nanoTime() +
                                    SessionTimeouts.TCP_LOGIN_MILLIS * 1_000_000L;
            DataInputStream input = new DataInputStream(socket.getInputStream());
            DataOutputStream output = new DataOutputStream(socket.getOutputStream());

            writeFrame(output, nativeBuildVersionMessage());
            setLoginTimeout(socket, loginDeadlineNanos);
            byte[] challengeFrame = readFrame(input);
            int challengeType = messageType(challengeFrame);
            if (challengeType == MSG_ERROR) {
                throw new IOException("V1 login failed for " + callsign + ": " +
                        readError(challengeFrame));
            }
            if (challengeType != MSG_AUTH_CHALLENGE) {
                throw new IOException("Expected V1 authentication challenge, received type " +
                        challengeType);
            }
            MessageReader challengeReader = new MessageReader(challengeFrame);
            byte[] challenge = challengeReader.readByteVector();
            if (!challengeReader.isAtEnd() || challenge.length != 20) {
                throw new IOException("Reflector sent a malformed V1 challenge");
            }

            byte[] digest = hmacSha1(password, challenge);
            writeFrame(output, nativeBuildAuthResponse(
                    callsign, digest));

            boolean authenticated = false;
            while (running && System.nanoTime() < loginDeadlineNanos) {
                setLoginTimeout(socket, loginDeadlineNanos);
                byte[] payload = readFrame(input);
                int type = messageType(payload);
                if (type == MSG_ERROR) {
                    String reason = readError(payload);
                    if (authenticated) {
                        throw new IOException("Reflector closed the session: " + reason);
                    }
                    throw new IOException("V1 login failed for " + callsign + ": " + reason);
                }
                if (type == MSG_AUTH_OK) {
                    if (payload.length != 2 || authenticated) {
                        throw new IOException("Malformed or duplicate V1 AuthOk");
                    }
                    authenticated = true;
                } else if (type == MSG_SERVER_INFO) {
                    if (!authenticated) {
                        throw new IOException("Received ServerInfo before AuthOk");
                    }
                    ServerInfo serverInfo = parseServerInfo(payload);
                    if (serverInfo.clientId == 0) {
                        throw new IOException("Reflector assigned an invalid client ID");
                    }
                    if (serverInfo.codecs.isEmpty() ||
                            !"OPUS".equals(serverInfo.codecs.get(0))) {
                        String codec = serverInfo.codecs.isEmpty()
                                ? "none" : serverInfo.codecs.get(0);
                        throw new IOException("RX supports OPUS only; reflector selected " + codec);
                    }
                    socket.setSoTimeout(35000);
                    return new LoginSession(socket, input, output,
                            serverInfo.clientId, callsign);
                } else if (type == MSG_HEARTBEAT) {
                    if (payload.length != 2) {
                        throw new IOException("Malformed TCP heartbeat during login");
                    }
                }
            }
            throw new IOException("Connection cancelled");
        } catch (IOException | GeneralSecurityException error) {
            closeSocket(socket);
            if (tcpSocket == socket) {
                tcpSocket = null;
            }
            throw error;
        }
    }

    private void runUdpLoop(DatagramSocket udp, int clientId, String callsign,
                            int nextUdpSequence) throws IOException {
        byte[] buffer = new byte[8192];
        byte[] encodedFrame = new byte[V1AudioTx.MAX_ENCODED_BYTES];
        DatagramPacket datagram = new DatagramPacket(buffer, buffer.length);
        long nextUdpHeartbeat = System.nanoTime() + 15_000_000_000L;
        long nextTcpHeartbeat = System.nanoTime() + 10_000_000_000L;
        long lastUdpRx = System.nanoTime();
        boolean receivedUdpHeartbeat = false;
        boolean haveSequence = false;
        boolean txActive = false;
        boolean txDrainPending = false;
        boolean txFlushPending = false;
        int lastSequence = 0;

        while (running) {
            long now = System.nanoTime();
            if (now >= nextTcpHeartbeat) {
                writeFrame(tcpOutput, new byte[] {0, (byte) MSG_HEARTBEAT});
                nextTcpHeartbeat = now + 10_000_000_000L;
            }
            if (now >= nextUdpHeartbeat) {
                sendUdpHeartbeat(udp, clientId, nextUdpSequence++ & 0xffff);
                nextUdpHeartbeat = now + 15_000_000_000L;
            }
            if (now - lastTcpRxNanos > 30_000_000_000L) {
                throw new IOException("TCP heartbeat timeout");
            }
            if (now - lastUdpRx > 125_000_000_000L) {
                throw new IOException("UDP heartbeat timeout");
            }
            if (!running) {
                break;
            }

            updateTxSafetyTimerLimits();
            pollTxTimerWarning();
            if (txActive && expireTxIfNeeded(txSafetyTimer)) {
                txActive = false;
                txDrainPending = false;
                txFlushPending = true;
            }

            if (txActive && stopTxForBusyChannel(txSafetyTimer, callsign)) {
                txActive = false;
                txDrainPending = false;
                txFlushPending = true;
            }

            String captureFailure = audioTx.captureFailure();
            if (txActive && captureFailure != null) {
                clearPttRequestFromNetwork();
                audioTx.stopCapture(false);
                audioTx.discardPendingAudio();
                stopTxSafetyTimer();
                txActive = false;
                txDrainPending = false;
                txFlushPending = true;
                transmitting = false;
                txRemainingSeconds = txTimedOut ? 0 : -1;
                notifyStateChanged();
                notifyStatus("TX stopped: " + captureFailure);
            }

            if (!txActive && !txDrainPending && !txFlushPending && pttRequested) {
                if (!udpReady || isRemoteTalkerActive(callsign)) {
                    clearPttRequestFromNetwork();
                } else {
                    VoiceHistoryService history = historyService;
                    long txActivityToken = 0;
                    try {
                        if (history != null) {
                            synchronized (historyLock) {
                                txActivityToken = history.beginTransmitActivity(historyOwnerToken);
                                if (txActivityToken <= 0)
                                    throw new IllegalStateException("History TX ownership unavailable");
                                historyTxActivityToken = txActivityToken;
                            }
                            history.setLiveActivity(historyOwnerToken, true);
                        }
                        audioTx.prepareForCapture();
                        audioTx.startCapture();
                        if (!running) {
                            audioTx.stopCapture(false);
                            audioTx.discardPendingAudio();
                            break;
                        }
                        long captureStartedAtNanos = System.nanoTime();
                        startTxSafetyTimer(captureStartedAtNanos);
                        txActive = true;
                        if (history != null) {
                            synchronized (historyLock) {
                                historyTxToken = history.begin("TX", System.currentTimeMillis(), serverHost + ":" + serverPort);
                                history.renameUnknown(callsign, serverHost + ":" + serverPort, historyTxToken);
                                historyTxActive = historyTxToken > 0;
                            }
                        }
                        txTimedOut = false;
                        transmitting = true;
                        allowTxTimerWarning();
                        startTxWarningFromTimer();
                        LocalPttTone.play();
                        txRemainingSeconds = txSafetyTimer.remainingSeconds(
                                System.nanoTime());
                        notifyStateChanged();
                        notifyStatus("Transmitting as " + callsign + " — release PTT to stop");
                    } catch (Exception error) {
                        if (txActivityToken > 0 && history != null) {
                            synchronized (historyLock) {
                                history.endTransmitActivity(historyOwnerToken, txActivityToken);
                                if (historyTxActivityToken == txActivityToken) historyTxActivityToken = 0;
                            }
                        }
                        clearPttRequestFromNetwork();
                        audioTx.stopCapture(false);
                        audioTx.discardPendingAudio();
                        stopTxSafetyTimer();
                        transmitting = false;
                        txRemainingSeconds = txTimedOut ? 0 : -1;
                        notifyStateChanged();
                        notifyStatus("Microphone TX failed: " + readableError(error));
                    }
                }
            }

            if (running && txActive && !pttRequested) {
                audioTx.stopCapture(true);
                txActive = false;
                txDrainPending = true;
                txFlushPending = true;
                transmitting = false;
                if (expireTxIfNeeded(txSafetyTimer)) {
                    txDrainPending = false;
                } else {
                    txRemainingSeconds = txSafetyTimer.remainingSeconds(
                            System.nanoTime());
                    notifyStateChanged();
                    notifyStatus("Finishing TX audio...");
                }
            }

            while (running && (txActive || txDrainPending)) {
                if (txActive || txDrainPending) {
                    updateTxSafetyTimerLimits();
                    if (expireTxIfNeeded(txSafetyTimer)) {
                        txActive = false;
                        txDrainPending = false;
                        txFlushPending = true;
                        break;
                    }
                }
                if ((txActive || txDrainPending) &&
                        stopTxForBusyChannel(txSafetyTimer, callsign)) {
                    txActive = false;
                    txDrainPending = false;
                    txFlushPending = true;
                    break;
                }

                int encodedLength = audioTx.encodeNextFrame(encodedFrame);
                if (encodedLength <= 0) {
                    txDrainPending = false;
                    break;
                }

                if (txActive || txDrainPending) {
                    updateTxSafetyTimerLimits();
                    if (expireTxIfNeeded(txSafetyTimer)) {
                        txActive = false;
                        txDrainPending = false;
                        txFlushPending = true;
                        break;
                    }
                }
                if ((txActive || txDrainPending) &&
                        stopTxForBusyChannel(txSafetyTimer, callsign)) {
                    txActive = false;
                    txDrainPending = false;
                    txFlushPending = true;
                    break;
                }

                int sequence = nextUdpSequence++ & 0xffff;
                DatagramPacket audioPacket = createUdpAudioPacket(
                        clientId, sequence, encodedFrame, encodedLength);
                boolean deadlineApplies = txActive || txDrainPending;
                if (deadlineApplies &&
                        stopTxForBusyChannel(txSafetyTimer, callsign)) {
                    txActive = false;
                    txDrainPending = false;
                    txFlushPending = true;
                    break;
                }
                deadlineApplies = txActive || txDrainPending;
                if (!sendTxAudioPacket(udp, audioPacket, deadlineApplies)) {
                    if (running && deadlineApplies &&
                            expireTxIfNeeded(txSafetyTimer)) {
                        txActive = false;
                        txDrainPending = false;
                        txFlushPending = true;
                    }
                    break;
                }
                VoiceHistoryService history = historyService;
                long txToken = historyTxToken;
                if (history != null && historyTxActive && txToken > 0) history.append(encodedFrame, encodedLength, txToken);
            }

            boolean txDeadlinePending = txActive || txDrainPending ||
                    (txFlushPending && txSafetyTimer.isActive());
            updateTxRemaining(txSafetyTimer, txDeadlinePending);
            if (!running) {
                break;
            }
            if (txFlushPending) {
                if (txSafetyTimer.isActive() && expireTxIfNeeded(txSafetyTimer)) {
                    txActive = false;
                    txDrainPending = false;
                }
                sendUdpControl(udp, UDP_FLUSH, clientId,
                        nextUdpSequence++ & 0xffff);
                VoiceHistoryService history = historyService;
                if (history != null) {
                    long txActivityToken;
                    synchronized (historyLock) {
                        if (historyTxActive && historyTxToken > 0)
                            history.end(txTimedOut || !running, historyTxToken);
                        historyTxToken = 0;
                        historyTxActive = false;
                        txActivityToken = historyTxActivityToken;
                        historyTxActivityToken = 0;
                    }
                    if (txActivityToken > 0)
                        history.endTransmitActivity(historyOwnerToken, txActivityToken);
                    if (!isRxSourceActive()) history.setLiveActivity(historyOwnerToken, false);
                }
                txFlushPending = false;
                if (txSafetyTimer.isActive()) {
                    expireTxIfNeeded(txSafetyTimer);
                }
                stopTxSafetyTimer();
                updateTxRemaining(txSafetyTimer, false);
                if (txTimedOut) {
                    notifyStatus("TX timed out; online as " + callsign + "; RX ready");
                } else {
                    notifyStatus(isRemoteTalkerActive(callsign)
                            ? "Channel busy: " + activeTalker
                            : "Online as " + callsign + "; RX ready");
                }
            }

            datagram.setLength(buffer.length);
            try {
                udp.receive(datagram);
            } catch (SocketTimeoutException timeout) {
                continue;
            }
            int offset = datagram.getOffset();
            int length = datagram.getLength();
            if (length < 6) {
                continue;
            }
            int type = readU16(buffer, offset);
            int receivedClientId = readU16(buffer, offset + 2);
            int sequence = readU16(buffer, offset + 4);
            if (receivedClientId != clientId ||
                    (haveSequence && !nativeIsForwardSequence16(sequence, lastSequence))) {
                continue;
            }
            lastSequence = sequence;
            haveSequence = true;
            lastUdpRx = System.nanoTime();

            if (type == UDP_HEARTBEAT) {
                if (length == 6) {
                    udpReady = true;
                    if (!receivedUdpHeartbeat) {
                        receivedUdpHeartbeat = true;

                        hasEverBeenOnline = true;
                        reconnectCountdown.clear();
                        reconnectPolicy.onConnected();
                        notifyStatus("Online as " + callsign + "; waiting for RX audio");
                    }
                }
            } else if (type == UDP_AUDIO) {
                if (length < 8) {
                    continue;
                }
                int receivedLength = readU16(buffer, offset + 6);
                if (receivedLength == 0 || receivedLength > 4000 ||
                        length != 8 + receivedLength) {
                    continue;
                }
                int result = nativeQueueAudio(buffer, offset + 8, receivedLength);
                boolean decoded = HistoryRecordingPolicy.decodedForRecording(result);
                if (decoded) {
                    VoiceHistoryService history = historyService;
                    boolean ownLoopback = transmitting || (!"NONE".equals(activeTalker) && callsign.equals(activeTalker));
                    if (history != null && !ownLoopback) {
                        synchronized (historyLock) {
                            String knownTalker = "NONE".equals(activeTalker) ? "UNKNOWN" : activeTalker;
                            HistoryTurnPolicy.Decision audioDecision = historyRxPolicy.onAudio(knownTalker);
                            if (audioDecision.begin) beginHistoryRxLocked(history, audioDecision.speaker);
                            long token = historyRxToken;
                            if (token > 0) history.append(java.util.Arrays.copyOfRange(buffer, offset + 8, offset + 8 + receivedLength), receivedLength, token);
                            scheduleHistoryEnd(history, token, historyRxPolicy.generation(), historyClientGeneration, HISTORY_RECORDING_IDLE_END_MS);
                        }
                    }
                }
                if (result == 0) {
                    long acceptedAt = System.nanoTime();
                    if (acceptedAt >= rxAudioActiveUntilNanos) meterEpoch++;
                    rxAudioActiveUntilNanos = acceptedAt + 700_000_000L;
                    VoiceHistoryService history = historyService;
                    if (history != null) {
                        history.setLiveActivity(historyOwnerToken, true);
                        scheduleLiveRelease(history, historyClientGeneration);
                    }
                    playbackIdleState.onAudio(acceptedAt);
                    long packetCount = ++receivedAudioPackets;
                    if (packetCount == 1) {
                        String talker = activeTalker;
                        notifyStatus(talker.equals("NONE")
                                ? "Receiving OPUS RX as " + callsign
                                : "Receiving OPUS RX from " + talker);
                    } else if (packetCount % 10 == 0) {
                        notifyStateChanged();
                    }
                }
            } else if (type == UDP_FLUSH || type == UDP_ALL_FLUSHED) {
                if (length != 6) {
                    continue;
                }
                VoiceHistoryService history = historyService;
                if (type == UDP_FLUSH && history != null) {
                    synchronized (historyLock) {
                        if (historyRxTurnActive && historyRxToken > 0) {
                            scheduleHistoryEnd(history, historyRxToken, historyRxPolicy.generation(), historyClientGeneration, 250L);
                        }
                    }
                }
            }
        }
    }

    private void updateTxSafetyTimerLimits() {
        synchronized (txSafetyTimer) {
            txSafetyTimer.updateLimits(pttLockTimerSeconds, txTimerSeconds, lockMode);
        }
    }

    private void startTxSafetyTimer(long startedAtNanos) {
        synchronized (txSafetyTimer) {
            txSafetyTimer.start(startedAtNanos, pttLockTimerSeconds,
                    txTimerSeconds, lockMode);
        }
    }

    private void startTxWarningFromTimer() {
        synchronized (txSafetyTimer) {
            txTimerWarning.start(txSafetyTimer.startedAtNanos(),
                    txSafetyTimer.deadlineNanos());
        }
    }

    private void stopTxSafetyTimer() {
        synchronized (txSafetyTimer) {
            txSafetyTimer.stop();
        }
        resetTxTimerWarning();
    }

    private void pollTxTimerWarning() {
        boolean active;
        synchronized (txSafetyTimer) {
            active = txSafetyTimer.isActive();
        }
        if (!transmitting || !active) {
            resetTxTimerWarning();
            return;
        }
        if (txTimerWarning.poll(System.nanoTime()) != 0) {
            LocalPttCue cue = txWarningGate.claim();
            if (cue != null) LocalPttTone.play(cue);
        }
    }

    private void allowTxTimerWarning() {
        txWarningGate.allow();
    }

    private void resetTxTimerWarning() {
        txTimerWarning.reset();
        LocalPttCue cue = txWarningGate.disarm();
        if (cue != null) cue.cancel();
    }

    private void clearPttRequestFromNetwork() {
        synchronized (pttRequestLock) {
            pttRequested = false;
        }
    }

    private boolean stopTxForBusyChannel(TxSafetyTimer timer, String localCallsign) {
        if (!isRemoteTalkerActive(localCallsign)) {
            return false;
        }
        clearPttRequestFromNetwork();
        audioTx.stopCapture(false);
        audioTx.discardPendingAudio();
        timer.stop();
        resetTxTimerWarning();
        transmitting = false;
        txRemainingSeconds = txTimedOut ? 0 : -1;
        notifyStateChanged();
        notifyStatus("TX stopped: channel busy (" + activeTalker + ")");
        return true;
    }

    private boolean expireTxIfNeeded(TxSafetyTimer timer) {
        if (!timer.isExpired(System.nanoTime())) {
            return false;
        }

        audioTx.stopCapture(false);
        audioTx.discardPendingAudio();
        timer.stop();
        resetTxTimerWarning();
        synchronized (pttRequestLock) {
            pttRequested = false;
            pttRequestGate.inhibitUntilRelease();
        }
        transmitting = false;
        txRemainingSeconds = 0;
        txTimedOut = true;
        if (txTimeoutCount < Long.MAX_VALUE) {
            txTimeoutCount++;
        }
        notifyStatus("TX safety timer expired");
        notifyStateChanged();
        return true;
    }

    private void updateTxRemaining(TxSafetyTimer timer, boolean txActive) {
        int remaining = txActive
                ? timer.remainingSeconds(System.nanoTime())
                : (txTimedOut ? 0 : -1);
        if (txRemainingSeconds != remaining) {
            txRemainingSeconds = remaining;
            notifyStateChanged();
        }
    }

    private boolean sendTxAudioPacket(DatagramSocket udp, DatagramPacket packet,
                                      boolean deadlineApplies) throws IOException {
        if (!running) {
            return false;
        }
        if (!deadlineApplies) {
            udp.send(packet);
            return true;
        }
        synchronized (txSafetyTimer) {
            txSafetyTimer.updateLimits(pttLockTimerSeconds, txTimerSeconds, lockMode);
            if (!running || txSafetyTimer.isExpired(System.nanoTime())) {
                return false;
            }
            udp.send(packet);
            return true;
        }
    }

    private void startTcpReader(final DataInputStream input, final String callsign) {
        tcpReaderThread = new Thread(new Runnable() {
            @Override
            public void run() {
                try {
                    while (running) {
                        byte[] payload = readFrame(input);
                        int type = messageType(payload);
                        lastTcpRxNanos = System.nanoTime();
                        if (type == MSG_ERROR) {
                            throw new IOException("Reflector closed the session: " +
                                    readError(payload));
                        }
                        if (type == MSG_HEARTBEAT) {
                            if (payload.length != 2) {
                                throw new IOException("Malformed TCP heartbeat");
                            }
                        } else if (type == MSG_TALKER_START || type == MSG_TALKER_STOP) {
                            MessageReader reader = new MessageReader(payload);
                            String talker = reader.readString();
                            if (!reader.isAtEnd()) {
                                throw new IOException("Malformed V1 talker event");
                            }
                            if (type == MSG_TALKER_START) {
                                String normalizedTalker = talker.isEmpty() ? "UNKNOWN" : talker;
                                String previousTalker = activeTalker;
                                meterEpoch++;
                                handleTalkerStart(normalizedTalker);
                                activeTalker = normalizedTalker;
                                if (callsign.equals(normalizedTalker)) {
                                    talkerTurnTimer.reset();
                                } else if (!previousTalker.equals(normalizedTalker)) {
                                    talkerTurnTimer.onTalkerStart(System.nanoTime());
                                }
                                notifyStatus("Talker active: " + activeTalker);
                            } else {
                                handleTalkerStop(talker);
                                if (activeTalker.equals(talker) || "NONE".equals(activeTalker) ||
                                        "NONE".equals(talker) || "UNKNOWN".equals(activeTalker)) {
                                    activeTalker = "NONE";
                                    talkerTurnTimer.onTalkerStop();
                                    notifyStatus("Online as " + callsign + "; RX ready");
                                }
                            }
                        }
                    }
                } catch (Exception error) {
                    if (running) {
                        failureMessage = readableError(error);
                        lastFailureKind = ConnectionErrorClassifier.classify(error);
                        running = false;
                        activeTalker = "NONE";
                        talkerTurnTimer.reset();
                        closeSockets();
                    }
                }
            }
        }, "svx-v1-rx-tcp");
        tcpReaderThread.start();
    }

    private void startAudioPlayback() {
        playbackIdleState.startSession();
        playbackRunning = true;
        playbackThread = new Thread(new Runnable() {
            @Override
            public void run() {
                playbackLoop();
            }
        }, "svx-opus-rx-audio");
        playbackThread.start();
    }

    private void playbackLoop() {
        Process.setThreadPriority(Process.THREAD_PRIORITY_AUDIO);
        short[] pcm = new short[FRAME_SAMPLES];
        long samplesWritten = 0L;
        long realAudioEndPosition = 0L;
        AudioTrack track = null;
        try {
            boolean liveOutputMuted = false;
            while (running && playbackRunning) {
                long observedRevision = playbackIdleState.revision();
                VoiceHistoryService history = historyService;
                playbackMutePolicy.setHistoryOutputPriority(history != null && history.isOutputPriority());
                boolean muteLiveOutput = playbackMutePolicy.isMuted(history != null,
                        history != null && history.isPlaybackMuted());
                if (track != null && muteLiveOutput != liveOutputMuted) {
                    track.setVolume(muteLiveOutput ? 0.0f : 1.0f);
                    liveOutputMuted = muteLiveOutput;
                }
                if (track == null && playbackIdleState.shouldStart()) {
                    track = createAudioTrack();
                    synchronized (audioTrackLock) {
                        if (!running || !playbackRunning) {
                            track.release();
                            track = null;
                            break;
                        }
                        audioTrack = track;
                        history = historyService;
                        playbackMutePolicy.setHistoryOutputPriority(history != null && history.isOutputPriority());
                        liveOutputMuted = playbackMutePolicy.isMuted(history != null,
                                history != null && history.isPlaybackMuted());
                        track.setVolume(liveOutputMuted ? 0.0f : 1.0f);
                        track.play();
                        samplesWritten = 0L;
                    }
                }
                if (track == null) {
                    playbackIdleState.awaitChange(observedRevision, 1000L);
                    continue;
                }
                int queuedSamples = nativeRenderPcm(pcm);
                if (queuedSamples > 0) {
                    history = historyService;
                    playbackMutePolicy.setHistoryOutputPriority(history != null && history.isOutputPriority());
                    muteLiveOutput = playbackMutePolicy.isMuted(history != null,
                            history != null && history.isPlaybackMuted());
                    if (muteLiveOutput != liveOutputMuted) {
                        track.setVolume(muteLiveOutput ? 0.0f : 1.0f);
                        liveOutputMuted = muteLiveOutput;
                    }
                    if (muteLiveOutput) java.util.Arrays.fill(pcm, (short) 0);
                    long frameStart = samplesWritten;
                    int offset = 0;
                    while (offset < pcm.length && running && playbackRunning) {
                        if (audioTrack != track) {
                            break;
                        }
                        int written = track.write(pcm, offset, pcm.length - offset);
                        if (written < 0) {
                            if (running && playbackRunning) {
                                failureMessage = "Android audio output write failed (" + written + ")";
                                running = false;
                                closeSockets();
                            }
                            return;
                        }
                        if (written == 0) {
                            Thread.sleep(5L);
                        } else {
                            offset += written;
                            samplesWritten += written;
                        }
                    }
                    if (offset == pcm.length) {
                        realAudioEndPosition = frameStart + queuedSamples;
                    }
                    continue;
                }
                long playbackHead = track.getPlaybackHeadPosition() & 0xffffffffL;
                boolean drained = RxPlaybackIdleState.hasDrainedAudio(
                        playbackHead, realAudioEndPosition);
                long now = System.nanoTime();
                if (playbackIdleState.tryRelease(now, true, drained, observedRevision)) {
                    synchronized (audioTrackLock) {
                        if (audioTrack == track) {
                            audioTrack = null;
                            track.release();
                        }
                    }
                    track = null;
                    samplesWritten = 0L;
                    realAudioEndPosition = 0L;
                    continue;
                }
                if (!drained) {
                    java.util.Arrays.fill(pcm, (short) 0);
                    int offset = 0;
                    while (offset < pcm.length && running && playbackRunning) {
                        int written = track.write(pcm, offset, pcm.length - offset);
                        if (written < 0) {
                            if (running && playbackRunning) {
                                failureMessage = "Android audio output write failed (" + written + ")";
                                running = false;
                                closeSockets();
                            }
                            return;
                        }
                        if (written == 0) {
                            Thread.sleep(5L);
                        } else {
                            offset += written;
                            samplesWritten += written;
                        }
                    }
                    continue;
                }
                long waitNanos = playbackIdleState.nanosUntilIdle(now);
                playbackIdleState.awaitChange(observedRevision, waitNanos == Long.MAX_VALUE
                        ? 1000L : Math.max(10L, Math.min(50L, waitNanos / 1_000_000L)));
            }
        } catch (InterruptedException ignored) {
            Thread.currentThread().interrupt();
        } catch (IOException error) {
            failureMessage = readableError(error);
            running = false;
            closeSockets();
        } finally {
            synchronized (audioTrackLock) {
                if (audioTrack == track) {
                    audioTrack = null;
                }
                if (track != null) {
                    try {
                        track.release();
                    } catch (IllegalStateException ignored) {
                    }
                }
            }
        }
    }

    private AudioTrack createAudioTrack() throws IOException {
        int minimumBuffer = AudioTrack.getMinBufferSize(
                SAMPLE_RATE, AudioFormat.CHANNEL_OUT_MONO,
                AudioFormat.ENCODING_PCM_16BIT);
        if (minimumBuffer <= 0) {
            throw new IOException("Android could not choose a 48 kHz mono output format");
        }
        int bufferBytes = Math.max(minimumBuffer, FRAME_SAMPLES * 2 * 3);
        AudioTrack track = new AudioTrack(AudioManager.STREAM_MUSIC, SAMPLE_RATE,
                AudioFormat.CHANNEL_OUT_MONO, AudioFormat.ENCODING_PCM_16BIT,
                bufferBytes, AudioTrack.MODE_STREAM);
        if (track.getState() != AudioTrack.STATE_INITIALIZED) {
            track.release();
            throw new IOException("Could not initialize the Android default audio output");
        }

        return track;
    }

    private void stopAudioPlayback() {
        playbackRunning = false;
        playbackIdleState.stopSession();
        Thread thread = playbackThread;
        if (thread != null) {
            thread.interrupt();
        }
        synchronized (audioTrackLock) {
            AudioTrack track = audioTrack;
            if (track != null) {
                try {
                    track.stop();
                } catch (IllegalStateException ignored) {
                }
            }
        }
        if (thread != null && thread != Thread.currentThread()) {
            boolean interrupted = false;
            while (thread.isAlive()) {
                try {
                    thread.join();
                } catch (InterruptedException ignored) {
                    interrupted = true;
                }
            }
            if (interrupted) {
                Thread.currentThread().interrupt();
            }
        }
    }

    private void runUdpLoopSendRegistration(DatagramSocket udp, int clientId,
                                            int sequence) throws IOException {
        sendUdpHeartbeat(udp, clientId, sequence);
    }

    private void sendUdpHeartbeat(DatagramSocket udp, int clientId,
                                  int sequence) throws IOException {
        byte[] heartbeat = nativeBuildUdpHeartbeat(clientId, sequence & 0xffff);
        udp.send(new DatagramPacket(heartbeat, heartbeat.length));
    }

    private static void sendUdpControl(DatagramSocket udp, int type,
                                       int clientId, int sequence) throws IOException {
        byte[] packet = new byte[6];
        writeU16(packet, 0, type);
        writeU16(packet, 2, clientId);
        writeU16(packet, 4, sequence);
        udp.send(new DatagramPacket(packet, packet.length));
    }

    private static DatagramPacket createUdpAudioPacket(int clientId, int sequence,
                                                       byte[] encoded, int encodedLength)
            throws IOException {
        if (encodedLength <= 0 || encodedLength > encoded.length || encodedLength > 0xffff) {
            throw new IOException("The OPUS encoder returned an invalid TX frame size");
        }
        byte[] packet = new byte[8 + encodedLength];
        writeU16(packet, 0, UDP_AUDIO);
        writeU16(packet, 2, clientId);
        writeU16(packet, 4, sequence);
        writeU16(packet, 6, encodedLength);
        System.arraycopy(encoded, 0, packet, 8, encodedLength);
        return new DatagramPacket(packet, packet.length);
    }

    private static void writeU16(byte[] bytes, int offset, int value) {
        bytes[offset] = (byte) ((value >>> 8) & 0xff);
        bytes[offset + 1] = (byte) (value & 0xff);
    }

    private boolean isRemoteTalkerActive(String localCallsign) {
        String talker = activeTalker;
        return !"NONE".equals(talker) && !localCallsign.equals(talker);
    }

    private void writeFrame(DataOutputStream output, byte[] payload) throws IOException {
        if (payload == null || payload.length < 2 || payload.length > 65536) {
            throw new IOException("Invalid outgoing V1 frame size");
        }
        output.writeInt(payload.length);
        output.write(payload);
        output.flush();
    }

    private static void setLoginTimeout(Socket socket, long deadlineNanos)
            throws IOException {
        long remainingNanos = deadlineNanos - System.nanoTime();
        if (remainingNanos <= 0) throw new SocketTimeoutException("V1 login timed out after " +
                        SessionTimeouts.TCP_LOGIN_MILLIS / 1000 + " s");
        long remainingMillis = (remainingNanos + 999_999L) / 1_000_000L;
        socket.setSoTimeout((int) Math.max(1L, Math.min(SessionTimeouts.TCP_LOGIN_MILLIS, remainingMillis)));
    }

    private static byte[] readFrame(DataInputStream input) throws IOException {
        int size;
        try {
            size = input.readInt();
        } catch (EOFException closed) {
            throw new EOFException("Reflector closed the TCP connection");
        }
        if (size < 2 || size > 65536) {
            throw new IOException("Reflector sent an invalid TCP frame length");
        }
        byte[] payload = new byte[size];
        input.readFully(payload);
        return payload;
    }

    private static byte[] hmacSha1(String password, byte[] challenge)
            throws GeneralSecurityException {
        Mac mac = Mac.getInstance("HmacSHA1");
        mac.init(new SecretKeySpec(password.getBytes(StandardCharsets.UTF_8), "HmacSHA1"));
        return mac.doFinal(challenge);
    }

    private static ServerInfo parseServerInfo(byte[] payload) throws IOException {
        MessageReader reader = new MessageReader(payload);
        reader.readU16();
        int clientId = reader.readU16();
        reader.readStringVector();
        List<String> codecs = reader.readStringVector();
        if (!reader.isAtEnd()) {
            throw new IOException("Reflector sent trailing bytes in ServerInfo");
        }
        return new ServerInfo(clientId, codecs);
    }

    private static String readError(byte[] payload) {
        try {
            MessageReader reader = new MessageReader(payload);
            String reason = reader.readString();
            return reader.isAtEnd() ? reason : "malformed reflector error";
        } catch (IOException malformed) {
            return "malformed reflector error";
        }
    }

    private static int messageType(byte[] payload) throws IOException {
        if (payload == null || payload.length < 2) {
            throw new IOException("Reflector sent a truncated message type");
        }
        return readU16(payload, 0);
    }

    private static int readU16(byte[] bytes, int offset) {
        return ((bytes[offset] & 0xff) << 8) | (bytes[offset + 1] & 0xff);
    }

    private void notifyStatus(String status) {
        Listener current = listener;
        if (current != null) {
            current.onStatus(status);
            current.onStateChanged();
        }
    }

    private void notifyStateChanged() {
        Listener current = listener;
        if (current != null) current.onStateChanged();
    }

    private void closeSockets() {
        Socket tcp = tcpSocket;
        tcpSocket = null;
        closeSocket(tcp);
        DatagramSocket udp = udpSocket;
        udpSocket = null;
        if (udp != null) {
            udp.close();
        }
    }

    private static void closeSocket(Socket socket) {
        if (socket != null) {
            try {
                socket.close();
            } catch (IOException ignored) {
            }
        }
    }

    private static void joinThread(Thread thread, long timeoutMs) {
        if (thread == null || thread == Thread.currentThread()) {
            return;
        }
        try {
            thread.join(timeoutMs);
        } catch (InterruptedException interrupted) {
            Thread.currentThread().interrupt();
        }
    }

    private static String readableError(Exception error) {
        String message = error.getMessage();
        return message == null || message.isEmpty()
                ? error.getClass().getSimpleName() : message;
    }

    private static final class LoginSession {
        final Socket socket;
        final DataInputStream input;
        final DataOutputStream output;
        final int clientId;
        final String callsign;

        LoginSession(Socket socket, DataInputStream input, DataOutputStream output,
                     int clientId, String callsign) {
            this.socket = socket;
            this.input = input;
            this.output = output;
            this.clientId = clientId;
            this.callsign = callsign;
        }
    }

    private static final class ServerInfo {
        final int clientId;
        final List<String> codecs;

        ServerInfo(int clientId, List<String> codecs) {
            this.clientId = clientId;
            this.codecs = codecs;
        }
    }

    private static final class MessageReader {
        private final byte[] payload;
        private int offset = 2;

        MessageReader(byte[] payload) throws IOException {
            if (payload == null || payload.length < 2) {
                throw new IOException("Reflector sent a truncated message");
            }
            this.payload = payload;
        }

        int readU16() throws IOException {
            require(2);
            int value = V1RxClient.readU16(payload, offset);
            offset += 2;
            return value;
        }

        byte[] readByteVector() throws IOException {
            int length = readU16();
            require(length);
            byte[] value = new byte[length];
            System.arraycopy(payload, offset, value, 0, length);
            offset += length;
            return value;
        }

        String readString() throws IOException {
            return new String(readByteVector(), StandardCharsets.UTF_8);
        }

        List<String> readStringVector() throws IOException {
            int count = readU16();
            if (count > 4096) {
                throw new IOException("Reflector sent an unreasonable list size");
            }
            List<String> values = new ArrayList<String>(count);
            for (int index = 0; index < count; index++) {
                values.add(readString());
            }
            return values;
        }

        boolean isAtEnd() {
            return offset == payload.length;
        }

        private void require(int amount) throws IOException {
            if (amount < 0 || offset > payload.length || amount > payload.length - offset) {
                throw new IOException("Reflector sent a truncated message");
            }
        }
    }
}
