package fi.svxlink.client;

public final class MeterRefreshPolicyOfflineTest {
    private static void check(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }

    public static void main(String[] args) {
        check(MeterRefreshPolicy.refreshDelayMs(false, false) == 250,
                "idle meter sampling is bounded to 250ms");
        check(MeterRefreshPolicy.refreshDelayMs(true, false) == 100,
                "RX/audio activity restores 100ms sampling");
        check(MeterRefreshPolicy.refreshDelayMs(false, true) == 100,
                "TX activity restores 100ms sampling");
        check(MeterRefreshPolicy.refreshDelayMs(false, false) == 250,
                "return to idle uses the reduced cadence");
        System.out.println("MeterRefreshPolicyOfflineTest: PASS");
    }
}
