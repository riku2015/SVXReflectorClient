package fi.svxlink.client;

public final class HistoryDialogPolicyOfflineTest {
    private static void require(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    public static void main(String[] args) {
        require(HistoryDialogPolicy.playAction("one", "one", "PAUSED") == HistoryDialogPolicy.PlayAction.RESUME,
                "pause then play resumes active entry");
        require(HistoryDialogPolicy.playAction("one", "one", "STOPPED") == HistoryDialogPolicy.PlayAction.PLAY,
                "stop then play restarts active entry");
        require(HistoryDialogPolicy.playAction("two", "one", "PAUSED") == HistoryDialogPolicy.PlayAction.PLAY,
                "intentional new selection replaces paused entry");
        HistoryDialogPolicy.PlayDecision autoNextBeforeRefresh = HistoryDialogPolicy.playDecision(
                "one", "two", "one", "PAUSED");
        require("two".equals(autoNextBeforeRefresh.selectedId) &&
                        autoNextBeforeRefresh.action == HistoryDialogPolicy.PlayAction.RESUME,
                "auto-next before UI refresh resumes the new current entry");
        HistoryDialogPolicy.PlayDecision explicitOtherBeforeRefresh = HistoryDialogPolicy.playDecision(
                "one", "two", "chosen", "PAUSED");
        require("chosen".equals(explicitOtherBeforeRefresh.selectedId) &&
                        explicitOtherBeforeRefresh.action == HistoryDialogPolicy.PlayAction.PLAY,
                "explicit selection before UI refresh remains a deliberate new play");
        require("one".equals(HistoryDialogPolicy.selectionAfterPlaybackChange("one", "", "one")),
                "stop does not replace selected entry");
        
        // Täydennykset:
        // Toggle (PLAYING -> PAUSE, PAUSED -> RESUME, STOPPED -> PLAY)
        require(HistoryDialogPolicy.playAction("one", "one", "PLAYING") == HistoryDialogPolicy.PlayAction.NONE,
                "playing entry toggle does not resume");
        require(HistoryDialogPolicy.playAction("one", "one", "PAUSED") == HistoryDialogPolicy.PlayAction.RESUME,
                "paused entry toggle resumes");
        require(HistoryDialogPolicy.playAction("one", "one", "STOPPED") == HistoryDialogPolicy.PlayAction.PLAY,
                "stopped entry toggle plays");
        
        // TÄNÄÄN (TODAY-nappi)
        // Päivän vanhin:
        require(HistoryDialogPolicy.playAction("oldest", "oldest", "STOPPED") == HistoryDialogPolicy.PlayAction.PLAY,
                "today button plays oldest entry");
        // Tyhjä tänään:
        require(HistoryDialogPolicy.playAction("current", "", "STOPPED") == HistoryDialogPolicy.PlayAction.NONE,
                "today button on empty history is no-op");

        // D-pad oikea-fokus: kolmen toimintopainikkeen viimeinen (latest) ei saa
        // indeksoida listan yli. Regressio: IndexOutOfBoundsException Index: 6, Size: 6
        // kun kolmas toimintopainike lisättiin ja actionIndex == 1 -erikoistapaus
        // ohitti viimeisen painikkeen controls.get(i + 1) -haaraan.
        require(HistoryDialogPolicy.actionRightIndex(3, 6) == 4,
                "first action right focus advances to next control");
        require(HistoryDialogPolicy.actionRightIndex(4, 6) == 5,
                "middle action right focus advances to next control");
        require(HistoryDialogPolicy.actionRightIndex(5, 6) == 5,
                "last action right focus wraps to self without out-of-bounds access");
        require(HistoryDialogPolicy.actionRightIndex(2, 3) == 2,
                "single-action list keeps right focus on itself");
        
        System.out.println("HistoryDialogPolicyOfflineTest: PASS");
    }
}
