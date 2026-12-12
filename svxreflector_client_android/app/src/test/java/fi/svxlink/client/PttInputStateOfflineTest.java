package fi.svxlink.client;

final class PttInputStateOfflineTest {
    private PttInputStateOfflineTest() {
    }

    public static void main(String[] arguments) {
        testTimeoutWaitsForEveryPhysicalSource();
        testReleasedToggleCanStartAgain();
        testRepeatDoesNotActivate();
        System.out.println("PttInputStateOfflineTest: OK");
    }

    private static void testTimeoutWaitsForEveryPhysicalSource() {
        PttInputState state = new PttInputState();
        check(state.onDown(1L, true), "first physical source activates");
        check(!state.onDown(2L, true), "simultaneous source does not activate again");
        check(!state.onTimeout(), "timeout waits while inputs remain down");
        check(state.isTimeoutReleasePending(), "timeout release stays pending");
        check(!state.onDown(3L, true), "new source cannot reactivate during timeout drain");
        check(!state.onUp(1L), "first release does not re-arm while another source is down");
        check(!state.onUp(2L), "release waits for source pressed during drain");
        check(state.onUp(3L), "last physical release requests timeout-arm release");
        check(!state.isTimeoutReleasePending(), "drain ends after the last release");
        check(state.onDown(1L, true), "fresh press activates after drain");
    }

    private static void testReleasedToggleCanStartAgain() {
        PttInputState state = new PttInputState();
        check(state.onDown(7L, true), "toggle input activates");
        check(!state.onUp(7L), "normal toggle release does not imply timeout");
        check(state.onTimeout(), "timeout after released toggle can re-arm immediately");
        check(state.onDown(7L, true), "next fresh toggle press activates");
    }

    private static void testRepeatDoesNotActivate() {
        PttInputState state = new PttInputState();
        check(!state.onDown(9L, false), "repeat-only down does not activate");
        check(!state.onDown(9L, true), "repeat of tracked source does not activate");
        check(!state.onUp(9L), "ordinary up does not signal timeout release");
        check(state.onDown(9L, true), "new physical edge activates after release");
    }

    private static void check(boolean condition, String description) {
        if (!condition) {
            throw new AssertionError(description);
        }
    }
}
