package fi.svxlink.client;

import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Set;

final class ServerProfile {
    final String name;
    final String host;
    final int port;
    final String username;
    final String password;

    ServerProfile(String name, String host, int port, String username, String password) {
        this.name = name;
        this.host = host;
        this.port = port;
        this.username = username;
        this.password = password;
    }
}

final class ServerProfileSupport {
    static final int MAX_PROFILES = 64;
    static final int MAX_NAME_BYTES = 256;
    static final int MAX_HOST_BYTES = 1024;
    static final int MAX_USERNAME_BYTES = 256;
    static final int MAX_PASSWORD_BYTES = 4096;
    static final long MAX_PROFILE_STORAGE_BYTES = 512L * 1024L;

    private ServerProfileSupport() {
    }

    static List<ServerProfile> normalizeAndValidate(List<ServerProfile> profiles) {
        if (profiles == null || profiles.size() > MAX_PROFILES) {
            return null;
        }

        List<ServerProfile> normalized = new ArrayList<ServerProfile>(profiles.size());
        Set<String> names = new HashSet<String>();
        long estimatedBytes = 256;
        for (ServerProfile profile : profiles) {
            if (profile == null || profile.name == null || profile.host == null ||
                    profile.username == null || profile.password == null ||
                    isBlank(profile.name) || isBlank(profile.host) ||
                    isBlank(profile.username) || profile.port < 1 || profile.port > 65535) {
                return null;
            }

            String username = uppercaseUsername(profile.username);
            if (!fitsUtf8(profile.name, MAX_NAME_BYTES) ||
                    !fitsUtf8(profile.host, MAX_HOST_BYTES) ||
                    !fitsUtf8(username, MAX_USERNAME_BYTES) ||
                    !fitsUtf8(profile.password, MAX_PASSWORD_BYTES) ||
                    !names.add(profile.name)) {
                return null;
            }

            estimatedBytes += encodedLength(profile.name) + encodedLength(profile.host) +
                    encodedLength(Integer.toString(profile.port)) + encodedLength(username) +
                    encodedLength(profile.password) + 384;
            if (estimatedBytes > MAX_PROFILE_STORAGE_BYTES) {
                return null;
            }
            normalized.add(new ServerProfile(profile.name, profile.host, profile.port,
                    username, profile.password));
        }
        return normalized;
    }

    static boolean containsProfileName(List<ServerProfile> profiles, String name) {
        if (profiles == null || name == null || name.isEmpty()) {
            return false;
        }
        for (ServerProfile profile : profiles) {
            if (profile.name.equals(name)) {
                return true;
            }
        }
        return false;
    }

    static String resolvePassword(List<ServerProfile> profiles, String activeName,
                                  String host, int port, String username,
                                  String fallback) {
        if (profiles == null || host == null || username == null || port < 1 || port > 65535) {
            return fallback;
        }

        if (activeName != null && !activeName.isEmpty()) {
            for (ServerProfile profile : profiles) {
                if (profile.name.equals(activeName) &&
                        matchesIdentity(profile, host, port, username)) {
                    return profile.password;
                }
            }
        }

        String matchingPassword = null;
        boolean matched = false;
        for (ServerProfile profile : profiles) {
            if (!matchesIdentity(profile, host, port, username)) {
                continue;
            }
            if (matched && !matchingPassword.equals(profile.password)) {
                return fallback;
            }
            matchingPassword = profile.password;
            matched = true;
        }
        return matched ? matchingPassword : fallback;
    }

    private static boolean matchesIdentity(ServerProfile profile, String host, int port,
                                           String username) {
        return profile.host.equals(host) && profile.port == port &&
                uppercaseUsername(profile.username).equals(uppercaseUsername(username));
    }

    private static boolean fitsUtf8(String value, int maximumBytes) {
        byte[] bytes = value.getBytes(StandardCharsets.UTF_8);
        return bytes.length <= maximumBytes &&
                value.equals(new String(bytes, StandardCharsets.UTF_8));
    }

    private static long encodedLength(String value) {
        long bytes = value.getBytes(StandardCharsets.UTF_8).length;
        return ((bytes + 2L) / 3L) * 4L;
    }

    private static boolean isBlank(String value) {
        return value.trim().isEmpty();
    }

    private static String uppercaseUsername(String username) {
        StringBuilder uppercase = new StringBuilder(username.length());
        for (int index = 0; index < username.length(); index++) {
            char character = username.charAt(index);
            if (character >= 'a' && character <= 'z') {
                character = (char) (character - ('a' - 'A'));
            } else if (character == 'ä') {
                character = 'Ä';
            } else if (character == 'ö') {
                character = 'Ö';
            } else if (character == 'å') {
                character = 'Å';
            }
            uppercase.append(character);
        }
        return uppercase.toString();
    }
}
