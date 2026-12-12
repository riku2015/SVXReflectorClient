package fi.svxlink.client;

final class MeterPresentation {
    static final int REFRESH_MS = 100;
    static final int HOLD_MS = 2000;
    static final int SEGMENT_COUNT = 10;
    private static final double FLOOR_DBFS = -60.0;

    private double heldPeakDbfs = FLOOR_DBFS;
    private long holdStartedMs;
    private boolean holdValid;
    private boolean heldClipped;
    private boolean lastTransmitting;
    private boolean directionKnown;

    static final class Frame {
        final double rmsDbfs;
        final double peakDbfs;
        final boolean active;
        final boolean clipped;
        final boolean transmitting;

        Frame(double rmsDbfs, double peakDbfs, boolean active, boolean clipped,
              boolean transmitting) {
            this.rmsDbfs = rmsDbfs;
            this.peakDbfs = peakDbfs;
            this.active = active;
            this.clipped = clipped;
            this.transmitting = transmitting;
        }
    }

    Frame update(PcmMeterSnapshot snapshot, boolean sourceActive, boolean transmitting,
                 long nowMs) {
        if (directionKnown && transmitting != lastTransmitting) clearHold();
        directionKnown = true;
        lastTransmitting = transmitting;

        double rms = !sourceActive || snapshot == null
                ? Double.NEGATIVE_INFINITY : snapshot.rmsDbfs();
        double peak = snapshot == null ? Double.NEGATIVE_INFINITY : snapshot.peakDbfs();
        if (Double.isNaN(rms) || rms == Double.NEGATIVE_INFINITY) rms = FLOOR_DBFS;
        else rms = clampDbfs(rms);
        if (Double.isNaN(peak) || peak == Double.NEGATIVE_INFINITY) peak = FLOOR_DBFS;
        else peak = clampDbfs(peak);

        boolean clipped = snapshot != null && snapshot.clipped();
        if (sourceActive && (!holdValid || peak > heldPeakDbfs)) {
            heldPeakDbfs = peak;
            holdStartedMs = nowMs;
            holdValid = true;
            heldClipped = clipped;
        } else if (sourceActive && clipped) {
            heldClipped = true;
        }

        boolean holding = holdValid && nowMs - holdStartedMs < HOLD_MS;
        if (!holding) {
            clearHold();
            if (sourceActive) {
                heldPeakDbfs = peak;
                holdStartedMs = nowMs;
                holdValid = true;
                heldClipped = clipped;
                holding = true;
            } else {
                return new Frame(rms, FLOOR_DBFS, false, false, transmitting);
            }
        }
        return new Frame(rms, heldPeakDbfs, sourceActive || holding,
                heldClipped, transmitting);
    }

    void onRxStart() { clearHold(); }

    void reset() {
        clearHold();
        directionKnown = false;
        lastTransmitting = false;
    }

    static double fillPercent(double dbfs) {
        if (Double.isNaN(dbfs) || dbfs == Double.NEGATIVE_INFINITY) return 0.0;
        if (dbfs == Double.POSITIVE_INFINITY) return 100.0;
        return (Math.max(FLOOR_DBFS, Math.min(0.0, dbfs)) - FLOOR_DBFS) * (100.0 / -FLOOR_DBFS);
    }

    static int colorBand(int segmentIndex) {
        if (segmentIndex < 0 || segmentIndex >= SEGMENT_COUNT) throw new IndexOutOfBoundsException();
        return segmentIndex < 6 ? 0 : segmentIndex < 8 ? 1 : 2;
    }

    private static double clampDbfs(double value) {
        return Math.max(FLOOR_DBFS, Math.min(0.0, value));
    }

    private void clearHold() {
        holdValid = false;
        heldPeakDbfs = FLOOR_DBFS;
        holdStartedMs = 0;
        heldClipped = false;
    }
}
