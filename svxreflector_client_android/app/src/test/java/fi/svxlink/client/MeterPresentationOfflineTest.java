package fi.svxlink.client;

final class MeterPresentationOfflineTest {
    private static void require(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }

    private static void near(double actual, double expected, String message) {
        require(Math.abs(actual - expected) < 1e-9, message + ": " + actual);
    }

    private static PcmMeterSnapshot sample(int power, int peak) {
        return PcmMeterSnapshot.fromNative(new int[] {power, peak});
    }

    public static void main(String[] args) {
        MeterPresentation meter = new MeterPresentation();
        PcmMeterSnapshot loud = sample(0x40000000, 16384);
        PcmMeterSnapshot louder = sample(0x40000000, 24576);
        MeterPresentation.Frame f = meter.update(loud, true, false, 100);
        double firstPeak = f.peakDbfs;
        f = meter.update(PcmMeterSnapshot.SILENT, false, false, 2099);
        require(f.active, "hold remains active at 1999ms");
        near(f.peakDbfs, firstPeak, "held peak at 1999ms");
        f = meter.update(PcmMeterSnapshot.SILENT, false, false, 2100);
        require(!f.active, "hold expires at 2000ms");
        near(f.peakDbfs, -60.0, "idle peak floor");
        require(f.rmsDbfs == -60.0, "silent snapshot produces RMS floor");

        MeterPresentation staleMeter = new MeterPresentation();
        f = staleMeter.update(loud, true, false, 3000);
        double staleSnapshotPeak = f.peakDbfs;
        f = staleMeter.update(loud, false, false, 3100);
        near(f.rmsDbfs, -60.0, "inactive stale snapshot RMS floor");
        require(f.active, "inactive stale snapshot preserves peak hold");
        near(f.peakDbfs, staleSnapshotPeak, "inactive stale snapshot preserves held peak");
        f = staleMeter.update(loud, false, false, 4999);
        require(f.active, "stale snapshot hold remains at 1999ms");
        f = staleMeter.update(loud, false, false, 5000);
        require(!f.active, "stale snapshot hold expires at 2000ms");

        meter.update(loud, true, false, 6000);
        f = meter.update(louder, true, false, 4000);
        double high = f.peakDbfs;
        f = meter.update(loud, false, false, 5999);
        require(f.active, "higher peak starts a new hold");
        near(f.peakDbfs, high, "lower peak does not replace held peak");
        f = meter.update(PcmMeterSnapshot.SILENT, false, false, 6000);
        require(!f.active, "higher peak hold ends after two seconds");

        meter.update(loud, true, false, 7000);
        f = meter.update(PcmMeterSnapshot.SILENT, false, true, 7001);
        require(!f.active && f.transmitting, "direction change clears RX hold");
        meter.update(loud, true, false, 8000);
        meter.onRxStart();
        f = meter.update(PcmMeterSnapshot.SILENT, false, false, 8001);
        require(!f.active, "RX start clears hold");
        meter.update(loud, true, false, 9000);
        meter.reset();
        f = meter.update(PcmMeterSnapshot.SILENT, false, false, 9001);
        require(!f.active, "reset clears hold");

        for (int i = 0; i < 10; i++) require(MeterPresentation.colorBand(i) == (i < 6 ? 0 : i < 8 ? 1 : 2), "color band " + i);
        near(MeterPresentation.fillPercent(Double.NaN), 0, "NaN fill");
        near(MeterPresentation.fillPercent(Double.NEGATIVE_INFINITY), 0, "negative infinity fill");
        near(MeterPresentation.fillPercent(Double.POSITIVE_INFINITY), 100, "positive infinity fill");
        near(MeterPresentation.fillPercent(-60), 0, "floor fill");
        near(MeterPresentation.fillPercent(0), 100, "full fill");

        f = meter.update(sample(0x40000000, 32767), true, false, 10000);
        require(f.clipped, "positive saturation is clipped");
        f = meter.update(sample(0x40000000, 32768), true, false, 10100);
        require(f.clipped, "negative magnitude saturation is clipped");
        f = meter.update(PcmMeterSnapshot.SILENT, false, false, 12099);
        require(f.clipped, "clipped state follows peak hold");
        f = meter.update(PcmMeterSnapshot.SILENT, false, false, 12100);
        require(!f.clipped, "clipped state expires with hold");
    }
}
