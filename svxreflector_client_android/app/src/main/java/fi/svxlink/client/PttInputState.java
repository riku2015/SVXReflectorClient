package fi.svxlink.client;

import java.util.HashSet;
import java.util.Set;

final class PttInputState {
    private final Set<Long> downSources = new HashSet<Long>();
    private boolean timeoutReleasePending;

    boolean onDown(long source, boolean allowActivation) {
        boolean wasIdle = downSources.isEmpty();
        boolean added = downSources.add(source);
        return added && wasIdle && allowActivation && !timeoutReleasePending;
    }

    boolean onUp(long source) {
        downSources.remove(source);
        if (timeoutReleasePending && downSources.isEmpty()) {
            timeoutReleasePending = false;
            return true;
        }
        return false;
    }

    boolean onTimeout() {
        timeoutReleasePending = !downSources.isEmpty();
        return !timeoutReleasePending;
    }

    boolean isDown(long source) {
        return downSources.contains(source);
    }

    boolean hasDownSources() {
        return !downSources.isEmpty();
    }

    boolean isTimeoutReleasePending() {
        return timeoutReleasePending;
    }
}
