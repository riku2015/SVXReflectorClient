package fi.svxlink.client;

final class SessionRunGate {
    private boolean active;

    synchronized boolean tryStart() {
        if (active) return false;
        active = true;
        return true;
    }

    synchronized void finish() {
        active = false;
    }

    synchronized boolean isBusy() {
        return active;
    }
}
