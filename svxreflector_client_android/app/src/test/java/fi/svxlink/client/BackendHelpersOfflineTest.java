package fi.svxlink.client;

import java.util.ArrayList;
import java.util.List;

final class BackendHelpersOfflineTest {
    private BackendHelpersOfflineTest() {
    }

    public static void main(String[] arguments) {
        testTimerLimitsAndEdges();
        testPttRequestEdges();
        testProfileIdentityAndPasswordSelection();
        testProfileBoundsRejectWithoutTruncating();
        System.out.println("BackendHelpersOfflineTest: OK");
    }

    private static void testTimerLimitsAndEdges() {
        TxSafetyTimer idle = new TxSafetyTimer();
        check(idle.remainingSeconds(1_000_000_000L) == -1, "idle timer value");
        check(TxSafetyTimer.clampLockSeconds(0) == 1, "lock lower bound");
        check(TxSafetyTimer.clampLockSeconds(61) == 60, "lock upper bound");
        check(TxSafetyTimer.clampTxSeconds(0) == 1, "hold lower bound");
        check(TxSafetyTimer.clampTxSeconds(301) == 300, "hold upper bound");

        TxSafetyTimer holdTimer = new TxSafetyTimer();
        long start = 2_000_000_000L;
        holdTimer.start(start, 1, 3, false);
        check(holdTimer.remainingSeconds(start) == 3, "hold mode selects hold limit");
        holdTimer.start(start + 900_000_000L, 1, 1, true);
        check(holdTimer.remainingSeconds(start + 900_000_000L) == 3,
                "repeated start does not reset timer");
        holdTimer.updateLimits(1, 2, false);
        check(holdTimer.remainingSeconds(start + 1_100_000_000L) == 1,
                "settings update may shorten active deadline");
        holdTimer.updateLimits(60, 300, false);
        check(holdTimer.remainingSeconds(start + 1_100_000_000L) == 1,
                "settings update cannot lengthen active deadline");
        check(holdTimer.isExpired(start + 2_000_000_000L), "deadline expiration");
        holdTimer.stop();
        check(holdTimer.remainingSeconds(start + 2_000_000_000L) == -1,
                "stopped timer value");

        TxSafetyTimer lockTimer = new TxSafetyTimer();
        lockTimer.start(start, 4, 9, true);
        check(lockTimer.remainingSeconds(start) == 4, "lock mode selects lock limit");
        lockTimer.updateLimits(60, 300, false);
        check(lockTimer.remainingSeconds(start) == 4,
                "mode change cannot extend active deadline");
        lockTimer.updateLimits(2, 300, true);
        check(lockTimer.remainingSeconds(start) == 2,
                "mode change can shorten active deadline");

        TxSafetyTimer drainTimer = new TxSafetyTimer();
        long drainStart = 5_000_000_000L;
        drainTimer.start(drainStart, 10, 3, false);
        long releaseAt = drainStart + 2_000_000_000L;
        check(drainTimer.isActive(), "normal release keeps deadline active for drain");
        check(drainTimer.remainingSeconds(releaseAt) == 1,
                "drain countdown uses original TX start");
        check(drainTimer.isExpired(drainStart + 3_000_000_000L),
                "normal-release drain still expires at original deadline");
        drainTimer.stop();
        check(drainTimer.remainingSeconds(drainStart + 3_000_000_000L) == -1,
                "completed drain can stop the deadline");
    }

    private static void testPttRequestEdges() {
        PttRequestGate gate = new PttRequestGate();
        check(gate.onPress(true), "new available press is accepted");
        check(!gate.onPress(true), "held repeat does not re-arm PTT");
        gate.inhibitUntilRelease();
        check(!gate.onPress(true), "timeout inhibition rejects held repeat");
        gate.onRelease();
        check(gate.onPress(true), "release then new press is accepted");
        gate.onRelease();
        check(!gate.onPress(false), "unavailable press is rejected");
        check(!gate.onPress(true), "held repeat cannot auto-start when availability changes");
        gate.onRelease();
        check(gate.onPress(true), "availability after a new edge is accepted");
    }

    private static void testProfileIdentityAndPasswordSelection() {
        List<ServerProfile> profiles = new ArrayList<ServerProfile>();
        profiles.add(new ServerProfile("Empty password", "reflector.example", 5300,
                "demo1", ""));
        profiles.add(new ServerProfile("Case-sensitive password", "reflector.example", 5300,
                "DEMO1", "Secret"));
        profiles.add(new ServerProfile("Lowercase password", "reflector.example", 5300,
                "DEMO1", "secret"));
        List<ServerProfile> validated = ServerProfileSupport.normalizeAndValidate(profiles);
        check(validated != null, "valid profiles accepted");
        check("DEMO1".equals(validated.get(0).username), "username normalized uppercase");
        check("".equals(ServerProfileSupport.resolvePassword(validated,
                "Empty password", "reflector.example", 5300, "demo1", "fallback")),
                "empty password round-trips");
        check("Secret".equals(ServerProfileSupport.resolvePassword(validated,
                "Case-sensitive password", "reflector.example", 5300, "DEMO1", "fallback")),
                "active profile resolves its exact password");
        check("secret".equals(ServerProfileSupport.resolvePassword(validated,
                "Lowercase password", "reflector.example", 5300, "DEMO1", "fallback")),
                "password case is preserved");
        check("fallback".equals(ServerProfileSupport.resolvePassword(validated, "",
                "reflector.example", 5300, "DEMO1", "fallback")),
                "ambiguous credentials use fallback");
        check("fallback".equals(ServerProfileSupport.resolvePassword(validated,
                "Case-sensitive password", "other.example", 5300, "DEMO1", "fallback")),
                "active profile requires matching endpoint");
    }

    private static void testProfileBoundsRejectWithoutTruncating() {
        List<ServerProfile> tooMany = new ArrayList<ServerProfile>();
        for (int index = 0; index <= ServerProfileSupport.MAX_PROFILES; index++) {
            tooMany.add(new ServerProfile("Profile " + index, "host", 5300,
                    "DEMO1", "pw"));
        }
        check(ServerProfileSupport.normalizeAndValidate(tooMany) == null,
                "profile count over limit rejected");

        List<ServerProfile> oversizedPassword = new ArrayList<ServerProfile>();
        StringBuilder password = new StringBuilder();
        for (int index = 0; index <= ServerProfileSupport.MAX_PASSWORD_BYTES; index++) {
            password.append('x');
        }
        oversizedPassword.add(new ServerProfile("Profile", "host", 5300,
                "DEMO1", password.toString()));
        check(ServerProfileSupport.normalizeAndValidate(oversizedPassword) == null,
                "oversized password rejected");
    }

    private static void check(boolean condition, String description) {
        if (!condition) {
            throw new AssertionError(description);
        }
    }
}
