package fi.svxlink.client;

import java.io.EOFException;
import java.net.ConnectException;
import java.net.NoRouteToHostException;
import java.net.SocketTimeoutException;
import java.net.UnknownHostException;

/**
 * Categories for a failed V1 connection attempt. They are derived only from the
 * failure the attempt itself reported: an explicit reflector error frame, a
 * socket/DNS exception type, or a message the client built itself. No cause is
 * inferred when the reflector has not transmitted that information.
 *
 * The reflector uses the same "Access denied" reason for an unknown identity,
 * an already connected identity and a wrong password, so it maps to a generic
 * authentication error and is never presented as a wrong password.
 */
final class ConnectionErrorClassifier {
    enum Kind {
        NONE,
        DNS,
        TIMEOUT,
        TCP,
        AUTH_DENIED,
        INVALID_CALLSIGN,
        SERVER_REJECTED,
        CLOSED,
        OTHER,
    }

    // Markers that the client itself prepends to an explicit reflector error.
    // V1RxClient wraps a login rejection as
    // "V1 login failed for <callsign>: <server text>" and a post-auth MsgError
    // as "Reflector closed the session: <server text>".
    private static final String REJECTED_MARKER = "V1 login failed for ";
    private static final String REFLECTOR_ERROR_MARKER = "Reflector closed the session: ";

    private ConnectionErrorClassifier() {
    }

    static Kind classify(Throwable error) {
        if (error == null) {
            return Kind.NONE;
        }
        String message = error.getMessage() == null ? "" : error.getMessage();

        // Explicit reflector errors are classified before any local-network
        // heuristics so a server text such as "... timed out" is not mistaken
        // for a local connect/login timeout.
        String reason = serverErrorReason(message);
        if (reason != null) {
            if (reason.equals("Access denied")) {
                return Kind.AUTH_DENIED;
            }
            if (reason.equals("Invalid callsign")) {
                return Kind.INVALID_CALLSIGN;
            }
            return Kind.SERVER_REJECTED;
        }

        if (error instanceof UnknownHostException) {
            return Kind.DNS;
        }
        if (contains(message, "no IPv4 address")) {
            return Kind.DNS;
        }
        // A connect/login/heartbeat attempt that never gets an answer is a
        // timeout, while a refused/unreachable connect is a TCP failure.
        if (error instanceof SocketTimeoutException ||
                contains(message, "timed out") || contains(message, "timeout")) {
            return Kind.TIMEOUT;
        }
        if (error instanceof ConnectException || error instanceof NoRouteToHostException ||
                contains(message, "Connection refused") ||
                contains(message, "Network is unreachable") ||
                contains(message, "TCP connection failed")) {
            return Kind.TCP;
        }
        if (error instanceof EOFException || contains(message, "Reflector closed")) {
            return Kind.CLOSED;
        }
        return Kind.OTHER;
    }

    /**
     * The reflector-provided text of an explicit server error, or null when the
     * message is not in a recognised server-error context.
     */
    private static String serverErrorReason(String message) {
        int marker = message.indexOf(REFLECTOR_ERROR_MARKER);
        if (marker != -1) {
            return message.substring(marker + REFLECTOR_ERROR_MARKER.length());
        }
        marker = message.indexOf(REJECTED_MARKER);
        if (marker != -1) {
            String rest = message.substring(marker + REJECTED_MARKER.length());
            int separator = rest.lastIndexOf(": ");
            if (separator != -1) {
                return rest.substring(separator + 2);
            }
        }
        return null;
    }

    private static boolean contains(String haystack, String needle) {
        return haystack.contains(needle);
    }
}