package fi.svxlink.client;

import java.io.IOException;
import java.net.Inet4Address;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.util.ArrayList;
import java.util.List;

final class Ipv4TcpConnector {
    interface Resolver {
        InetAddress[] resolve(String host) throws IOException;
    }

    interface SocketFactory {
        Socket create() throws IOException;
    }

    interface Clock {
        long nanoTime();
    }

    interface Control {
        boolean isCancelled();
        void publish(Socket socket);
        void clear(Socket socket);
    }

    static final class Result {
        final Socket socket;
        final InetAddress address;

        Result(Socket socket, InetAddress address) {
            this.socket = socket;
            this.address = address;
        }
    }

    private final Resolver resolver;
    private final SocketFactory socketFactory;
    private final Clock clock;

    Ipv4TcpConnector(Resolver resolver, SocketFactory socketFactory, Clock clock) {
        this.resolver = resolver;
        this.socketFactory = socketFactory;
        this.clock = clock;
    }

    static Ipv4TcpConnector createDefault() {
        return new Ipv4TcpConnector(new Resolver() {
            @Override public InetAddress[] resolve(String host) throws IOException {
                return InetAddress.getAllByName(host);
            }
        }, new SocketFactory() {
            @Override public Socket create() throws IOException { return new Socket(); }
        }, new Clock() {
            @Override public long nanoTime() { return System.nanoTime(); }
        });
    }

    Result connect(String host, int port, int budgetMs, Control control) throws IOException {
        if (control.isCancelled()) throw new IOException("Connection cancelled");
        InetAddress[] resolved = resolver.resolve(host);
        List<Inet4Address> candidates = new ArrayList<Inet4Address>();
        for (InetAddress address : resolved) {
            if (address instanceof Inet4Address) candidates.add((Inet4Address) address);
        }
        if (candidates.isEmpty()) {
            throw new IOException("Server host has no IPv4 address");
        }

        long deadline = clock.nanoTime() + budgetMs * 1_000_000L;
        IOException lastError = null;
        for (int index = 0; index < candidates.size(); index++) {
            if (control.isCancelled()) throw new IOException("Connection cancelled");
            long remainingNanos = deadline - clock.nanoTime();
            if (remainingNanos <= 0) {
                if (lastError != null) throw lastError;
                throw new IOException("TCP connection timed out");
            }
            long remainingMs = Math.max(1L,
                    Math.min(Integer.MAX_VALUE, (remainingNanos + 999_999L) / 1_000_000L));
            int remainingCandidates = candidates.size() - index;
            int attemptTimeoutMs = (int) Math.max(1L,
                    (remainingMs + remainingCandidates - 1L) / remainingCandidates);
            Socket socket = socketFactory.create();
            if (control.isCancelled()) {
                closeQuietly(socket);
                throw new IOException("Connection cancelled");
            }
            control.publish(socket);
            try {
                if (control.isCancelled()) throw new IOException("Connection cancelled");
                socket.connect(new InetSocketAddress(candidates.get(index), port), attemptTimeoutMs);
                if (control.isCancelled()) throw new IOException("Connection cancelled");
                return new Result(socket, candidates.get(index));
            } catch (IOException error) {
                lastError = error;
                closeQuietly(socket);
                control.clear(socket);
                if (control.isCancelled()) throw new IOException("Connection cancelled", error);
            }
        }
        throw lastError == null ? new IOException("TCP connection failed") : lastError;
    }

    static boolean isIpv4(InetAddress address) {
        return address instanceof Inet4Address;
    }

    private static void closeQuietly(Socket socket) {
        try { socket.close(); } catch (IOException ignored) { }
    }
}
