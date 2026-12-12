package fi.svxlink.client;

import java.util.concurrent.locks.ReentrantLock;

final class NativeSessionGate {
    private final ReentrantLock lock = new ReentrantLock(true);

    void acquireInterruptibly() throws InterruptedException {
        lock.lockInterruptibly();
    }

    void release() {
        lock.unlock();
    }
}
