package fi.svxlink.client;

import java.util.concurrent.atomic.AtomicLong;

/** Owner token gate prevents stale client cleanup from changing the current live lock. */
final class HistoryLiveOwner {
    private final AtomicLong sequence = new AtomicLong();
    private volatile long owner;

    long claim() {
        long token = sequence.incrementAndGet();
        owner = token;
        return token;
    }

    boolean owns(long token) { return token > 0 && token == owner; }
    long current() { return owner; }
}
