package fi.svxlink.client;

/** Verifies worker ownership is retained through failed first writes and cancellation. */
public final class HistoryOutputOwnerOfflineTest {
    private static final class FakeOutput {
        int releases;
        int volumeUpdates;
        int volumeUpdatesAfterRelease;
        boolean released;
        void firstWrite() { throw new IllegalStateException("synthetic first-write failure"); }
        void setVolume() {
            volumeUpdates++;
            if (released) volumeUpdatesAfterRelease++;
        }
    }

    public static void main(String[] args) {
        FakeOutput first = new FakeOutput();
        HistoryOutputOwner<FakeOutput> firstWorker = new HistoryOutputOwner<>(output -> output.releases++);
        firstWorker.adopt(first);
        try {
            first.firstWrite();
            throw new AssertionError("synthetic write unexpectedly succeeded");
        } catch (IllegalStateException expected) {
            firstWorker.close();
        }
        if (first.releases != 1 || firstWorker.get() != null)
            throw new AssertionError("failed first write leaked worker-owned output");

        FakeOutput nextGeneration = new FakeOutput();
        HistoryOutputOwner<FakeOutput> nextWorker = new HistoryOutputOwner<>(output -> output.releases++);
        nextWorker.adopt(nextGeneration);
        firstWorker.close();
        if (nextGeneration.releases != 0 || nextWorker.get() != nextGeneration)
            throw new AssertionError("old worker released another generation's output");
        nextWorker.close();
        if (nextGeneration.releases != 1)
            throw new AssertionError("cancelled generation did not release its output");

        Object muteLock = new Object();
        FakeOutput[] published = new FakeOutput[1];
        FakeOutput ending = new FakeOutput();
        HistoryOutputOwner<FakeOutput> endingWorker = new HistoryOutputOwner<>(output -> {
            if (published[0] != null)
                throw new AssertionError("resource released before unpublish");
            output.released = true;
            output.releases++;
        });
        endingWorker.adopt(ending);
        published[0] = ending;
        Runnable simulatedMuteUpdate = () -> {
            synchronized (muteLock) {
                FakeOutput current = published[0];
                if (current != null) current.setVolume();
            }
        };
        simulatedMuteUpdate.run();
        endingWorker.closeAfterUnpublish(() -> {
            synchronized (muteLock) {
                if (published[0] == ending) published[0] = null;
                simulatedMuteUpdate.run();
            }
        });
        simulatedMuteUpdate.run();
        if (ending.releases != 1 || ending.volumeUpdates != 1 ||
                ending.volumeUpdatesAfterRelease != 0 || published[0] != null)
            throw new AssertionError("mute update raced released track publication");
        System.out.println("HistoryOutputOwnerOfflineTest: PASS");
    }
}
