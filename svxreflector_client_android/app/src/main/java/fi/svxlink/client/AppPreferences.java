package fi.svxlink.client;

import android.content.Context;
import android.content.SharedPreferences;
import android.util.Base64;

import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

final class AppPreferences {
    static final int DISPLAY_MODE_FULL = 0;
    static final int DISPLAY_MODE_ROIP = 1;
    static final int DEFAULT_RX_VOLUME_PERCENT = 100;
    static final int DEFAULT_MIC_GAIN_PERCENT = 100;
    static final int MAX_MIC_GAIN_PERCENT = 200;
    static final int DEFAULT_TX_BASS_PERCENT = 50;
    static final int DEFAULT_TX_TREBLE_PERCENT = 50;
    static final int DEFAULT_PTT_LOCK_TIMER_SECONDS =
            TxSafetyTimer.DEFAULT_PTT_LOCK_TIMER_SECONDS;
    static final int DEFAULT_TX_TIMER_SECONDS = TxSafetyTimer.DEFAULT_TX_TIMER_SECONDS;

    private static final String FILE_NAME = "svxreflector_client_settings";
    private static final String KEY_DISPLAY_MODE = "display_mode";
    private static final String KEY_SERVER_HOST = "server_host";
    private static final String KEY_SERVER_PORT = "server_port";
    private static final String KEY_SERVER_USERNAME = "server_username";
    private static final String KEY_LANGUAGE = "language";
    private static final String KEY_AUTO_RECONNECT = "auto_reconnect";
    private static final String KEY_HISTORY_RECORDING_ENABLED = "history_recording_enabled";
        private static final String KEY_PLAYBACK_MUTED = "playback_muted";
    private static final String KEY_HISTORY_LIMIT_MB = "history_limit_mb";
    private static final String KEY_HISTORY_PLAYBACK_SPEED_PERCENT = "history_playback_speed_percent";
    private static final String KEY_PTT_KEY_CODE = "ptt_key_code";
    private static final String KEY_PTT_SCAN_CODE = "ptt_scan_code";
    private static final String KEY_RX_VOLUME_PERCENT = "rx_volume_percent";
    private static final String KEY_MIC_GAIN_PERCENT = "mic_gain_percent";
    private static final String KEY_TX_BASS_PERCENT = "tx_bass_percent";
    private static final String KEY_TX_TREBLE_PERCENT = "tx_treble_percent";
    private static final String KEY_PTT_LOCK_TIMER_SECONDS = "ptt_lock_timer_seconds";
    private static final String KEY_TX_TIMER_SECONDS = "tx_timer_seconds";
    private static final String KEY_SERVER_PROFILES_VERSION = "server_profiles_version";
    private static final String KEY_SERVER_PROFILE_COUNT = "server_profile_count";
    private static final String KEY_ACTIVE_SERVER_PROFILE_NAME =
            "active_server_profile_name_base64";
    private static final int SERVER_PROFILES_VERSION = 1;

    private final SharedPreferences preferences;

    AppPreferences(Context context) {
        preferences = context.getSharedPreferences(FILE_NAME, Context.MODE_PRIVATE);
    }


    int getDisplayMode(int defaultMode) {
        int mode = preferences.getInt(KEY_DISPLAY_MODE, defaultMode);
        return mode == DISPLAY_MODE_FULL || mode == DISPLAY_MODE_ROIP
                ? mode : defaultMode;
    }

    void saveDisplayMode(int mode) {
        if (mode == DISPLAY_MODE_FULL || mode == DISPLAY_MODE_ROIP) {
            preferences.edit().putInt(KEY_DISPLAY_MODE, mode).apply();
        }
    }

    String getServerHost(String defaultHost) {
        String fallback = defaultHost == null ? "" : defaultHost;
        String host = preferences.getString(KEY_SERVER_HOST, fallback);
        return host == null || host.trim().isEmpty() ? fallback : host;
    }

    int getServerPort(int defaultPort) {
        int port = preferences.getInt(KEY_SERVER_PORT, defaultPort);
        return port >= 1 && port <= 65535 ? port : defaultPort;
    }

    String getServerUsername(String defaultUsername) {
        String username = preferences.getString(KEY_SERVER_USERNAME, defaultUsername);
        if (username == null) {
            return normalizeCallsign(defaultUsername);
        }
        String normalized = normalizeCallsign(username.trim());
        if (!normalized.equals(username)) {
            preferences.edit().putString(KEY_SERVER_USERNAME, normalized).apply();
        }
        return normalized;
    }

    void saveConnectionSettings(String host, int port, String username) {
        preferences.edit()
                .putString(KEY_SERVER_HOST, host)
                .putInt(KEY_SERVER_PORT, port)
                .putString(KEY_SERVER_USERNAME, normalizeCallsign(username))
                .apply();
    }

    List<ServerProfile> getServerProfiles() {
        try {
            if (preferences.getInt(KEY_SERVER_PROFILES_VERSION, -1) !=
                    SERVER_PROFILES_VERSION) {
                return new ArrayList<ServerProfile>();
            }
            int count = preferences.getInt(KEY_SERVER_PROFILE_COUNT, -1);
            if (count < 0 || count > ServerProfileSupport.MAX_PROFILES) {
                return new ArrayList<ServerProfile>();
            }

            List<ServerProfile> profiles = new ArrayList<ServerProfile>(count);
            for (int index = 0; index < count; index++) {
                String name = readProfileField(index, "name", ServerProfileSupport.MAX_NAME_BYTES);
                String host = readProfileField(index, "host", ServerProfileSupport.MAX_HOST_BYTES);
                String portText = readProfileField(index, "port", 16);
                String username = readProfileField(index, "username",
                        ServerProfileSupport.MAX_USERNAME_BYTES);
                String password = readProfileField(index, "password",
                        ServerProfileSupport.MAX_PASSWORD_BYTES);
                if (name == null || host == null || portText == null ||
                        username == null || password == null) {
                    return new ArrayList<ServerProfile>();
                }
                int port;
                try {
                    port = Integer.parseInt(portText);
                } catch (NumberFormatException invalidPort) {
                    return new ArrayList<ServerProfile>();
                }
                profiles.add(new ServerProfile(name, host, port, username, password));
            }
            List<ServerProfile> validated = ServerProfileSupport.normalizeAndValidate(profiles);
            return validated == null ? new ArrayList<ServerProfile>() : validated;
        } catch (ClassCastException | IllegalArgumentException invalidSettings) {
            return new ArrayList<ServerProfile>();
        }
    }

    String getActiveServerProfileName() {
        try {
            if (!preferences.contains(KEY_ACTIVE_SERVER_PROFILE_NAME)) {
                return "";
            }
            String encoded = preferences.getString(KEY_ACTIVE_SERVER_PROFILE_NAME, "");
            String activeName = decodeProfileString(encoded, ServerProfileSupport.MAX_NAME_BYTES);
            return activeName == null ? "" : activeName;
        } catch (ClassCastException | IllegalArgumentException invalidSettings) {
            return "";
        }
    }

    boolean saveServerProfiles(List<ServerProfile> profiles, String activeProfileName) {
        List<ServerProfile> normalized =
                ServerProfileSupport.normalizeAndValidate(profiles);
        String activeName = activeProfileName == null ? "" : activeProfileName;
        if (normalized == null ||
                (!activeName.isEmpty() &&
                        !ServerProfileSupport.containsProfileName(normalized, activeName))) {
            return false;
        }

        SharedPreferences.Editor editor = preferences.edit();
        for (int index = 0; index < ServerProfileSupport.MAX_PROFILES; index++) {
            for (String field : new String[] {"name", "host", "port", "username", "password"}) {
                editor.remove(profileKey(index, field));
            }
        }
        editor.putInt(KEY_SERVER_PROFILES_VERSION, SERVER_PROFILES_VERSION);
        editor.putInt(KEY_SERVER_PROFILE_COUNT, normalized.size());
        editor.putString(KEY_ACTIVE_SERVER_PROFILE_NAME,
                encodeProfileString(activeName));
        for (int index = 0; index < normalized.size(); index++) {
            ServerProfile profile = normalized.get(index);
            editor.putString(profileKey(index, "name"), encodeProfileString(profile.name));
            editor.putString(profileKey(index, "host"), encodeProfileString(profile.host));
            editor.putString(profileKey(index, "port"),
                    encodeProfileString(Integer.toString(profile.port)));
            editor.putString(profileKey(index, "username"),
                    encodeProfileString(profile.username));
            editor.putString(profileKey(index, "password"),
                    encodeProfileString(profile.password));
        }
        return editor.commit();
    }

    String getSavedServerPassword(String host, int port, String username, String fallback) {
        return ServerProfileSupport.resolvePassword(getServerProfiles(),
                getActiveServerProfileName(), host, port,
                username == null ? null : normalizeCallsign(username), fallback);
    }

    private String readProfileField(int index, String field, int maximumBytes) {
        String key = profileKey(index, field);
        if (!preferences.contains(key)) {
            return null;
        }
        String encoded = preferences.getString(key, null);
        if (encoded == null || encoded.length() > ((maximumBytes + 2) / 3) * 4) {
            return null;
        }
        return decodeProfileString(encoded, maximumBytes);
    }

    private static String profileKey(int index, String field) {
        return "profile_" + index + "_" + field + "_base64";
    }

    // Palautettava Base64-muoto on vain koodaus, ei salasanojen salaus.
    private static String encodeProfileString(String value) {
        return Base64.encodeToString(value.getBytes(StandardCharsets.UTF_8), Base64.NO_WRAP);
    }

    private static String decodeProfileString(String encoded, int maximumBytes) {
        if (encoded == null || encoded.length() > ((maximumBytes + 2) / 3) * 4) {
            return null;
        }
        byte[] bytes = Base64.decode(encoded, Base64.NO_WRAP);
        if (bytes.length > maximumBytes) {
            return null;
        }
        String value = new String(bytes, StandardCharsets.UTF_8);
        return Arrays.equals(bytes, value.getBytes(StandardCharsets.UTF_8)) ? value : null;
    }

    String getLanguage() {
        String language = preferences.getString(KEY_LANGUAGE, UiTextCatalog.DEFAULT_LANGUAGE);
        return language == null || language.trim().isEmpty()
                ? UiTextCatalog.DEFAULT_LANGUAGE : language;
    }

    void saveLanguage(String language) {
        String value = language == null || language.trim().isEmpty()
                ? UiTextCatalog.DEFAULT_LANGUAGE : language.trim();
        preferences.edit().putString(KEY_LANGUAGE, value).apply();
    }

    boolean getPlaybackMuted() { return preferences.getBoolean(KEY_PLAYBACK_MUTED, false); }
    void savePlaybackMuted(boolean muted) { preferences.edit().putBoolean(KEY_PLAYBACK_MUTED, muted).apply(); }

    boolean getHistoryRecordingEnabled() { return preferences.getBoolean(KEY_HISTORY_RECORDING_ENABLED, true); }
    void saveHistoryRecordingEnabled(boolean enabled) { preferences.edit().putBoolean(KEY_HISTORY_RECORDING_ENABLED, enabled).apply(); }
    int getHistoryLimitMb() { return clamp(preferences.getInt(KEY_HISTORY_LIMIT_MB, 100), 10, 2000); }
    void saveHistoryLimitMb(int megabytes) { preferences.edit().putInt(KEY_HISTORY_LIMIT_MB, clamp(megabytes, 10, 2000)).apply(); }
    int getHistoryPlaybackSpeedPercent() {
        int speed=preferences.getInt(KEY_HISTORY_PLAYBACK_SPEED_PERCENT,100);
        return speed==75||speed==100||speed==150||speed==200?speed:100;
    }
    void saveHistoryPlaybackSpeedPercent(int percent) {
        if(percent==75||percent==100||percent==150||percent==200) preferences.edit().putInt(KEY_HISTORY_PLAYBACK_SPEED_PERCENT,percent).apply();
    }

    boolean getAutoReconnectEnabled() {
        return preferences.getBoolean(KEY_AUTO_RECONNECT, true);
    }

    void saveAutoReconnectEnabled(boolean enabled) {
        preferences.edit().putBoolean(KEY_AUTO_RECONNECT, enabled).apply();
    }

    static String normalizeCallsign(String callsign) {
        if (callsign == null) {
            return "";
        }
        StringBuilder normalized = new StringBuilder(callsign.length());
        for (int index = 0; index < callsign.length(); index++) {
            char character = callsign.charAt(index);
            if (character >= 'a' && character <= 'z') {
                character = (char) (character - ('a' - 'A'));
            } else if (character == 'ä') {
                character = 'Ä';
            } else if (character == 'ö') {
                character = 'Ö';
            } else if (character == 'å') {
                character = 'Å';
            }
            normalized.append(character);
        }
        return normalized.toString();
    }

    boolean hasCustomPttBinding() {
        return preferences.contains(KEY_PTT_KEY_CODE);
    }

    int getPttKeyCode(int defaultKeyCode) {
        return preferences.getInt(KEY_PTT_KEY_CODE, defaultKeyCode);
    }

    int getPttScanCode() {
        return preferences.getInt(KEY_PTT_SCAN_CODE, 0);
    }

    void savePttBinding(int keyCode, int scanCode) {
        preferences.edit()
                .putInt(KEY_PTT_KEY_CODE, keyCode)
                .putInt(KEY_PTT_SCAN_CODE, scanCode)
                .apply();
    }

    void clearPttBinding() {
        preferences.edit()
                .remove(KEY_PTT_KEY_CODE)
                .remove(KEY_PTT_SCAN_CODE)
                .apply();
    }

    int getRxVolumePercent() {
        return clamp(preferences.getInt(KEY_RX_VOLUME_PERCENT,
                DEFAULT_RX_VOLUME_PERCENT), 0, 100);
    }

    void saveRxVolumePercent(int volumePercent) {
        preferences.edit().putInt(KEY_RX_VOLUME_PERCENT,
                clamp(volumePercent, 0, 100)).apply();
    }

    int getMicGainPercent() {
        return clamp(preferences.getInt(KEY_MIC_GAIN_PERCENT,
                DEFAULT_MIC_GAIN_PERCENT), 0, MAX_MIC_GAIN_PERCENT);
    }

    void saveMicGainPercent(int gainPercent) {
        preferences.edit().putInt(KEY_MIC_GAIN_PERCENT,
                clamp(gainPercent, 0, MAX_MIC_GAIN_PERCENT)).apply();
    }

    int getTxBassPercent() {
        return clamp(preferences.getInt(KEY_TX_BASS_PERCENT,
                DEFAULT_TX_BASS_PERCENT), 0, 100);
    }

    int getTxTreblePercent() {
        return clamp(preferences.getInt(KEY_TX_TREBLE_PERCENT,
                DEFAULT_TX_TREBLE_PERCENT), 0, 100);
    }

    void saveTxTonePercent(int bass, int treble) {
        preferences.edit()
                .putInt(KEY_TX_BASS_PERCENT, clamp(bass, 0, 100))
                .putInt(KEY_TX_TREBLE_PERCENT, clamp(treble, 0, 100))
                .apply();
    }

    int getPttLockTimerSeconds() {
        return TxSafetyTimer.clampLockSeconds(preferences.getInt(
                KEY_PTT_LOCK_TIMER_SECONDS, DEFAULT_PTT_LOCK_TIMER_SECONDS));
    }

    int getTxTimerSeconds() {
        return TxSafetyTimer.clampTxSeconds(preferences.getInt(
                KEY_TX_TIMER_SECONDS, DEFAULT_TX_TIMER_SECONDS));
    }

    void savePttTimers(int lockSeconds, int txSeconds) {
        preferences.edit()
                .putInt(KEY_PTT_LOCK_TIMER_SECONDS,
                        TxSafetyTimer.clampLockSeconds(lockSeconds))
                .putInt(KEY_TX_TIMER_SECONDS, TxSafetyTimer.clampTxSeconds(txSeconds))
                .apply();
    }

    private static int clamp(int value, int min, int max) {
        return Math.max(min, Math.min(max, value));
    }
}
