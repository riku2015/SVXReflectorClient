package fi.svxlink.client;

import android.Manifest;
import android.app.Activity;
import android.app.AlertDialog;
import android.app.Dialog;
import android.content.DialogInterface;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.ServiceConnection;
import android.os.IBinder;
import android.content.res.ColorStateList;
import android.content.pm.PackageManager;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.ColorFilter;
import android.graphics.Paint;
import android.graphics.PixelFormat;

import android.graphics.Rect;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.StateListDrawable;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.text.SpannableString;
import android.text.Spanned;
import android.text.TextUtils;
import android.text.style.AbsoluteSizeSpan;
import android.text.style.ForegroundColorSpan;
import android.text.style.StyleSpan;
import android.view.ContextThemeWrapper;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.widget.AbsListView;
import android.widget.AdapterView;
import android.widget.ArrayAdapter;
import android.widget.Button;
import android.widget.CompoundButton;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.HorizontalScrollView;
import android.widget.ImageButton;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ListView;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.Spinner;
import android.widget.Switch;
import android.widget.TextView;

import android.text.InputFilter;
import android.text.InputType;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;

public final class MainActivity extends Activity {
    private static final int POC_FONT_TITLE = 25;
    private static final int POC_FONT_HELP = 18;
    private static final int POC_FONT_LABEL = 20;
    private static final int POC_FONT_CONTROL = 21;
    private static final int POC_FONT_VALUE = 23;
    private static final int POC_FONT_ADJUSTABLE_VALUE = 20;
    static {
        System.loadLibrary("svxclient_android");
    }


    private static final int REQUEST_RECORD_AUDIO = 1;
    private static final int REQUEST_POST_NOTIFICATIONS = 2;
    private static final String STATE_COLD_START_PENDING = "cold_start_pending";

    private static final int DEFAULT_PTT_KEY_CODE = 261;
    private static final long HARDWARE_PTT_SOURCE = 1L << 62;
    private static final long BUTTON_KEY_PTT_SOURCE = 2L << 62;
    private static final long TOUCH_PTT_SOURCE = 3L << 62;

    private VoiceHistoryService historyService;
    private RadioSessionService sessionOwner;
    private RadioSessionService.UiListener uiSessionListener;
    private boolean sessionBound;
    private static boolean notificationPermissionRequested;
    private final ServiceConnection sessionConnection = new ServiceConnection() {
        @Override public void onServiceConnected(ComponentName name, IBinder binder) {
            RadioSessionService.LocalBinder local = (RadioSessionService.LocalBinder) binder;
            sessionOwner = local.service();
            historyService = sessionOwner.history();
            rxClient = sessionOwner.client();
            if (activityResumed) attachToSession();
            launchColdStartConnectionIfReady();
            updateMainControls();
        }
        @Override public void onServiceDisconnected(ComponentName name) {
            if (sessionOwner != null && uiSessionListener != null) sessionOwner.detachUi(uiSessionListener);
            sessionOwner = null; rxClient = null;
            updateMainControls();
        }
    };
    private final MeterPresentation meterPresentation = new MeterPresentation();
    private MeterPresentation.Frame meterFrame;
    private long lastMeterEpoch=-1;
    private boolean lastMeterTransmitting;
    private ImageButton historyButton;
    private ImageButton historyPlayPauseIcon;
    private Button historyPlayPauseButton;
    private Button playLatestButton;
    private String latestRecordingTimeText = "--:--:--";
    private long displayedLatestRecordingTimestamp = Long.MIN_VALUE;
    private Dialog historyDialog;
    private ListView historyListView;
    private TextView historyStateView;
    private TextView historySettingsInfo;
    private int selectedHistoryPosition = -1;
    private String selectedHistoryId;
    private String lastFollowedHistoryId;
    private String historyCurrentId;
    private String displayedHistoryStateText;
    private boolean historyProgrammaticSelection;
    private int ignoreHistorySelectionPosition = -1;
    private List<VoiceHistoryStore.Turn> shownHistoryEntries = java.util.Collections.emptyList();
    private ArrayList<HistoryDayGroups.Row> historyRows = new ArrayList<HistoryDayGroups.Row>();
    private final Set<String> expandedHistoryDays = new HashSet<String>();
    private String latestHistoryDay;
    private final Set<Long> historyModalPttSources = new HashSet<Long>();
    private AppPreferences preferences;
    private UiTextCatalog texts;
    private int displayMode;
    private View mainScreen;
    private Button mainSetPttButton;
    private TextView statusView;
    private TextView settingsStatusView;
    private TextView settingsKeyView;
    private TextView settingsMetaView;
    private TextView serverFeedbackView;

    private Button pttButton;
    private ImageButton settingsButton;
    private ImageButton audioSettingsShortcutButton;
    private Switch displayModeSwitch;
    private View fullEndpointCard;
    private TextView fullEndpointView;
    private TextView compactEndpointView;
    private TextView fullIdentityView;
    private TextView fullChannelStateView;
    private TextView fullTalkerView;
    private TextView fullRxCountView;
    private VuMeterView vuMeterView;
    private LinearLayout fullStatusBadge;
    private Switch toggleModeSwitch;
    private LinearLayout toggleModeRow;
    private TextView toggleModeValueView;
    private boolean toggleMode;
    private String serverHost = "";
    private int serverPort = V1RxClient.SERVER_PORT;
    private String serverUsername = "";
    private String serverPassword = "";
    private V1RxClient rxClient;
    private int clientGeneration;
    private boolean pttHeld;
    private final PttInputState pttInputState = new PttInputState();
    private final Set<Long> touchPttSources = new HashSet<Long>();
    private boolean activityResumed;
    private boolean coldStartLaunchPending;

    private boolean txUiRefreshScheduled;
    private long lastMainHistoryUiRefreshMs;
    private final Runnable vuMeterRefresh = new Runnable() {
        @Override public void run() {
            if (!activityResumed || isFinishing() || settingsVisible || mainScreen == null ||
                    !mainScreen.isShown()) return;
            updateVuMeter();
            long now = SystemClock.uptimeMillis();
            if (playLatestButton != null && now - lastMainHistoryUiRefreshMs >= 1000L) {
                lastMainHistoryUiRefreshMs = now;
                VoiceHistoryService.Snapshot hs = historyService == null ? null : historyService.snapshot();
                boolean playing = hs != null && hs.playState != VoiceHistoryService.PlaybackState.STOPPED;
                setPlayLatestButtonText(playing ? text("history.stop") :
                        text("history.latest"),
                        !playing && !isRoipMode());
                playLatestButton.setContentDescription(text(playing ? "history.stop" : "history.latest"));
                updateLatestRecordingTime();
            }
            V1RxClient client = rxClient;
            boolean audioActive = client != null && client.isRxSourceActive();
            boolean transmitting = client != null && client.isTransmitting();
            uiHandler.postDelayed(this, MeterRefreshPolicy.refreshDelayMs(audioActive, transmitting));
        }
    };
    private long lastTxTimeoutCount = -1;
    private long txTimeoutDisplayUntilMs;
    private boolean txTimedOutForUi;
    private final Handler uiHandler = new Handler(Looper.getMainLooper());
    private final Runnable txUiRefresh = new Runnable() {
        @Override
        public void run() {
            txUiRefreshScheduled = false;
            if (activityResumed && !isFinishing()) {
                updateMainControls();
            }
        }
    };
    private boolean settingsVisible;
    private boolean pttSettingsVisible;
    private boolean connectionSettingsVisible;
    private boolean audioSettingsVisible;
    private boolean generalSettingsVisible;
    private boolean infoVisible;
    private boolean audioOpenedFromMain;
    private boolean capturingPttButton;
    private boolean awaitingCapturedKeyUp;
    private boolean pttKeyMapped;
    private boolean captureFailed;
    private int activePttKeyCode = DEFAULT_PTT_KEY_CODE;
    private int activePttScanCode;
    private int pendingCapturedKeyCode = KeyEvent.KEYCODE_UNKNOWN;
    private int pendingCapturedScanCode;
    private String statusMessage = "Starting RX...";

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        coldStartLaunchPending = savedInstanceState == null ||
                savedInstanceState.getBoolean(STATE_COLD_START_PENDING, false);

        setVolumeControlStream(android.media.AudioManager.STREAM_MUSIC);
        getWindow().setStatusBarColor(Color.rgb(9, 15, 22));

        preferences = new AppPreferences(this);
        historyService = RadioSessionService.historyFor(getApplicationContext());
        texts = new UiTextCatalog(this, preferences.getLanguage());
        serverHost = preferences.getServerHost("");
        serverPort = preferences.getServerPort(V1RxClient.SERVER_PORT);
        serverUsername = preferences.getServerUsername("");
        serverPassword = preferences.getSavedServerPassword(serverHost, serverPort, serverUsername, "");
        displayMode = preferences.getDisplayMode(defaultDisplayMode());
        pttKeyMapped = preferences.hasCustomPttBinding();
        if (pttKeyMapped) {
            activePttKeyCode = preferences.getPttKeyCode(DEFAULT_PTT_KEY_CODE);
            activePttScanCode = preferences.getPttScanCode();
        }

        buildMainScreen();
        setContentView(mainScreen);
        updateMainControls();
        pttButton.requestFocus();
        attachToSession();
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        long hardwareSource = hardwarePttInputSource(event);
        long buttonKeySource = buttonKeyPttInputSource(event);
        if (event.getAction() == KeyEvent.ACTION_UP && historyModalPttSources.remove(hardwareSource)) return true;
        if (event.getAction() == KeyEvent.ACTION_UP && historyModalPttSources.remove(buttonKeySource)) return true;
        boolean historyModal = historyDialog != null && historyDialog.isShowing();
        if (historyModal && event.getAction() == KeyEvent.ACTION_DOWN &&
                (matchesActivePttKey(event) || (isPttActivationKey(event.getKeyCode()) && pttButton != null && pttButton.hasFocus()))) {
            historyModalPttSources.add(matchesActivePttKey(event) ? hardwareSource : buttonKeySource);
            return true;
        }
        if (historyModalPttSources.contains(hardwareSource) || historyModalPttSources.contains(buttonKeySource)) return true;
        if (event.getAction() == KeyEvent.ACTION_UP) {
            if (pttInputState.isDown(hardwareSource)) {
                finishPttInput(hardwareSource);
                return true;
            }
            if (pttInputState.isDown(buttonKeySource)) {
                finishPttInput(buttonKeySource);
                return true;
            }
        }
        if (event.getAction() == KeyEvent.ACTION_DOWN && event.getRepeatCount() > 0) {
            if (pttInputState.isDown(hardwareSource)) {
                pttInputState.onDown(hardwareSource, false);
                return true;
            }
            if (pttInputState.isDown(buttonKeySource)) {
                pttInputState.onDown(buttonKeySource, false);
                return true;
            }
        }
        if (capturingPttButton) {
            if (event.getKeyCode() == KeyEvent.KEYCODE_BACK ||
                    event.getKeyCode() == KeyEvent.KEYCODE_ESCAPE) {
                if (event.getAction() == KeyEvent.ACTION_UP) {
                    capturingPttButton = false;
                    captureFailed = false;
                    updateSettingsStatus();
                }
                return true;
            }
            if (event.getAction() == KeyEvent.ACTION_DOWN &&
                    event.getRepeatCount() == 0) {
                pendingCapturedKeyCode = event.getKeyCode();
                pendingCapturedScanCode = event.getScanCode();
                awaitingCapturedKeyUp = true;
                capturingPttButton = false;

                if (pendingCapturedKeyCode != KeyEvent.KEYCODE_UNKNOWN ||
                        pendingCapturedScanCode != 0) {
                    activePttKeyCode = pendingCapturedKeyCode;
                    activePttScanCode = pendingCapturedScanCode;
                    pttKeyMapped = true;
                    captureFailed = false;
                    preferences.savePttBinding(activePttKeyCode, activePttScanCode);
                } else {
                    captureFailed = true;
                }
                updateSettingsStatus();
            }
            return true;
        }
        if (event.getKeyCode() == KeyEvent.KEYCODE_ESCAPE &&
                event.getAction() == KeyEvent.ACTION_UP) {
            onBackPressed();
            return true;
        }
        if (awaitingCapturedKeyUp && matchesKeyBinding(event,
                pendingCapturedKeyCode, pendingCapturedScanCode)) {
            if (event.getAction() == KeyEvent.ACTION_UP) {
                awaitingCapturedKeyUp = false;
            }
            return true;
        }
        if (matchesActivePttKey(event)) {
            return handlePttKeyInput(event, hardwareSource);
        }
        if (isPttActivationKey(event.getKeyCode()) && pttButton != null &&
                pttButton.hasFocus()) {
            return handlePttKeyInput(event, buttonKeySource);
        }
        return super.dispatchKeyEvent(event);
    }

    @Override
    public void onBackPressed() {
        if (capturingPttButton) {
            capturingPttButton = false;
            awaitingCapturedKeyUp = false;
            captureFailed = false;
            updateSettingsStatus();
        } else if (audioSettingsVisible && audioOpenedFromMain) {
            showMainScreen();
        } else if (pttSettingsVisible || connectionSettingsVisible ||
                audioSettingsVisible || generalSettingsVisible || infoVisible) {
            showSettings();
        } else if (settingsVisible) {
            showMainScreen();
        } else {
            super.onBackPressed();
        }
    }

    @Override
    protected void onStart() {
        super.onStart();
        Intent intent = new Intent(this, RadioSessionService.class);
        sessionBound = bindService(intent, sessionConnection, Context.BIND_AUTO_CREATE);
    }

    @Override
    protected void onSaveInstanceState(Bundle outState) {
        outState.putBoolean(STATE_COLD_START_PENDING, coldStartLaunchPending);

        super.onSaveInstanceState(outState);
    }

    @Override
    protected void onStop() {
        if (sessionOwner != null && uiSessionListener != null) sessionOwner.detachUi(uiSessionListener);
        if (sessionBound) { unbindService(sessionConnection); sessionBound = false; }
        sessionOwner = null;
        super.onStop();
    }

    @Override
    protected void onResume() {
        super.onResume();
        activityResumed = true;
        attachToSession();
        requestNotificationPermissionIfNeeded();
        launchColdStartConnectionIfReady();
        updateMainControls();
        uiHandler.removeCallbacks(vuMeterRefresh);
        uiHandler.post(vuMeterRefresh);
        if (historyDialog != null && historyDialog.isShowing() && historyService != null) {
            uiHandler.removeCallbacks(historyUiRefresh);
            uiHandler.post(historyUiRefresh);
        }
    }

    @Override
    protected void onPause() {
        activityResumed = false;
        uiHandler.removeCallbacks(txUiRefresh);
        uiHandler.removeCallbacks(vuMeterRefresh);
        uiHandler.removeCallbacks(historyUiRefresh);
        txUiRefreshScheduled = false;
        capturingPttButton = false;
        awaitingCapturedKeyUp = false;
        updateSettingsStatus();
        releasePtt();
        if (sessionOwner != null && uiSessionListener != null) sessionOwner.detachUi(uiSessionListener);
        super.onPause();
    }

    @Override
    protected void onDestroy() {
        uiHandler.removeCallbacks(txUiRefresh);
        uiHandler.removeCallbacks(vuMeterRefresh);
        uiHandler.removeCallbacks(historyUiRefresh);
        txUiRefreshScheduled = false;
        clientGeneration++;
        releasePtt();
        if (sessionOwner != null && uiSessionListener != null) sessionOwner.detachUi(uiSessionListener);
        uiSessionListener = null;
        Dialog oldHistoryDialog = historyDialog;
        if (oldHistoryDialog != null) {
            oldHistoryDialog.setOnDismissListener(null);
            if (oldHistoryDialog.isShowing()) oldHistoryDialog.dismiss();
        }
        historyDialog = null;
        historyListView = null;
        historyStateView = null;
        rxClient = null;
        historyService = null;
        super.onDestroy();
    }

    private void buildMainScreen() {
        final boolean compact = isRoipMode();
        if (!compact) {
            buildDesktopMainScreen();
            return;
        }
        LinearLayout content = new LinearLayout(this);
        mainSetPttButton = null;
        fullEndpointCard = null;
        fullEndpointView = null;
        compactEndpointView = null;
        toggleModeSwitch = null;
        toggleModeRow = null;
        toggleModeValueView = null;
        content.setOrientation(LinearLayout.VERTICAL);
        content.setGravity(Gravity.CENTER_VERTICAL);
        content.setPadding(dp(compact ? 5 : 6), dp(compact ? 3 : 6),
                dp(compact ? 5 : 6), dp(compact ? 3 : 6));
        content.setBackgroundColor(Color.rgb(9, 15, 22));

        LinearLayout header = new LinearLayout(this);
        header.setOrientation(LinearLayout.HORIZONTAL);
        header.setGravity(Gravity.CENTER_VERTICAL);

        TextView title = new TextView(this);
        title.setText(text("android.main.title"));
        title.setTextColor(Color.rgb(231, 239, 243));
        title.setTextSize(19);
        header.addView(title, new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));

        settingsButton = new ImageButton(this);
        settingsButton.setId(View.generateViewId());
        settingsButton.setImageDrawable(new ToolbarIconDrawable(
                true, Color.rgb(231, 239, 243)));
        settingsButton.setContentDescription(text("main.settings_accessibility"));
        settingsButton.setBackgroundColor(Color.TRANSPARENT);
        makeDpadFocusable(settingsButton);
        settingsButton.setPadding(0, 0, 0, 0);
        audioSettingsShortcutButton = new ImageButton(this);
        audioSettingsShortcutButton.setId(View.generateViewId());
        updateAudioShortcutState();
        audioSettingsShortcutButton.setBackgroundColor(Color.TRANSPARENT);
        audioSettingsShortcutButton.setPadding(0, 0, 0, 0);
        makeDpadFocusable(audioSettingsShortcutButton);
        addHistoryToolbarButton(header,compact);
        header.addView(audioSettingsShortcutButton, new LinearLayout.LayoutParams(
                dp(compact ? 34 : 38), dp(compact ? 34 : 38)));
        header.addView(settingsButton, new LinearLayout.LayoutParams(
                dp(compact ? 34 : 38), dp(compact ? 34 : 38)));
        configureAudioShortcut();
        audioSettingsShortcutButton.setOnFocusChangeListener(new View.OnFocusChangeListener() {
            @Override public void onFocusChange(View view, boolean hasFocus) {
                audioSettingsShortcutButton.setBackgroundColor(hasFocus
                        ? Color.rgb(75, 105, 123) : Color.TRANSPARENT);
            }
        });
        settingsButton.setOnFocusChangeListener(new View.OnFocusChangeListener() {
            @Override
            public void onFocusChange(View view, boolean hasFocus) {
                settingsButton.setBackgroundColor(hasFocus
                        ? Color.rgb(75, 105, 123) : Color.TRANSPARENT);
            }
        });
        content.addView(header, matchWidthWrapHeight());
        settingsButton.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View view) {
                showSettings();
            }
        });

        compactEndpointView = new TextView(this);
        compactEndpointView.setId(View.generateViewId());
        compactEndpointView.setTextColor(Color.rgb(231, 239, 243));
        compactEndpointView.setTextSize(16);
        compactEndpointView.setSingleLine(true);
        compactEndpointView.setEllipsize(TextUtils.TruncateAt.END);
        compactEndpointView.setContentDescription(text("settings.server_title"));
        compactEndpointView.setPadding(dp(7), 0, dp(7), 0);
        compactEndpointView.setBackground(buttonBackground(false));
        makeDpadFocusable(compactEndpointView);
        compactEndpointView.setOnFocusChangeListener(new View.OnFocusChangeListener() {
            @Override
            public void onFocusChange(View view, boolean hasFocus) {
                compactEndpointView.setBackground(buttonBackground(hasFocus));
            }
        });
        compactEndpointView.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View view) {
                showSavedServerProfiles();
            }
        });
        content.addView(compactEndpointView, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(28)));
        historyButton.setNextFocusUpId(historyButton.getId());
        historyButton.setNextFocusDownId(audioSettingsShortcutButton.getId());
        audioSettingsShortcutButton.setNextFocusUpId(historyButton.getId());
        audioSettingsShortcutButton.setNextFocusDownId(settingsButton.getId());
        settingsButton.setNextFocusUpId(audioSettingsShortcutButton.getId());
        settingsButton.setNextFocusDownId(compactEndpointView.getId());
        compactEndpointView.setNextFocusUpId(settingsButton.getId());

        statusView = new TextView(this);
        statusView.setId(View.generateViewId());
        statusView.setTextColor(Color.rgb(89, 226, 153));
        statusView.setTextSize(compact ? 18 : 14);
        statusView.setMaxLines(1);
        statusView.setEllipsize(TextUtils.TruncateAt.END);
        statusView.setGravity(Gravity.CENTER_VERTICAL);
        statusView.setMinimumHeight(dp(compact ? 30 : 28));
        statusView.setPadding(dp(compact ? 8 : 4), dp(2),
                dp(compact ? 8 : 4), dp(2));
        statusView.setContentDescription(text("main.connect"));
        makeDpadFocusable(statusView);
        statusView.setOnFocusChangeListener(new View.OnFocusChangeListener() {
            @Override
            public void onFocusChange(View view, boolean hasFocus) {
                updateMainControls();
            }
        });
        statusView.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View view) {
                toggleConnection();
            }
        });
        content.addView(statusView, matchWidthWrapHeight());

        vuMeterView = createVuMeterView(compact);
        content.addView(vuMeterView, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(compact ? 36 : 30)));

        pttButton = new Button(this);
        pttButton.setId(View.generateViewId());
        pttButton.setTextSize(compact ? 22 : 19);
        pttButton.setTextColor(Color.rgb(255, 255, 255));
        pttButton.setMinHeight(dp(compact ? 54 : 56));
        pttButton.setPadding(dp(6), 0, dp(6), 0);
        pttButton.setFocusable(true);
        pttButton.setFocusableInTouchMode(true);
        content.addView(pttButton, matchWidthWrapHeight());
        compactEndpointView.setNextFocusDownId(statusView.getId());
        statusView.setNextFocusUpId(compactEndpointView.getId());
        statusView.setNextFocusDownId(pttButton.getId());
        pttButton.setNextFocusUpId(statusView.getId());
        pttButton.setOnFocusChangeListener(new View.OnFocusChangeListener() {
            @Override
            public void onFocusChange(View view, boolean hasFocus) {
                updatePttButton();
            }
        });
        pttButton.setOnKeyListener(new View.OnKeyListener() {
            @Override
            public boolean onKey(View view, int keyCode, KeyEvent event) {
                if (!isPttActivationKey(keyCode)) {
                    return false;
                }
                return handlePttKeyInput(event, buttonKeyPttInputSource(event));
            }
        });
        pttButton.setOnTouchListener(new View.OnTouchListener() {
            @Override
            public boolean onTouch(View view, MotionEvent event) {
                return handlePttTouch(event);
            }
        });

        if (!compact) {
            mainSetPttButton = createSettingsButton(12, 30);
            mainSetPttButton.setId(View.generateViewId());
            mainSetPttButton.setText(text("android.main.set_ptt_button"));
            mainSetPttButton.setContentDescription(
                    text("android.main.set_ptt_description"));
            mainSetPttButton.setNextFocusUpId(pttButton.getId());
            mainSetPttButton.setOnClickListener(new View.OnClickListener() {
                @Override
                public void onClick(View view) {
                    showSettings();
                    startPttButtonCapture();
                }
            });
            content.addView(mainSetPttButton, matchWidthWrapHeight());
            pttButton.setNextFocusDownId(mainSetPttButton.getId());
        }


        toggleModeRow = new LinearLayout(this);
        toggleModeRow.setOrientation(LinearLayout.HORIZONTAL);
        toggleModeRow.setGravity(Gravity.CENTER_VERTICAL);
        toggleModeRow.setPadding(dp(8), 0, dp(8), 0);
        toggleModeRow.setBackground(buttonBackground(false));
        toggleModeRow.setMinimumHeight(dp(44));
        TextView toggleModeLabel = new TextView(this);
        toggleModeLabel.setText(text("main.toggle_mode"));
        toggleModeLabel.setTextColor(Color.rgb(231, 239, 243));
        toggleModeLabel.setTextSize(14);
        toggleModeRow.addView(toggleModeLabel, new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        toggleModeValueView = new TextView(this);
        toggleModeValueView.setTextSize(14);
        toggleModeValueView.setPadding(0, 0, dp(7), 0);
        toggleModeRow.addView(toggleModeValueView, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        toggleModeSwitch = new Switch(this);
        toggleModeSwitch.setId(View.generateViewId());
        toggleModeSwitch.setShowText(false);
        toggleModeSwitch.setThumbDrawable(displaySwitchDrawable(false));
        toggleModeSwitch.setTrackDrawable(displaySwitchDrawable(true));
        toggleModeSwitch.setChecked(toggleMode);
        toggleModeSwitch.setContentDescription(text("main.toggle_mode"));
        makeDpadFocusable(toggleModeSwitch);
        toggleModeRow.addView(toggleModeSwitch, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, dp(44)));
        toggleModeSwitch.setOnFocusChangeListener(new View.OnFocusChangeListener() {
            @Override
            public void onFocusChange(View view, boolean hasFocus) {
                toggleModeRow.setBackground(buttonBackground(hasFocus));
            }
        });
        toggleModeSwitch.setOnCheckedChangeListener(
                new CompoundButton.OnCheckedChangeListener() {
                    @Override
                    public void onCheckedChanged(CompoundButton buttonView,
                                                boolean isChecked) {
                        onToggleModeChanged(isChecked);
                    }
                });
        LinearLayout bottomActions=createHistoryBottomActions(toggleModeRow,compact);
        content.addView(bottomActions,matchWidthWrapHeight());
        pttButton.setNextFocusDownId(playLatestButton.getId());
        playLatestButton.setNextFocusUpId(pttButton.getId());
        playLatestButton.setNextFocusDownId(toggleModeSwitch.getId());
        toggleModeSwitch.setNextFocusUpId(playLatestButton.getId());
        toggleModeSwitch.setNextFocusDownId(toggleModeSwitch.getId());

        updateMainControls();
        if (compact) {
            ScrollView scrollView = new ScrollView(this);
            scrollView.setFillViewport(true);
            scrollView.setVerticalScrollBarEnabled(false);
            scrollView.setBackgroundColor(Color.rgb(9, 15, 22));
            scrollView.addView(content, new ScrollView.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT,
                    ViewGroup.LayoutParams.WRAP_CONTENT));
            mainScreen = scrollView;
        } else {
            ScrollView scrollView = new ScrollView(this);
            scrollView.setFillViewport(true);
            scrollView.setVerticalScrollBarEnabled(false);
            scrollView.addView(content, new ScrollView.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT,
                    ViewGroup.LayoutParams.WRAP_CONTENT));
            mainScreen = scrollView;
        }
    }

    private void buildDesktopMainScreen() {
        mainSetPttButton = null;
        fullEndpointCard = null;
        fullEndpointView = null;
        compactEndpointView = null;
        toggleModeRow = null;
        fullIdentityView = null;
        fullChannelStateView = null;
        fullTalkerView = null;
        fullRxCountView = null;
        fullStatusBadge = null;
        toggleModeSwitch = null;
        toggleModeValueView = null;

        FrameLayout root = new FrameLayout(this);
        root.setBackgroundColor(Color.rgb(9, 15, 22));
        FrameLayout.LayoutParams contentFrameParams = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT);
        contentFrameParams.topMargin = dp(5);
        contentFrameParams.bottomMargin = dp(26);
        FrameLayout fullFrame = new FrameLayout(this);
        fullFrame.setBackgroundColor(Color.rgb(9, 15, 22));
        root.addView(fullFrame, contentFrameParams);
        View topAccent = new View(this);
        topAccent.setBackgroundColor(Color.rgb(89, 226, 153));
        root.addView(topAccent, new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(5), Gravity.TOP));
        TextView versionFooter = new TextView(this);
        versionFooter.setText(text("app.version") + " " + appVersionName());
        versionFooter.setTextColor(Color.rgb(126, 148, 161));
        versionFooter.setTextSize(10);
        versionFooter.setSingleLine(true);
        versionFooter.setGravity(Gravity.END | Gravity.CENTER_VERTICAL);
        versionFooter.setPadding(dp(8), 0, dp(20), 0);
        root.addView(versionFooter, new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(26), Gravity.BOTTOM));


        LinearLayout content = new LinearLayout(this);
        content.setOrientation(LinearLayout.VERTICAL);
        content.setGravity(Gravity.TOP);
        content.setPadding(dp(16), dp(6), dp(16), dp(6));
        content.setBackgroundColor(Color.rgb(9, 15, 22));
        FrameLayout.LayoutParams contentParams = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.TOP);
        fullFrame.addView(content, contentParams);

        LinearLayout header = new LinearLayout(this);
        header.setOrientation(LinearLayout.HORIZONTAL);
        header.setGravity(Gravity.TOP);

        LinearLayout brand = new LinearLayout(this);
        brand.setOrientation(LinearLayout.VERTICAL);
        PixelTextView brandMark = new PixelTextView();
        brandMark.setText("SVX");
        brandMark.setTextColor(Color.rgb(89, 226, 153));
        brandMark.setTextSize(30);
        brandMark.setPixelScaleDp(4);
        brand.addView(brandMark, matchWidthWrapHeight());
        PixelTextView brandName = new PixelTextView();
        brandName.setText(text("main.field_radio"));
        brandName.setTextColor(Color.rgb(231, 239, 243));
        brandName.setTextSize(17);
        brandName.setPixelScaleDp(2);
        brand.addView(brandName, matchWidthWrapHeight());
        PixelTextView brandCaption = new PixelTextView();
        brandCaption.setText(text("main.digital_reflector_client"));
        brandCaption.setTextColor(Color.rgb(126, 148, 161));
        brandCaption.setTextSize(10);
        brandCaption.setPixelScaleDp(1);
        brand.addView(brandCaption, matchWidthWrapHeight());
        header.addView(brand, new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));

        LinearLayout headerControls = new LinearLayout(this);
        headerControls.setOrientation(LinearLayout.HORIZONTAL);
        headerControls.setGravity(Gravity.CENTER_VERTICAL | Gravity.RIGHT);
        fullStatusBadge = new LinearLayout(this);
        fullStatusBadge.setGravity(Gravity.CENTER);
        fullStatusBadge.setBackground(statusBadgeBackground(false, false));
        statusView = new PixelTextView();
        statusView.setTextColor(Color.rgb(255, 190, 87));
        statusView.setTextSize(11);
        ((PixelTextView) statusView).setPixelScaleDp(1);
        statusView.setGravity(Gravity.CENTER);
        statusView.setMaxLines(2);
        statusView.setEllipsize(TextUtils.TruncateAt.END);
        fullStatusBadge.addView(statusView, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        fullStatusBadge.setId(View.generateViewId());
        makeDpadFocusable(fullStatusBadge);
        fullStatusBadge.setClickable(true);
        fullStatusBadge.setContentDescription(text("main.connect"));
        fullStatusBadge.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View view) { toggleConnection(); }
        });
        fullStatusBadge.setOnFocusChangeListener(new View.OnFocusChangeListener() {
            @Override public void onFocusChange(View view, boolean hasFocus) {
                updateMainControls();
            }
        });

        settingsButton = new ImageButton(this);
        settingsButton.setId(View.generateViewId());
        settingsButton.setImageDrawable(new ToolbarIconDrawable(
                true, Color.rgb(231, 239, 243)));
        settingsButton.setContentDescription(text("main.settings_accessibility"));
        settingsButton.setBackground(buttonBackground(false));
        settingsButton.setOnFocusChangeListener(new View.OnFocusChangeListener() {
            @Override
            public void onFocusChange(View view, boolean hasFocus) {
                settingsButton.setBackground(buttonBackground(hasFocus));
            }
        });
        makeDpadFocusable(settingsButton);
        settingsButton.setPadding(0, 0, 0, 0);
        audioSettingsShortcutButton = new ImageButton(this);
        audioSettingsShortcutButton.setId(View.generateViewId());
        updateAudioShortcutState();
        audioSettingsShortcutButton.setBackground(buttonBackground(false));
        audioSettingsShortcutButton.setOnFocusChangeListener(new View.OnFocusChangeListener() {
            @Override public void onFocusChange(View view, boolean hasFocus) {
                audioSettingsShortcutButton.setBackground(buttonBackground(hasFocus));
            }
        });
        makeDpadFocusable(audioSettingsShortcutButton);
        audioSettingsShortcutButton.setPadding(0, 0, 0, 0);
        addHistoryToolbarButton(headerControls, false);
        LinearLayout.LayoutParams historyIconParams = (LinearLayout.LayoutParams) historyButton.getLayoutParams();
        historyIconParams.setMargins(0, 0, dp(2), 0);
        historyButton.setLayoutParams(historyIconParams);
        LinearLayout.LayoutParams audioIconParams = new LinearLayout.LayoutParams(dp(38), dp(38));
        audioIconParams.setMargins(0, 0, dp(2), 0);
        headerControls.addView(audioSettingsShortcutButton, audioIconParams);
        LinearLayout.LayoutParams settingsIconParams = new LinearLayout.LayoutParams(dp(38), dp(38));
        settingsIconParams.setMargins(0, 0, dp(2), 0);
        headerControls.addView(settingsButton, settingsIconParams);
        header.addView(headerControls, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        configureAudioShortcut();
        settingsButton.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View view) {
                showSettings();
            }
        });

        content.addView(header, matchWidthWrapHeight());
        addVerticalSpace(content, 6);

        LinearLayout endpointRow = new LinearLayout(this);
        endpointRow.setOrientation(LinearLayout.HORIZONTAL);
        endpointRow.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout endpointCard = createDesktopCard();
        fullEndpointCard = endpointCard;
        endpointCard.setId(View.generateViewId());
        makeDpadFocusable(endpointCard);
        endpointCard.setClickable(true);
        endpointCard.setContentDescription(text("settings.server_title") + ": " + serverHost + ":" + serverPort);
        endpointCard.setOnFocusChangeListener(new View.OnFocusChangeListener() {
            @Override
            public void onFocusChange(View view, boolean hasFocus) {
                endpointCard.setBackground(buttonBackground(hasFocus));
            }
        });
        endpointCard.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View view) {
                showSavedServerProfiles();
            }
        });
        endpointCard.setOrientation(LinearLayout.HORIZONTAL);
        endpointCard.setGravity(Gravity.CENTER_VERTICAL);
        endpointCard.setPadding(dp(10), dp(4), dp(10), dp(4));
        LinearLayout endpointText = new LinearLayout(this);
        endpointText.setOrientation(LinearLayout.VERTICAL);
        endpointText.setGravity(Gravity.CENTER_VERTICAL);
        endpointText.setContentDescription(text("settings.server_title") + ": " + serverHost + ":" + serverPort);
        PixelTextView endpointLabel = desktopCardLabel(text("main.reflector_endpoint"));
        endpointLabel.setIncludeFontPadding(false);
        endpointText.addView(endpointLabel, matchWidthWrapHeight());
        fullEndpointView = desktopCardValue("", 18, Color.rgb(231, 239, 243));
        fullEndpointView.setSingleLine(true);
        fullEndpointView.setIncludeFontPadding(false);
        fullEndpointView.setEllipsize(TextUtils.TruncateAt.END);
        fullEndpointView.setMaxWidth(dp(320));
        endpointText.addView(fullEndpointView, matchWidthWrapHeight());
        TextView endpointAddress = new TextView(this);
        endpointAddress.setTextColor(Color.rgb(126, 148, 161));
        endpointAddress.setTextSize(12);
        endpointAddress.setSingleLine(true);
        endpointAddress.setIncludeFontPadding(false);
        endpointAddress.setEllipsize(TextUtils.TruncateAt.END);
        endpointAddress.setTag("full_endpoint_address");
        endpointText.addView(endpointAddress, matchWidthWrapHeight());
        endpointCard.addView(endpointText, new LinearLayout.LayoutParams(0,
                ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        LinearLayout.LayoutParams endpointCardParams = new LinearLayout.LayoutParams(
                0, dp(66), 1);
        endpointRow.addView(endpointCard, endpointCardParams);
        LinearLayout.LayoutParams connectionParams = new LinearLayout.LayoutParams(dp(96), dp(66));
        connectionParams.leftMargin = dp(8);
        endpointRow.addView(fullStatusBadge, connectionParams);
        content.addView(endpointRow, matchWidthWrapHeight());
        addVerticalSpace(content, 5);

        LinearLayout stationRow = new LinearLayout(this);
        stationRow.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout identityCard = createDesktopCard();
        identityCard.addView(desktopCardLabel(text("main.my_callsign")),
                matchWidthWrapHeight());
        fullIdentityView = desktopCardValue("—", 16, Color.rgb(103, 180, 255));
        identityCard.addView(fullIdentityView, matchWidthWrapHeight());
        stationRow.addView(identityCard, new LinearLayout.LayoutParams(
                0, dp(58), 1));
        LinearLayout talkerCard = createDesktopCard();
        fullChannelStateView = desktopCardLabel(text("android.status.offline"));
        talkerCard.addView(fullChannelStateView, matchWidthWrapHeight());
        fullTalkerView = desktopCardValue("NONE", 15, Color.rgb(126, 148, 161));
        talkerCard.addView(fullTalkerView, matchWidthWrapHeight());
        LinearLayout.LayoutParams talkerParams = new LinearLayout.LayoutParams(
                0, dp(58), 1);
        talkerParams.leftMargin = dp(10);
        stationRow.addView(talkerCard, talkerParams);
        content.addView(stationRow, matchWidthWrapHeight());
        addVerticalSpace(content, 5);

        LinearLayout audioCard = createDesktopCard();
        LinearLayout audioHeader = new LinearLayout(this);
        audioHeader.setOrientation(LinearLayout.HORIZONTAL);
        audioHeader.setGravity(Gravity.CENTER_VERTICAL);
        PixelTextView audioTitle = desktopCardLabel(text("main.audio_levels"));
        audioHeader.addView(audioTitle, new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        fullRxCountView = desktopCardLabel(text("main.rx_waiting"));
        fullRxCountView.setTextColor(Color.rgb(126, 148, 161));
        fullRxCountView.setGravity(Gravity.RIGHT | Gravity.CENTER_VERTICAL);
        audioHeader.addView(fullRxCountView, new LinearLayout.LayoutParams(
                dp(82), ViewGroup.LayoutParams.WRAP_CONTENT));
        audioCard.addView(audioHeader, matchWidthWrapHeight());
        vuMeterView = createVuMeterView(false);
        audioCard.addView(vuMeterView, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(48)));

        content.addView(audioCard, matchWidthWrapHeight());
        addVerticalSpace(content, 5);

        PixelTextButton pixelPttButton = new PixelTextButton();
        pttButton = pixelPttButton;
        pttButton.setId(View.generateViewId());
        pttButton.setTextSize(23);
        pixelPttButton.setPixelTextLayout(4, 2, 29);
        pttButton.setTextColor(Color.rgb(255, 255, 255));
        pttButton.setGravity(Gravity.CENTER);
        pttButton.setMinHeight(dp(96));
        pttButton.setPadding(dp(8), dp(8), dp(8), dp(8));
        pttButton.setFocusable(true);
        pttButton.setFocusableInTouchMode(true);
        content.addView(pttButton, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(96)));
        pttButton.setOnKeyListener(new View.OnKeyListener() {
            @Override
            public boolean onKey(View view, int keyCode, KeyEvent event) {
                if (!isPttActivationKey(keyCode)) {
                    return false;
                }
                return handlePttKeyInput(event, buttonKeyPttInputSource(event));
            }
        });
        pttButton.setOnTouchListener(new View.OnTouchListener() {
            @Override
            public boolean onTouch(View view, MotionEvent event) {
                return handlePttTouch(event);
            }
        });
        pttButton.setOnFocusChangeListener(new View.OnFocusChangeListener() {
            @Override
            public void onFocusChange(View view, boolean hasFocus) {
                updatePttButton();
            }
        });
        addVerticalSpace(content, 5);

        LinearLayout toggleRow = new LinearLayout(this);
        toggleRow.setOrientation(LinearLayout.HORIZONTAL);
        toggleRow.setGravity(Gravity.CENTER_VERTICAL);
        toggleRow.setPadding(dp(12), 0, dp(8), 0);
        toggleRow.setBackground(buttonBackground(false));
        toggleRow.setMinimumHeight(dp(48));
        PixelTextView toggleLabel = new PixelTextView();
        toggleLabel.setText(text("main.toggle_mode"));
        toggleLabel.setTextColor(Color.rgb(231, 239, 243));
        toggleLabel.setTextSize(14);
        toggleLabel.setPixelScaleDp(1);
        toggleRow.addView(toggleLabel, new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        toggleModeValueView = new PixelTextView();
        toggleModeValueView.setTextSize(13);
        ((PixelTextView) toggleModeValueView).setPixelScaleDp(1);
        toggleModeValueView.setPadding(0, 0, dp(8), 0);
        toggleRow.addView(toggleModeValueView, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        toggleModeSwitch = new Switch(this);
        toggleModeSwitch.setId(View.generateViewId());
        toggleModeSwitch.setShowText(false);
        toggleModeSwitch.setThumbDrawable(displaySwitchDrawable(false));
        toggleModeSwitch.setTrackDrawable(displaySwitchDrawable(true));
        toggleModeSwitch.setChecked(toggleMode);
        toggleModeSwitch.setContentDescription(text("main.toggle_mode"));
        makeDpadFocusable(toggleModeSwitch);
        toggleRow.addView(toggleModeSwitch, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, dp(48)));
        toggleModeSwitch.setOnFocusChangeListener(new View.OnFocusChangeListener() {
            @Override
            public void onFocusChange(View view, boolean hasFocus) {
                toggleRow.setBackground(buttonBackground(hasFocus));
            }
        });
        toggleModeSwitch.setOnCheckedChangeListener(
                new CompoundButton.OnCheckedChangeListener() {
                    @Override
                    public void onCheckedChanged(CompoundButton buttonView,
                                                boolean isChecked) {
                        onToggleModeChanged(isChecked);
                    }
                });
        LinearLayout bottomActions=createHistoryBottomActions(toggleRow,false);
        content.addView(bottomActions,matchWidthWrapHeight());
        pttButton.setNextFocusDownId(playLatestButton.getId());
        playLatestButton.setNextFocusUpId(pttButton.getId());
        playLatestButton.setNextFocusDownId(toggleModeSwitch.getId());
        toggleModeSwitch.setNextFocusUpId(playLatestButton.getId());
        addVerticalSpace(content, 4);

        PixelTextView controlHint = new PixelTextView();
        controlHint.setTextColor(Color.rgb(126, 148, 161));
        controlHint.setTextSize(11);
        controlHint.setPixelScaleDp(1);
        controlHint.setGravity(Gravity.CENTER);
        controlHint.setText(text(toggleMode
                ? "main.toggle_tx_hint" : "main.hold_ptt_hint"));
        content.addView(controlHint, matchWidthWrapHeight());
        PixelTextView quitHint = new PixelTextView();
        quitHint.setTextColor(Color.rgb(126, 148, 161));
        quitHint.setTextSize(10);
        quitHint.setPixelScaleDp(1);
        quitHint.setGravity(Gravity.CENTER);
        quitHint.setText(text("android.main.connection_settings_hint"));
        content.addView(quitHint, matchWidthWrapHeight());

        historyButton.setNextFocusUpId(historyButton.getId());
        historyButton.setNextFocusDownId(audioSettingsShortcutButton.getId());
        audioSettingsShortcutButton.setNextFocusUpId(historyButton.getId());
        audioSettingsShortcutButton.setNextFocusDownId(settingsButton.getId());
        settingsButton.setNextFocusUpId(audioSettingsShortcutButton.getId());
        settingsButton.setNextFocusDownId(endpointCard.getId());
        endpointCard.setNextFocusUpId(settingsButton.getId());
        endpointCard.setNextFocusRightId(fullStatusBadge.getId());
        fullStatusBadge.setNextFocusLeftId(endpointCard.getId());
        endpointCard.setNextFocusDownId(fullStatusBadge.getId());
        fullStatusBadge.setNextFocusUpId(endpointCard.getId());
        fullStatusBadge.setNextFocusDownId(pttButton.getId());
        pttButton.setNextFocusUpId(fullStatusBadge.getId());
        pttButton.setNextFocusDownId(playLatestButton.getId());
        playLatestButton.setNextFocusUpId(pttButton.getId());
        playLatestButton.setNextFocusDownId(toggleModeSwitch.getId());
        toggleModeSwitch.setNextFocusUpId(playLatestButton.getId());
        toggleModeSwitch.setNextFocusDownId(toggleModeSwitch.getId());

        mainScreen = root;
        updateMainControls();
    }

    private static final class HistoryIconDrawable extends Drawable {
        static final int CLOCK = 0, PLAY = 1, PAUSE = 2, STOP = 3, BACK = 4, CLOSE = 5, COLLAPSE = 6, LATEST = 7, TODAY = 8;
        private final int icon;
        private final int intrinsicSize;
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        HistoryIconDrawable(int icon) { this(icon, 24); }
        HistoryIconDrawable(int icon, int intrinsicSize) {
            this.icon = icon;
            this.intrinsicSize = intrinsicSize;
        }
        @Override public int getIntrinsicWidth() { return intrinsicSize; }
        @Override public int getIntrinsicHeight() { return intrinsicSize; }
        @Override public void draw(Canvas canvas) {
            Rect bounds = getBounds();
            float side = Math.min(bounds.width(), bounds.height()) * .76f;
            float cx = bounds.exactCenterX(), cy = bounds.exactCenterY(), r = side / 2f;
            paint.setColor(Color.rgb(231, 239, 243));
            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth(Math.max(1.7f, side * .09f));
            paint.setStrokeCap(Paint.Cap.ROUND);
            paint.setStrokeJoin(Paint.Join.ROUND);
            if (icon == CLOCK) {
                canvas.drawCircle(cx, cy, r * .84f, paint);
                canvas.drawLine(cx, cy, cx, cy - r * .48f, paint);
                canvas.drawLine(cx, cy, cx + r * .42f, cy + r * .22f, paint);
            } else if (icon == PLAY) {
                paint.setStyle(Paint.Style.FILL);
                android.graphics.Path path = new android.graphics.Path();
                path.moveTo(cx - r * .55f, cy - r * .75f);
                path.lineTo(cx + r * .72f, cy);
                path.lineTo(cx - r * .55f, cy + r * .75f);
                path.close();
                canvas.drawPath(path, paint);
            } else if (icon == PAUSE) {
                paint.setStyle(Paint.Style.FILL);
                canvas.drawRoundRect(cx - r * .62f, cy - r * .72f, cx - r * .12f, cy + r * .72f, 1, 1, paint);
                canvas.drawRoundRect(cx + r * .12f, cy - r * .72f, cx + r * .62f, cy + r * .72f, 1, 1, paint);
            } else if (icon == STOP) {
                paint.setStyle(Paint.Style.FILL);
                canvas.drawRoundRect(cx - r * .58f, cy - r * .58f, cx + r * .58f, cy + r * .58f, 2, 2, paint);
            } else if (icon == COLLAPSE) {
                canvas.drawLine(cx - r * .62f, cy - r * .25f, cx, cy + r * .38f, paint);
                canvas.drawLine(cx, cy + r * .38f, cx + r * .62f, cy - r * .25f, paint);
                canvas.drawLine(cx - r * .62f, cy - r * .70f, cx, cy - r * .07f, paint);
                canvas.drawLine(cx, cy - r * .07f, cx + r * .62f, cy - r * .70f, paint);
            } else if (icon == LATEST) {
                canvas.drawCircle(cx - r * .18f, cy - r * .18f, r * .48f, paint);
                canvas.drawLine(cx + r * .18f, cy + r * .18f, cx + r * .70f, cy + r * .70f, paint);
                canvas.drawLine(cx - r * .18f, cy - r * .48f, cx - r * .18f, cy + r * .10f, paint);
                canvas.drawLine(cx - r * .18f, cy + r * .10f, cx + r * .13f, cy - r * .10f, paint);
            } else if (icon == TODAY) {
                canvas.drawRoundRect(cx - r * .70f, cy - r * .50f, cx + r * .70f, cy + r * .72f, 2, 2, paint);
                canvas.drawLine(cx - r * .70f, cy - r * .22f, cx + r * .70f, cy - r * .22f, paint);
                canvas.drawLine(cx - r * .35f, cy - r * .72f, cx - r * .35f, cy - r * .42f, paint);
                canvas.drawLine(cx + r * .35f, cy - r * .72f, cx + r * .35f, cy - r * .42f, paint);
                paint.setStyle(Paint.Style.FILL);
                android.graphics.Path todayPath = new android.graphics.Path();
                todayPath.moveTo(cx - r * .22f, cy - r * .02f);
                todayPath.lineTo(cx + r * .36f, cy + r * .25f);
                todayPath.lineTo(cx - r * .22f, cy + r * .52f);
                todayPath.close();
                canvas.drawPath(todayPath, paint);
            } else if (icon == BACK) {
                canvas.drawLine(cx + r * .62f, cy, cx - r * .55f, cy, paint);
                canvas.drawLine(cx - r * .55f, cy, cx - r * .02f, cy - r * .55f, paint);
                canvas.drawLine(cx - r * .55f, cy, cx - r * .02f, cy + r * .55f, paint);
            } else {
                canvas.drawLine(cx - r * .55f, cy - r * .55f, cx + r * .55f, cy + r * .55f, paint);
                canvas.drawLine(cx + r * .55f, cy - r * .55f, cx - r * .55f, cy + r * .55f, paint);
            }
        }
        @Override public void setAlpha(int alpha) { paint.setAlpha(alpha); invalidateSelf(); }
        @Override public void setColorFilter(ColorFilter filter) { paint.setColorFilter(filter); invalidateSelf(); }
        @Override public int getOpacity() { return PixelFormat.TRANSLUCENT; }
    }

    private void addHistoryToolbarButton(LinearLayout header, boolean compact) {
        historyButton = new ImageButton(this);
        historyButton.setId(View.generateViewId());
        historyButton.setImageDrawable(new HistoryIconDrawable(HistoryIconDrawable.CLOCK, dp(24)));
        historyButton.setScaleType(ImageView.ScaleType.CENTER);
        historyButton.setContentDescription(text("history.title"));
        historyButton.setPadding(0, 0, 0, 0);
        historyButton.setBackground(buttonBackground(false));
        makeDpadFocusable(historyButton);
        header.addView(historyButton, new LinearLayout.LayoutParams(dp(compact ? 34 : 38), dp(compact ? 34 : 38)));
        historyButton.setOnClickListener(v -> showHistoryDialog());
        historyButton.setOnFocusChangeListener((v, focus) -> historyButton.setBackground(buttonBackground(focus)));
    }

    private int[] historyBottomActionWidths(boolean compact) {
        float screenWidthDp = getResources().getDisplayMetrics().widthPixels /
                getResources().getDisplayMetrics().density;
        int contentPaddingDp = compact ? 10 : 40;
        int availableWidthDp = Math.max(1, Math.round(screenWidthDp) - contentPaddingDp);
        int gapDp = 6;
        int minimumToggleWidthDp = 180;
        int minimumPlayWidthDp = compact ? 120 : 130;
        if (availableWidthDp >= minimumToggleWidthDp * 2 + gapDp) {
            int halfWidthDp = (availableWidthDp - gapDp) / 2;
            return new int[]{halfWidthDp, availableWidthDp - gapDp - halfWidthDp};
        }
        int playWidthDp = Math.min(minimumPlayWidthDp,
                Math.max(1, availableWidthDp - gapDp - minimumToggleWidthDp));
        int toggleWidthDp = Math.max(1, availableWidthDp - gapDp - playWidthDp);
        return new int[]{playWidthDp, toggleWidthDp};
    }

    private LinearLayout createHistoryBottomActions(View toggleRow, boolean compact) {
        LinearLayout row = new LinearLayout(this);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.TOP);
        int[] actionWidths = historyBottomActionWidths(compact);
        int actionHeightDp = compact ? 44 : 48;
        LinearLayout playColumn = new LinearLayout(this);
        playColumn.setOrientation(LinearLayout.VERTICAL);
        playColumn.setGravity(Gravity.CENTER);
        playLatestButton = createSettingsButton(13, actionHeightDp);
        playLatestButton.setId(View.generateViewId());
        setPlayLatestButtonText(compact && !isRoipMode()
                ? text("history.play_latest_short")
                : text("history.latest"),
                !compact && !isRoipMode());
        playLatestButton.setContentDescription(text("history.latest"));
        playLatestButton.setSingleLine(false);
        playLatestButton.setGravity(Gravity.CENTER);
        playLatestButton.setPadding(dp(2), 0, dp(2), 0);
        playLatestButton.setOnClickListener(v -> {
            VoiceHistoryService.Snapshot snapshot = historyService.snapshot();
            if (snapshot != null && snapshot.playState != VoiceHistoryService.PlaybackState.STOPPED) historyService.stopPlayback();
            else requestHistoryForeground(null, true, false);
            refreshHistoryUi();
        });
        playLatestButton.setLayoutParams(new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(actionHeightDp)));
        playColumn.addView(playLatestButton);
        displayedLatestRecordingTimestamp = Long.MIN_VALUE;
        updateLatestRecordingTime();
        LinearLayout.LayoutParams playParams = new LinearLayout.LayoutParams(
                dp(actionWidths[0]), ViewGroup.LayoutParams.WRAP_CONTENT);
        playParams.rightMargin = dp(6);
        row.addView(playColumn, playParams);
        row.addView(toggleRow, new LinearLayout.LayoutParams(
                dp(actionWidths[1]), dp(actionHeightDp)));
        return row;
    }

    private void showHistoryDialog() {
        if (historyDialog != null && historyDialog.isShowing()) return;
        releasePtt();
        Dialog dialog = new Dialog(this);
        dialog.requestWindowFeature(Window.FEATURE_NO_TITLE);
        historyDialog = dialog;
        boolean compact = isRoipMode();
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setPadding(dp(compact ? 2 : 8), dp(compact ? 1 : 6), dp(compact ? 2 : 8), dp(compact ? 1 : 6));
        root.setBackgroundColor(Color.rgb(9, 15, 22));

        LinearLayout header = new LinearLayout(this);
        header.setGravity(Gravity.CENTER_VERTICAL);
        TextView title = new TextView(this);
        title.setText(text("history.title"));
        title.setTextColor(Color.WHITE);
        title.setTextSize(compact ? 18 : 20);
        title.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
        header.addView(title, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        View dialogBack;
        if (compact) {
            ImageButton back = new ImageButton(this);
            back.setId(View.generateViewId());
            back.setImageDrawable(new HistoryIconDrawable(HistoryIconDrawable.BACK, dp(24)));
            back.setContentDescription(text("settings.back"));
            back.setPadding(dp(6), dp(6), dp(6), dp(6));
            back.setScaleType(android.widget.ImageView.ScaleType.FIT_CENTER);
            back.setBackground(buttonBackground(false));
            back.setOnFocusChangeListener((v, focus) -> back.setBackground(buttonBackground(focus)));
            makeDpadFocusable(back);
            header.addView(back, new LinearLayout.LayoutParams(dp(36), dp(36)));
            back.setOnClickListener(v -> dialog.dismiss());
            dialogBack = back;
        } else {
            Button back = createSettingsButton(13, 42);
            back.setId(View.generateViewId());
            back.setText(text("settings.back"));
            back.setContentDescription(text("settings.back"));
            back.setBackground(buttonBackground(false));
            back.setOnFocusChangeListener((v, focus) -> back.setBackground(buttonBackground(focus)));
            makeDpadFocusable(back);
            header.addView(back, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, dp(42)));
            back.setOnClickListener(v -> dialog.dismiss());
            dialogBack = back;
        }
        root.addView(header, matchWidthWrapHeight());

        historyStateView = new TextView(this);
        historyStateView.setTextColor(Color.rgb(126, 148, 161));
        historyStateView.setTextSize(12);
        historyStateView.setSingleLine(true);
        root.addView(historyStateView, matchWidthWrapHeight());

        LinearLayout toolRow = new LinearLayout(this);
        toolRow.setOrientation(LinearLayout.VERTICAL);
        toolRow.setGravity(Gravity.CENTER_VERTICAL);
        ArrayList<View> controls = new ArrayList<View>();
        int fullTransportControlCount = 0;
        if (compact) {
            HorizontalScrollView horizontal = new HorizontalScrollView(this);
            horizontal.setHorizontalScrollBarEnabled(false);
            horizontal.setFillViewport(false);
            LinearLayout compactTools = new LinearLayout(this);
            compactTools.setGravity(Gravity.CENTER_VERTICAL);
            compactTools.setOrientation(LinearLayout.HORIZONTAL);
            ImageButton playPause = addHistoryIconAction(compactTools, "history.play", HistoryIconDrawable.PLAY, this::toggleHistoryPlayback);
            historyPlayPauseIcon = playPause;
            ImageButton stop = addHistoryIconAction(compactTools, "history.stop", HistoryIconDrawable.STOP, () -> { historyService.stopPlayback(); refreshHistoryUi(); });
            controls.add(playPause); controls.add(stop);
            Spinner speed = createHistorySpeedSpinner(true);
            speed.setBackground(buttonBackground(false));
            compactTools.addView(speed, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, dp(38)));
            controls.add(speed);
            addHistoryIconAction(compactTools, "history.collapse_all_hint", HistoryIconDrawable.COLLAPSE, this::collapseAllHistoryDays);
            addHistoryIconAction(compactTools, "history.play_today_hint", HistoryIconDrawable.TODAY, this::playTodayHistoryEntry);
            addHistoryIconAction(compactTools, "history.jump_latest_hint", HistoryIconDrawable.LATEST, this::playLatestHistoryEntry);
            controls.add(compactTools.getChildAt(compactTools.getChildCount() - 3));
            controls.add(compactTools.getChildAt(compactTools.getChildCount() - 2));
            controls.add(compactTools.getChildAt(compactTools.getChildCount() - 1));
            horizontal.addView(compactTools, new HorizontalScrollView.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, dp(38)));
            toolRow.addView(horizontal, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, dp(38)));
        } else {
            HorizontalScrollView horizontal = new HorizontalScrollView(this);
            horizontal.setHorizontalScrollBarEnabled(false);
            horizontal.setFillViewport(false);
            LinearLayout fullTools = new LinearLayout(this);
            fullTools.setGravity(Gravity.CENTER_VERTICAL);
            fullTools.setOrientation(LinearLayout.HORIZONTAL);
            addHistoryAction(fullTools, "history.play", this::toggleHistoryPlayback);
            historyPlayPauseButton = (Button) fullTools.getChildAt(fullTools.getChildCount() - 1);
            addHistoryAction(fullTools, "history.stop", () -> { historyService.stopPlayback(); refreshHistoryUi(); });
            final Spinner speed = createHistorySpeedSpinner(false);
            fullTools.addView(speed, new LinearLayout.LayoutParams(dp(104), dp(48)));
            fullTransportControlCount = fullTools.getChildCount();
            for (int i = 0; i < fullTransportControlCount; i++) controls.add(fullTools.getChildAt(i));
            horizontal.addView(fullTools, new HorizontalScrollView.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, dp(48)));
            toolRow.addView(horizontal, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, dp(48)));

            LinearLayout fullHistoryActions = new LinearLayout(this);
            fullHistoryActions.setOrientation(LinearLayout.HORIZONTAL);
            fullHistoryActions.setGravity(Gravity.CENTER_VERTICAL);
            Button collapseDays = createFullHistoryAction("history.collapse_all", this::collapseAllHistoryDays);
            Button today = createFullHistoryAction("history.play_today", this::playTodayHistoryEntry);
            Button latest = createFullHistoryAction("history.jump_latest", this::playLatestHistoryEntry);
            fullHistoryActions.addView(collapseDays, new LinearLayout.LayoutParams(0,
                    ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
            fullHistoryActions.addView(today, new LinearLayout.LayoutParams(0,
                    ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
            fullHistoryActions.addView(latest, new LinearLayout.LayoutParams(0,
                    ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
            toolRow.addView(fullHistoryActions, new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
            controls.add(collapseDays);
            controls.add(today);
            controls.add(latest);
        }
        root.addView(toolRow, matchWidthWrapHeight());

        int historyListTheme = getResources().getIdentifier("HistoryListTheme", "style", getPackageName());
        historyListView = new ListView(new ContextThemeWrapper(this, historyListTheme));
        historyListView.setId(View.generateViewId());
        historyListView.setChoiceMode(ListView.CHOICE_MODE_SINGLE);
        // Compact (POC) only: draw the D-pad selector above the rows so the cursor stays
        // visible over opaque day-header backgrounds. Full mode keeps the platform default.
        historyListView.setDrawSelectorOnTop(compact);
        historyListView.setVerticalScrollBarEnabled(!compact);
        historyListView.setScrollBarStyle(View.SCROLLBARS_INSIDE_INSET);
        historyListView.setScrollbarFadingEnabled(false);
        historyListView.setScrollBarDefaultDelayBeforeFade(0);
        historyListView.setScrollBarFadeDuration(0);
        historyListView.setCacheColorHint(Color.rgb(9, 15, 22));
        ArrayList<String> labels = new ArrayList<String>();
        ArrayAdapter<String> adapter = new ArrayAdapter<String>(this, android.R.layout.simple_list_item_activated_1, labels) {
            @Override public View getView(int position, View convertView, ViewGroup parent) {
                TextView row = (TextView) super.getView(position, convertView, parent);
                row.setTextColor(Color.rgb(231, 239, 243));
                row.setTextSize(compact ? 15 : 14);
                row.setPadding(dp(6), dp(compact ? 2 : 8), dp(6), dp(compact ? 2 : 8));
                row.setMinHeight(dp(compact ? 36 : 52));
                HistoryDayGroups.Row item = position < historyRows.size() ? historyRows.get(position) : null;
                if (item == null) return row;
                if (item.isHeader()) {
                    row.setText((item.expanded ? "▾ " : "▸ ") + item.day + " (" + item.dayCount + ")  " + HistoryDuration.formatDayDuration(item.dayDurationMs));
                    row.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
                    row.setBackgroundColor(Color.rgb(19, 31, 39));
                } else {
                    VoiceHistoryStore.Turn turn = item.turn;
                    row.setText(HistoryUiSupport.formatTurn(turn.callsign, turn.timestamp, turn.duration, turn.direction));
                    boolean selected = turn.id.equals(selectedHistoryId);
                    boolean playing = turn.id.equals(historyCurrentId);
                    row.setTypeface(Typeface.DEFAULT, Typeface.NORMAL);
                    row.setBackgroundColor(selected ? Color.rgb(34, 56, 66) : Color.TRANSPARENT);
                    if (playing) row.setTextColor(Color.rgb(89, 226, 153));
                }
                return row;
            }
        };
        historyListView.setAdapter(adapter);
        historyListView.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            @Override public void onItemSelected(AdapterView<?> parent, View view, int position, long id) {
                if (ignoreHistorySelectionPosition == position) { ignoreHistorySelectionPosition = -1; return; }
                if (!historyProgrammaticSelection && position >= 0 && position < historyRows.size() && !historyRows.get(position).isHeader()) {
                    selectHistoryPosition(shownHistoryEntries.indexOf(historyRows.get(position).turn));
                }
            }
            @Override public void onNothingSelected(AdapterView<?> parent) { }
        });
        final long[] lastTap = {0};
        final String[] lastTapId = {null};
        historyListView.setOnKeyListener((view, keyCode, event) -> {
            if (keyCode != KeyEvent.KEYCODE_DPAD_LEFT && keyCode != KeyEvent.KEYCODE_DPAD_RIGHT) return false;
            if (event.getAction() == KeyEvent.ACTION_DOWN && event.getRepeatCount() == 0 && !controls.isEmpty()) {
                controls.get(0).requestFocus();
            }
            return event.getAction() == KeyEvent.ACTION_DOWN || event.getAction() == KeyEvent.ACTION_UP;
        });
        historyListView.setOnItemClickListener((parent, view, position, id) -> {
            if (position < 0 || position >= historyRows.size()) return;
            HistoryDayGroups.Row item = historyRows.get(position);
            if (item.isHeader()) {
                lastTap[0] = 0;
                lastTapId[0] = null;
                if (item.expanded) expandedHistoryDays.remove(item.day); else expandedHistoryDays.add(item.day);
                rebuildHistoryRows();
                return;
            }
            int entryPosition = shownHistoryEntries.indexOf(item.turn);
            selectHistoryPosition(entryPosition);
            long now = SystemClock.uptimeMillis();
            if (item.turn.id.equals(lastTapId[0]) && now - lastTap[0] < 450) playSelectedHistory();
            lastTapId[0] = item.turn.id;
            lastTap[0] = now;
        });
        root.addView(historyListView, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1));
        if (!controls.isEmpty()) {
            int first = controls.get(0).getId();
            for (int i = 0; i < controls.size(); i++) {
                View control = controls.get(i);
                if (!compact && i < fullTransportControlCount) {
                    int actionIndex = fullTransportControlCount + (i < 2 ? 0 : 1);
                    control.setNextFocusDownId(controls.get(actionIndex).getId());
                } else {
                    control.setNextFocusDownId(historyListView.getId());
                }
                if (!compact && i == fullTransportControlCount) {
                    control.setNextFocusUpId(controls.get(0).getId());
                } else if (!compact && i == fullTransportControlCount + 1) {
                    control.setNextFocusUpId(controls.get(Math.min(3, fullTransportControlCount - 1)).getId());
                }
                if (!compact && i < fullTransportControlCount) {
                    control.setNextFocusLeftId(i == 0 ? control.getId() : controls.get(i - 1).getId());
                    control.setNextFocusRightId(i + 1 == fullTransportControlCount
                            ? control.getId() : controls.get(i + 1).getId());
                } else if (!compact) {
                    int actionIndex = i - fullTransportControlCount;
                    control.setNextFocusLeftId(actionIndex == 0 ? control.getId() : controls.get(i - 1).getId());
                    control.setNextFocusRightId(controls.get(HistoryDialogPolicy.actionRightIndex(i, controls.size())).getId());
                } else {
                    control.setNextFocusLeftId(i == 0 ? control.getId() : controls.get(i - 1).getId());
                    control.setNextFocusRightId(i + 1 == controls.size() ? control.getId() : controls.get(i + 1).getId());
                }
                control.setOnFocusChangeListener((v, focused) -> {
                    if (v instanceof Button || v instanceof ImageButton || (compact && v instanceof Spinner))
                        v.setBackground(buttonBackground(focused));
                    if (focused) v.requestRectangleOnScreen(new Rect(0, 0, v.getWidth(), v.getHeight()));
                });
            }
            historyListView.setNextFocusUpId(!compact && controls.size() > fullTransportControlCount
                    ? controls.get(fullTransportControlCount).getId() : first);
            historyListView.setNextFocusDownId(historyListView.getId());
            dialogBack.setNextFocusDownId(first);
            dialogBack.setNextFocusUpId(dialogBack.getId());
        }

        dialog.setContentView(root);
        dialog.setOnKeyListener((d, keyCode, event) -> {
            if ((keyCode == KeyEvent.KEYCODE_ESCAPE || keyCode == KeyEvent.KEYCODE_BACK) && event.getAction() == KeyEvent.ACTION_UP) {
                dialog.dismiss(); return true;
            }
            return false;
        });
        dialog.setOnDismissListener(d -> {
            VoiceHistoryService currentHistory = historyService;
            if (currentHistory != null && !isFinishing() && !isDestroyed()) currentHistory.stopPlayback();
            uiHandler.removeCallbacks(historyUiRefresh);
            historyDialog = null; historyListView = null; historyStateView = null;
            shownHistoryEntries = java.util.Collections.emptyList(); historyRows.clear(); expandedHistoryDays.clear(); latestHistoryDay = null; lastFollowedHistoryId = null; historyCurrentId = null; displayedHistoryStateText = null;
        });
        dialog.show();
        if (dialog.getWindow() != null) {
            dialog.getWindow().setBackgroundDrawableResource(android.R.color.transparent);
            dialog.getWindow().getDecorView().setPadding(0, 0, 0, 0);
            dialog.getWindow().setLayout(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT);
        }
        refreshHistoryUi();
        uiHandler.removeCallbacks(historyUiRefresh);
        uiHandler.post(historyUiRefresh);
    }

    private ImageButton addHistoryIconAction(LinearLayout row, String key, int icon, Runnable action) {
        ImageButton button = new ImageButton(this);
        button.setId(View.generateViewId());
        button.setImageDrawable(new HistoryIconDrawable(icon));
        button.setContentDescription(text(key));
        button.setBackground(buttonBackground(false));
        button.setPadding(dp(6), dp(6), dp(6), dp(6));
        button.setScaleType(android.widget.ImageView.ScaleType.FIT_CENTER);
        makeDpadFocusable(button);
        row.addView(button, new LinearLayout.LayoutParams(dp(36), dp(36)));
        button.setOnClickListener(v -> action.run());
        return button;
    }

    private Button createFullHistoryAction(String key, Runnable action) {
        Button button = createSettingsButton(12, 42);
        button.setId(View.generateViewId());
        button.setText(text(key));
        button.setContentDescription(text(key));
        makeDpadFocusable(button);
        button.setSingleLine(false);
        button.setMaxLines(2);
        button.setMinWidth(0);
        button.setGravity(Gravity.CENTER);
        button.setPadding(dp(4), button.getPaddingTop(), dp(4), button.getPaddingBottom());
        button.setOnClickListener(v -> action.run());
        return button;
    }

    private void addHistoryAction(LinearLayout row, String key, Runnable action) {
        Button button = createSettingsButton(12, 42);
        button.setId(View.generateViewId());
        button.setText(text(key));
        button.setContentDescription(text(key));
        makeDpadFocusable(button);
        button.setSingleLine(true);
        button.setMinWidth(dp(88));
        button.setPadding(dp(10), button.getPaddingTop(), dp(10), button.getPaddingBottom());
        row.addView(button, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, dp(42)));
        button.setOnClickListener(v -> action.run());
    }

    private Spinner createHistorySpeedSpinner(boolean compact) {
        Spinner speed = new Spinner(this, compact ? Spinner.MODE_DIALOG : Spinner.MODE_DROPDOWN);
        speed.setId(View.generateViewId());
        String[] labels = {"0.75x", "1x", "1.5x", "2x"};
        int[] values = {75, 100, 150, 200};
        ArrayAdapter<String> adapter = new ArrayAdapter<String>(this, android.R.layout.simple_spinner_item, labels) {
            @Override public View getView(int position, View convertView, ViewGroup parent) {
                TextView item = (TextView) super.getView(position, convertView, parent);
                item.setTextColor(Color.WHITE); item.setTextSize(compact ? 15 : 14); item.setGravity(Gravity.CENTER);
                return item;
            }
            @Override public View getDropDownView(int position, View convertView, ViewGroup parent) {
                TextView item = (TextView) super.getDropDownView(position, convertView, parent);
                item.setTextColor(Color.BLACK); item.setTextSize(compact ? 15 : 14);
                item.setMinHeight(dp(compact ? 56 : 44));
                item.setLayoutParams(new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                        ViewGroup.LayoutParams.WRAP_CONTENT));
                return item;
            }
        };
        adapter.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);
        speed.setAdapter(adapter);
        for (int i = 0; i < values.length; i++) if (values[i] == preferences.getHistoryPlaybackSpeedPercent()) speed.setSelection(i);
        speed.setContentDescription(text("history.speed"));
        makeDpadFocusable(speed);
        speed.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            @Override public void onNothingSelected(AdapterView<?> parent) { }
            @Override public void onItemSelected(AdapterView<?> parent, View view, int position, long id) { historyService.setPlaybackSpeed(values[position]); }
        });
        return speed;
    }

    private void selectHistoryPosition(int position) {
        if (position < 0 || position >= shownHistoryEntries.size()) return;
        selectedHistoryPosition = position;
        selectedHistoryId = shownHistoryEntries.get(position).id;
        if (historyListView != null) {
            int row = HistoryDayGroups.rowForId(historyRows, selectedHistoryId);
            if (row >= 0) historyListView.setItemChecked(row, true);
            historyListView.invalidateViews();
        }
    }

    private void requestHistoryForeground(String entryId, boolean latest, boolean resume) {
        RadioSessionService.requestHistoryPlayback(getApplicationContext(), entryId, latest, resume);
    }

    private void playSelectedHistory() {
        VoiceHistoryService.Snapshot snapshot = historyService.snapshot();
        if (snapshot == null) return;
        HistoryDialogPolicy.PlayDecision decision = HistoryDialogPolicy.playDecision(
                historyCurrentId, snapshot.currentId, selectedHistoryId, snapshot.playState.name());
        selectedHistoryId = decision.selectedId;
        selectedHistoryPosition = findHistoryPosition(selectedHistoryId);
        if (decision.action == HistoryDialogPolicy.PlayAction.RESUME) requestHistoryForeground(null, false, true);
        else if (decision.action == HistoryDialogPolicy.PlayAction.PLAY) requestHistoryForeground(selectedHistoryId, false, false);
        refreshHistoryUi();
    }

    private final Runnable historyUiRefresh = new Runnable() {
        @Override public void run() {
            if (!activityResumed || historyService == null || historyDialog == null || !historyDialog.isShowing()) return;
            refreshHistoryUi();
            uiHandler.postDelayed(this, 125);
        }
    };

    private void refreshHistoryUi() {
        if (historyService == null || historyDialog == null || historyListView == null) return;
        VoiceHistoryService.Snapshot snapshot = historyService.snapshot();
        if (snapshot == null) return;
        @SuppressWarnings("unchecked") ArrayAdapter<String> adapter = (ArrayAdapter<String>) historyListView.getAdapter();
        boolean rowsChanged = snapshot.entries != shownHistoryEntries;
        if (rowsChanged) {
            int firstPosition = historyListView.getFirstVisiblePosition();
            int firstTop = historyListView.getChildCount() > 0 ? historyListView.getChildAt(0).getTop() : 0;
            String firstVisibleId = firstPosition >= 0 && firstPosition < historyRows.size() && !historyRows.get(firstPosition).isHeader()
                    ? historyRows.get(firstPosition).turn.id : null;
            shownHistoryEntries = snapshot.entries;
            String newestDay = shownHistoryEntries.isEmpty() ? null :
                    HistoryDayGroups.dayForId(shownHistoryEntries, shownHistoryEntries.get(shownHistoryEntries.size() - 1).id);
            if (newestDay != null && !newestDay.equals(latestHistoryDay)) expandedHistoryDays.add(newestDay);
            latestHistoryDay = newestDay;
            historyRows = new ArrayList<HistoryDayGroups.Row>(HistoryDayGroups.flatten(shownHistoryEntries, expandedHistoryDays));
            ArrayList<String> labels = new ArrayList<String>();
            for (int i=0; i<historyRows.size(); i++) labels.add("");
            adapter.clear(); adapter.addAll(labels);
            if (selectedHistoryId != null && findHistoryPosition(selectedHistoryId) < 0) selectedHistoryId = null;
            selectedHistoryPosition = findHistoryPosition(selectedHistoryId);
            historyProgrammaticSelection = true;
            int selectedRow = HistoryDayGroups.rowForId(historyRows, selectedHistoryId);
            if (selectedRow >= 0) historyListView.setItemChecked(selectedRow, true);
            int restore = HistoryDayGroups.rowForId(historyRows, firstVisibleId);
            if (restore >= 0) { ignoreHistorySelectionPosition = restore; historyListView.setSelectionFromTop(restore, firstTop); }
            historyProgrammaticSelection = false;
        }
        if (HistoryDialogPolicy.shouldFollow(snapshot.currentId, lastFollowedHistoryId)) {
            String selectionAfterAdvance = HistoryDialogPolicy.selectionAfterPlaybackChange(
                    historyCurrentId, snapshot.currentId, selectedHistoryId);
            if (!java.util.Objects.equals(selectionAfterAdvance, selectedHistoryId)) {
                selectedHistoryId = selectionAfterAdvance;
                selectedHistoryPosition = findHistoryPosition(selectedHistoryId);
            }
            int current = findHistoryPosition(snapshot.currentId);
            if (current >= 0) {
                if (HistoryDayGroups.shouldOpenForPlaybackChange(shownHistoryEntries, historyCurrentId, snapshot.currentId) &&
                        HistoryDayGroups.openDayForId(shownHistoryEntries, expandedHistoryDays, snapshot.currentId)) rebuildHistoryRows();
                int currentRow = HistoryDayGroups.rowForId(historyRows, snapshot.currentId);
                if (currentRow >= 0) {
                    historyProgrammaticSelection = true;
                    ignoreHistorySelectionPosition = currentRow;
                    historyListView.setSelection(currentRow);
                    historyProgrammaticSelection = false;
                }
            }
            lastFollowedHistoryId = snapshot.currentId;
        }
        boolean currentChanged = !java.util.Objects.equals(historyCurrentId, snapshot.currentId);
        historyCurrentId = snapshot.currentId;
        if (rowsChanged || currentChanged) historyListView.invalidateViews();
        String stateText = HistoryUiSupport.formatBytes(snapshot.usedBytes) + " / " +
                HistoryUiSupport.formatBytes(snapshot.limitBytes) +
                (snapshot.error.isEmpty() ? "" : "  " + snapshot.error);
        if (!stateText.equals(displayedHistoryStateText)) {
            displayedHistoryStateText = stateText;
            historyStateView.setText(stateText);
        }

        boolean historyPlaying = snapshot.playState == VoiceHistoryService.PlaybackState.PLAYING;
        if (historyPlayPauseIcon != null) {
            historyPlayPauseIcon.setImageDrawable(new HistoryIconDrawable(historyPlaying ? HistoryIconDrawable.PAUSE : HistoryIconDrawable.PLAY));
            historyPlayPauseIcon.setContentDescription(text(historyPlaying ? "history.pause" : "history.play"));
        }
        if (historyPlayPauseButton != null) {
            historyPlayPauseButton.setText(text(historyPlaying ? "history.pause" : "history.play"));
            historyPlayPauseButton.setContentDescription(text(historyPlaying ? "history.pause" : "history.play"));
        }

        if (playLatestButton != null) {
            boolean playing = snapshot.playState != VoiceHistoryService.PlaybackState.STOPPED;
            setPlayLatestButtonText(playing ? text("history.stop") :
                    text("history.latest"),
                    !playing && !isRoipMode());
            playLatestButton.setContentDescription(text(playing ? "history.stop" : "history.latest"));
            updateLatestRecordingTime();
        }
    }

    private void updateLatestRecordingTime() {
        Button button = playLatestButton;
        if (button == null) return;
        VoiceHistoryService service = historyService;
        VoiceHistoryService.Snapshot snapshot = service == null ? null : service.snapshot();
        long timestamp = snapshot == null || snapshot.entries.isEmpty() ? 0L :
                snapshot.entries.get(snapshot.entries.size() - 1).timestamp;
        if (timestamp != displayedLatestRecordingTimestamp) {
            displayedLatestRecordingTimestamp = timestamp;
            latestRecordingTimeText = HistoryUiSupport.formatLatestTime(timestamp);
            setPlayLatestButtonText(button.getText().toString().split("\\n", 2)[0],
                    !isRoipMode());
        }
    }

    private void setPlayLatestButtonText(String label, boolean fitFullLabel) {
        Button button = playLatestButton;
        if (button == null) return;
        String combined = label + "\n" + latestRecordingTimeText;
        SpannableString styled = new SpannableString(combined);
        int separator = label.length();
        styled.setSpan(new AbsoluteSizeSpan(Math.round(12f * getResources()
                        .getDisplayMetrics().scaledDensity)), separator + 1, combined.length(),
                Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        styled.setSpan(new ForegroundColorSpan(Color.rgb(126, 148, 161)), separator + 1,
                combined.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        button.setText(styled);
        float targetScale = 1f;
        if (fitFullLabel) {
            Paint naturalPaint = new Paint(button.getPaint());
            naturalPaint.setTextScaleX(1f);
            float naturalWidth = naturalPaint.measureText(label);
            int buttonWidth = button.getWidth();
            if (buttonWidth <= 0) {
                buttonWidth = dp(historyBottomActionWidths(isRoipMode())[0]);
            }
            float availableWidth = buttonWidth - button.getPaddingLeft() -
                    button.getPaddingRight();
            if (naturalWidth > availableWidth && naturalWidth > 0f) {
                targetScale = availableWidth / naturalWidth;
            }
        }
        if (Math.abs(button.getTextScaleX() - targetScale) > 0.001f) {
            button.setTextScaleX(targetScale);
        }
    }

    private int findHistoryPosition(String id) {
        if (id == null) return -1;
        for (int i = 0; i < shownHistoryEntries.size(); i++) if (id.equals(shownHistoryEntries.get(i).id)) return i;
        return -1;
    }

    private void collapseAllHistoryDays() {
        if (expandedHistoryDays.isEmpty()) return;
        expandedHistoryDays.clear();
        rebuildHistoryRows();
    }

    private void playLatestHistoryEntry() {
        if (shownHistoryEntries.isEmpty()) return;
        VoiceHistoryStore.Turn latest = shownHistoryEntries.get(shownHistoryEntries.size() - 1);
        String day = HistoryDayGroups.dayForId(shownHistoryEntries, latest.id);
        expandedHistoryDays.clear();
        if (day != null) expandedHistoryDays.add(day);
        selectedHistoryId = latest.id;
        selectedHistoryPosition = shownHistoryEntries.size() - 1;
        rebuildHistoryRows();
        int row = HistoryDayGroups.rowForId(historyRows, latest.id);
        if (row >= 0) historyListView.setSelection(row);
        requestHistoryForeground(latest.id, false, false);
        refreshHistoryUi();
    }

    private void toggleHistoryPlayback() {
        VoiceHistoryService.Snapshot snapshot = historyService == null ? null : historyService.snapshot();
        if (snapshot != null && snapshot.playState == VoiceHistoryService.PlaybackState.PLAYING) {
            historyService.pause();
            refreshHistoryUi();
        } else {
            playSelectedHistory();
        }
    }

    private void playTodayHistoryEntry() {
        if (shownHistoryEntries.isEmpty()) return;
        java.util.Calendar midnight = java.util.Calendar.getInstance();
        midnight.set(java.util.Calendar.HOUR_OF_DAY, 0);
        midnight.set(java.util.Calendar.MINUTE, 0);
        midnight.set(java.util.Calendar.SECOND, 0);
        midnight.set(java.util.Calendar.MILLISECOND, 0);
        long todayStart = midnight.getTimeInMillis();
        VoiceHistoryStore.Turn earliest = null;
        for (VoiceHistoryStore.Turn turn : shownHistoryEntries) {
            if (turn.timestamp >= todayStart) { earliest = turn; break; }
        }
        if (earliest == null) return;
        String today = new java.text.SimpleDateFormat("yyyy-MM-dd", java.util.Locale.ROOT).format(new java.util.Date());
        expandedHistoryDays.clear();
        expandedHistoryDays.add(today);
        selectedHistoryId = earliest.id;
        selectedHistoryPosition = findHistoryPosition(earliest.id);
        rebuildHistoryRows();
        int row = HistoryDayGroups.rowForId(historyRows, earliest.id);
        if (row >= 0) historyListView.setSelection(row);
        requestHistoryForeground(earliest.id, false, false);
        refreshHistoryUi();
    }

    private void rebuildHistoryRows() {
        if (historyListView == null) return;
        historyRows = new ArrayList<HistoryDayGroups.Row>(HistoryDayGroups.flatten(shownHistoryEntries, expandedHistoryDays));
        @SuppressWarnings("unchecked") ArrayAdapter<String> adapter = (ArrayAdapter<String>) historyListView.getAdapter();
        ArrayList<String> labels = new ArrayList<String>();
        for (int i=0; i<historyRows.size(); i++) labels.add("");
        historyProgrammaticSelection = true;
        adapter.clear(); adapter.addAll(labels);
        int selectedRow = HistoryDayGroups.rowForId(historyRows, selectedHistoryId);
        if (selectedRow >= 0) historyListView.setItemChecked(selectedRow, true);
        historyProgrammaticSelection = false;
        historyListView.invalidateViews();
    }

    private VuMeterView createVuMeterView(boolean compact) {
        VuMeterView view = new VuMeterView(compact);
        view.setContentDescription("RX/TX dBFS");
        return view;
    }

    private void updateVuMeter() {
        VuMeterView view = vuMeterView;
        if (view == null || !view.isShown()) return;
        V1RxClient client=rxClient;boolean connected=client!=null&&client.isConnected();boolean tx=connected&&client.isTransmitting();boolean rx=connected&&client.isRxSourceActive();long epoch=client==null?-1:client.getMeterEpoch();if(epoch!=lastMeterEpoch){meterPresentation.onRxStart();lastMeterEpoch=epoch;}if(tx!=lastMeterTransmitting){meterPresentation.reset();lastMeterTransmitting=tx;}PcmMeterSnapshot snap=tx?client.getTxMeterSnapshot():(rx?client.getRxMeterSnapshot():PcmMeterSnapshot.SILENT);meterFrame=meterPresentation.update(snap,tx||rx,tx,SystemClock.elapsedRealtime());view.setMeter(snap,meterFrame);
    }

    private final class VuMeterView extends View {
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final boolean compact;
        private PcmMeterSnapshot rx = PcmMeterSnapshot.SILENT;
        private PcmMeterSnapshot tx = PcmMeterSnapshot.SILENT;
        private boolean rxActive;
        private boolean txActive;
        private MeterPresentation.Frame frame;

        VuMeterView(boolean compact) {
            super(MainActivity.this);
            this.compact = compact;
            setWillNotDraw(false);
        }

        void setMeter(PcmMeterSnapshot value,MeterPresentation.Frame frame){this.rx=value;this.frame=frame;invalidate();}

        @Override protected void onDraw(Canvas canvas) {
            super.onDraw(canvas);
            PcmMeterSnapshot selected=rx;MeterPresentation.Frame f=frame;if(f==null)f=meterPresentation.update(selected,false,false,SystemClock.elapsedRealtime());drawMeterRow(canvas,text(f.transmitting?"main.meter_tx":"main.meter_rx"),selected,f,0,getHeight());
        }

        private void drawMeterRow(Canvas canvas,String label,PcmMeterSnapshot meter,MeterPresentation.Frame frame,int top,int rowHeight) {
            boolean active=frame.active;
            float density = getResources().getDisplayMetrics().density;
            float left = dp(25);
            float right = getWidth() - dp(4);
            float scaledDensity = getResources().getDisplayMetrics().scaledDensity;
            paint.setTextSize((compact ? 14 : 10) * scaledDensity);
            Paint.FontMetrics fontMetrics = paint.getFontMetrics();
            float textHeight = fontMetrics.descent - fontMetrics.ascent;
            float textBaseline = top + Math.max(dp(1),
                    (rowHeight - textHeight - dp(compact ? 7 : 8)) / 2f) - fontMetrics.ascent;
            paint.setColor(Color.rgb(195, 211, 219));
            String values = active ? formatDb(meter) : "—";
            canvas.drawText(label + " " + values +
                    (active && meter.clipped() ? " " + text("main.meter_clip") : ""),
                    dp(2), textBaseline, paint);

            float barTop = Math.max(textBaseline + fontMetrics.descent + dp(1),
                    top + dp(compact ? 14 : 16));
            float barBottom = Math.min(top + rowHeight - dp(2), barTop + dp(5));
            paint.setColor(Color.rgb(43, 59, 68));
            canvas.drawRect(left, barTop, right, barBottom, paint);
            if (!active) return;

            int count=MeterPresentation.SEGMENT_COUNT;float gap=dp(2),width=(right-left-gap*(count-1))/count;int filled=(int)Math.ceil(MeterPresentation.fillPercent(frame.rmsDbfs)*count/100.0);for(int i=0;i<count;i++){int band=MeterPresentation.colorBand(i);paint.setColor(i<filled?(band==0?Color.rgb(89,226,153):band==1?Color.rgb(255,190,87):Color.rgb(255,75,75)):Color.rgb(43,59,68));float x=left+i*(width+gap);canvas.drawRect(x,barTop,x+width,barBottom,paint);}float peakX=left+(right-left)*(float)(MeterPresentation.fillPercent(frame.peakDbfs)/100.0);paint.setColor(Color.BLACK);canvas.drawRect(peakX-dp(3),barTop-dp(1),peakX+dp(3),barBottom+dp(1),paint);paint.setColor(frame.clipped?Color.RED:Color.WHITE);canvas.drawRect(peakX-dp(2),barTop-dp(1),peakX+dp(2),barBottom+dp(1),paint);
        }

        private String formatDb(PcmMeterSnapshot meter) {
            String rms = Double.isInfinite(meter.rmsDbfs()) ? "-∞" :
                    String.format(Locale.ROOT, "%.0f", meter.rmsDbfs());
            String peak = Double.isInfinite(meter.peakDbfs()) ? "-∞" :
                    String.format(Locale.ROOT, "%.0f", meter.peakDbfs());
            return rms + "/" + peak + " dBFS";
        }
    }

    private final class PixelTextView extends TextView {
        private final Paint pixelPaint = new Paint();
        private float pixelScaleDp = 1f;

        PixelTextView() {
            super(MainActivity.this);
            setIncludeFontPadding(false);
            pixelPaint.setStyle(Paint.Style.FILL);
            pixelPaint.setAntiAlias(false);
        }

        void setPixelScaleDp(float scaleDp) {
            pixelScaleDp = scaleDp;
            invalidate();
        }

        @Override
        protected void onDraw(Canvas canvas) {
            drawPixelText(canvas, this, getText(), pixelPaint,
                    new float[]{pixelScaleDp}, dp(2));
        }
    }

    private final class PixelTextButton extends Button {
        private final Paint pixelPaint = new Paint();
        private float[] pixelScalesDp = new float[]{4f, 2f};
        private float lineGapDp = 29f;

        PixelTextButton() {
            super(MainActivity.this);
            setIncludeFontPadding(false);
            setMaxLines(2);
            pixelPaint.setStyle(Paint.Style.FILL);
            pixelPaint.setAntiAlias(false);
        }

        void setPixelTextLayout(float firstScaleDp, float secondScaleDp,
                                float gapDp) {
            pixelScalesDp = new float[]{firstScaleDp, secondScaleDp};
            lineGapDp = gapDp;
            invalidate();
        }

        @Override
        protected void onDraw(Canvas canvas) {
            drawPixelText(canvas, this, getText(), pixelPaint,
                    pixelScalesDp, Math.round(lineGapDp *
                            getResources().getDisplayMetrics().density));
        }
    }

    private void drawPixelText(Canvas canvas, View view, CharSequence text,
                               Paint paint, float[] scalesDp, int lineGapPx) {
        if (text == null || text.length() == 0) {
            return;
        }
        String[] lines = text.toString().toUpperCase(Locale.US).split("\\n", -1);
        float density = getResources().getDisplayMetrics().density;
        float[] scales = new float[lines.length];
        float[] lineHeights = new float[lines.length];
        float blockHeight = 0;
        for (int i = 0; i < lines.length; i++) {
            float scaleDp = scalesDp[Math.min(i, scalesDp.length - 1)];
            scales[i] = Math.max(1f, scaleDp * density);
            lineHeights[i] = 7f * scales[i];
            blockHeight += lineHeights[i];
            if (i > 0) {
                blockHeight += lineGapPx;
            }
        }

        int gravity = view instanceof TextView
                ? ((TextView) view).getGravity() : Gravity.LEFT | Gravity.TOP;
        float availableTop = view.getPaddingTop();
        float availableBottom = view.getHeight() - view.getPaddingBottom();
        float y = availableTop;
        if ((gravity & Gravity.VERTICAL_GRAVITY_MASK) == Gravity.CENTER_VERTICAL) {
            y = availableTop + (availableBottom - availableTop - blockHeight) / 2f;
        } else if ((gravity & Gravity.VERTICAL_GRAVITY_MASK) == Gravity.BOTTOM) {
            y = availableBottom - blockHeight;
        }

        paint.setColor(view instanceof TextView
                ? ((TextView) view).getCurrentTextColor() : Color.WHITE);
        for (int i = 0; i < lines.length; i++) {
            float scale = scales[i];
            float availableLeft = view.getPaddingLeft();
            float availableRight = view.getWidth() - view.getPaddingRight();
            float availableWidth = Math.max(0, availableRight - availableLeft);
            int maxCharacters = Math.max(0,
                    (int) ((availableWidth + scale) / (6f * scale)));
            String line = fitPixelLine(lines[i], maxCharacters,
                    view instanceof TextView &&
                            ((TextView) view).getEllipsize() == TextUtils.TruncateAt.END);
            float lineWidth = line.isEmpty() ? 0
                    : line.length() * 6f * scale - scale;
            float x = availableLeft;
            int horizontalGravity = gravity & Gravity.HORIZONTAL_GRAVITY_MASK;
            if (horizontalGravity == Gravity.CENTER_HORIZONTAL) {
                x = availableLeft + (availableWidth - lineWidth) / 2f;
            } else if (horizontalGravity == Gravity.RIGHT) {
                x = availableRight - lineWidth;
            }
            drawPixelGlyphLine(canvas, line, x, y, scale, paint);
            y += lineHeights[i] + lineGapPx;
        }
    }

    private String fitPixelLine(String line, int maxCharacters, boolean ellipsize) {
        if (line.length() <= maxCharacters) {
            return line;
        }
        if (maxCharacters <= 0) {
            return "";
        }
        if (ellipsize && maxCharacters > 3) {
            return line.substring(0, maxCharacters - 3) + "...";
        }
        return line.substring(0, maxCharacters);
    }

    private void drawPixelGlyphLine(Canvas canvas, String text, float x, float y,
                                    float scale, Paint paint) {
        float cursorX = x;
        for (int index = 0; index < text.length(); index++) {
            int[] glyph = pixelGlyphRows(text.charAt(index));
            for (int row = 0; row < 7; row++) {
                int column = 0;
                while (column < 5) {
                    boolean lit = (glyph[row] & (1 << (4 - column))) != 0;
                    if (!lit) {
                        column++;
                        continue;
                    }
                    int runStart = column;
                    do {
                        column++;
                    } while (column < 5 &&
                            (glyph[row] & (1 << (4 - column))) != 0);
                    canvas.drawRect(cursorX + runStart * scale, y + row * scale,
                            cursorX + column * scale, y + (row + 1) * scale, paint);
                }
            }
            cursorX += 6f * scale;
        }
    }

    private int[] pixelGlyphRows(char input) {
        switch (Character.toUpperCase(input)) {
            case 'A': return new int[]{14, 17, 17, 31, 17, 17, 17};
            case 'Ä': return new int[]{10, 14, 17, 17, 31, 17, 17};
            case 'Å': return new int[]{4, 10, 14, 17, 31, 17, 17};
            case 'B': return new int[]{30, 17, 17, 30, 17, 17, 30};
            case 'C': return new int[]{14, 17, 16, 16, 16, 17, 14};
            case 'D': return new int[]{30, 17, 17, 17, 17, 17, 30};
            case 'E': return new int[]{31, 16, 16, 30, 16, 16, 31};
            case 'F': return new int[]{31, 16, 16, 30, 16, 16, 16};
            case 'G': return new int[]{14, 17, 16, 23, 17, 17, 15};
            case 'H': return new int[]{17, 17, 17, 31, 17, 17, 17};
            case 'I': return new int[]{14, 4, 4, 4, 4, 4, 14};
            case 'J': return new int[]{7, 2, 2, 2, 2, 18, 12};
            case 'K': return new int[]{17, 18, 20, 24, 20, 18, 17};
            case 'L': return new int[]{16, 16, 16, 16, 16, 16, 31};
            case 'M': return new int[]{17, 27, 21, 21, 17, 17, 17};
            case 'N': return new int[]{17, 25, 25, 21, 19, 19, 17};
            case 'O': return new int[]{14, 17, 17, 17, 17, 17, 14};
            case 'Ö': return new int[]{10, 14, 17, 17, 17, 17, 14};
            case 'P': return new int[]{30, 17, 17, 30, 16, 16, 16};
            case 'Q': return new int[]{14, 17, 17, 17, 21, 18, 13};
            case 'R': return new int[]{30, 17, 17, 30, 20, 18, 17};
            case 'S': return new int[]{15, 16, 16, 14, 1, 1, 30};
            case 'T': return new int[]{31, 4, 4, 4, 4, 4, 4};
            case 'U': return new int[]{17, 17, 17, 17, 17, 17, 14};
            case 'V': return new int[]{17, 17, 17, 17, 17, 10, 4};
            case 'W': return new int[]{17, 17, 17, 21, 21, 21, 10};
            case 'X': return new int[]{17, 17, 10, 4, 10, 17, 17};
            case 'Y': return new int[]{17, 17, 10, 4, 4, 4, 4};
            case 'Z': return new int[]{31, 1, 2, 4, 8, 16, 31};
            case '0': return new int[]{14, 17, 19, 21, 25, 17, 14};
            case '1': return new int[]{4, 12, 4, 4, 4, 4, 14};
            case '2': return new int[]{30, 1, 1, 14, 16, 16, 31};
            case '3': return new int[]{30, 1, 1, 14, 1, 1, 30};
            case '4': return new int[]{18, 18, 18, 31, 2, 2, 2};
            case '5': return new int[]{31, 16, 16, 30, 1, 1, 30};
            case '6': return new int[]{14, 16, 16, 30, 17, 17, 14};
            case '7': return new int[]{31, 1, 2, 4, 8, 8, 8};
            case '8': return new int[]{14, 17, 17, 14, 17, 17, 14};
            case '9': return new int[]{14, 17, 17, 15, 1, 1, 14};
            case ':': return new int[]{0, 4, 4, 0, 4, 4, 0};
            case '.': return new int[]{0, 0, 0, 0, 0, 12, 12};
            case ',': return new int[]{0, 0, 0, 0, 4, 4, 8};
            case '-': return new int[]{0, 0, 0, 31, 0, 0, 0};
            case '_': return new int[]{0, 0, 0, 0, 0, 0, 31};
            case '/': return new int[]{1, 2, 2, 4, 8, 8, 16};
            case '[': return new int[]{14, 8, 8, 8, 8, 8, 14};
            case ']': return new int[]{14, 2, 2, 2, 2, 2, 14};
            case '(': return new int[]{2, 4, 8, 8, 8, 4, 2};
            case ')': return new int[]{8, 4, 2, 2, 2, 4, 8};
            case '+': return new int[]{0, 4, 4, 31, 4, 4, 0};
            case '!': return new int[]{4, 4, 4, 4, 4, 0, 4};
            case '?': return new int[]{14, 17, 1, 2, 4, 0, 4};
            case '=': return new int[]{0, 31, 0, 31, 0, 0, 0};
            case '*': return new int[]{0, 4, 21, 14, 21, 4, 0};
            case ' ': return new int[]{0, 0, 0, 0, 0, 0, 0};
            default: return new int[]{0, 0, 0, 0, 0, 0, 0};
        }
    }

    private GradientDrawable desktopPttBackground(int fillColor, int borderColor,
                                                   boolean focused) {
        GradientDrawable background = new GradientDrawable();
        background.setShape(GradientDrawable.RECTANGLE);
        background.setCornerRadius(0);
        background.setColor(fillColor);
        background.setStroke(dp(focused ? 3 : 1), focused
                ? Color.rgb(105, 198, 224) : borderColor);
        return background;
    }

    private void setDesktopPttState(String text, float firstScaleDp,
                                    float secondScaleDp, int fillColor,
                                    int borderColor) {
        pttButton.setText(text);
        PixelTextButton pixelButton = (PixelTextButton) pttButton;
        pixelButton.setPixelTextLayout(firstScaleDp, secondScaleDp, 29);
        pttButton.setBackground(desktopPttBackground(fillColor, borderColor,
                pttButton.hasFocus()));
    }

    private final class ToolbarIconDrawable extends Drawable {
        private final boolean settingsIcon;
        private final boolean speakerIcon;
        private final boolean speakerMuted;
        private final int iconColor;
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private int alpha = 255;
        private ColorFilter colorFilter;

        ToolbarIconDrawable(boolean settingsIcon, int iconColor) {
            this(settingsIcon, false, false, iconColor);
        }

        ToolbarIconDrawable(boolean settingsIcon, boolean speakerIcon, int iconColor) {
            this(settingsIcon, speakerIcon, false, iconColor);
        }

        ToolbarIconDrawable(boolean settingsIcon, boolean speakerIcon, boolean speakerMuted,
                            int iconColor) {
            this.settingsIcon = settingsIcon;
            this.speakerIcon = speakerIcon;
            this.speakerMuted = speakerMuted;
            this.iconColor = iconColor;
            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeCap(Paint.Cap.ROUND);
            paint.setStrokeJoin(Paint.Join.ROUND);
        }

        @Override
        public void draw(Canvas canvas) {
            Rect bounds = getBounds();
            float size = Math.min(bounds.width(), bounds.height());
            float cx = bounds.exactCenterX();
            float cy = bounds.exactCenterY();
            paint.setColor(iconColor);
            paint.setAlpha(alpha);
            paint.setColorFilter(colorFilter);
            paint.setStrokeWidth(Math.max(1f, size * 0.09f));

            if (settingsIcon) {
                float innerRadius = size * 0.27f;
                float outerRadius = size * 0.43f;
                canvas.drawCircle(cx, cy, innerRadius, paint);
                for (int tooth = 0; tooth < 8; tooth++) {
                    double angle = tooth * Math.PI / 4.0;
                    float startX = cx + (float) Math.cos(angle) * innerRadius;
                    float startY = cy + (float) Math.sin(angle) * innerRadius;
                    float endX = cx + (float) Math.cos(angle) * outerRadius;
                    float endY = cy + (float) Math.sin(angle) * outerRadius;
                    canvas.drawLine(startX, startY, endX, endY, paint);
                }
                canvas.drawCircle(cx, cy, size * 0.10f, paint);
            } else if (speakerIcon) {
                canvas.drawLine(cx - size * 0.34f, cy - size * 0.16f,
                        cx - size * 0.12f, cy - size * 0.16f, paint);
                canvas.drawLine(cx - size * 0.12f, cy - size * 0.16f,
                        cx + size * 0.16f, cy - size * 0.38f, paint);
                canvas.drawLine(cx + size * 0.16f, cy - size * 0.38f,
                        cx + size * 0.16f, cy + size * 0.38f, paint);
                canvas.drawLine(cx + size * 0.16f, cy + size * 0.38f,
                        cx - size * 0.12f, cy + size * 0.16f, paint);
                canvas.drawLine(cx - size * 0.12f, cy + size * 0.16f,
                        cx - size * 0.34f, cy + size * 0.16f, paint);
                canvas.drawLine(cx - size * 0.34f, cy + size * 0.16f,
                        cx - size * 0.34f, cy - size * 0.16f, paint);
                if (speakerMuted) {
                    canvas.drawLine(cx + size * 0.22f, cy - size * 0.26f,
                            cx + size * 0.48f, cy + size * 0.26f, paint);
                    canvas.drawLine(cx + size * 0.48f, cy - size * 0.26f,
                            cx + size * 0.22f, cy + size * 0.26f, paint);
                } else {
                    canvas.drawArc(cx + size * 0.02f, cy - size * 0.27f,
                            cx + size * 0.52f, cy + size * 0.27f,
                            -65, 130, false, paint);
                    canvas.drawArc(cx - size * 0.02f, cy - size * 0.43f,
                            cx + size * 0.70f, cy + size * 0.43f,
                            -60, 120, false, paint);
                }
            } else {
                canvas.drawLine(cx - size * 0.32f, cy,
                        cx + size * 0.32f, cy, paint);
                canvas.drawLine(cx + size * 0.32f, cy,
                        cx + size * 0.10f, cy - size * 0.22f, paint);
                canvas.drawLine(cx + size * 0.32f, cy,
                        cx + size * 0.10f, cy + size * 0.22f, paint);
                canvas.drawLine(cx - size * 0.32f, cy - size * 0.25f,
                        cx - size * 0.32f, cy + size * 0.25f, paint);
            }
        }

        @Override
        public void setAlpha(int value) {
            alpha = value;
            invalidateSelf();
        }

        @Override
        public void setColorFilter(ColorFilter filter) {
            colorFilter = filter;
            invalidateSelf();
        }

        @Override
        public int getOpacity() {
            return PixelFormat.TRANSLUCENT;
        }

        @Override
        public int getIntrinsicWidth() {
            return dp(24);
        }

        @Override
        public int getIntrinsicHeight() {
            return dp(24);
        }
    }

    private LinearLayout createDesktopCard() {
        LinearLayout card = new LinearLayout(this);
        card.setOrientation(LinearLayout.VERTICAL);
        card.setPadding(dp(10), dp(6), dp(10), dp(6));
        GradientDrawable background = new GradientDrawable();
        background.setShape(GradientDrawable.RECTANGLE);
        background.setCornerRadius(0);
        background.setColor(Color.rgb(17, 27, 38));
        background.setStroke(dp(1), Color.rgb(43, 61, 76));
        card.setBackground(background);
        return card;
    }

    private PixelTextView desktopCardLabel(String text) {
        PixelTextView label = new PixelTextView();
        label.setText(text);
        label.setTextColor(Color.rgb(126, 148, 161));
        label.setTextSize(11);
        label.setPixelScaleDp(1);
        return label;
    }

    private PixelTextView desktopCardValue(String text, int textSize, int color) {
        PixelTextView value = new PixelTextView();
        value.setText(text);
        value.setTextColor(color);
        value.setTextSize(textSize);
        value.setPixelScaleDp(2);
        value.setSingleLine(true);
        value.setEllipsize(TextUtils.TruncateAt.END);
        return value;
    }

    private GradientDrawable statusBadgeBackground(boolean connected, boolean failed) {
        GradientDrawable background = new GradientDrawable();
        background.setShape(GradientDrawable.RECTANGLE);
        background.setCornerRadius(dp(6));
        background.setColor(connected ? Color.rgb(18, 76, 53) : Color.rgb(100, 35, 43));
        background.setStroke(dp(1), connected ? Color.rgb(89, 226, 153)
                : Color.rgb(255, 101, 111));
        return background;
    }

    private GradientDrawable compactStatusBackground(boolean connected, boolean failed,
                                                      boolean focused) {
        GradientDrawable background = new GradientDrawable();
        background.setShape(GradientDrawable.RECTANGLE);
        background.setCornerRadius(dp(3));
        background.setColor(connected ? Color.rgb(18, 76, 53) : Color.rgb(100, 35, 43));
        background.setStroke(dp(focused ? 3 : 1), focused
                ? Color.rgb(255, 255, 255)
                : (connected ? Color.rgb(89, 226, 153) : Color.rgb(255, 101, 111)));
        return background;
    }

    private GradientDrawable compactPttBackground(int fillColor, int borderColor,
                                                   boolean focused) {
        GradientDrawable background = new GradientDrawable();
        background.setShape(GradientDrawable.RECTANGLE);
        background.setCornerRadius(dp(4));
        background.setColor(fillColor);
        background.setStroke(dp(focused ? 3 : 1), focused
                ? Color.rgb(255, 255, 255) : borderColor);
        return background;
    }

    private SeekBar addDesktopAudioSlider(LinearLayout card,
                                          final boolean microphoneGain) {
        final int maximum = microphoneGain
                ? AppPreferences.MAX_MIC_GAIN_PERCENT : 100;
        int initialValue = microphoneGain
                ? preferences.getMicGainPercent() : preferences.getRxVolumePercent();
        LinearLayout row = new LinearLayout(this);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setPadding(0, dp(2), 0, dp(2));

        PixelTextView label = new PixelTextView();
        label.setText(text(microphoneGain ? "main.mic_gain" : "main.rx_volume"));
        label.setTextColor(Color.rgb(231, 239, 243));
        label.setTextSize(12);
        label.setPixelScaleDp(1);
        row.addView(label, new LinearLayout.LayoutParams(dp(38), dp(34)));

        final PixelTextView value = new PixelTextView();
        value.setText(Integer.toString(initialValue));
        value.setTextColor(Color.rgb(231, 239, 243));
        value.setTextSize(12);
        value.setPixelScaleDp(1);
        value.setGravity(Gravity.RIGHT | Gravity.CENTER_VERTICAL);

        final SeekBar slider = new SeekBar(this);
        slider.setId(View.generateViewId());
        slider.setMax(maximum);
        slider.setProgress(initialValue);
        slider.setContentDescription(text(microphoneGain
                ? "android.audio.mic_description" : "android.audio.rx_description"));
        slider.setProgressTintList(ColorStateList.valueOf(Color.rgb(103, 180, 255)));
        slider.setThumbTintList(ColorStateList.valueOf(Color.rgb(255, 255, 255)));
        slider.setProgressBackgroundTintList(ColorStateList.valueOf(Color.rgb(74, 87, 98)));
        slider.setFocusable(true);
        slider.setFocusableInTouchMode(true);
        LinearLayout.LayoutParams sliderParams = new LinearLayout.LayoutParams(
                0, dp(36), 1);
        row.addView(slider, sliderParams);
        row.addView(value, new LinearLayout.LayoutParams(dp(44), dp(34)));
        card.addView(row, matchWidthWrapHeight());
        slider.setProgress(initialValue);
        slider.setOnFocusChangeListener(new View.OnFocusChangeListener() {
            @Override
            public void onFocusChange(View view, boolean hasFocus) {
                slider.setBackground(hasFocus ? buttonBackground(true) : null);
            }
        });
        slider.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override
            public void onProgressChanged(SeekBar seekBar, int progress,
                                          boolean fromUser) {
                value.setText(Integer.toString(progress));
                if (microphoneGain) {
                    preferences.saveMicGainPercent(progress);
                    if (rxClient != null) {
                        rxClient.setMicrophoneGainPercent(progress);
                    }
                } else {
                    preferences.saveRxVolumePercent(progress);
                    if (rxClient != null) {
                        rxClient.setPlaybackVolumePercent(progress);
                    }
                }
            }

            @Override
            public void onStartTrackingTouch(SeekBar seekBar) {
            }

            @Override
            public void onStopTrackingTouch(SeekBar seekBar) {
            }
        });
        return slider;
    }

    private void showSettings() {
        releasePtt();
        infoVisible = false;
        settingsVisible = true;
        pttSettingsVisible = false;
        connectionSettingsVisible = false;
        audioSettingsVisible = false;
        generalSettingsVisible = false;
        capturingPttButton = false;
        awaitingCapturedKeyUp = false;
        captureFailed = false;

        LinearLayout panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setBackgroundColor(Color.rgb(9, 15, 22));

        ScrollView scrollView = new ScrollView(this);
        scrollView.setFillViewport(true);
        LinearLayout form = new LinearLayout(this);
        form.setOrientation(LinearLayout.VERTICAL);
        form.setPadding(dp(isRoipMode() ? 5 : 12), dp(isRoipMode() ? 4 : 12),
                dp(isRoipMode() ? 5 : 12), dp(isRoipMode() ? 4 : 12));
        scrollView.addView(form, new ScrollView.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        panel.addView(scrollView, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, 0, 1));

        TextView title = new TextView(this);
        title.setText(text("settings.title"));
        title.setTextColor(Color.rgb(231, 239, 243));
        title.setTextSize(isRoipMode() ? POC_FONT_TITLE : 20);
        title.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
        form.addView(title, matchWidthWrapHeight());
        TextView subtitle = new TextView(this);
        subtitle.setText(text("settings.subtitle"));
        subtitle.setTextColor(Color.rgb(126, 148, 161));
        subtitle.setTextSize(isRoipMode() ? POC_FONT_HELP : 11);
        form.addView(subtitle, matchWidthWrapHeight());
        addVerticalSpace(form, isRoipMode() ? 2 : 6);

        final LinearLayout displayModeRow = new LinearLayout(this);
        displayModeRow.setOrientation(LinearLayout.HORIZONTAL);
        displayModeRow.setGravity(Gravity.CENTER_VERTICAL);
        displayModeRow.setPadding(dp(8), 0, dp(8), 0);
        displayModeRow.setBackground(buttonBackground(false));
        form.addView(displayModeRow, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                isRoipMode() ? ViewGroup.LayoutParams.WRAP_CONTENT : dp(48)));
        if (isRoipMode()) displayModeRow.setMinimumHeight(dp(56));

        TextView displayModeLabel = new TextView(this);
        displayModeLabel.setText(displayModeRowLabel());
        displayModeLabel.setTextColor(Color.rgb(231, 239, 243));
        displayModeLabel.setTextSize(isRoipMode() ? 18 : 14);
        displayModeLabel.setSingleLine(isRoipMode());
        displayModeRow.addView(displayModeLabel, new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));

        displayModeSwitch = new Switch(this);
        displayModeSwitch.setId(View.generateViewId());

        displayModeSwitch.setThumbDrawable(displaySwitchDrawable(false));
        displayModeSwitch.setTrackDrawable(displaySwitchDrawable(true));
        displayModeSwitch.setChecked(isRoipMode());
        displayModeSwitch.setContentDescription(text("android.main.display_mode") + ": " +
                text(isRoipMode()
                        ? "android.main.roip_selected" : "android.main.full_selected"));
        makeDpadFocusable(displayModeSwitch);
        displayModeRow.addView(displayModeSwitch, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.MATCH_PARENT));
        displayModeSwitch.setOnCheckedChangeListener(
                new CompoundButton.OnCheckedChangeListener() {
                    @Override
                    public void onCheckedChanged(CompoundButton buttonView, boolean isChecked) {
                        setDisplayMode(!isChecked);
                    }
                });
        displayModeSwitch.setOnFocusChangeListener(new View.OnFocusChangeListener() {
            @Override
            public void onFocusChange(View view, boolean hasFocus) {
                displayModeRow.setBackground(buttonBackground(hasFocus));
            }
        });


        settingsStatusView = null;
        settingsKeyView = null;
        settingsMetaView = null;

        final Button connectionSettingsButton = createSettingsButton(
                isRoipMode() ? POC_FONT_CONTROL : 14, isRoipMode() ? 56 : 42);
        connectionSettingsButton.setId(View.generateViewId());
        connectionSettingsButton.setText(text("settings.server_title"));
        form.addView(connectionSettingsButton, matchWidthWrapHeight());
        connectionSettingsButton.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View view) {
                showConnectionSettings();
            }
        });

        final Button audioSettingsButton = createSettingsButton(
                isRoipMode() ? POC_FONT_CONTROL : 14, isRoipMode() ? 56 : 42);
        audioSettingsButton.setId(View.generateViewId());
        audioSettingsButton.setText(text("settings.audio_title"));
        form.addView(audioSettingsButton, matchWidthWrapHeight());
        audioSettingsButton.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View view) {
                showAudioSettings();
            }
        });

        final Button pttSettingsButton = createSettingsButton(
                isRoipMode() ? POC_FONT_CONTROL : 14, isRoipMode() ? 56 : 42);
        pttSettingsButton.setId(View.generateViewId());
        pttSettingsButton.setText(text("settings.ptt_title"));
        form.addView(pttSettingsButton, matchWidthWrapHeight());
        pttSettingsButton.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View view) {
                showPttSettings();
            }
        });

        final Button generalSettingsButton = createSettingsButton(
                isRoipMode() ? POC_FONT_CONTROL : 14, isRoipMode() ? 56 : 42);
        generalSettingsButton.setId(View.generateViewId());
        generalSettingsButton.setText(text("settings.general_title"));
        form.addView(generalSettingsButton, matchWidthWrapHeight());
        generalSettingsButton.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View view) {
                showGeneralSettings();
            }
        });

        final Button infoButton = createSettingsButton(
                isRoipMode() ? POC_FONT_CONTROL : 14, isRoipMode() ? 56 : 42);
        infoButton.setId(View.generateViewId());
        infoButton.setText(text("settings.info_title"));
        form.addView(infoButton, matchWidthWrapHeight());
        infoButton.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View view) { showInfo(); }
        });

        final Button backButton = createSettingsButton(isRoipMode() ? POC_FONT_CONTROL : 13,
                isRoipMode() ? 56 : 40);
        backButton.setId(View.generateViewId());
        backButton.setText(text("settings.back"));
        form.addView(backButton, matchWidthWrapHeight());
        backButton.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View view) {
                showMainScreen();
            }
        });

        displayModeSwitch.setNextFocusUpId(displayModeSwitch.getId());
        displayModeSwitch.setNextFocusDownId(connectionSettingsButton.getId());
        connectionSettingsButton.setNextFocusUpId(displayModeSwitch.getId());
        connectionSettingsButton.setNextFocusDownId(audioSettingsButton.getId());
        audioSettingsButton.setNextFocusUpId(connectionSettingsButton.getId());
        audioSettingsButton.setNextFocusDownId(pttSettingsButton.getId());
        pttSettingsButton.setNextFocusUpId(audioSettingsButton.getId());
        pttSettingsButton.setNextFocusDownId(generalSettingsButton.getId());
        generalSettingsButton.setNextFocusUpId(pttSettingsButton.getId());
        generalSettingsButton.setNextFocusDownId(infoButton.getId());
        infoButton.setNextFocusUpId(generalSettingsButton.getId());
        infoButton.setNextFocusDownId(backButton.getId());
        backButton.setNextFocusUpId(infoButton.getId());
        backButton.setNextFocusDownId(backButton.getId());
        updateSettingsStatus();
        setContentView(panel);
        displayModeSwitch.requestFocus();
    }

    private void showInfo() {
        settingsVisible = true;
        infoVisible = true;
        generalSettingsVisible = false;
        pttSettingsVisible = false;
        connectionSettingsVisible = false;
        audioSettingsVisible = false;
        capturingPttButton = false;
        awaitingCapturedKeyUp = false;

        LinearLayout panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setBackgroundColor(Color.rgb(9, 15, 22));
        ScrollView scrollView = new ScrollView(this);
        scrollView.setFillViewport(true);
        LinearLayout form = new LinearLayout(this);
        form.setOrientation(LinearLayout.VERTICAL);
        form.setPadding(dp(isRoipMode() ? 5 : 12), dp(isRoipMode() ? 4 : 12),
                dp(isRoipMode() ? 5 : 12), dp(isRoipMode() ? 4 : 12));
        scrollView.addView(form, new ScrollView.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        panel.addView(scrollView, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, 0, 1));

        TextView title = new TextView(this);
        title.setText(text("settings.info_title"));
        title.setTextColor(Color.rgb(231, 239, 243));
        title.setTextSize(isRoipMode() ? POC_FONT_TITLE : 20);
        title.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
        form.addView(title, matchWidthWrapHeight());

        TextView version = new TextView(this);
        version.setText(text("app.version") + ": " + appVersionName());
        version.setTextColor(Color.rgb(196, 213, 221));
        version.setTextSize(isRoipMode() ? POC_FONT_HELP : 14);
        version.setPadding(0, dp(8), 0, dp(4));
        form.addView(version, matchWidthWrapHeight());

        TextView build = new TextView(this);
        build.setText(text("app.build") + ": " + appBuildNumber());
        build.setTextColor(Color.rgb(196, 213, 221));
        build.setTextSize(isRoipMode() ? POC_FONT_HELP : 14);
        build.setPadding(0, dp(4), 0, dp(8));
        form.addView(build, matchWidthWrapHeight());

        TextView authorLabel = new TextView(this);
        authorLabel.setText(text("app.author"));
        authorLabel.setTextColor(Color.rgb(126, 148, 161));
        authorLabel.setTextSize(isRoipMode() ? POC_FONT_HELP : 12);
        form.addView(authorLabel, matchWidthWrapHeight());
        TextView author = new TextView(this);
        author.setText(text("app.author_name"));
        author.setTextColor(Color.rgb(231, 239, 243));
        author.setTextSize(isRoipMode() ? POC_FONT_LABEL : 16);
        form.addView(author, matchWidthWrapHeight());

        Button back = createSettingsButton(isRoipMode() ? POC_FONT_CONTROL : 13,
                isRoipMode() ? 56 : 40);
        back.setText(text("settings.back"));
        form.addView(back, matchWidthWrapHeight());
        back.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View view) { showSettings(); }
        });
        back.setNextFocusUpId(back.getId());
        back.setNextFocusDownId(back.getId());
        setContentView(panel);
        back.requestFocus();
    }

    private void showGeneralSettings() {
        infoVisible = false;
        settingsVisible = true;
        generalSettingsVisible = true;
        pttSettingsVisible = false;
        connectionSettingsVisible = false;
        audioSettingsVisible = false;
        capturingPttButton = false;
        awaitingCapturedKeyUp = false;
        settingsStatusView = null;
        settingsKeyView = null;
        settingsMetaView = null;

        LinearLayout panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setBackgroundColor(Color.rgb(9, 15, 22));
        ScrollView scrollView = new ScrollView(this);
        scrollView.setFillViewport(true);
        LinearLayout form = new LinearLayout(this);
        form.setOrientation(LinearLayout.VERTICAL);
        form.setPadding(dp(isRoipMode() ? 5 : 12), dp(isRoipMode() ? 4 : 12),
                dp(isRoipMode() ? 5 : 12), dp(isRoipMode() ? 4 : 12));
        scrollView.addView(form, new ScrollView.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        panel.addView(scrollView, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, 0, 1));

        TextView title = new TextView(this);
        title.setText(text("settings.general_title"));
        title.setTextColor(Color.rgb(231, 239, 243));
        title.setTextSize(isRoipMode() ? POC_FONT_TITLE : 20);
        title.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
        form.addView(title, matchWidthWrapHeight());
        TextView subtitle = new TextView(this);
        subtitle.setText(text("settings.general_subtitle"));
        subtitle.setTextColor(Color.rgb(126, 148, 161));
        subtitle.setTextSize(isRoipMode() ? POC_FONT_HELP : 12);
        form.addView(subtitle, matchWidthWrapHeight());
        addVerticalSpace(form, isRoipMode() ? 3 : 8);

        LinearLayout reconnectRow = new LinearLayout(this);
        reconnectRow.setOrientation(LinearLayout.HORIZONTAL);
        reconnectRow.setGravity(Gravity.CENTER_VERTICAL);
        reconnectRow.setPadding(dp(8), 0, dp(8), 0);
        reconnectRow.setBackground(buttonBackground(false));
        if (isRoipMode()) reconnectRow.setMinimumHeight(dp(56));
        TextView reconnectLabel = new TextView(this);
        reconnectLabel.setText(text("settings.auto_reconnect"));
        reconnectLabel.setTextColor(Color.rgb(231, 239, 243));
        reconnectLabel.setTextSize(isRoipMode() ? POC_FONT_LABEL : 14);
        reconnectRow.addView(reconnectLabel, new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        Switch reconnectSwitch = new Switch(this);
        reconnectSwitch.setId(View.generateViewId());
        reconnectSwitch.setChecked(preferences.getAutoReconnectEnabled());
        reconnectSwitch.setContentDescription(text("settings.auto_reconnect"));
        makeDpadFocusable(reconnectSwitch);
        reconnectRow.addView(reconnectSwitch, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, isRoipMode() ? dp(56) : dp(48)));
        reconnectSwitch.setOnCheckedChangeListener(new CompoundButton.OnCheckedChangeListener() {
            @Override
            public void onCheckedChanged(CompoundButton button, boolean checked) {
                preferences.saveAutoReconnectEnabled(checked);
                if (rxClient != null) rxClient.setAutoReconnectEnabled(checked);
            }
        });
        reconnectSwitch.setOnFocusChangeListener(new View.OnFocusChangeListener() {
            @Override
            public void onFocusChange(View view, boolean hasFocus) {
                reconnectRow.setBackground(buttonBackground(hasFocus));
            }
        });
        form.addView(reconnectRow, matchWidthWrapHeight());

        LinearLayout languageRow = new LinearLayout(this);
        languageRow.setOrientation(LinearLayout.VERTICAL);
        languageRow.setPadding(dp(4), dp(3), dp(4), dp(3));
        TextView languageLabel = new TextView(this);
        languageLabel.setText(text("settings.language"));
        languageLabel.setTextColor(Color.rgb(231, 239, 243));
        languageLabel.setTextSize(isRoipMode() ? POC_FONT_LABEL : 13);
        languageRow.addView(languageLabel, matchWidthWrapHeight());
        final String[] languageCodes = texts.languageCodes();
        String[] languageNames = new String[languageCodes.length];
        int selectedLanguage = 0;
        for (int i = 0; i < languageCodes.length; i++) {
            languageNames[i] = texts.languageName(languageCodes[i]);
            if (languageCodes[i].equals(texts.language())) selectedLanguage = i;
        }
        Spinner languageSpinner = isRoipMode()
                ? new Spinner(this, Spinner.MODE_DIALOG) : new Spinner(this);
        ArrayAdapter<String> languageAdapter = new ArrayAdapter<String>(this,
                android.R.layout.simple_spinner_item, languageNames) {
            @Override
            public View getView(int position, View convertView, ViewGroup parent) {
                TextView item = (TextView) super.getView(position, convertView, parent);
                item.setTextColor(Color.rgb(231, 239, 243));
                if (isRoipMode()) item.setTextSize(POC_FONT_CONTROL);
                return item;
            }
            @Override
            public View getDropDownView(int position, View convertView, ViewGroup parent) {
                TextView item = (TextView) super.getDropDownView(position, convertView, parent);
                if (isRoipMode()) {
                    item.setTextSize(POC_FONT_CONTROL);
                    item.setTextColor(Color.BLACK);
                    ViewGroup.LayoutParams params = item.getLayoutParams();
                    if (params == null) params = new AbsListView.LayoutParams(
                            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
                    else params.height = ViewGroup.LayoutParams.WRAP_CONTENT;
                    item.setLayoutParams(params);
                    item.setMinHeight(dp(56));
                    item.setPadding(dp(12), dp(8), dp(12), dp(8));
                }
                return item;
            }
        };
        languageAdapter.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);
        languageSpinner.setId(View.generateViewId());
        languageSpinner.setAdapter(languageAdapter);
        languageSpinner.setSelection(selectedLanguage);
        languageSpinner.setContentDescription(text("settings.language"));
        if (isRoipMode()) {
            languageSpinner.setBackground(buttonBackground(false));
            languageSpinner.setOnFocusChangeListener((v, focused) -> v.setBackground(buttonBackground(focused)));
            languageSpinner.setMinimumHeight(dp(56));
        }
        languageRow.addView(languageSpinner, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                isRoipMode() ? ViewGroup.LayoutParams.WRAP_CONTENT : dp(48)));
        form.addView(languageRow, matchWidthWrapHeight());
        languageSpinner.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            @Override
            public void onItemSelected(AdapterView<?> parent, View view, int position, long id) {
                String selected = languageCodes[position];
                if (!selected.equals(texts.language())) {
                    preferences.saveLanguage(selected);
                    texts.setLanguage(selected);
                    buildMainScreen();
                    showGeneralSettings();
                }
            }
            @Override public void onNothingSelected(AdapterView<?> parent) { }
        });

        LinearLayout recordingRow=new LinearLayout(this);recordingRow.setOrientation(LinearLayout.HORIZONTAL);recordingRow.setGravity(Gravity.CENTER_VERTICAL);recordingRow.setPadding(dp(8),0,dp(8),0);recordingRow.setBackground(buttonBackground(false));if(isRoipMode())recordingRow.setMinimumHeight(dp(56));TextView recordingLabel=new TextView(this);recordingLabel.setText(text("history.recording"));recordingLabel.setTextColor(Color.rgb(231,239,243));recordingLabel.setTextSize(isRoipMode()?POC_FONT_LABEL:14);recordingRow.addView(recordingLabel,new LinearLayout.LayoutParams(0,ViewGroup.LayoutParams.WRAP_CONTENT,1));Switch recordingSwitch=new Switch(this);recordingSwitch.setId(View.generateViewId());recordingSwitch.setChecked(preferences.getHistoryRecordingEnabled());makeDpadFocusable(recordingSwitch);recordingRow.addView(recordingSwitch,new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT,isRoipMode()?dp(56):dp(48)));recordingSwitch.setOnCheckedChangeListener((button,checked)->{historyService.setRecordingEnabled(checked);refreshHistorySettingsStatus();});recordingSwitch.setOnFocusChangeListener((v,focus)->recordingRow.setBackground(buttonBackground(focus)));form.addView(recordingRow,matchWidthWrapHeight());
        TextView quotaLabel=new TextView(this);quotaLabel.setTextColor(Color.rgb(196,213,221));quotaLabel.setTextSize(isRoipMode()?POC_FONT_LABEL:14);form.addView(quotaLabel,matchWidthWrapHeight());historySettingsInfo=quotaLabel;SeekBar quota=new SeekBar(this);quota.setId(View.generateViewId());quota.setMax(1990);quota.setProgress(preferences.getHistoryLimitMb()-10);quota.setProgressTintList(ColorStateList.valueOf(Color.rgb(89,226,153)));quota.setFocusable(true);quota.setFocusableInTouchMode(true);form.addView(quota,new LinearLayout.LayoutParams(-1,dp(isRoipMode()?48:42)));quota.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener(){public void onProgressChanged(SeekBar b,int p,boolean from){int mb=p+10;quotaLabel.setText(text("history.limit")+": "+mb+" MB · "+currentHistoryUsage());if(from){historyService.setLimitMegabytes(mb);}}public void onStartTrackingTouch(SeekBar b){}public void onStopTrackingTouch(SeekBar b){}});quotaLabel.setText(text("history.limit")+": "+(quota.getProgress()+10)+" MB · "+currentHistoryUsage());
        if (isRoipMode()) {
            quota.setBackground(buttonBackground(false));
            quota.setOnFocusChangeListener((v, focused) -> v.setBackground(buttonBackground(focused)));
        }
        Button clearHistory=createSettingsButton(isRoipMode()?POC_FONT_CONTROL:13,isRoipMode()?56:42);clearHistory.setId(View.generateViewId());clearHistory.setText(text("history.clear"));form.addView(clearHistory,matchWidthWrapHeight());clearHistory.setOnClickListener(v->new AlertDialog.Builder(this).setMessage(text("history.clear_confirm")).setNegativeButton(text("settings.cancel"),(d,w)->{}).setPositiveButton(text("history.clear"),(d,w)->{historyService.clear();refreshHistorySettingsStatus();}).show());

        Button backButton = createSettingsButton(isRoipMode() ? POC_FONT_CONTROL : 13,
                isRoipMode() ? 56 : 40);
        backButton.setId(View.generateViewId());
        backButton.setText(text("settings.back"));
        form.addView(backButton, matchWidthWrapHeight());
        backButton.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View view) { showSettings(); }
        });
        reconnectSwitch.setNextFocusUpId(reconnectSwitch.getId());
        reconnectSwitch.setNextFocusDownId(languageSpinner.getId());
        languageSpinner.setNextFocusUpId(reconnectSwitch.getId());
        languageSpinner.setNextFocusDownId(recordingSwitch.getId());
        recordingSwitch.setNextFocusUpId(languageSpinner.getId());recordingSwitch.setNextFocusDownId(quota.getId());quota.setNextFocusUpId(recordingSwitch.getId());quota.setNextFocusDownId(clearHistory.getId());clearHistory.setNextFocusUpId(quota.getId());clearHistory.setNextFocusDownId(backButton.getId());
        backButton.setNextFocusUpId(clearHistory.getId());
        backButton.setNextFocusDownId(backButton.getId());
        setContentView(panel);
        reconnectSwitch.requestFocus();
    }

    private void showAudioSettings() {
        showAudioSettings(false);
    }

    private void showAudioSettings(boolean fromMain) {
        releasePtt();
        audioOpenedFromMain = fromMain;
        settingsVisible = true;
        audioSettingsVisible = true;
        pttSettingsVisible = false;
        connectionSettingsVisible = false;
        capturingPttButton = false;
        awaitingCapturedKeyUp = false;
        captureFailed = false;
        settingsStatusView = null;
        settingsKeyView = null;
        settingsMetaView = null;

        LinearLayout panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setBackgroundColor(Color.rgb(9, 15, 22));

        ScrollView scrollView = new ScrollView(this);
        scrollView.setFillViewport(true);
        LinearLayout form = new LinearLayout(this);
        form.setOrientation(LinearLayout.VERTICAL);
        form.setPadding(dp(isRoipMode() ? 7 : 12), dp(isRoipMode() ? 7 : 12),
                dp(isRoipMode() ? 7 : 12), dp(isRoipMode() ? 7 : 12));
        scrollView.addView(form, new ScrollView.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        panel.addView(scrollView, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, 0, 1));

        TextView title = new TextView(this);
        title.setText(text("settings.audio_title"));
        title.setTextColor(Color.rgb(231, 239, 243));
        title.setTextSize(isRoipMode() ? POC_FONT_TITLE : 20);
        title.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
        form.addView(title, matchWidthWrapHeight());
        TextView subtitle = new TextView(this);
        subtitle.setText(text("settings.audio_subtitle"));
        subtitle.setTextColor(Color.rgb(126, 148, 161));
        subtitle.setTextSize(isRoipMode() ? POC_FONT_HELP : 12);
        form.addView(subtitle, matchWidthWrapHeight());
        addVerticalSpace(form, isRoipMode() ? 3 : 8);

        SeekBar rxVolumeSlider = addAudioSettingSlider(form, false);
        SeekBar micGainSlider = addAudioSettingSlider(form, true);
        SeekBar txBassSlider = addAudioToneSlider(form, true);
        SeekBar txTrebleSlider = addAudioToneSlider(form, false);
        Button backButton = createSettingsButton(isRoipMode() ? 15 : 13,
                isRoipMode() ? 36 : 40);
        backButton.setId(View.generateViewId());
        backButton.setText(text("settings.back"));
        form.addView(backButton, matchWidthWrapHeight());
        backButton.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View view) {
                if (audioOpenedFromMain) showMainScreen();
                else showSettings();
            }
        });

        rxVolumeSlider.setNextFocusUpId(rxVolumeSlider.getId());
        rxVolumeSlider.setNextFocusDownId(micGainSlider.getId());
        micGainSlider.setNextFocusUpId(rxVolumeSlider.getId());
        micGainSlider.setNextFocusDownId(txBassSlider.getId());
        txBassSlider.setNextFocusUpId(micGainSlider.getId());
        txBassSlider.setNextFocusDownId(txTrebleSlider.getId());
        txTrebleSlider.setNextFocusUpId(txBassSlider.getId());
        txTrebleSlider.setNextFocusDownId(backButton.getId());
        backButton.setNextFocusUpId(txTrebleSlider.getId());
        backButton.setNextFocusDownId(backButton.getId());
        setContentView(panel);
        rxVolumeSlider.requestFocus();
    }

    private void showSavedServerProfiles() {
        final ArrayList<ServerProfile> profiles =
                new ArrayList<ServerProfile>(preferences.getServerProfiles());
        if (profiles.isEmpty()) {
            showConnectionSettings();
            return;
        }
        final String[] labels = new String[profiles.size()];
        int checkedIndex = -1;
        String activeName = preferences.getActiveServerProfileName();
        for (int index = 0; index < profiles.size(); index++) {
            ServerProfile profile = profiles.get(index);
            labels[index] = profile.name + "  ·  " + profile.host + ":" + profile.port;
            if (profile.name.equals(activeName)) checkedIndex = index;
        }
        ArrayAdapter<String> adapter = new ArrayAdapter<String>(this,
                android.R.layout.select_dialog_singlechoice, labels) {
            @Override
            public View getView(int position, View convertView, ViewGroup parent) {
                View item = super.getView(position, convertView, parent);
                if (item instanceof TextView) {
                    TextView textView = (TextView) item;
                    textView.setTextColor(Color.BLACK);
                    if (isRoipMode()) textView.setTextSize(POC_FONT_CONTROL);
                    textView.setPadding(dp(12), dp(isRoipMode() ? 10 : 8),
                            dp(12), dp(isRoipMode() ? 10 : 8));
                    ViewGroup.LayoutParams params = textView.getLayoutParams();
                    if (isRoipMode()) {
                        if (params == null) params = new AbsListView.LayoutParams(
                                ViewGroup.LayoutParams.MATCH_PARENT,
                                ViewGroup.LayoutParams.WRAP_CONTENT);
                        else params.height = ViewGroup.LayoutParams.WRAP_CONTENT;
                        textView.setLayoutParams(params);
                    }
                    textView.setMinHeight(dp(isRoipMode() ? 56 : 48));
                }
                return item;
            }
        };
        AlertDialog dialog = new AlertDialog.Builder(this)
                .setTitle(text("settings.server_title"))
                .setSingleChoiceItems(adapter, checkedIndex,
                        new DialogInterface.OnClickListener() {
                            @Override
                            public void onClick(DialogInterface dialog, int which) {
                                selectSavedServerProfile(profiles, which);
                                dialog.dismiss();
                            }
                        })
                .setNegativeButton(text("settings.cancel"), null)
                .create();
        dialog.show();
    }

    private void selectSavedServerProfile(ArrayList<ServerProfile> profiles, int index) {
        if (index < 0 || index >= profiles.size()) return;
        ServerProfile profile = profiles.get(index);
        if (!preferences.saveServerProfiles(profiles, profile.name)) return;
        serverHost = profile.host;
        serverPort = profile.port;
        serverUsername = profile.username;
        serverPassword = profile.password;
        preferences.saveConnectionSettings(serverHost, serverPort, serverUsername);
        if (settingsVisible) showMainScreen();
        startRx();
    }

    private void showConnectionSettings() {
        settingsVisible = true;
        connectionSettingsVisible = true;
        pttSettingsVisible = false;
        audioSettingsVisible = false;
        capturingPttButton = false;
        awaitingCapturedKeyUp = false;
        captureFailed = false;
        settingsStatusView = null;
        settingsKeyView = null;
        settingsMetaView = null;
        serverFeedbackView = null;

        final ArrayList<ServerProfile> profileDraft =
                new ArrayList<ServerProfile>(preferences.getServerProfiles());
        final String activeProfileName = preferences.getActiveServerProfileName();
        int activeIndex = -1;
        for (int index = 0; index < profileDraft.size(); index++) {
            if (profileDraft.get(index).name.equals(activeProfileName)) {
                activeIndex = index;
                break;
            }
        }
        if (activeIndex < 0) {
            for (int index = 0; index < profileDraft.size(); index++) {
                ServerProfile profile = profileDraft.get(index);
                if (profile.host.equals(serverHost) && profile.port == serverPort &&
                        profile.username.equalsIgnoreCase(serverUsername) &&
                        profile.password.equals(serverPassword)) {
                    activeIndex = index;
                    break;
                }
            }
        }
        final int[] selectedProfileIndex = new int[] {activeIndex};
        final String defaultHost = serverHost;
        final int defaultPort = serverPort;
        final String defaultUsername = serverUsername;
        final String defaultPassword = serverPassword;
        // Profileless form ("No profile" / New) shows legacy single-server config
        // ONLY when there are NO saved profiles AND a valid legacy config exists.
        // When named profiles exist, the profileless draft is blank:
        // empty host, port 5300, no copied username/password.
        final boolean hasProfiles = !profileDraft.isEmpty();
        final boolean hasLegacyConfig = defaultHost != null && !defaultHost.trim().isEmpty();
        final boolean blankNewProfile = hasProfiles || !hasLegacyConfig;
        final String newProfileHost = blankNewProfile ? "" : defaultHost;
        final int newProfilePort = blankNewProfile ? V1RxClient.SERVER_PORT : defaultPort;
        final String newProfileUsername = blankNewProfile ? "" : defaultUsername;
        final String newProfilePassword = blankNewProfile ? "" : defaultPassword;
        ServerProfile initialProfile = activeIndex >= 0
                ? profileDraft.get(activeIndex) : null;

        LinearLayout panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setBackgroundColor(Color.rgb(9, 15, 22));

        ScrollView scrollView = new ScrollView(this);
        scrollView.setFillViewport(true);
        LinearLayout form = new LinearLayout(this);
        form.setOrientation(LinearLayout.VERTICAL);
        form.setPadding(dp(isRoipMode() ? 7 : 12), dp(isRoipMode() ? 7 : 12),
                dp(isRoipMode() ? 7 : 12), dp(isRoipMode() ? 7 : 12));
        scrollView.addView(form, new ScrollView.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        panel.addView(scrollView, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, 0, 1));

        TextView title = new TextView(this);
        title.setText(text("settings.server_title"));
        title.setTextColor(Color.rgb(231, 239, 243));
        title.setTextSize(isRoipMode() ? 25 : 20);
        title.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
        form.addView(title, matchWidthWrapHeight());
        if (isRoipMode()) {
            TextView help = new TextView(this);
            help.setText(text("android.settings.server_help"));
            help.setTextColor(Color.rgb(196, 213, 221));
            help.setTextSize(18);
            form.addView(help, matchWidthWrapHeight());
        } else {
            TextView subtitle = new TextView(this);
            subtitle.setText(text("settings.server_subtitle"));
            subtitle.setTextColor(Color.rgb(126, 148, 161));
            subtitle.setTextSize(12);
            form.addView(subtitle, matchWidthWrapHeight());
            TextView help = new TextView(this);
            help.setText(text("android.settings.server_help"));
            help.setTextColor(Color.rgb(126, 148, 161));
            help.setTextSize(11);
            form.addView(help, matchWidthWrapHeight());
        }
        addVerticalSpace(form, isRoipMode() ? 4 : 8);

        TextView profileLabel = new TextView(this);
        profileLabel.setText(text("settings.profiles"));
        profileLabel.setTextColor(isRoipMode()
                ? Color.rgb(196, 213, 221) : Color.rgb(126, 148, 161));
        profileLabel.setTextSize(isRoipMode() ? 20 : 11);
        if (isRoipMode()) {
            profileLabel.setPadding(0, dp(2), 0, dp(2));
        }
        form.addView(profileLabel, matchWidthWrapHeight());

        final ArrayList<String> profileSpinnerLabels = new ArrayList<String>();
        profileSpinnerLabels.add(text("settings.profile_none"));
        profileSpinnerLabels.addAll(profileDisplayNames(profileDraft));
        final ArrayAdapter<String> profileAdapter =
                createProfileSpinnerAdapter(profileSpinnerLabels);
        final Spinner profileSpinner = isRoipMode()
                ? new Spinner(this, Spinner.MODE_DIALOG) : new Spinner(this);
        profileSpinner.setId(View.generateViewId());
        profileSpinner.setAdapter(profileAdapter);
        profileSpinner.setSelection(activeIndex + 1);
        profileSpinner.setContentDescription(text("settings.profiles"));
        makeDpadFocusable(profileSpinner);

        final Button newProfileButton;
        final Button deleteProfileButton;
        if (isRoipMode()) {
            profileSpinner.setMinimumHeight(dp(56));
            form.addView(profileSpinner, new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT,
                    ViewGroup.LayoutParams.WRAP_CONTENT));
            LinearLayout profileActionsRow = new LinearLayout(this);
            profileActionsRow.setOrientation(LinearLayout.HORIZONTAL);
            profileActionsRow.setGravity(Gravity.CENTER_VERTICAL);
            newProfileButton = createSettingsButton(21, 56);
            newProfileButton.setId(View.generateViewId());
            newProfileButton.setText(text("settings.profile_new"));
            LinearLayout.LayoutParams newButtonParams = new LinearLayout.LayoutParams(
                    0, ViewGroup.LayoutParams.WRAP_CONTENT, 1);
            newButtonParams.setMargins(0, dp(2), dp(2), dp(2));
            profileActionsRow.addView(newProfileButton, newButtonParams);
            deleteProfileButton = createSettingsButton(21, 56);
            deleteProfileButton.setId(View.generateViewId());
            deleteProfileButton.setText(text("settings.profile_delete"));
            deleteProfileButton.setEnabled(activeIndex >= 0);
            LinearLayout.LayoutParams deleteButtonParams = new LinearLayout.LayoutParams(
                    0, ViewGroup.LayoutParams.WRAP_CONTENT, 1);
            deleteButtonParams.setMargins(dp(2), dp(2), 0, dp(2));
            profileActionsRow.addView(deleteProfileButton, deleteButtonParams);
            form.addView(profileActionsRow, matchWidthWrapHeight());
        } else {
            LinearLayout profileRow = new LinearLayout(this);
            profileRow.setOrientation(LinearLayout.HORIZONTAL);
            profileRow.setGravity(Gravity.CENTER_VERTICAL);
            profileRow.addView(profileSpinner, new LinearLayout.LayoutParams(
                    0, dp(46), 1));
            newProfileButton = createSettingsButton(12, 40);
            newProfileButton.setId(View.generateViewId());
            newProfileButton.setText(text("settings.profile_new"));
            profileRow.addView(newProfileButton, new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.WRAP_CONTENT, dp(40)));
            deleteProfileButton = createSettingsButton(12, 40);
            deleteProfileButton.setId(View.generateViewId());
            deleteProfileButton.setText(text("settings.profile_delete"));
            deleteProfileButton.setEnabled(activeIndex >= 0);
            profileRow.addView(deleteProfileButton, new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.WRAP_CONTENT, dp(40)));
            form.addView(profileRow, matchWidthWrapHeight());
        }

        serverFeedbackView = new TextView(this);
        serverFeedbackView.setTextColor(isRoipMode()
                ? Color.rgb(196, 213, 221) : Color.rgb(255, 190, 87));
        serverFeedbackView.setTextSize(isRoipMode() ? 18 : 11);
        form.addView(serverFeedbackView, matchWidthWrapHeight());

        final EditText profileNameField = addConnectionField(form,
                text("settings.profile_name_label"), initialProfile == null
                        ? "" : initialProfile.name,
                InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_CAP_SENTENCES, false);
        final EditText serverField = addConnectionField(form,
                text("settings.server_label"), initialProfile == null
                        ? newProfileHost : initialProfile.host,
                InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_URI, false);
        final EditText portField = addConnectionField(form, text("settings.port_label"),
                Integer.toString(initialProfile == null ? newProfilePort : initialProfile.port),
                InputType.TYPE_CLASS_NUMBER, false);
        final EditText usernameField = addConnectionField(form,
                text("settings.username_label"), initialProfile == null
                        ? newProfileUsername
                        : initialProfile.username,
                InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_CAP_CHARACTERS, true);
        final EditText passwordField = addConnectionField(form,
                text("settings.password_label"), initialProfile == null
                        ? newProfilePassword : initialProfile.password,
                InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_PASSWORD, false);

        final Button connectSettingsButton = createSettingsButton(
                isRoipMode() ? 21 : 14, isRoipMode() ? 58 : 42);
        connectSettingsButton.setId(View.generateViewId());
        connectSettingsButton.setText(text("settings.save"));
        form.addView(connectSettingsButton, matchWidthWrapHeight());
        connectSettingsButton.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View view) {
                applyConnectionSettings(profileNameField, serverField, portField,
                        usernameField, passwordField, profileDraft, selectedProfileIndex);
            }
        });

        final Button backButton = createSettingsButton(isRoipMode() ? 21 : 13,
                isRoipMode() ? 58 : 40);
        backButton.setId(View.generateViewId());
        backButton.setText(text("settings.cancel"));
        form.addView(backButton, matchWidthWrapHeight());
        backButton.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View view) {
                showSettings();
            }
        });

        profileSpinner.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            @Override
            public void onItemSelected(AdapterView<?> parent, View view,
                                       int position, long id) {
                if (position <= 0 || position > profileDraft.size()) {
                    selectedProfileIndex[0] = -1;
                    deleteProfileButton.setEnabled(false);
                    setConnectionFieldValue(profileNameField, "");
                    setConnectionFieldValue(serverField, newProfileHost);
                    setConnectionFieldValue(portField, Integer.toString(newProfilePort));
                    setConnectionFieldValue(usernameField, newProfileUsername);
                    setConnectionFieldValue(passwordField, newProfilePassword);
                } else {
                    int selectedIndex = position - 1;
                    ServerProfile profile = profileDraft.get(selectedIndex);
                    selectedProfileIndex[0] = selectedIndex;
                    deleteProfileButton.setEnabled(true);
                    setConnectionFieldValue(profileNameField, profile.name);
                    setConnectionFieldValue(serverField, profile.host);
                    setConnectionFieldValue(portField, Integer.toString(profile.port));
                    setConnectionFieldValue(usernameField, profile.username);
                    setConnectionFieldValue(passwordField, profile.password);
                }
                setServerFeedback("", false);
            }

            @Override
            public void onNothingSelected(AdapterView<?> parent) {
                selectedProfileIndex[0] = -1;
                deleteProfileButton.setEnabled(false);
            }
        });

        newProfileButton.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View view) {
                selectedProfileIndex[0] = -1;
                profileSpinner.setSelection(0);
                setConnectionFieldValue(profileNameField, "");
                setConnectionFieldValue(serverField, "");
                setConnectionFieldValue(portField, Integer.toString(V1RxClient.SERVER_PORT));
                setConnectionFieldValue(usernameField, "");
                setConnectionFieldValue(passwordField, "");
                deleteProfileButton.setEnabled(false);
                setServerFeedback("", false);
                profileNameField.requestFocus();
            }
        });

        deleteProfileButton.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View view) {
                int selectedIndex = selectedProfileIndex[0];
                if (selectedIndex < 0 || selectedIndex >= profileDraft.size()) {
                    return;
                }
                ServerProfile removed = profileDraft.remove(selectedIndex);
                String activeName = preferences.getActiveServerProfileName();
                boolean activeNameStillExists = false;
                for (ServerProfile profile : profileDraft) {
                    if (profile.name.equals(activeName)) {
                        activeNameStillExists = true;
                        break;
                    }
                }
                if (removed.name.equals(activeName) && !activeNameStillExists) {
                    activeName = "";
                }
                if (!preferences.saveServerProfiles(profileDraft, activeName)) {
                    profileDraft.add(selectedIndex, removed);
                    setServerFeedback(text("settings.error_profile_delete_failed"), true);
                    return;
                }
                selectedProfileIndex[0] = -1;
                profileAdapter.clear();
                profileAdapter.add(text("settings.profile_none"));
                for (String label : profileDisplayNames(profileDraft)) {
                    profileAdapter.add(label);
                }
                profileSpinner.setSelection(0);
                setConnectionFieldValue(profileNameField, "");
                setConnectionFieldValue(serverField, newProfileHost);
                setConnectionFieldValue(portField, Integer.toString(newProfilePort));
                setConnectionFieldValue(usernameField, newProfileUsername);
                setConnectionFieldValue(passwordField, newProfilePassword);
                deleteProfileButton.setEnabled(false);
                setServerFeedback(text("settings.profile_deleted"), false);
            }
        });


        profileSpinner.setNextFocusUpId(profileSpinner.getId());
        profileSpinner.setNextFocusDownId(newProfileButton.getId());
        newProfileButton.setNextFocusUpId(profileSpinner.getId());
        newProfileButton.setNextFocusDownId(deleteProfileButton.getId());
        deleteProfileButton.setNextFocusUpId(newProfileButton.getId());
        deleteProfileButton.setNextFocusDownId(profileNameField.getId());
        profileNameField.setNextFocusUpId(deleteProfileButton.getId());
        profileNameField.setNextFocusDownId(serverField.getId());
        serverField.setNextFocusUpId(profileNameField.getId());
        serverField.setNextFocusDownId(portField.getId());
        portField.setNextFocusUpId(serverField.getId());
        portField.setNextFocusDownId(usernameField.getId());
        usernameField.setNextFocusUpId(portField.getId());
        usernameField.setNextFocusDownId(passwordField.getId());
        passwordField.setNextFocusUpId(usernameField.getId());
        passwordField.setNextFocusDownId(connectSettingsButton.getId());
        connectSettingsButton.setNextFocusUpId(passwordField.getId());
        connectSettingsButton.setNextFocusDownId(backButton.getId());
        backButton.setNextFocusUpId(connectSettingsButton.getId());
        backButton.setNextFocusDownId(backButton.getId());

        setContentView(panel);
        if (initialProfile == null) {
            profileSpinner.setSelection(0);
        }
        serverField.requestFocus();
        serverField.setSelection(serverField.length());
    }

    private ArrayList<String> profileDisplayNames(List<ServerProfile> profiles) {
        ArrayList<String> labels = new ArrayList<String>();
        for (int index = 0; index < profiles.size(); index++) {
            ServerProfile profile = profiles.get(index);
            int sameNameCount = 0;
            for (ServerProfile candidate : profiles) {
                if (candidate.name.equalsIgnoreCase(profile.name)) {
                    sameNameCount++;
                }
            }
            labels.add(sameNameCount > 1
                    ? profile.name + " #" + (index + 1) : profile.name);
        }
        return labels;
    }

    private ArrayAdapter<String> createProfileSpinnerAdapter(ArrayList<String> labels) {
        ArrayAdapter<String> adapter = new ArrayAdapter<String>(this,
                android.R.layout.simple_spinner_item, labels) {
            @Override
            public View getView(int position, View convertView, ViewGroup parent) {
                TextView selected = (TextView) super.getView(position, convertView, parent);
                selected.setTextColor(Color.rgb(231, 239, 243));
                if (isRoipMode()) {
                    selected.setTextSize(21);
                }
                selected.setSingleLine(true);
                selected.setEllipsize(TextUtils.TruncateAt.END);
                return selected;
            }

            @Override
            public View getDropDownView(int position, View convertView,
                                        ViewGroup parent) {
                TextView item = (TextView) super.getDropDownView(
                        position, convertView, parent);
                item.setTextColor(Color.BLACK);
                if (isRoipMode()) {
                    item.setTextSize(21);
                    item.setSingleLine(true);
                    item.setEllipsize(TextUtils.TruncateAt.END);
                    ViewGroup.LayoutParams popupItemParams = item.getLayoutParams();
                    if (popupItemParams == null) {
                        popupItemParams = new AbsListView.LayoutParams(
                                ViewGroup.LayoutParams.MATCH_PARENT,
                                ViewGroup.LayoutParams.WRAP_CONTENT);
                    } else {
                        popupItemParams.height = ViewGroup.LayoutParams.WRAP_CONTENT;
                    }
                    item.setLayoutParams(popupItemParams);
                    item.setMinHeight(dp(56));
                }
                item.setPadding(dp(12), dp(8), dp(12), dp(8));
                return item;
            }
        };
        adapter.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);
        return adapter;
    }

    private void setServerFeedback(String message, boolean error) {
        if (serverFeedbackView != null) {
            serverFeedbackView.setText(message);
            serverFeedbackView.setTextColor(error
                    ? Color.rgb(255, 101, 111) : Color.rgb(89, 226, 153));
        }
    }

    private void showPttSettings() {
        connectionSettingsVisible = false;
        audioSettingsVisible = false;
        pttSettingsVisible = true;
        capturingPttButton = false;
        awaitingCapturedKeyUp = false;
        captureFailed = false;

        LinearLayout panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setPadding(dp(isRoipMode() ? 7 : 12), dp(isRoipMode() ? 7 : 12),
                dp(isRoipMode() ? 7 : 12), dp(isRoipMode() ? 7 : 12));
        panel.setBackgroundColor(Color.rgb(9, 15, 22));

        TextView title = new TextView(this);
        title.setText(text("settings.ptt_title"));
        title.setTextColor(Color.rgb(231, 239, 243));
        title.setTextSize(isRoipMode() ? POC_FONT_TITLE : 20);
        title.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
        panel.addView(title, matchWidthWrapHeight());
        addVerticalSpace(panel, 8);

        settingsStatusView = new TextView(this);
        settingsStatusView.setTextColor(Color.rgb(196, 213, 221));
        settingsStatusView.setTextSize(isRoipMode() ? POC_FONT_HELP : 14);
        panel.addView(settingsStatusView, matchWidthWrapHeight());

        settingsKeyView = new TextView(this);
        settingsKeyView.setTextColor(Color.rgb(231, 239, 243));
        settingsKeyView.setTextSize(isRoipMode() ? POC_FONT_CONTROL : 19);
        settingsKeyView.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
        settingsKeyView.setSingleLine(!isRoipMode());
        if (!isRoipMode()) settingsKeyView.setEllipsize(TextUtils.TruncateAt.END);
        panel.addView(settingsKeyView, matchWidthWrapHeight());

        settingsMetaView = new TextView(this);
        settingsMetaView.setTextColor(Color.rgb(196, 213, 221));
        settingsMetaView.setTextSize(isRoipMode() ? POC_FONT_HELP : 13);
        panel.addView(settingsMetaView, matchWidthWrapHeight());
        addVerticalSpace(panel, 8);

        Button setPttButton = createSettingsButton(
                isRoipMode() ? POC_FONT_CONTROL : 15, isRoipMode() ? 56 : 40);
        setPttButton.setId(View.generateViewId());
        setPttButton.setText(text("settings.set_ptt_key"));
        panel.addView(setPttButton, matchWidthWrapHeight());
        setPttButton.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View view) {
                startPttButtonCapture();
            }
        });
        addVerticalSpace(panel, 5);

        Button resetPttButton = createSettingsButton(
                isRoipMode() ? POC_FONT_CONTROL : 15, isRoipMode() ? 56 : 40);
        resetPttButton.setId(View.generateViewId());
        resetPttButton.setText(text("android.ptt.reset_default"));
        panel.addView(resetPttButton, matchWidthWrapHeight());
        resetPttButton.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View view) {
                preferences.clearPttBinding();
                pttKeyMapped = false;
                activePttKeyCode = DEFAULT_PTT_KEY_CODE;
                activePttScanCode = 0;
                captureFailed = false;
                updateSettingsStatus();
                updatePttButton();
            }
        });
        addVerticalSpace(panel, 5);

        SeekBar pttLockTimerSlider = addPttTimerSlider(panel, true);
        SeekBar txTimerSlider = addPttTimerSlider(panel, false);
        addVerticalSpace(panel, 5);

        Button backButton = createSettingsButton(
                isRoipMode() ? POC_FONT_CONTROL : 15, isRoipMode() ? 56 : 40);
        backButton.setId(View.generateViewId());
        backButton.setText(text("settings.back"));
        panel.addView(backButton, matchWidthWrapHeight());
        backButton.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View view) {
                showSettings();
            }
        });

        setPttButton.setNextFocusDownId(resetPttButton.getId());
        setPttButton.setNextFocusUpId(setPttButton.getId());
        resetPttButton.setNextFocusUpId(setPttButton.getId());
        resetPttButton.setNextFocusDownId(pttLockTimerSlider.getId());
        pttLockTimerSlider.setNextFocusUpId(resetPttButton.getId());
        pttLockTimerSlider.setNextFocusDownId(txTimerSlider.getId());
        txTimerSlider.setNextFocusUpId(pttLockTimerSlider.getId());
        txTimerSlider.setNextFocusDownId(backButton.getId());
        backButton.setNextFocusUpId(txTimerSlider.getId());
        backButton.setNextFocusDownId(backButton.getId());

        ScrollView scrollView = new ScrollView(this);
        scrollView.setFillViewport(true);
        scrollView.addView(panel, new ScrollView.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        setContentView(scrollView);
        updateSettingsStatus();
        setPttButton.requestFocus();
    }

    private void applyConnectionSettings(EditText profileNameField,
                                         EditText serverField,
                                         EditText portField,
                                         EditText usernameField,
                                         EditText passwordField,
                                         ArrayList<ServerProfile> profileDraft,
                                         int[] selectedProfileIndex) {
        String profileName = profileNameField.getText().toString().trim();
        if (profileName.isEmpty()) {
            profileNameField.setError(text("settings.error_profile_name_required"));
            profileNameField.requestFocus();
            return;
        }

        String host = serverField.getText().toString().trim();
        if (host.isEmpty()) {
            serverField.setError(text("settings.error_server_required"));
            serverField.requestFocus();
            return;
        }

        int port;
        try {
            port = Integer.parseInt(portField.getText().toString().trim());
        } catch (NumberFormatException error) {
            portField.setError(text("settings.error_port_range"));
            portField.requestFocus();
            return;
        }
        if (port < 1 || port > 65535) {
            portField.setError(text("settings.error_port_range"));
            portField.requestFocus();
            return;
        }

        String callsign = AppPreferences.normalizeCallsign(
                usernameField.getText().toString().trim());
        if (callsign.isEmpty()) {
            usernameField.setError(text("settings.error_username_required"));
            usernameField.requestFocus();
            return;
        }

        int targetIndex = selectedProfileIndex[0];
        if (targetIndex < 0 || targetIndex >= profileDraft.size()) {
            targetIndex = -1;
        }
        for (int index = 0; index < profileDraft.size(); index++) {
            if (index != targetIndex &&
                    profileDraft.get(index).name.equalsIgnoreCase(profileName)) {
                profileNameField.setError(text("settings.error_profile_name_exists"));
                profileNameField.requestFocus();
                return;
            }
        }

        String password = passwordField.getText().toString();
        ServerProfile updatedProfile = new ServerProfile(
                profileName, host, port, callsign, password);
        ArrayList<ServerProfile> updatedProfiles =
                new ArrayList<ServerProfile>(profileDraft);
        if (targetIndex >= 0) {
            updatedProfiles.set(targetIndex, updatedProfile);
        } else {
            updatedProfiles.add(updatedProfile);
        }
        if (!preferences.saveServerProfiles(updatedProfiles, profileName)) {
            setServerFeedback(text("settings.error_profile_save_failed"), true);
            return;
        }

        serverHost = host;
        serverPort = port;
        serverUsername = callsign;
        serverPassword = password;
        preferences.saveConnectionSettings(serverHost, serverPort, serverUsername);
        showMainScreen();
        startRx();
    }

    private void setConnectionFieldValue(EditText field, String value) {
        String nextValue = value == null ? "" : value;
        if (field.getText().toString().equals(nextValue)) {
            return;
        }
        field.setText(nextValue);
        field.setSelection(field.length());
    }

    private EditText addConnectionField(LinearLayout form, String labelText,
                                        String initialValue, int inputType,
                                        boolean uppercaseCallsign) {
        boolean compact = isRoipMode();
        TextView label = new TextView(this);
        label.setText(labelText);
        label.setTextColor(compact
                ? Color.rgb(196, 213, 221) : Color.rgb(126, 148, 161));
        label.setTextSize(compact ? 20 : 11);
        if (compact) {
            label.setPadding(0, dp(2), 0, dp(2));
        }
        form.addView(label, matchWidthWrapHeight());

        EditText field = new EditText(this);
        field.setId(View.generateViewId());
        field.setSingleLine(true);
        field.setInputType(inputType);
        field.setCursorVisible(true);
        if (uppercaseCallsign) {
            field.setFilters(new InputFilter[] {new InputFilter() {
                @Override
                public CharSequence filter(CharSequence source, int start, int end,
                                           Spanned dest, int dstart, int dend) {
                    String entered = source.subSequence(start, end).toString();
                    String normalized = AppPreferences.normalizeCallsign(entered);
                    return normalized.equals(entered) ? null : normalized;
                }
            }});
        }
        field.setText(initialValue);
        field.setSelection(field.length());
        field.setTextColor(Color.rgb(231, 239, 243));
        field.setTextSize(compact ? 23 : 15);
        field.setPadding(dp(compact ? 8 : 10), dp(compact ? 4 : 0),
                dp(compact ? 8 : 10), dp(compact ? 4 : 0));
        if (compact) {
            field.setMinHeight(dp(62));
        }
        field.setBackground(buttonBackground(false));
        field.setOnFocusChangeListener(new View.OnFocusChangeListener() {
            @Override
            public void onFocusChange(View view, boolean hasFocus) {
                field.setBackground(buttonBackground(hasFocus));
            }
        });
        form.addView(field, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                compact ? ViewGroup.LayoutParams.WRAP_CONTENT : dp(42)));
        addVerticalSpace(form, 5);
        return field;
    }

    private SeekBar addAudioSettingSlider(LinearLayout form,
                                          final boolean microphoneGain) {
        final boolean compact = isRoipMode();
        final int maximum = microphoneGain
                ? AppPreferences.MAX_MIC_GAIN_PERCENT : 100;
        int initialValue = microphoneGain
                ? preferences.getMicGainPercent() : preferences.getRxVolumePercent();

        final TextView valueLabel = new TextView(this);
        valueLabel.setMaxLines(2);
        valueLabel.setText(audioSettingLabel(microphoneGain, initialValue));
        valueLabel.setTextColor(compact
                ? Color.rgb(196, 213, 221) : Color.rgb(126, 148, 161));
        valueLabel.setTextSize(compact ? POC_FONT_LABEL : 14);
        valueLabel.setPadding(0, dp(compact ? 1 : 4), 0, 0);
        form.addView(valueLabel, matchWidthWrapHeight());

        final SeekBar slider = new SeekBar(this);
        slider.setId(View.generateViewId());
        slider.setMax(maximum);
        slider.setProgress(initialValue);
        slider.setContentDescription(text(microphoneGain
                ? "android.audio.mic_description" : "android.audio.rx_description"));
        slider.setProgressTintList(ColorStateList.valueOf(Color.rgb(89, 226, 153)));
        slider.setThumbTintList(ColorStateList.valueOf(Color.rgb(231, 239, 243)));
        slider.setProgressBackgroundTintList(ColorStateList.valueOf(Color.rgb(66, 85, 96)));
        slider.setPadding(dp(5), 0, dp(5), 0);
        slider.setFocusable(true);
        slider.setFocusableInTouchMode(true);
        slider.setBackground(buttonBackground(false));
        slider.setOnFocusChangeListener(new View.OnFocusChangeListener() {
            @Override
            public void onFocusChange(View view, boolean hasFocus) {
                slider.setBackground(buttonBackground(hasFocus));
            }
        });
        form.addView(slider, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(compact ? 48 : 42)));
        addVerticalSpace(form, compact ? 1 : 4);
        if (microphoneGain) {
            TextView gainHint = new TextView(this);
            gainHint.setText(text("android.settings.gain_hint"));
            gainHint.setTextColor(Color.rgb(126, 148, 161));
            gainHint.setTextSize(compact ? POC_FONT_HELP : 11);
            form.addView(gainHint, matchWidthWrapHeight());
        }
        slider.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override
            public void onProgressChanged(SeekBar seekBar, int progress,
                                          boolean fromUser) {
                valueLabel.setText(audioSettingLabel(microphoneGain, progress));
                if (microphoneGain) {
                    preferences.saveMicGainPercent(progress);
                    if (rxClient != null) {
                        rxClient.setMicrophoneGainPercent(progress);
                    }
                } else {
                    preferences.saveRxVolumePercent(progress);
                    if (rxClient != null) {
                        rxClient.setPlaybackVolumePercent(progress);
                    }
                }
            }

            @Override
            public void onStartTrackingTouch(SeekBar seekBar) {
            }

            @Override
            public void onStopTrackingTouch(SeekBar seekBar) {
            }
        });
        return slider;
    }

    private SeekBar addAudioToneSlider(LinearLayout form, final boolean bass) {
        final String key = bass ? "settings.tx_bass" : "settings.tx_treble";
        final TextView valueLabel = new TextView(this);
        int initialValue = bass ? preferences.getTxBassPercent()
                : preferences.getTxTreblePercent();
        valueLabel.setText(text(key) + ": " + initialValue + "%");
        valueLabel.setMaxLines(2);
        valueLabel.setTextColor(Color.rgb(196, 213, 221));
        valueLabel.setTextSize(isRoipMode() ? POC_FONT_ADJUSTABLE_VALUE : 14);
        valueLabel.setPadding(0, dp(isRoipMode() ? 1 : 4), 0, 0);
        form.addView(valueLabel, matchWidthWrapHeight());

        final SeekBar slider = new SeekBar(this);
        slider.setId(View.generateViewId());
        slider.setMax(100);
        slider.setProgress(initialValue);
        slider.setContentDescription(text(key));
        slider.setProgressTintList(ColorStateList.valueOf(Color.rgb(89, 226, 153)));
        slider.setThumbTintList(ColorStateList.valueOf(Color.rgb(231, 239, 243)));
        slider.setProgressBackgroundTintList(ColorStateList.valueOf(Color.rgb(66, 85, 96)));
        slider.setPadding(dp(5), 0, dp(5), 0);
        slider.setFocusable(true);
        slider.setFocusableInTouchMode(true);
        slider.setBackground(buttonBackground(false));
        slider.setOnFocusChangeListener(new View.OnFocusChangeListener() {
            @Override
            public void onFocusChange(View view, boolean hasFocus) {
                slider.setBackground(buttonBackground(hasFocus));
            }
        });
        form.addView(slider, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(isRoipMode() ? 34 : 42)));
        addVerticalSpace(form, isRoipMode() ? 1 : 4);
        slider.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override
            public void onProgressChanged(SeekBar seekBar, int progress,
                                          boolean fromUser) {
                valueLabel.setText(text(key) + ": " + progress + "%");
                int bassValue = bass ? progress : preferences.getTxBassPercent();
                int trebleValue = bass ? preferences.getTxTreblePercent() : progress;
                preferences.saveTxTonePercent(bassValue, trebleValue);
                if (rxClient != null) {
                    rxClient.setTransmitTonePercent(bassValue, trebleValue);
                }
            }

            @Override
            public void onStartTrackingTouch(SeekBar seekBar) {
            }

            @Override
            public void onStopTrackingTouch(SeekBar seekBar) {
            }
        });
        return slider;
    }

    private SeekBar addPttTimerSlider(LinearLayout form, final boolean lockTimer) {
        final String key = lockTimer ? "settings.ptt_lock_timer" : "settings.tx_timer";
        final int maximumSeconds = lockTimer ? 60 : 300;
        final TextView valueLabel = new TextView(this);
        int initialValue = lockTimer ? preferences.getPttLockTimerSeconds()
                : preferences.getTxTimerSeconds();
        valueLabel.setText(text(key) + ": " + initialValue + " " +
                text("main.seconds_short"));
        valueLabel.setTextColor(Color.rgb(196, 213, 221));
        valueLabel.setTextSize(isRoipMode() ? POC_FONT_ADJUSTABLE_VALUE : 14);
        valueLabel.setPadding(0, dp(isRoipMode() ? 1 : 4), 0, 0);
        form.addView(valueLabel, matchWidthWrapHeight());

        final SeekBar slider = new SeekBar(this);
        slider.setId(View.generateViewId());
        slider.setMax(maximumSeconds - 1);
        slider.setProgress(initialValue - 1);
        slider.setContentDescription(text(key));
        slider.setProgressTintList(ColorStateList.valueOf(Color.rgb(89, 226, 153)));
        slider.setThumbTintList(ColorStateList.valueOf(Color.rgb(231, 239, 243)));
        slider.setProgressBackgroundTintList(ColorStateList.valueOf(Color.rgb(66, 85, 96)));
        slider.setPadding(dp(5), 0, dp(5), 0);
        slider.setFocusable(true);
        slider.setFocusableInTouchMode(true);
        slider.setBackground(buttonBackground(false));
        slider.setOnFocusChangeListener(new View.OnFocusChangeListener() {
            @Override
            public void onFocusChange(View view, boolean hasFocus) {
                slider.setBackground(buttonBackground(hasFocus));
            }
        });
        form.addView(slider, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(isRoipMode() ? 34 : 42)));
        addVerticalSpace(form, isRoipMode() ? 1 : 4);
        slider.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override
            public void onProgressChanged(SeekBar seekBar, int progress,
                                          boolean fromUser) {
                int seconds = progress + 1;
                valueLabel.setText(text(key) + ": " + seconds + " " +
                        text("main.seconds_short"));
                int lockSeconds = lockTimer ? seconds
                        : preferences.getPttLockTimerSeconds();
                int txSeconds = lockTimer ? preferences.getTxTimerSeconds() : seconds;
                preferences.savePttTimers(lockSeconds, txSeconds);
                if (rxClient != null) {
                    rxClient.setPttTimerSettings(lockSeconds, txSeconds, toggleMode);
                }
            }

            @Override
            public void onStartTrackingTouch(SeekBar seekBar) {
            }

            @Override
            public void onStopTrackingTouch(SeekBar seekBar) {
            }
        });
        return slider;
    }

    private String audioSettingLabel(boolean microphoneGain, int value) {
        return text(microphoneGain ? "main.mic_gain" : "main.rx_volume") + ": " +
                value + "%";
    }

    private void makeDpadFocusable(View view) {
        view.setFocusable(true);
        view.setFocusableInTouchMode(false);
    }

    private Button createSettingsButton(int textSize, int minHeight) {
        Button button = new Button(this);
        button.setTextSize(textSize);
        button.setTextColor(Color.rgb(231, 239, 243));
        button.setMinHeight(dp(minHeight));
        button.setPadding(dp(5), 0, dp(5), 0);
        button.setBackground(buttonBackground(false));
        makeDpadFocusable(button);
        button.setOnFocusChangeListener(new View.OnFocusChangeListener() {
            @Override
            public void onFocusChange(View view, boolean hasFocus) {
                button.setBackground(buttonBackground(hasFocus));
            }
        });
        return button;
    }

    private GradientDrawable buttonBackground(boolean focused) {
        GradientDrawable background = new GradientDrawable();
        background.setShape(GradientDrawable.RECTANGLE);
        background.setCornerRadius(dp(6));
        background.setColor(focused ? Color.rgb(43, 82, 99) : Color.rgb(23, 34, 43));
        background.setStroke(dp(focused ? 2 : 1), focused
                ? Color.rgb(105, 198, 224) : Color.rgb(66, 85, 96));
        return background;
    }

    private StateListDrawable displaySwitchDrawable(boolean track) {
        StateListDrawable states = new StateListDrawable();
        states.addState(new int[] {android.R.attr.state_checked},
                displaySwitchPart(track, true));
        states.addState(new int[0], displaySwitchPart(track, false));
        return states;
    }

    private GradientDrawable displaySwitchPart(boolean track, boolean checked) {
        GradientDrawable drawable = new GradientDrawable();
        drawable.setShape(track
                ? GradientDrawable.RECTANGLE : GradientDrawable.OVAL);
        if (track) {
            drawable.setCornerRadius(dp(8));
            drawable.setSize(dp(48), dp(16));
            drawable.setColor(checked
                    ? Color.rgb(48, 137, 96) : Color.rgb(77, 91, 100));
        } else {
            drawable.setSize(dp(24), dp(24));
            drawable.setColor(checked
                    ? Color.rgb(100, 230, 165) : Color.rgb(231, 239, 243));
            drawable.setStroke(dp(1), checked
                    ? Color.rgb(199, 255, 224) : Color.rgb(140, 158, 167));
        }
        return drawable;
    }

    private void addVerticalSpace(LinearLayout parent, int heightDp) {
        parent.addView(new View(this), new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(heightDp)));
    }

    private void startPttButtonCapture() {
        releasePtt();
        capturingPttButton = true;
        awaitingCapturedKeyUp = false;
        captureFailed = false;
        updateSettingsStatus();
    }

    private void updateSettingsStatus() {
        if (settingsStatusView == null || settingsKeyView == null ||
                settingsMetaView == null) {
            return;
        }
        if (capturingPttButton) {
            settingsStatusView.setText(isRoipMode()
                    ? text("settings.press_key_to_assign")
                    : text("android.ptt.capture_prompt"));
            settingsKeyView.setText(text("android.ptt.waiting"));
            settingsMetaView.setText(text("android.ptt.back_cancels"));
        } else if (captureFailed) {
            settingsStatusView.setText(text("android.ptt.unusable_key"));
            settingsKeyView.setText(pttKeyMapped ? pttKeyLabel()
                    : text("android.ptt.key_code") + DEFAULT_PTT_KEY_CODE);
            settingsMetaView.setText(isRoipMode()
                    ? text("android.ptt.try_again")
                    : text("android.ptt.previous_setting_active"));
        } else if (pttKeyMapped) {
            settingsStatusView.setText(text("android.ptt.key_saved"));
            settingsKeyView.setText(pttKeyLabel());
            settingsMetaView.setText(String.format(Locale.ROOT,
                    text("android.ptt.scan_hold_saved"), activePttScanCode));
        } else {
            settingsStatusView.setText(text("android.ptt.default_active"));
            settingsKeyView.setText(text("android.ptt.key_code") + DEFAULT_PTT_KEY_CODE);
            settingsMetaView.setText(text("android.ptt.set_button_hint"));
        }
    }

    private String pttKeyLabel() {
        return String.format(Locale.US, "%s (%d)",
                KeyEvent.keyCodeToString(activePttKeyCode), activePttKeyCode);
    }

    private CharSequence displayModeRowLabel() {
        String labelText = isRoipMode()
                ? text("android.main.display_mode_compact")
                : text("android.main.display_mode");
        SpannableString label = new SpannableString(labelText);
        int start = isRoipMode()
                ? labelText.indexOf("ROIP") : labelText.indexOf("FULL");
        int end = start + (isRoipMode() ? "ROIP".length() : "FULL".length());
        label.setSpan(new ForegroundColorSpan(Color.rgb(89, 226, 153)), start, end,
                Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        label.setSpan(new StyleSpan(Typeface.BOLD), start, end,
                Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        return label;
    }

    private void setDisplayMode(boolean fullDisplay) {
        int selectedMode = fullDisplay
                ? AppPreferences.DISPLAY_MODE_FULL : AppPreferences.DISPLAY_MODE_ROIP;
        if (displayMode == selectedMode) {
            return;
        }
        displayMode = selectedMode;
        preferences.saveDisplayMode(displayMode);
        buildMainScreen();
        showSettings();
    }

    private void showMainScreen() {
        settingsVisible = false;
        pttSettingsVisible = false;
        connectionSettingsVisible = false;
        audioSettingsVisible = false;
        generalSettingsVisible = false;
        capturingPttButton = false;
        awaitingCapturedKeyUp = false;
        settingsStatusView = null;
        settingsKeyView = null;
        settingsMetaView = null;
        setContentView(mainScreen);
        updateMainControls();
        updateVuMeter();
        uiHandler.removeCallbacks(vuMeterRefresh);
        uiHandler.post(vuMeterRefresh);
        settingsButton.requestFocus();
    }

    private boolean matchesActivePttKey(KeyEvent event) {
        return pttKeyMapped
                ? matchesKeyBinding(event, activePttKeyCode, activePttScanCode)
                : event.getKeyCode() == DEFAULT_PTT_KEY_CODE;
    }

    private boolean matchesKeyBinding(KeyEvent event, int keyCode, int scanCode) {
        return event.getKeyCode() == keyCode && event.getScanCode() == scanCode;
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions,
                                           int[] grantResults) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults);
        if (requestCode == REQUEST_RECORD_AUDIO) {
            if (grantResults.length > 0 &&
                    grantResults[0] == PackageManager.PERMISSION_GRANTED) {
                setStatusMessage("Microphone allowed; press and hold PTT to transmit");
            } else {
                setStatusMessage("Microphone permission denied; TX is unavailable");
            }
            updatePttButton();
        }
    }

    private boolean handlePttKeyInput(KeyEvent event, long source) {
        if (event.getAction() == KeyEvent.ACTION_DOWN) {
            handlePttInputDown(source, event.getRepeatCount() == 0);
            return true;
        }
        if (event.getAction() == KeyEvent.ACTION_UP) {
            if (pttInputState.isDown(source)) {
                finishPttInput(source);
            }
            return true;
        }
        return true;
    }

    private long hardwarePttInputSource(KeyEvent event) {
        return keyedPttInputSource(HARDWARE_PTT_SOURCE, event);
    }

    private long buttonKeyPttInputSource(KeyEvent event) {
        return keyedPttInputSource(BUTTON_KEY_PTT_SOURCE, event);
    }

    private long keyedPttInputSource(long category, KeyEvent event) {
        long device = ((long) event.getDeviceId() & 0x3fffffffL) << 32;
        long keyCode = ((long) event.getKeyCode() & 0xffffL) << 16;
        long scanCode = (long) event.getScanCode() & 0xffffL;
        return category | device | keyCode | scanCode;
    }

    private void handlePttInputDown(long source, boolean allowActivation) {
        observeTxTimeoutState();
        boolean activate = pttInputState.onDown(source, allowActivation);
        if (activate && activityResumed && !settingsVisible && !capturingPttButton) {
            if (toggleMode) {
                togglePttFromControl();
            } else {
                pressPtt();
            }
        } else {
            updateMainControls();
        }
    }

    private void finishPttInput(long source) {
        observeTxTimeoutState();
        touchPttSources.remove(source);
        boolean timeoutRelease = pttInputState.onUp(source);
        if (timeoutRelease) {
            requestTimedOutPttArmRelease();
            updateMainControls();
        } else if (!pttInputState.hasDownSources() && !toggleMode && pttHeld) {
            releasePtt();
        } else {
            updateMainControls();
        }
    }

    private boolean handlePttTouch(MotionEvent event) {
        int action = event.getActionMasked();
        if (action == MotionEvent.ACTION_DOWN ||
                action == MotionEvent.ACTION_POINTER_DOWN) {
            int pointerId = event.getPointerId(event.getActionIndex());
            long source = TOUCH_PTT_SOURCE | ((long) pointerId & 0xffffffffL);
            touchPttSources.add(source);
            handlePttInputDown(source, true);
            return true;
        }
        if (action == MotionEvent.ACTION_UP ||
                action == MotionEvent.ACTION_POINTER_UP) {
            int pointerId = event.getPointerId(event.getActionIndex());
            long source = TOUCH_PTT_SOURCE | ((long) pointerId & 0xffffffffL);
            finishPttInput(source);
            return true;
        }
        if (action == MotionEvent.ACTION_CANCEL) {
            List<Long> cancelledSources = new ArrayList<Long>(touchPttSources);
            for (Long source : cancelledSources) {
                finishPttInput(source);
            }
        }
        return true;
    }

    private void requestTimedOutPttArmRelease() {
        if (rxClient != null) {
            rxClient.requestPtt(false);
        }
    }

    private void pressPtt() {
        observeTxTimeoutState();
        if (pttInputState.isTimeoutReleasePending()) {
            updateMainControls();
            return;
        }
        if (pttHeld) {
            return;
        }
        if (rxClient == null || !rxClient.isPttAvailable()) {
            setStatusMessage("PTT unavailable until connected and channel is clear");
            updatePttButton();
            return;
        }
        if (!hasMicrophonePermission()) {
            setStatusMessage("Allow microphone access, then press PTT again");
            if (Build.VERSION.SDK_INT >= 23) {
                requestMicrophonePermission();
            }
            return;
        }
        pttHeld = true;
        rxClient.requestPtt(true);
        updateMainControls();
    }

    private void onToggleModeChanged(boolean enabled) {
        if (toggleMode == enabled) {
            return;
        }
        toggleMode = enabled;
        if (pttHeld) {
            releasePtt();
        }
        if (rxClient != null) {
            rxClient.setPttTimerSettings(preferences.getPttLockTimerSeconds(),
                    preferences.getTxTimerSeconds(), toggleMode);
        }
        updateMainControls();
    }

    private void togglePttFromControl() {
        if (pttHeld) {
            releasePtt();
        } else {
            pressPtt();
        }
    }

    private void releasePtt() {
        boolean timeoutReleaseSent = observeTxTimeoutState();
        pttHeld = false;
        if (rxClient != null && !timeoutReleaseSent &&
                !pttInputState.isTimeoutReleasePending()) {
            rxClient.requestPtt(false);
        }
        updateMainControls();
    }

    private boolean hasMicrophonePermission() {
        if(Build.VERSION.SDK_INT<23)return true;
        try{return ((Integer)Activity.class.getMethod("checkSelfPermission",String.class).invoke(this,Manifest.permission.RECORD_AUDIO))==PackageManager.PERMISSION_GRANTED;}catch(Exception e){return false;}
    }
    private void requestMicrophonePermission(){try{Activity.class.getMethod("requestPermissions",String[].class,int.class).invoke(this,new Object[]{new String[]{Manifest.permission.RECORD_AUDIO},REQUEST_RECORD_AUDIO});}catch(Exception e){setStatusMessage("Microphone permission request failed");}}

    private void configureAudioShortcut() {
        audioSettingsShortcutButton.setOnClickListener(view -> showAudioSettings(true));
        audioSettingsShortcutButton.setOnLongClickListener(view -> {
            boolean nextMuted = !isPlaybackMuted();
            RadioSessionService owner = sessionOwner;
            if (owner != null) owner.setPlaybackMuted(nextMuted);
            else if (historyService != null) historyService.setPlaybackMuted(nextMuted);
            else preferences.savePlaybackMuted(nextMuted);
            updateAudioShortcutState();
            return true;
        });
    }

    private boolean isPlaybackMuted() {
        RadioSessionService owner = sessionOwner;
        if (owner != null) return owner.isPlaybackMuted();
        if (historyService != null) return historyService.isPlaybackMuted();
        return preferences.getPlaybackMuted();
    }

    private void updateAudioShortcutState() {
        if (audioSettingsShortcutButton == null) return;
        boolean muted = isPlaybackMuted();
        int iconColor = muted && isRoipMode()
                ? Color.rgb(235, 24, 42) : Color.rgb(231, 239, 243);
        audioSettingsShortcutButton.setImageDrawable(new ToolbarIconDrawable(false, true,
                muted, iconColor));
        String state = muted ? text("audio.muted") : text("audio.mute");
        audioSettingsShortcutButton.setContentDescription(state + ". " + text("audio.shortcut_hint"));
    }

    private String appVersionName() {
        try {
            android.content.pm.PackageInfo info = getPackageManager().getPackageInfo(getPackageName(), 0);
            return info.versionName == null ? "" : info.versionName;
        } catch (android.content.pm.PackageManager.NameNotFoundException ignored) {
            return "";
        }
    }

    private String appBuildNumber() {
        try {
            return Integer.toString(getPackageManager()
                    .getPackageInfo(getPackageName(), 0).versionCode);
        } catch (android.content.pm.PackageManager.NameNotFoundException ignored) {
            return "";
        }
    }

    private void updateMainControls() {
        updateAudioShortcutState();
        observeTxTimeoutState();
        V1RxClient statusClient = rxClient;
        boolean statusConnected = statusClient != null && statusClient.isConnected();
        boolean statusFailed = statusLooksLikeFailure(statusMessage) ||
                hasSpecificConnectionError();
        if (statusView != null) {
            statusView.setText(mainStatusLabel(statusMessage, isRoipMode()));
            statusView.setTextColor(statusConnected ? Color.rgb(89, 226, 153)
                    : Color.rgb(255, 101, 111));
            if (isRoipMode()) {
                statusView.setBackground(compactStatusBackground(statusConnected,
                        statusFailed, statusView.hasFocus()));
            }
        }
        String endpointAddress = serverHost.isEmpty() ? "—" : serverHost + ":" + serverPort;
        if (compactEndpointView != null) {
            String compactProfileName = preferences.getActiveServerProfileName();
            compactEndpointView.setText(compactProfileName.isEmpty()
                    ? endpointAddress
                    : compactProfileName + " - " + endpointAddress);
            compactEndpointView.setContentDescription(text("settings.server_title") + ": " +
                    (compactProfileName.isEmpty()
                            ? endpointAddress
                            : compactProfileName + ", " + endpointAddress));
        }
        if (fullEndpointView != null) {
            String activeProfile = preferences.getActiveServerProfileName();
            fullEndpointView.setText(limitVisibleProfileName(activeProfile.isEmpty()
                    ? endpointAddress : activeProfile));
            if (fullEndpointCard != null) {
                View address = fullEndpointCard.findViewWithTag("full_endpoint_address");
                if (address instanceof TextView) {
                    ((TextView) address).setText(activeProfile.isEmpty()
                            ? "" : endpointAddress);
                }
            }
            if (fullEndpointCard != null) {
                fullEndpointCard.setContentDescription(text("settings.server_title") + ": " +
                        endpointAddress);
            }
            V1RxClient client = rxClient;
            boolean connected = client != null && client.isConnected();
            boolean failed = statusLooksLikeFailure(statusMessage) ||
                    hasSpecificConnectionError();
            String callsign = client == null ? "" : client.getCallsign();
            fullIdentityView.setText(callsign.isEmpty()
                    ? (serverUsername.isEmpty() ? "—" : serverUsername) : callsign);

            String talker = displayTalker(client);
            fullTalkerView.setText(talker == null ? text("main.no_talker") : talker);
            boolean channelBusy = client != null && client.isChannelBusy();
            boolean pttAvailable = client != null && client.isPttAvailable();
            fullChannelStateView.setText(!connected ? text("android.status.offline")
                    : (channelBusy ? text("main.channel_busy")
                    : (pttAvailable ? text("main.on_air")
                    : text("status.connecting"))));
            fullChannelStateView.setTextColor(channelBusy
                    ? Color.rgb(255, 190, 87) : Color.rgb(126, 148, 161));
            fullTalkerView.setTextColor(talker == null
                    ? Color.rgb(126, 148, 161) : Color.rgb(255, 190, 87));
            long packetCount = client == null ? 0 : client.getReceivedAudioPackets();
            fullRxCountView.setText(packetCount == 0
                    ? text("main.rx_waiting")
                    : text("main.rx_prefix") + packetCount);
            fullRxCountView.setTextColor(packetCount == 0
                    ? Color.rgb(126, 148, 161) : Color.rgb(89, 226, 153));
            fullStatusBadge.setBackground(statusBadgeBackground(connected, failed));
            statusView.setTextColor(connected ? Color.rgb(89, 226, 153)
                    : Color.rgb(255, 101, 111));
            fullStatusBadge.setContentDescription(text(connected
                    ? "main.disconnect" : "main.connect"));
        }
        if (toggleModeValueView != null) {
            toggleModeValueView.setText(text(toggleMode ? "main.ptt_lock_on" : "main.ptt_lock_off"));
            toggleModeValueView.setTextColor(toggleMode
                    ? Color.rgb(89, 226, 153) : Color.rgb(126, 148, 161));
        }
        if (statusView != null) {
            statusView.setContentDescription(text(statusConnected
                    ? "main.disconnect" : "main.connect"));
        }
        updatePttButton();
        scheduleTxUiRefresh();
    }

    private String limitVisibleProfileName(String name) {
        if (name == null) return "";
        int count = name.codePointCount(0, name.length());
        if (count <= 24) return name;
        int end = name.offsetByCodePoints(0, 23);
        return name.substring(0, end) + "...";
    }

    private String mainStatusLabel(String status, boolean compact) {
        V1RxClient client = rxClient;
        int reconnectSeconds = client == null ? 0 : client.getReconnectWaitSeconds();
        if (reconnectSeconds > 0) {
            String cause = connectionErrorLabel(
                    client == null ? null : client.getLastFailureKind());
            return (cause != null ? cause
                    : text(compact ? "status.reconnect_wait_short" : "status.reconnect_wait")) +
                    " " + reconnectSeconds + " s";
        }
        if (txTimedOutForUi) {
            return text("main.tx_timeout");
        }
        if (client != null && client.isTransmitting()) {
            int seconds = client.getTxRemainingSeconds();
            return seconds >= 0 ? String.format(Locale.ROOT,
                    text("android.status.tx_countdown"), seconds)
                    : text("status.transmitting");
        }
        if (compact && client != null && client.isConnected()) {
            String talker = displayTalker(client);
            if (client.isChannelBusy() && talker != null) {
                return talker;
            }
            String lower = status.toLowerCase(Locale.ROOT);
            if (lower.startsWith("talker active") || lower.startsWith("channel busy") ||
                    lower.startsWith("receiving opus")) {
                return text("status.online");
            }
            if (lower.startsWith("online as") && !client.isChannelBusy()) {
                String callsign = client.getCallsign();
                if (callsign == null || callsign.trim().isEmpty()) {
                    callsign = serverUsername;
                }
                return text("status.online") + " - " + callsign.trim();
            }
        }
        return localizedStatusLabel(status, compact);
    }

    private String displayTalker(V1RxClient client) {
        if (client == null || !client.isConnected()) {
            return null;
        }
        String talker = client.getActiveTalker();
        if (talker == null) {
            return null;
        }
        talker = talker.trim();
        if (talker.isEmpty() || "NONE".equalsIgnoreCase(talker) ||
                "UNKNOWN".equalsIgnoreCase(talker)) {
            return null;
        }
        return talker;
    }

    private boolean observeTxTimeoutState() {
        V1RxClient client = rxClient;
        long now = SystemClock.uptimeMillis();
        boolean timeoutReleaseSent = false;
        if (client != null) {
            long timeoutCount = client.getTxTimeoutCount();
            if (lastTxTimeoutCount < 0) {
                lastTxTimeoutCount = timeoutCount;
            } else if (timeoutCount != lastTxTimeoutCount) {
                lastTxTimeoutCount = timeoutCount;
                txTimeoutDisplayUntilMs = now + 3000;
                pttHeld = false;
                if (pttInputState.onTimeout()) {
                    requestTimedOutPttArmRelease();
                    timeoutReleaseSent = true;
                }
            }
            boolean transmitting = client.isTransmitting();
            if (transmitting) {
                txTimeoutDisplayUntilMs = 0;
            }
            txTimedOutForUi = pttInputState.isTimeoutReleasePending() ||
                    (now < txTimeoutDisplayUntilMs && !transmitting);
        } else {
            txTimedOutForUi = pttInputState.isTimeoutReleasePending() ||
                    now < txTimeoutDisplayUntilMs;
        }
        return timeoutReleaseSent;
    }

    private void scheduleTxUiRefresh() {
        V1RxClient client = rxClient;
        boolean shouldRefresh = activityResumed && client != null &&
                (client.isTransmitting() || client.isChannelBusy() ||
                        client.getReconnectWaitSeconds() > 0 ||
                        SystemClock.uptimeMillis() < txTimeoutDisplayUntilMs);
        if (shouldRefresh && !txUiRefreshScheduled) {
            txUiRefreshScheduled = true;
            uiHandler.postDelayed(txUiRefresh, 1000);
        } else if (!shouldRefresh && txUiRefreshScheduled) {
            uiHandler.removeCallbacks(txUiRefresh);
            txUiRefreshScheduled = false;
        }
    }

    private String desktopStatusLabel(String status) {
        return localizedStatusLabel(status, false);
    }

    private String localizedStatusLabel(String status, boolean compact) {
        ConnectionErrorClassifier.Kind kind = rxClient == null
                ? null : rxClient.getLastFailureKind();
        if (kind != null && statusLooksLikeFailure(status)) {
            String specific = connectionErrorLabel(kind);
            if (specific != null) return specific;
        }
        String lower = status.toLowerCase(Locale.ROOT);
        if (lower.startsWith("ptt unavailable")) {
            return text("android.status.ptt_not_ready");
        }
        if (lower.startsWith("allow microphone access")) {
            return text("android.ptt.allow_mic");
        }
        if (lower.startsWith("microphone permission denied")) {
            return text("status.mic_error");
        }
        if (lower.startsWith("failed:") || lower.contains("error") ||
                lower.contains("denied")) {
            return text("android.status.error");
        }
        if (lower.startsWith("transmitting")) {
            return text("status.transmitting");
        }
        if (lower.startsWith("talker active") || lower.startsWith("channel busy")) {
            return text("status.busy");
        }
        if (lower.startsWith("receiving opus")) {
            return text("status.rx_active");
        }
        if (lower.startsWith("online as")) {
            return text("status.online");
        }
        if (lower.startsWith("disconnecting")) {
            return text("android.status.stopping");
        }
        if (lower.contains("disconnected")) {
            return text("android.status.offline");
        }
        if (lower.startsWith("registering")) {
            return text("status.registering_udp");
        }
        if (lower.startsWith("authenticated")) {
            return text("status.authenticated");
        }
        if (lower.startsWith("connecting") || lower.startsWith("starting")) {
            return text("status.connecting");
        }
        if (lower.startsWith("microphone allowed")) {
            return text("android.status.mic_ready");
        }
        if (lower.startsWith("tx stopped")) {
            return text("android.status.tx_stopped");
        }
        if (lower.startsWith("finishing tx")) {
            return text("android.status.tx_finishing");
        }
        if (lower.contains("waiting")) {
            return text("android.status.waiting");
        }
        return text("android.status.error");
    }

    private String connectionErrorLabel(ConnectionErrorClassifier.Kind kind) {
        if (kind == null) return null;
        switch (kind) {
            case DNS: return text("status.error_dns");
            case TIMEOUT: return text("status.error_timeout");
            case TCP: return text("status.error_tcp");
            case AUTH_DENIED: return text("status.error_auth_denied");
            case INVALID_CALLSIGN: return text("status.error_callsign");
            case SERVER_REJECTED: return text("status.error_server");
            case CLOSED: return text("status.error_closed");
            case NONE:
            case OTHER:
            default: return null;
        }
    }

    private static boolean statusLooksLikeFailure(String status) {
        if (status == null) return false;
        String lower = status.toLowerCase(Locale.ROOT);
        return lower.startsWith("failed:") || lower.contains("error") ||
                lower.contains("denied") || lower.startsWith("connection lost");
    }

    private boolean hasSpecificConnectionError() {
        V1RxClient client = rxClient;
        if (client == null) return false;
        switch (client.getLastFailureKind()) {
            case DNS:
            case TIMEOUT:
            case TCP:
            case AUTH_DENIED:
            case INVALID_CALLSIGN:
            case SERVER_REJECTED:
            case CLOSED: return true;
            case NONE:
            case OTHER:
            default: return false;
        }
    }

    private void setStatusMessage(String message) {
        statusMessage = message;
        updateMainControls();
    }

    private String text(String key) {
        return texts.text(key, isRoipMode());
    }

    private String compactStatus(String status) {
        return localizedStatusLabel(status, true);
    }

    private void updatePttButton() {
        if (pttButton == null) {
            return;
        }
        boolean compact = isRoipMode();
        boolean available = rxClient != null && rxClient.isPttAvailable();
        boolean channelBusy = rxClient != null && rxClient.isChannelBusy();
        boolean transmitting = rxClient != null && rxClient.isTransmitting();
        boolean focused = pttButton.hasFocus();
        pttButton.setEnabled(true);
        if (txTimedOutForUi) {
            if (compact) {
                pttButton.setTextSize(14);
                pttButton.setText(text("main.tx_timeout") + "\n" +
                        text("main.tx_timeout_release"));
                pttButton.setTextColor(Color.rgb(255, 255, 255));
                pttButton.setBackground(compactPttBackground(Color.rgb(235, 24, 42),
                        Color.rgb(255, 101, 111), focused));
            } else {
                setDesktopPttState(text("main.tx_timeout") + "\n" +
                                text("main.tx_timeout_release"), 3, 1,
                        Color.rgb(100, 35, 43), Color.rgb(255, 101, 111));
            }
        } else if (transmitting || pttHeld) {
            if (compact) {
                pttButton.setTextSize(toggleMode ? 18 : 22);
                pttButton.setText(text("status.transmitting"));
                pttButton.setTextColor(Color.rgb(255, 255, 255));
                pttButton.setBackground(compactPttBackground(Color.rgb(235, 24, 42),
                        Color.rgb(255, 101, 111), focused));
            } else {
                int seconds = rxClient == null ? -1 : rxClient.getTxRemainingSeconds();
                String txLabel = text("status.transmitting");
                if (seconds >= 0) {
                    txLabel += "\n" + String.format(Locale.ROOT, "%d s", seconds);
                }
                setDesktopPttState(txLabel, 4, 2,
                        Color.rgb(100, 35, 43), Color.rgb(255, 101, 111));
            }
        } else if (channelBusy) {
            long busySeconds = rxClient == null ? 0L : rxClient.getChannelBusySeconds();
            if (compact) {
                pttButton.setTextSize(16);
                pttButton.setText(text("main.channel_busy") + "\n" + busySeconds + " s");
                pttButton.setBackground(compactPttBackground(Color.rgb(112, 75, 32),
                        Color.rgb(255, 190, 87), focused));
            } else {
                String talker = displayTalker(rxClient);
                String detail = talker == null
                        ? text("main.another_station_active")
                        : text("main.talker_prefix") + talker;
                setDesktopPttState(text("main.channel_busy") + "\n" + busySeconds + " s  " +
                        detail, 3, 1,
                        Color.rgb(82, 60, 31), Color.rgb(255, 190, 87));
            }
        } else if (!available) {
            if (compact) {
                pttButton.setText(text("android.status.ptt_not_ready"));
                pttButton.setBackground(compactPttBackground(Color.rgb(43, 65, 78),
                        Color.rgb(126, 148, 161), focused));
            } else {
                setDesktopPttState(text("status.connecting") + "\n" +
                                text("main.ptt_ready_online"), 2, 1,
                        Color.rgb(25, 38, 51), Color.rgb(43, 61, 76));
            }
        } else if (!hasMicrophonePermission()) {
            if (compact) {
                pttButton.setText(text("android.ptt.allow_mic"));
                pttButton.setBackground(compactPttBackground(Color.rgb(43, 65, 78),
                        Color.rgb(126, 148, 161), focused));
            } else {
                setDesktopPttState(text(toggleMode
                                ? "android.ptt.allow_mic_to_tap"
                                : "android.ptt.allow_mic_to_talk"),
                        2, 1, Color.rgb(25, 38, 51), Color.rgb(43, 61, 76));
            }
        } else if (compact) {
            pttButton.setTextSize(toggleMode ? 16 : 22);
            pttButton.setText(text(toggleMode
                    ? "main.tap_to_transmit" : "main.hold_to_talk"));
            pttButton.setTextColor(Color.rgb(255, 255, 255));
            pttButton.setBackground(compactPttBackground(Color.rgb(36, 112, 77),
                    Color.rgb(89, 226, 153), focused));
        } else {
            setDesktopPttState(text("main.tx_off") + "\n" + text(toggleMode
                            ? "main.tap_to_transmit" : "main.hold_to_talk"),
                    4, 2, Color.rgb(18, 76, 53), Color.rgb(89, 226, 153));
        }
    }

    private boolean isPttActivationKey(int keyCode) {
        return keyCode == KeyEvent.KEYCODE_DPAD_CENTER ||
                keyCode == KeyEvent.KEYCODE_ENTER ||
                keyCode == KeyEvent.KEYCODE_BUTTON_A ||
                keyCode == KeyEvent.KEYCODE_SPACE;
    }

    private void launchColdStartConnectionIfReady() {
        if (!RadioSessionLifecycle.shouldLaunchColdStart(activityResumed,
                sessionOwner != null, coldStartLaunchPending)) return;
        coldStartLaunchPending = false;
        if (!sessionOwner.claimColdStartLaunch()) return;
        if (!RadioSessionLifecycle.hasValidLaunchConfiguration(serverHost, serverPort,
                serverUsername)) {
            setStatusMessage(serverHost == null || serverHost.trim().isEmpty() ||
                    serverPort < 1 || serverPort > 65535
                    ? text("settings.error_server_required")
                    : text("settings.error_username_required"));
            return;
        }
        startRxNow();
    }

    private void toggleConnection() {
        if (rxClient != null && rxClient.isBusy()) {
            setStatusMessage("Disconnecting");
            RadioSessionService.requestStop(getApplicationContext());
        } else {
            startRx();
        }
    }

    private void startRx() {
        if (!RadioSessionLifecycle.hasValidLaunchConfiguration(serverHost, serverPort,
                serverUsername)) {
            setStatusMessage(serverHost == null || serverHost.trim().isEmpty() ||
                    serverPort < 1 || serverPort > 65535
                    ? text("settings.error_server_required")
                    : text("settings.error_username_required"));
            return;
        }
        requestNotificationPermissionIfNeeded();
        startRxNow();
    }

    private void requestNotificationPermissionIfNeeded() {
        boolean granted = Build.VERSION.SDK_INT < 33 ||
                checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) == PackageManager.PERMISSION_GRANTED;
        if (!RadioSessionLifecycle.shouldRequestNotificationPermission(Build.VERSION.SDK_INT,
                activityResumed, notificationPermissionRequested, granted)) return;
        notificationPermissionRequested = true;
        requestPermissions(new String[]{Manifest.permission.POST_NOTIFICATIONS},
                REQUEST_POST_NOTIFICATIONS);
    }

    private void startRxNow() {
        ++clientGeneration;
        setStatusMessage("Connecting to " + serverHost + ":" + serverPort);
        android.content.Intent intent = new android.content.Intent();
        intent.putExtra("host", serverHost);
        intent.putExtra("port", serverPort);
        intent.putExtra("callsign", serverUsername);
        intent.putExtra("password", serverPassword);
        intent.putExtra("autoReconnect", preferences.getAutoReconnectEnabled());
        intent.putExtra("rxVolume", preferences.getRxVolumePercent());
        intent.putExtra("micGain", preferences.getMicGainPercent());
        intent.putExtra("bass", preferences.getTxBassPercent());
        intent.putExtra("treble", preferences.getTxTreblePercent());
        intent.putExtra("pttLockSeconds", preferences.getPttLockTimerSeconds());
        intent.putExtra("txSeconds", preferences.getTxTimerSeconds());
        intent.putExtra("toggleMode", toggleMode);
        RadioSessionService.requestConnect(getApplicationContext(), intent);
        updateMainControls();
    }


    private void attachToSession() {
        RadioSessionService owner = sessionOwner;
        if (owner == null) return;
        historyService = owner.history();
        rxClient = owner.client();
        if (uiSessionListener == null) {
            uiSessionListener = new RadioSessionService.UiListener() {
                @Override public void onStatus(final String value) {
                    uiHandler.post(new Runnable() { @Override public void run() {
                        if (!activityResumed || isFinishing()) return;
                        setStatusMessage(value);
                        boolean txStopped = value.startsWith("TX stopped:");
                        boolean timedOut = rxClient != null && rxClient.isTxTimedOut();
                        if (pttHeld && !txStopped && !timedOut &&
                                (rxClient == null || !rxClient.isPttAvailable() || value.startsWith("Microphone TX failed:"))) releasePtt();
                    }});
                }
                @Override public void onStateChanged() {
                    uiHandler.post(new Runnable() { @Override public void run() {
                        if (activityResumed && !isFinishing()) {
                            RadioSessionService owner = sessionOwner;
                            rxClient = owner == null ? null : owner.client();
                            historyService = owner == null ? RadioSessionService.historyFor(getApplicationContext()) : owner.history();
                            updateMainControls();
                        }
                    }});
                }
            };
        }
        owner.attachUi(uiSessionListener);
    }

    private String currentHistoryUsage(){VoiceHistoryService.Snapshot s=historyService==null?null:historyService.snapshot();return s==null?"0.00 MB":HistoryUiSupport.formatBytes(s.usedBytes);}
    private void refreshHistorySettingsStatus(){if(historySettingsInfo!=null)historySettingsInfo.setText(text("history.limit")+": "+preferences.getHistoryLimitMb()+" MB · "+currentHistoryUsage());}

    private int defaultDisplayMode() {
        float density = getResources().getDisplayMetrics().density;
        float widthDp = getResources().getDisplayMetrics().widthPixels / density;
        float heightDp = getResources().getDisplayMetrics().heightPixels / density;
        return Math.min(widthDp, heightDp) <= 320f
                ? AppPreferences.DISPLAY_MODE_ROIP : AppPreferences.DISPLAY_MODE_FULL;
    }

    private boolean isRoipMode() {
        return displayMode == AppPreferences.DISPLAY_MODE_ROIP;
    }

    private LinearLayout.LayoutParams matchWidthWrapHeight() {
        return new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT);
    }

    private int dp(int value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }
}
