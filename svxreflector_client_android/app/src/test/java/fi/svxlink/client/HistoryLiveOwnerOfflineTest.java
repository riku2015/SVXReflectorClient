package fi.svxlink.client;

public final class HistoryLiveOwnerOfflineTest {
    public static void main(String[] args) {
        HistoryLiveOwner owners = new HistoryLiveOwner();
        long oldClient = owners.claim();
        long newClient = owners.claim();
        if (oldClient == newClient || owners.owns(oldClient) || !owners.owns(newClient)) throw new AssertionError("owner replacement");
        if (owners.owns(0) || owners.owns(-1)) throw new AssertionError("invalid owner");
        System.out.println("HistoryLiveOwnerOfflineTest: PASS");
    }
}
