package fi.svxlink.client;

import java.io.EOFException;
import java.io.IOException;
import java.net.ConnectException;
import java.net.NoRouteToHostException;
import java.net.SocketTimeoutException;
import java.net.UnknownHostException;

public final class ConnectionErrorClassifierOfflineTest {
    private static void check(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }

    public static void main(String[] args) {
        // Empty/unknown failures must not invent a cause.
        check(ConnectionErrorClassifier.classify(null) ==
                ConnectionErrorClassifier.Kind.NONE, "null is no failure");
        check(ConnectionErrorClassifier.classify(new IOException("")) ==
                ConnectionErrorClassifier.Kind.OTHER, "empty message is unknown");

        // Explicit reflector errors: "Access denied" is a generic
        // authentication failure, never a claim about a wrong password.
        check(ConnectionErrorClassifier.classify(new IOException(
                "V1 login failed for USER1: Access denied")) ==
                ConnectionErrorClassifier.Kind.AUTH_DENIED,
                "Access denied maps to the generic authentication error");
        check(ConnectionErrorClassifier.classify(new IOException(
                "Reflector closed the session: Access denied")) ==
                ConnectionErrorClassifier.Kind.AUTH_DENIED,
                "post-auth Access denied maps to the generic authentication error");
        check(ConnectionErrorClassifier.classify(new IOException(
                "V1 login failed for USER1: Invalid callsign")) ==
                ConnectionErrorClassifier.Kind.INVALID_CALLSIGN,
                "Invalid callsign maps to the callsign error");
        check(ConnectionErrorClassifier.classify(new IOException(
                "V1 login failed for USER1: Too many clients")) ==
                ConnectionErrorClassifier.Kind.SERVER_REJECTED,
                "other explicit server errors map to the server error");
        check(ConnectionErrorClassifier.classify(new IOException(
                "V1 login failed for USER1: connection timed out")) ==
                ConnectionErrorClassifier.Kind.SERVER_REJECTED,
                "server text is not mistaken for a local timeout");
        check(ConnectionErrorClassifier.classify(new IOException(
                "V1 login failed for USER1: malformed reflector error")) ==
                ConnectionErrorClassifier.Kind.SERVER_REJECTED,
                "a malformed explicit error stays a server error");
        check(ConnectionErrorClassifier.classify(new IOException("Access denied")) ==
                ConnectionErrorClassifier.Kind.OTHER,
                "a bare server text without context is not classified");

        // Local network failures are classified only from reliable signals.
        check(ConnectionErrorClassifier.classify(new UnknownHostException(
                "Unable to resolve host \"example.invalid\": No address associated with hostname")) ==
                ConnectionErrorClassifier.Kind.DNS, "unknown host is a DNS error");
        check(ConnectionErrorClassifier.classify(new IOException(
                "Server host has no IPv4 address")) ==
                ConnectionErrorClassifier.Kind.DNS,
                "IPv4-only host rejection is a DNS error");
        check(ConnectionErrorClassifier.classify(new SocketTimeoutException(
                "Read timed out")) == ConnectionErrorClassifier.Kind.TIMEOUT,
                "socket timeout is a timeout");
        check(ConnectionErrorClassifier.classify(new IOException(
                "V1 login timed out after 15 s")) ==
                ConnectionErrorClassifier.Kind.TIMEOUT, "login deadline is a timeout");
        check(ConnectionErrorClassifier.classify(new IOException(
                "TCP connection timed out")) ==
                ConnectionErrorClassifier.Kind.TIMEOUT, "connect deadline is a timeout");
        check(ConnectionErrorClassifier.classify(new ConnectException(
                "Failed to connect to /192.0.2.1:5300")) ==
                ConnectionErrorClassifier.Kind.TCP, "connect refusal is a TCP error");
        check(ConnectionErrorClassifier.classify(new NoRouteToHostException(
                "Network is unreachable")) ==
                ConnectionErrorClassifier.Kind.TCP, "no route is a TCP error");
        check(ConnectionErrorClassifier.classify(new IOException(
                "TCP connection failed")) ==
                ConnectionErrorClassifier.Kind.TCP, "TCP failure text is a TCP error");
        check(ConnectionErrorClassifier.classify(new EOFException(
                "Reflector closed the TCP connection")) ==
                ConnectionErrorClassifier.Kind.CLOSED, "EOF is a closed connection");
        check(ConnectionErrorClassifier.classify(new IOException(
                "Reflector closed or failed the TCP connection")) ==
                ConnectionErrorClassifier.Kind.CLOSED,
                "closed connection text is a closed connection");

        // A decoder/encoder failure is not a network cause.
        check(ConnectionErrorClassifier.classify(new IOException(
                "Could not initialize the OPUS RX decoder")) ==
                ConnectionErrorClassifier.Kind.OTHER, "local failure is unknown");

        System.out.println("ConnectionErrorClassifierOfflineTest: PASS");
    }
}