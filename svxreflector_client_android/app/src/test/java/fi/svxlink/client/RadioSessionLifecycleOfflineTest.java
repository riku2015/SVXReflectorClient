package fi.svxlink.client;

public final class RadioSessionLifecycleOfflineTest {
    public static void main(String[] args) {
        RadioSessionLifecycle lifecycle = new RadioSessionLifecycle();
        check("offline".equals(RadioSessionLifecycle.initialStatus(false, false,
                "connecting", "offline")), "binding an idle service does not report a connection attempt");
        check("connecting".equals(RadioSessionLifecycle.initialStatus(true, true,
                "connecting", "offline")), "only an owned active worker reports connecting");
        check(RadioSessionLifecycle.hasValidLaunchConfiguration("reflector.example", 5300, "N0CALL"),
                "valid saved connection launches");
        check(!RadioSessionLifecycle.hasValidLaunchConfiguration(" ", 5300, "N0CALL"),
                "empty host does not launch");
        check(!RadioSessionLifecycle.hasValidLaunchConfiguration("reflector.example", 0, "N0CALL"),
                "invalid port does not launch");
        check(!RadioSessionLifecycle.hasValidLaunchConfiguration("reflector.example", 5300, " "),
                "empty callsign does not launch");
        check(!RadioSessionLifecycle.shouldLaunchColdStart(false, true, true),
                "binder readiness before Activity resume is deferred");
        check(!RadioSessionLifecycle.shouldLaunchColdStart(true, false, true),
                "Activity resume before binder readiness is deferred");
        check(!RadioSessionLifecycle.shouldLaunchColdStart(true, true, false),
                "resume without cold-start intent does not connect");
        check(RadioSessionLifecycle.shouldLaunchColdStart(true, true, true),
                "resumed Activity and ready binder consume the pending launch");
        check(!RadioSessionLifecycle.shouldRequestNotificationPermission(35, false, false, false),
                "notification permission is never requested from background UI");
        check(RadioSessionLifecycle.shouldRequestNotificationPermission(35, true, false, false),
                "notification permission may be requested non-blockingly in foreground");
        check(!RadioSessionLifecycle.shouldRequestNotificationPermission(35, true, true, false),
                "notification permission prompt is once-only");
        check(!RadioSessionLifecycle.shouldRequestNotificationPermission(35, true, false, true),
                "already granted notification permission needs no prompt");
        check(lifecycle.claimColdStartLaunch(false, false), "cold start consumes one launch request");
        check(!lifecycle.claimColdStartLaunch(false, false), "duplicate bind/resume/recreation cannot relaunch");
        RadioSessionLifecycle activeService = new RadioSessionLifecycle();
        check(!activeService.claimColdStartLaunch(true, false), "active service is reused without another launch");
        RadioSessionLifecycle stoppedService = new RadioSessionLifecycle();
        check(!stoppedService.claimColdStartLaunch(false, true), "explicit stop blocks cold-start relaunch");
        RadioSessionLifecycle stoppedAfterLaunch = new RadioSessionLifecycle();
        check(stoppedAfterLaunch.claimColdStartLaunch(false, false), "launch is claimed before stop race");
        stoppedAfterLaunch.disconnect();
        check(!stoppedAfterLaunch.claimColdStartLaunch(false, false),
                "explicit disconnect does not permit a duplicate launch");
        assertPermissionCallbackDoesNotControlRadio();

        long session = lifecycle.beginUserSession();
        check(lifecycle.hasSessionIntent(), "connect establishes explicit intent");
        check(lifecycle.reuseExistingClient(true), "UI return reuses active client");
        check(!lifecycle.reuseExistingClient(false), "inactive worker is not reused");
        check(lifecycle.callbackIsCurrent(session), "current callback accepted");

        // UI attach/detach is intentionally not a session-lifecycle operation.
        check(lifecycle.hasSessionIntent(), "UI detach preserves radio session");
        check(lifecycle.callbackIsCurrent(session), "UI recreation keeps callback generation");
        SessionRunGate run = new SessionRunGate();
        check(run.tryStart(), "session run begins");
        check(run.isBusy(), "session remains busy during reconnect backoff");
        check(lifecycle.reuseExistingClient(run.isBusy()), "reconnect session is reused rather than duplicated");

        long nextSession = lifecycle.beginUserSession();
        check(!lifecycle.callbackIsCurrent(session), "old callback is rejected after profile switch");
        check(lifecycle.callbackIsCurrent(nextSession), "new profile callback is current");
        long stopped = lifecycle.disconnect();
        run.finish();
        check(!lifecycle.hasSessionIntent(), "explicit disconnect clears session intent");
        check(!lifecycle.callbackIsCurrent(session), "late callback cannot revive stopped session");
        check(stopped != session, "disconnect invalidates prior generation");
        check(!lifecycle.reuseExistingClient(true), "stopped session is not resurrected");
        check(RadioSessionLifecycle.shouldKeepForeground(true, false), "radio owns foreground notification");
        check(RadioSessionLifecycle.shouldKeepForeground(false, true), "offline history playback owns foreground notification");
        check(RadioSessionLifecycle.shouldKeepForeground(false, false) == false, "idle UI does not keep foreground service");
        check(RadioSessionLifecycle.shouldHoldWakeLock(true), "active radio may hold connection wakelock");
        check(!RadioSessionLifecycle.shouldHoldWakeLock(false), "history playback does not hold radio wakelock");
        long queuedCallbackEpoch = lifecycle.callbackEpoch();
        lifecycle.destroy();
        check(!lifecycle.callbackEpochIsCurrent(queuedCallbackEpoch), "queued callbacks are rejected after service destroy");
        check(!lifecycle.callbackIsCurrent(nextSession, queuedCallbackEpoch), "destroyed service cannot accept old client callbacks");
        System.out.println("RadioSessionLifecycleOfflineTest: PASS");
    }

    private static void assertPermissionCallbackDoesNotControlRadio() {
        try {
            String source = new String(java.nio.file.Files.readAllBytes(java.nio.file.Paths.get(
                    "app/src/main/java/fi/svxlink/client/MainActivity.java")),
                    java.nio.charset.StandardCharsets.UTF_8);
            int start = source.indexOf("public void onRequestPermissionsResult");
            int end = source.indexOf("\n    private ", start);
            check(start >= 0 && end > start, "permission callback source is present");
            String callback = source.substring(start, end);
            check(!callback.contains("startRxNow") && !callback.contains("startRx("),
                    "notification permission callback never starts radio");
            check(source.contains("if (activityResumed) attachToSession();\n            launchColdStartConnectionIfReady();"),
                    "binder-ready path defers startup until resumed state is checked");
            check(source.contains("requestNotificationPermissionIfNeeded();\n        launchColdStartConnectionIfReady();"),
                    "resume path retries deferred binder-ready startup");
            check(source.contains("outState.putBoolean(STATE_COLD_START_PENDING, coldStartLaunchPending)"),
                    "pending cold-start launch survives Activity recreation");
        } catch (java.io.IOException error) {
            throw new AssertionError("could not inspect Activity startup wiring", error);
        }
    }

    private static void check(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }
}
