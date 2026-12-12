package fi.svxlink.client;

/** Framework-independent selection and playback decisions used by the history dialog. */
final class HistoryDialogPolicy {
    enum PlayAction { PLAY, RESUME, NONE }
    static final class PlayDecision {
        final String selectedId;
        final PlayAction action;
        PlayDecision(String selectedId, PlayAction action) { this.selectedId = selectedId; this.action = action; }
    }
    private HistoryDialogPolicy() { }

    static PlayAction playAction(String currentId, String selectedId, String state) {
        if (selectedId == null || selectedId.isEmpty()) return PlayAction.NONE;
        if (!selectedId.equals(currentId)) return PlayAction.PLAY;
        if ("PAUSED".equals(state)) return PlayAction.RESUME;
        if ("PLAYING".equals(state)) return PlayAction.NONE;
        return PlayAction.PLAY;
    }

    static String selectionAfterPlaybackChange(String previousCurrentId, String newCurrentId, String selectedId) {
        if (newCurrentId == null || newCurrentId.isEmpty()) return selectedId;
        return equal(selectedId, previousCurrentId) ? newCurrentId : selectedId;
    }

    static PlayDecision playDecision(String previousCurrentId, String currentId, String selectedId, String state) {
        String currentSelection = selectionAfterPlaybackChange(previousCurrentId, currentId, selectedId);
        return new PlayDecision(currentSelection, playAction(currentId, currentSelection, state));
    }

    static boolean shouldFollow(String currentId, String lastFollowedId) {
        return currentId != null && !currentId.equals(lastFollowedId);
    }

    /**
     * D-pad right-focus neighbor index for an action control at {@code position}
     * among {@code controlCount} controls. The last control wraps to itself so
     * the caller never indexes past the list (regression: IndexOutOfBounds 6/6
     * when a third action button was added).
     */
    static int actionRightIndex(int position, int controlCount) {
        return position + 1 == controlCount ? position : position + 1;
    }

    static boolean sameEntry(String idA, String labelA, String idB, String labelB) {
        return equal(idA, idB) && equal(labelA, labelB);
    }

    private static boolean equal(String a, String b) { return a == null ? b == null : a.equals(b); }
}
