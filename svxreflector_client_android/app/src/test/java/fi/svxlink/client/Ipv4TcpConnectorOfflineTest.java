package fi.svxlink.client;

import java.io.IOException;
import java.net.Inet4Address;
import java.net.Inet6Address;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.net.SocketAddress;
import java.util.ArrayList;
import java.util.List;

final class Ipv4TcpConnectorOfflineTest {
    private Ipv4TcpConnectorOfflineTest() { }

    public static void main(String[] arguments) throws Exception {
        testIpv6ThenIpv4ConnectsOnlyIpv4();
        testSecondIpv4AndFailedSocketClose();
        testNoIpv4MeansNoSocket();
        testCancellationClosesPendingAndStopsFallback();
        testCancellationBeforePublishClosesCreatedSocket();
        testCancellationAtPublishClosesWithoutConnect();
        testSharedDeadline();
        testExpiredDeadlineStartsNoNewAttempt();
        System.out.println("Ipv4TcpConnectorOfflineTest: OK");
    }

    private static void testIpv6ThenIpv4ConnectsOnlyIpv4() throws Exception {
        InetAddress v6 = Inet6Address.getByAddress(null, new byte[16], 0);
        Inet4Address v4 = ipv4(10, 0, 0, 1);
        Fixture fixture = new Fixture(new InetAddress[] {v6, v4});
        Ipv4TcpConnector.Result result = fixture.connector.connect("host", 5300, 5000, fixture.control);
        check(result.address.equals(v4), "IPv4 selected after leading IPv6");
        check(fixture.attempted.equals(single(v4)), "only IPv4 attempted");
    }

    private static void testSecondIpv4AndFailedSocketClose() throws Exception {
        Inet4Address first = ipv4(192, 0, 2, 1);
        Inet4Address second = ipv4(192, 0, 2, 2);
        Fixture fixture = new Fixture(new InetAddress[] {first, second});
        fixture.failures.add(new IOException("refused"));
        Ipv4TcpConnector.Result result = fixture.connector.connect("host", 5300, 5000, fixture.control);
        check(result.address.equals(second), "second A record reached after TCP failure");
        check(fixture.attempted.equals(asList(first, second)), "A records kept in order");
        check(fixture.sockets.get(0).closed, "failed candidate socket closed");
        check(!fixture.sockets.get(1).closed, "successful socket retained");
    }

    private static void testNoIpv4MeansNoSocket() throws Exception {
        InetAddress v6 = Inet6Address.getByAddress(null, new byte[16], 0);
        Fixture onlyV6 = new Fixture(new InetAddress[] {v6});
        expectNoIpv4(onlyV6);
        Fixture empty = new Fixture(new InetAddress[0]);
        expectNoIpv4(empty);
    }

    private static void testCancellationClosesPendingAndStopsFallback() throws Exception {
        Inet4Address first = ipv4(192, 0, 2, 10);
        Inet4Address second = ipv4(192, 0, 2, 11);
        Fixture fixture = new Fixture(new InetAddress[] {first, second});
        fixture.cancelOnFailure = true;
        fixture.failures.add(new IOException("connect interrupted"));
        try {
            fixture.connector.connect("host", 5300, 5000, fixture.control);
            throw new AssertionError("cancelled connection should fail");
        } catch (IOException expected) {
            check("Connection cancelled".equals(expected.getMessage()), "clear cancellation error");
        }
        check(fixture.attempted.equals(single(first)), "cancellation prevents next address");
        check(fixture.sockets.get(0).closed, "cancelled pending socket closed");
        check(fixture.published == null, "pending socket cleared");
    }

    private static void testCancellationBeforePublishClosesCreatedSocket() throws Exception {
        Fixture fixture = new Fixture(new InetAddress[] {ipv4(192, 0, 2, 12)});
        fixture.cancelOnCreate = true;
        try {
            fixture.connector.connect("host", 5300, 5000, fixture.control);
            throw new AssertionError("cancelled connection should fail before publish");
        } catch (IOException expected) {
            check("Connection cancelled".equals(expected.getMessage()), "pre-publish cancellation");
        }
        check(fixture.sockets.size() == 1 && fixture.sockets.get(0).closed,
                "created socket closed before publish");
        check(fixture.published == null, "cancelled socket was never published");
    }

    private static void testCancellationAtPublishClosesWithoutConnect() throws Exception {
        Fixture fixture = new Fixture(new InetAddress[] {ipv4(192, 0, 2, 13),
                ipv4(192, 0, 2, 14)});
        fixture.cancelOnPublish = true;
        try {
            fixture.connector.connect("host", 5300, 5000, fixture.control);
            throw new AssertionError("publish cancellation should fail");
        } catch (IOException expected) {
            check("Connection cancelled".equals(expected.getMessage()), "publish cancellation error");
        }
        check(fixture.attempted.isEmpty(), "publish cancellation prevents connect");
        check(fixture.sockets.size() == 1 && fixture.sockets.get(0).closed,
                "published pending socket closed");
        check(fixture.published == null, "published pending socket cleared");
    }

    private static void testSharedDeadline() throws Exception {
        Inet4Address first = ipv4(198, 51, 100, 1);
        Inet4Address second = ipv4(198, 51, 100, 2);
        Fixture fixture = new Fixture(new InetAddress[] {first, second});
        fixture.advanceNanosOnFailure = 2_500_000_000L;
        fixture.failures.add(new IOException("first timeout"));
        fixture.connector.connect("host", 5300, 5000, fixture.control);
        check(fixture.timeouts.get(0) == 2500, "first candidate gets half the deadline");
        check(fixture.timeouts.get(1) == 2500,
                "second candidate gets remaining half of shared deadline");
    }

    private static void testExpiredDeadlineStartsNoNewAttempt() throws Exception {
        Fixture fixture = new Fixture(new InetAddress[] {ipv4(198, 51, 100, 3),
                ipv4(198, 51, 100, 4)});
        fixture.advanceNanosOnFailure = 5_000_000_000L;
        fixture.failures.add(new IOException("first used all remaining time"));
        try {
            fixture.connector.connect("host", 5300, 5000, fixture.control);
            throw new AssertionError("expired deadline should fail");
        } catch (IOException expected) {
            check(fixture.attempted.equals(single(fixture.addresses[0])),
                    "expired deadline prevents additional candidate attempt");
        }
        check(fixture.sockets.size() == 1, "expired deadline creates no next socket");
    }

    private static void expectNoIpv4(Fixture fixture) throws Exception {
        try {
            fixture.connector.connect("host", 5300, 5000, fixture.control);
            throw new AssertionError("no IPv4 should fail");
        } catch (IOException expected) {
            check(expected.getMessage().contains("no IPv4 address"), "clear no-IPv4 error");
        }
        check(fixture.sockets.isEmpty(), "no socket created without IPv4");
    }

    private static final class Fixture {
        final List<InetAddress> attempted = new ArrayList<InetAddress>();
        final List<FakeSocket> sockets = new ArrayList<FakeSocket>();
        final List<Integer> timeouts = new ArrayList<Integer>();
        final List<IOException> failures = new ArrayList<IOException>();
        final InetAddress[] addresses;
        final Ipv4TcpConnector connector;
        final Ipv4TcpConnector.Control control;
        final long[] now = {0};
        Socket published;
        boolean cancelled;
        boolean cancelOnFailure;
        boolean cancelOnCreate;
        boolean cancelOnPublish;
        long advanceNanosOnFailure;

        Fixture(final InetAddress[] addresses) {
            this.addresses = addresses;
            connector = new Ipv4TcpConnector(new Ipv4TcpConnector.Resolver() {
                @Override public InetAddress[] resolve(String host) { return addresses; }
            }, new Ipv4TcpConnector.SocketFactory() {
                @Override public Socket create() {
                    FakeSocket socket = new FakeSocket(Fixture.this);
                    sockets.add(socket);
                    if (cancelOnCreate) cancelled = true;
                    return socket;
                }
            }, new Ipv4TcpConnector.Clock() {
                @Override public long nanoTime() { return now[0]; }
            });
            control = new Ipv4TcpConnector.Control() {
                @Override public boolean isCancelled() { return cancelled; }
                @Override public void publish(Socket socket) {
                    published = socket;
                    if (cancelOnPublish) cancelled = true;
                }
                @Override public void clear(Socket socket) { if (published == socket) published = null; }
            };
        }
    }

    private static final class FakeSocket extends Socket {
        final Fixture fixture;
        boolean closed;
        FakeSocket(Fixture fixture) { this.fixture = fixture; }
        @Override public void connect(SocketAddress address, int timeout) throws IOException {
            InetSocketAddress endpoint = (InetSocketAddress) address;
            fixture.attempted.add(endpoint.getAddress());
            fixture.timeouts.add(timeout);
            if (!fixture.failures.isEmpty()) {
                fixture.now[0] += fixture.advanceNanosOnFailure;
                if (fixture.cancelOnFailure) fixture.cancelled = true;
                throw fixture.failures.remove(0);
            }
        }
        @Override public void close() { closed = true; }
        @Override public boolean isClosed() { return closed; }
    }

    private static Inet4Address ipv4(int a, int b, int c, int d) throws Exception {
        return (Inet4Address) InetAddress.getByAddress(new byte[] {(byte) a, (byte) b,
                (byte) c, (byte) d});
    }

    private static List<InetAddress> single(InetAddress address) {
        List<InetAddress> list = new ArrayList<InetAddress>();
        list.add(address);
        return list;
    }

    private static List<InetAddress> asList(InetAddress first, InetAddress second) {
        List<InetAddress> list = new ArrayList<InetAddress>();
        list.add(first);
        list.add(second);
        return list;
    }

    private static void check(boolean condition, String description) {
        if (!condition) throw new AssertionError(description);
    }
}
