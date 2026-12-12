package fi.svxlink.client;

import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicBoolean;

final class BackendAudioReconnectOfflineTest {
    private BackendAudioReconnectOfflineTest() {
    }

    public static void main(String[] arguments) throws Exception {
        testReconnectBackoffAndIntent();
        testRetryTransitionAfterSessionCleanup();
        testSessionTimeouts();
        testSessionSingleFlight();
        testNativeSessionSerialization();
        testPcmMeterConversions();
        testLocalTonePcm();
        testPttAcceptedEdgeGate();
        System.out.println("BackendAudioReconnectOfflineTest: OK");
    }

    private static void testReconnectBackoffAndIntent() {
        AutoReconnectPolicy policy = new AutoReconnectPolicy();
        check(policy.nextDelayMillis() == 2500L, "first retry delay");
        check(policy.nextDelayMillis() == 2500L, "second retry delay");
        check(policy.nextDelayMillis() == 10000L, "steady retry delay");
        check(policy.nextDelayMillis() == 10000L, "steady retry repeats");
        policy.onConnected();
        check(policy.nextDelayMillis() == 2500L, "successful connection resets backoff");
        check(AutoReconnectPolicy.shouldRetry(true, false, true),
                "unexpected loss retries when enabled after a live connection");
        check(!AutoReconnectPolicy.shouldRetry(true, true, true),
                "manual disconnect cancels retry without changing setting");
        check(!AutoReconnectPolicy.shouldRetry(true, false, false),
                "initial connection failure does not become reconnect loop");
        check(!AutoReconnectPolicy.shouldRetry(false, false, true),
                "disabled auto reconnect prevents retry");
    }

    private static void testRetryTransitionAfterSessionCleanup() {
        boolean runningAfterSessionFinally = false;
        check(AutoReconnectPolicy.shouldRetryAfterSession(runningAfterSessionFinally,
                        true, false, true),
                "session finally stops attempt but preserves user reconnect intent");
        check(!AutoReconnectPolicy.shouldRetryAfterSession(true, true, false, true),
                "retry cannot overlap a still-active session");
    }

    private static void testSessionTimeouts() {
        check(SessionTimeouts.TCP_CONNECT_MILLIS == 5000,
                "TCP connect timeout matches desktop reference");
        check(SessionTimeouts.TCP_LOGIN_MILLIS == 15000,
                "TCP login deadline matches desktop reference");
    }

    private static void testSessionSingleFlight() {
        SessionRunGate gate = new SessionRunGate();
        check(gate.tryStart(), "first session starts");
        check(!gate.tryStart(), "parallel session/retry is rejected");
        check(gate.isBusy(), "session remains busy during retries");
        gate.finish();
        check(gate.tryStart(), "manual connect can start after stop completed");
        gate.finish();
    }

    private static void testNativeSessionSerialization() throws Exception {
        final NativeSessionGate gate = new NativeSessionGate();
        final AtomicBoolean acquired = new AtomicBoolean();
        final CountDownLatch waiting = new CountDownLatch(1);
        gate.acquireInterruptibly();
        Thread nextProfile = new Thread(new Runnable() {
            @Override
            public void run() {
                waiting.countDown();
                try {
                    gate.acquireInterruptibly();
                    acquired.set(true);
                    gate.release();
                } catch (InterruptedException interrupted) {
                    Thread.currentThread().interrupt();
                }
            }
        }, "offline-native-session-waiter");
        nextProfile.start();
        check(waiting.await(1, TimeUnit.SECONDS), "second session reaches native gate");
        Thread.sleep(30L);
        check(!acquired.get(), "new profile cannot overlap old native session cleanup");
        gate.release();
        nextProfile.join(1000L);
        check(acquired.get(), "queued session acquires native resources after cleanup");

        gate.acquireInterruptibly();
        final CountDownLatch cancelWaiting = new CountDownLatch(1);
        final AtomicBoolean cancelled = new AtomicBoolean();
        Thread cancelledSession = new Thread(new Runnable() {
            @Override
            public void run() {
                cancelWaiting.countDown();
                try {
                    gate.acquireInterruptibly();
                    gate.release();
                    acquired.set(true);
                } catch (InterruptedException interrupted) {
                    cancelled.set(true);
                    Thread.currentThread().interrupt();
                }
            }
        }, "offline-cancelled-native-session");
        acquired.set(false);
        cancelledSession.start();
        check(cancelWaiting.await(1, TimeUnit.SECONDS), "cancelled session reaches gate");
        Thread.sleep(30L);
        cancelledSession.interrupt();
        cancelledSession.join(1000L);
        gate.release();
        check(cancelled.get() && !acquired.get(),
                "cancelled waiting session never initializes native resources");
    }

    private static void testPcmMeterConversions() {
        PcmMeterSnapshot halfScale = PcmMeterSnapshot.fromNative(
                new int[] {0x40000000, 16384});
        check(Math.abs(halfScale.rmsDbfs() + 3.0103) < 0.001,
                "RMS power converts from Q31 to dBFS");
        check(Math.abs(halfScale.peakDbfs() + 6.0206) < 0.001,
                "peak converts from signed PCM magnitude to dBFS");
        check(!halfScale.clipped(), "half-scale signal is not clipped");
        check(PcmMeterSnapshot.fromNative(new int[] {0, 32767}).clipped(),
                "positive PCM saturation at 32767 is marked clipped");
        check(PcmMeterSnapshot.fromNative(new int[] {0, 32768}).clipped(),
                "negative PCM saturation magnitude at 32768 is marked clipped");
        check(Double.isInfinite(PcmMeterSnapshot.SILENT.rmsDbfs()),
                "silent RMS is negative infinity");
    }

    private static void testLocalTonePcm() {
        short[] pcm = PttTonePcm.create();
        check(pcm.length == 2400, "50 ms at 48 kHz");
        check(pcm[0] == 0 && pcm[pcm.length - 1] == 0,
                "tone has zero-valued fade endpoints");
        int peak = 0;
        for (short sample : pcm) peak = Math.max(peak, Math.abs((int) sample));
        check(peak > 7400 && peak <= 7537, "tone peak is approximately 23 percent PCM without clipping");
        int crossings = 0;
        for (int index = 1; index < pcm.length; index++) {
            if ((pcm[index - 1] < 0 && pcm[index] >= 0) ||
                    (pcm[index - 1] >= 0 && pcm[index] < 0)) crossings++;
        }
        check(crossings >= 28 && crossings <= 30,
                "tone has 300 Hz zero-crossing cadence");
    }

    private static void testPttAcceptedEdgeGate() {
        PttRequestGate gate = new PttRequestGate();
        check(gate.onPress(true), "available OFF-to-ON press is accepted");
        check(!gate.onPress(true), "repeat cannot create another accepted edge");
        gate.inhibitUntilRelease();
        check(!gate.onPress(true), "inhibited PTT cannot create accepted edge");
        gate.onRelease();
        check(gate.onPress(true), "new released-to-pressed edge is accepted");
    }

    private static void check(boolean condition, String description) {
        if (!condition) throw new AssertionError(description);
    }
}
