package fi.svxlink.client;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.os.Build;
import android.os.IBinder;
import android.os.Binder;
import android.os.Handler;
import android.os.Looper;
import android.os.PowerManager;

import java.lang.ref.WeakReference;

/** Owns one user-requested radio session independently of any Activity instance. */
public final class RadioSessionService extends Service implements V1RxClient.Listener {
    static final String ACTION_CONNECT = "fi.svxlink.client.action.CONNECT";
    static final String ACTION_STOP = "fi.svxlink.client.action.STOP";
    private static final String ACTION_HISTORY_PLAYBACK = "fi.svxlink.client.action.HISTORY_PLAYBACK";
    private static final String CHANNEL_ID = "svx_radio";
    private static final int NOTIFICATION_ID = 7101;
    private static VoiceHistoryService processHistory;
    private final Handler mainHandler = new Handler(Looper.getMainLooper());
    private final LocalBinder binder = new LocalBinder();

    interface UiListener extends V1RxClient.Listener { }

    private volatile WeakReference<UiListener> uiListener = new WeakReference<>(null);
    private VoiceHistoryService history;
    private V1RxClient client;
    private PowerManager.WakeLock wakeLock;
    private String status;
    private UiTextCatalog texts;
    private String host;
    private int port;
    private String callsign;
    private String password;
    private boolean autoReconnect;
    private int rxVolume, micGain, bass, treble, pttLockSeconds, txSeconds;
    private boolean toggleMode;
    private boolean explicitlyStopped;
    private boolean foreground;
    private boolean historyRequestActive;
    private boolean historyPlaybackObserved;
    private volatile long historyCallbackEpoch;
    private final RadioSessionLifecycle lifecycle = new RadioSessionLifecycle();
    private final Runnable historyStartTimeout = () -> {
        if (!lifecycle.callbackEpochIsCurrent(lifecycle.callbackEpoch())) return;
        VoiceHistoryService.Snapshot current = history == null ? null : history.snapshot();
        if (historyRequestActive && (current == null || current.playState == VoiceHistoryService.PlaybackState.STOPPED)) {
            historyRequestActive = false;
            updateForegroundForCurrentState();
        }
    };
    private long clientGeneration;
    private String activeConfig;

    final class LocalBinder extends Binder { RadioSessionService service() { return RadioSessionService.this; } }
    static synchronized VoiceHistoryService historyFor(Context context) {
        if (processHistory == null) processHistory = new VoiceHistoryService(context.getApplicationContext());
        return processHistory;
    }

    static void requestConnect(Context context, Intent intent) {
        intent.setClass(context, RadioSessionService.class);
        intent.setAction(ACTION_CONNECT);
        if (Build.VERSION.SDK_INT >= 26) context.startForegroundService(intent);
        else context.startService(intent);
    }

    static void requestHistoryPlayback(Context context, String entryId, boolean latest, boolean resume) {
        Intent intent = new Intent(context, RadioSessionService.class).setAction(ACTION_HISTORY_PLAYBACK);
        intent.putExtra("entryId", entryId);
        intent.putExtra("latest", latest);
        intent.putExtra("resume", resume);
        if (Build.VERSION.SDK_INT >= 26) context.startForegroundService(intent);
        else context.startService(intent);
    }

    static void requestStop(Context context) {
        Intent intent = new Intent(context, RadioSessionService.class).setAction(ACTION_STOP);
        context.startService(intent);
    }

    @Override public void onCreate() {
        super.onCreate();
        history = historyFor(getApplicationContext());
        texts = new UiTextCatalog(getApplicationContext(), new AppPreferences(getApplicationContext()).getLanguage());
        status = RadioSessionLifecycle.initialStatus(false, false,
                texts.text("android.notification.radio_connecting"),
                texts.text("android.status.offline"));
        final long serviceEpoch = lifecycle.callbackEpoch();
        history.setPlaybackStateListener((state, priority) -> {
            final long playbackEpoch = historyCallbackEpoch;
            postServiceCallback(serviceEpoch, () -> {
            if (playbackEpoch != historyCallbackEpoch || explicitlyStopped) return;
            if (state != VoiceHistoryService.PlaybackState.STOPPED) {
                historyPlaybackObserved = true;
                historyRequestActive = false;
                mainHandler.removeCallbacks(historyStartTimeout);
                if (client == null || !client.isBusy()) status = texts.text("android.notification.radio_active");
            } else if (historyPlaybackObserved) {
                historyPlaybackObserved = false;
                historyRequestActive = false;
                mainHandler.removeCallbacks(historyStartTimeout);
            }
            updateForegroundForCurrentState();
        });
        });
        createChannel();
    }

    @Override public int onStartCommand(Intent intent, int flags, int startId) {
        if (intent != null && ACTION_STOP.equals(intent.getAction())) {
            stopOwnedSession();
            return START_NOT_STICKY;
        }
        if (intent != null && ACTION_HISTORY_PLAYBACK.equals(intent.getAction())) {
            explicitlyStopped = false;
            historyCallbackEpoch++;
            historyRequestActive = true;
            historyPlaybackObserved = false;
            mainHandler.removeCallbacks(historyStartTimeout);
            mainHandler.postDelayed(historyStartTimeout, 30_000L);
            if (client == null || !client.isBusy()) status = texts.text("android.notification.radio_active");
            ensureForeground();
            publishNotification();
            if (intent.getBooleanExtra("resume", false)) history.resume();
            else if (intent.getBooleanExtra("latest", false)) history.playLatest();
            else {
                String entryId = intent.getStringExtra("entryId");
                if (entryId != null) history.play(entryId);
            }
            return START_NOT_STICKY;
        }
        if (intent != null && ACTION_CONNECT.equals(intent.getAction())) {
            readConfiguration(intent);
            explicitlyStopped = false;
            status = texts.text("android.notification.radio_connecting");
            ensureForeground();
            if (foreground) publishNotification();
            String requested = host + "\\n" + port + "\\n" + callsign + "\\n" + password;
            if (client != null && lifecycle.reuseExistingClient(client.isBusy()) && requested.equals(activeConfig)) {
                publishNotification();
            } else {
                createClient(requested);
            }
        }
        return START_NOT_STICKY;
    }

    private void readConfiguration(Intent i) {
        host = i.getStringExtra("host"); port = i.getIntExtra("port", V1RxClient.SERVER_PORT);
        callsign = i.getStringExtra("callsign"); password = i.getStringExtra("password");
        autoReconnect = i.getBooleanExtra("autoReconnect", true);
        rxVolume = i.getIntExtra("rxVolume", 100); micGain = i.getIntExtra("micGain", 100);
        bass = i.getIntExtra("bass", 50); treble = i.getIntExtra("treble", 50);
        pttLockSeconds = i.getIntExtra("pttLockSeconds", AppPreferences.DEFAULT_PTT_LOCK_TIMER_SECONDS);
        txSeconds = i.getIntExtra("txSeconds", AppPreferences.DEFAULT_TX_TIMER_SECONDS);
        toggleMode = i.getBooleanExtra("toggleMode", false);
    }

    private void createClient(String requestedConfig) {
        if (host == null) return;
        if (client != null) { client.setListener(null); client.stop(); }
        final long generation = lifecycle.beginUserSession();
        clientGeneration = generation;
        activeConfig = requestedConfig;
        explicitlyStopped = false;
        final long serviceEpoch = lifecycle.callbackEpoch();
        final V1RxClient.Listener callback = new V1RxClient.Listener() {
            @Override public void onStatus(String value) {
                postServiceCallback(serviceEpoch, () -> { if (lifecycle.callbackIsCurrent(generation, serviceEpoch)) handleStatus(value); });
            }
            @Override public void onStateChanged() {
                postServiceCallback(serviceEpoch, () -> { if (lifecycle.callbackIsCurrent(generation, serviceEpoch)) handleStateChanged(); });
            }
        };
        final V1RxClient next = new V1RxClient(callback, host, port, callsign, password);
        client = next;
        next.setHistoryService(history);
        next.setPlaybackMuted(history != null && history.isPlaybackMuted());
        next.setAutoReconnectEnabled(autoReconnect);
        next.setPlaybackVolumePercent(rxVolume);
        next.setMicrophoneGainPercent(micGain);
        next.setTransmitTonePercent(bass, treble);
        next.setPttTimerSettings(pttLockSeconds, txSeconds, toggleMode);
        acquireWakeLock();
        next.start();
        postServiceCallback(serviceEpoch, () -> { if (lifecycle.callbackIsCurrent(generation, serviceEpoch)) notifyUiStateChanged(); });
    }

    boolean claimColdStartLaunch() {
        boolean active = lifecycle.hasSessionIntent() || (client != null && client.isBusy());
        return lifecycle.claimColdStartLaunch(active, explicitlyStopped);
    }

    void attachUi(UiListener listener) {
        uiListener = new WeakReference<>(listener);
        if (listener != null) { listener.onStatus(status); listener.onStateChanged(); }
    }
    void detachUi(UiListener listener) { if (uiListener.get() == listener) uiListener.clear(); }
    V1RxClient client() { return client; }
    VoiceHistoryService history() { return history; }
    void setAutoReconnectEnabled(boolean enabled) { if (client != null) client.setAutoReconnectEnabled(enabled); }

    boolean isPlaybackMuted() { return history != null && history.isPlaybackMuted(); }

    void setPlaybackMuted(boolean muted) {
        VoiceHistoryService owner = history;
        if (owner == null) owner = historyFor(getApplicationContext());
        history = owner;
        owner.setPlaybackMuted(muted);
        V1RxClient activeClient = client;
        if (activeClient != null) activeClient.setPlaybackMuted(muted);
    }
    @Override public void onStatus(String value) { dispatchStatus(clientGeneration, value); }
    private void dispatchStatus(long generation, String value) {
        long epoch = lifecycle.callbackEpoch();
        postServiceCallback(epoch, () -> { if (lifecycle.callbackIsCurrent(generation, epoch)) handleStatus(value); });
    }
    private void handleStatus(String value) {
        String next = value == null ? texts.text("android.notification.radio_active") : value;
        boolean changed = !next.equals(status);
        status = next;
        if (changed) publishNotification();
        UiListener ui = uiListener.get(); if (ui != null) ui.onStatus(status);
    }
    @Override public void onStateChanged() { dispatchStateChanged(clientGeneration); }
    private void dispatchStateChanged(long generation) {
        long epoch = lifecycle.callbackEpoch();
        postServiceCallback(epoch, () -> { if (lifecycle.callbackIsCurrent(generation, epoch)) handleStateChanged(); });
    }
    private void postServiceCallback(long epoch, Runnable callback) {
        mainHandler.post(() -> { if (lifecycle.callbackEpochIsCurrent(epoch)) callback.run(); });
    }
    private void handleStateChanged() {
        updateForegroundForCurrentState();
        UiListener ui = uiListener.get(); if (ui != null) ui.onStateChanged();
    }
    private void updateForegroundForCurrentState() {
        boolean radioActive = client != null && client.isBusy() && lifecycle.hasSessionIntent();
        VoiceHistoryService.Snapshot snapshot = history == null ? null : history.snapshot();
        boolean snapshotActive = snapshot != null && snapshot.playState != VoiceHistoryService.PlaybackState.STOPPED;
        boolean historyActive = historyRequestActive || snapshotActive;
        if (!RadioSessionLifecycle.shouldHoldWakeLock(radioActive)) releaseWakeLock();
        if (RadioSessionLifecycle.shouldKeepForeground(radioActive, historyActive)) {
            ensureForeground();
        } else {
            if (foreground) stopForegroundCompat();
            stopSelf();
        }
    }
    private void notifyUiStateChanged() {
        UiListener ui = uiListener.get(); if (ui != null) ui.onStateChanged();
    }
    private void ensureForeground() {
        if (!foreground) { startForegroundCompat(); foreground = true; }
    }

    private void stopOwnedSession() {
        explicitlyStopped = true;
        lifecycle.disconnect();
        historyCallbackEpoch++;
        historyRequestActive = false;
        historyPlaybackObserved = false;
        mainHandler.removeCallbacks(historyStartTimeout);
        status = texts.text("main.disconnect");
        UiListener ui = uiListener.get();
        if (ui != null) { ui.onStatus(status); ui.onStateChanged(); }
        activeConfig = null;
        V1RxClient old = client; client = null;
        if (old != null) { old.setListener(null); old.stop(); }
        if (history != null) history.stopPlayback();
        releaseWakeLock();
        stopForegroundCompat();
        stopSelf();
    }
    private void startForegroundCompat() {
        Notification n = notification();
        if (Build.VERSION.SDK_INT >= 29) startForeground(NOTIFICATION_ID, n, android.content.pm.ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK);
        else startForeground(NOTIFICATION_ID, n);
    }
    private void publishNotification() {
        NotificationManager manager = (NotificationManager)getSystemService(NOTIFICATION_SERVICE);
        if (manager != null && client != null) manager.notify(NOTIFICATION_ID, notification());
    }
    private Notification notification() {
        Intent open = new Intent(this, MainActivity.class).addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP | Intent.FLAG_ACTIVITY_CLEAR_TOP);
        int openFlags = PendingIntent.FLAG_UPDATE_CURRENT;
        if (Build.VERSION.SDK_INT >= 23) openFlags |= PendingIntent.FLAG_IMMUTABLE;
        PendingIntent contentIntent = PendingIntent.getActivity(this, 2, open, openFlags);
        Intent stop = new Intent(this, RadioSessionService.class).setAction(ACTION_STOP);
        int flags = PendingIntent.FLAG_UPDATE_CURRENT;
        if (Build.VERSION.SDK_INT >= 23) flags |= PendingIntent.FLAG_IMMUTABLE;
        PendingIntent action = PendingIntent.getService(this, 1, stop, flags);
        String title = texts.text("android.notification.radio_title");
        String content = status == null ? texts.text("android.notification.radio_active") : status;
        if (Build.VERSION.SDK_INT >= 26) {
            return new Notification.Builder(this, CHANNEL_ID).setSmallIcon(android.R.drawable.stat_sys_headset)
                    .setContentIntent(contentIntent).setContentTitle(title).setContentText(content).setOngoing(true)
                    .addAction(android.R.drawable.ic_menu_close_clear_cancel, texts.text("main.disconnect"), action).build();
        }
        return new Notification.Builder(this).setSmallIcon(android.R.drawable.stat_sys_headset)
                .setContentIntent(contentIntent).setContentTitle(title).setContentText(content).setOngoing(true)
                .addAction(android.R.drawable.ic_menu_close_clear_cancel, texts.text("main.disconnect"), action).build();
    }
    private void createChannel() {
        if (Build.VERSION.SDK_INT >= 26) {
            NotificationManager manager = (NotificationManager)getSystemService(NOTIFICATION_SERVICE);
            if (manager != null) manager.createNotificationChannel(new NotificationChannel(CHANNEL_ID, texts.text("android.notification.channel_radio"), NotificationManager.IMPORTANCE_LOW));
        }
    }
    private void acquireWakeLock() {
        if (wakeLock == null) {
            PowerManager pm = (PowerManager)getSystemService(POWER_SERVICE);
            if (pm != null) wakeLock = pm.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "SvxReflector:radio");
        }
        if (wakeLock != null && !wakeLock.isHeld()) wakeLock.acquire();
    }
    private void releaseWakeLock() { if (wakeLock != null && wakeLock.isHeld()) wakeLock.release(); }
    private void stopForegroundCompat() {
        if (!foreground) return;
        if (Build.VERSION.SDK_INT >= 24) stopForeground(STOP_FOREGROUND_REMOVE); else stopForeground(true);
        foreground = false;
    }
    @Override public void onTaskRemoved(Intent rootIntent) { /* User's radio session is independent of task visibility. */ }
    @Override public void onDestroy() {
        lifecycle.destroy();
        historyCallbackEpoch++;
        mainHandler.removeCallbacksAndMessages(null);
        historyRequestActive = false;
        historyPlaybackObserved = false;
        mainHandler.removeCallbacks(historyStartTimeout);
        if (client != null) { V1RxClient old = client; client = null; old.setListener(null); old.stop(); }
        if (history != null) { history.setPlaybackStateListener(null); history.stopPlayback(); }
        releaseWakeLock(); super.onDestroy();
    }
    @Override public IBinder onBind(Intent intent) { return binder; }
}
