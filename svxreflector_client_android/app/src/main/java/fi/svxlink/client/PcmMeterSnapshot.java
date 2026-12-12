package fi.svxlink.client;

final class PcmMeterSnapshot {
    static final PcmMeterSnapshot SILENT = new PcmMeterSnapshot(0, 0);
    final int rmsPowerQ31;
    final int peakMagnitude;

    private PcmMeterSnapshot(int rmsPowerQ31, int peakMagnitude) {
        this.rmsPowerQ31 = rmsPowerQ31;
        this.peakMagnitude = peakMagnitude;
    }

    static PcmMeterSnapshot fromNative(int[] values) {
        if (values == null || values.length < 2) return SILENT;
        return new PcmMeterSnapshot(values[0], values[1]);
    }

    double rmsDbfs() {
        return rmsPowerQ31 == 0 ? Double.NEGATIVE_INFINITY
                : 10.0 * Math.log10((((long) rmsPowerQ31) & 0xffffffffL) / 2147483648.0);
    }

    double peakDbfs() {
        return peakMagnitude == 0 ? Double.NEGATIVE_INFINITY
                : 20.0 * Math.log10(peakMagnitude / 32768.0);
    }

    boolean clipped() {
        return peakMagnitude >= Short.MAX_VALUE;
    }
}
