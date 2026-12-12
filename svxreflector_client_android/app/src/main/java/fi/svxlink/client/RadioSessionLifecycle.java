package fi.svxlink.client;

/** Pure session-intent gate shared by the service and offline lifecycle regressions. */
final class RadioSessionLifecycle {
    private long generation;
    private boolean intended;
    private boolean clientOwned;
    private long callbackEpoch = 1L;
    private boolean destroyed;
    private boolean coldStartLaunchConsumed;


    synchronized long beginUserSession() {
        intended = true;
        clientOwned = true;
        return ++generation;
    }

    synchronized boolean claimColdStartLaunch(boolean sessionActive, boolean explicitlyStopped) {
        if (coldStartLaunchConsumed) return false;
        coldStartLaunchConsumed = true;
        return !sessionActive && !explicitlyStopped;
    }

    static boolean shouldLaunchColdStart(boolean activityResumed, boolean serviceReady,
                                         boolean launchPending) {
        return activityResumed && serviceReady && launchPending;
    }

    static boolean shouldRequestNotificationPermission(int apiLevel, boolean activityResumed,
                                                       boolean alreadyRequested,
                                                       boolean alreadyGranted) {
        return apiLevel >= 33 && activityResumed && !alreadyRequested && !alreadyGranted;
    }

    static boolean hasValidLaunchConfiguration(String host, int port, String callsign) {
        return host != null && !host.trim().isEmpty() && port >= 1 && port <= 65535 &&
                callsign != null && !callsign.trim().isEmpty();
    }

    synchronized boolean reuseExistingClient(boolean busy) {
        return intended && clientOwned && busy;
    }

    synchronized boolean callbackIsCurrent(long callbackGeneration) {
        return callbackIsCurrent(callbackGeneration, callbackEpoch);
    }

    synchronized boolean callbackIsCurrent(long callbackGeneration, long epoch) {
        return !destroyed && callbackEpoch == epoch && intended && clientOwned && generation == callbackGeneration;
    }

    synchronized long callbackEpoch() { return callbackEpoch; }
    synchronized boolean callbackEpochIsCurrent(long epoch) { return !destroyed && callbackEpoch == epoch; }
    synchronized void destroy() { destroyed = true; callbackEpoch++; intended = false; clientOwned = false; generation++; }

    synchronized long disconnect() {
        intended = false;
        clientOwned = false;
        return ++generation;
    }

    synchronized boolean hasSessionIntent() { return intended && clientOwned; }
    synchronized long generation() { return generation; }

    static String initialStatus(boolean sessionIntent, boolean workerBusy,
                                String connecting, String offline) {
        return sessionIntent && workerBusy ? connecting : offline;
    }

    static boolean shouldKeepForeground(boolean radioActive, boolean historyPlayingOrPaused) {
        return radioActive || historyPlayingOrPaused;
    }

    static boolean shouldHoldWakeLock(boolean radioActive) { return radioActive; }
}
