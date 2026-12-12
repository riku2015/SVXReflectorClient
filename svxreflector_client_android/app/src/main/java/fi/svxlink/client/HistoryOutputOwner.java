package fi.svxlink.client;

/** Owns exactly one worker-created output resource until the worker closes it. */
final class HistoryOutputOwner<T> implements AutoCloseable {
    interface Releaser<T> { void release(T value); }

    private final Releaser<T> releaser;
    private T value;

    HistoryOutputOwner(Releaser<T> releaser) { this.releaser = releaser; }

    void adopt(T resource) {
        if (resource == null || value != null) throw new IllegalStateException("Output already owned");
        value = resource;
    }

    T get() { return value; }

    void closeAfterUnpublish(Runnable unpublish) {
        if (unpublish != null) unpublish.run();
        close();
    }

    @Override public void close() {
        T owned = value;
        value = null;
        if (owned != null) releaser.release(owned);
    }
}
