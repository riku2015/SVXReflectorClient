package fi.svxlink.client;

/** UI sampling cadence only; network, heartbeat, and TX safety deadlines are independent. */
final class MeterRefreshPolicy {
    static final int ACTIVE_REFRESH_MS = 100;
    static final int IDLE_REFRESH_MS = 250;

    private MeterRefreshPolicy() { }

    static int refreshDelayMs(boolean audioActive, boolean transmitting) {
        return audioActive || transmitting ? ACTIVE_REFRESH_MS : IDLE_REFRESH_MS;
    }
}
