package fi.svxlink.client;

import android.content.Context;

import org.json.JSONException;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

final class UiTextCatalog {
    static final String DEFAULT_LANGUAGE = UiTextResolver.DEFAULT_LANGUAGE;

    private final Map<String, Map<String, String>> catalog;
    private String language = DEFAULT_LANGUAGE;

    UiTextCatalog(Context context, String selectedLanguage) {
        try (InputStream input = context.getAssets().open("ui_texts.json");
             ByteArrayOutputStream output = new ByteArrayOutputStream()) {
            byte[] buffer = new byte[4096];
            int count;
            while ((count = input.read(buffer)) != -1) {
                output.write(buffer, 0, count);
            }
            JSONObject json = new JSONObject(new String(output.toByteArray(), StandardCharsets.UTF_8));
            Map<String, Map<String, String>> parsed = new HashMap<>();
            java.util.Iterator<String> locales = json.keys();
            while (locales.hasNext()) {
                String locale = locales.next();
                JSONObject translations = json.optJSONObject(locale);
                if (translations == null) continue;
                Map<String, String> entries = new HashMap<>();
                java.util.Iterator<String> keys = translations.keys();
                while (keys.hasNext()) {
                    String key = keys.next();
                    String value = translations.optString(key, null);
                    if (value != null) entries.put(key, value);
                }
                parsed.put(locale, entries);
            }
            catalog = Collections.unmodifiableMap(parsed);
        } catch (IOException | JSONException error) {
            throw new IllegalStateException("Could not load ui_texts.json", error);
        }
        setLanguage(selectedLanguage);
    }

    String language() {
        return language;
    }

    boolean setLanguage(String selectedLanguage) {
        if (selectedLanguage == null || !catalog.containsKey(selectedLanguage)) {
            selectedLanguage = DEFAULT_LANGUAGE;
        }
        boolean changed = !language.equals(selectedLanguage);
        language = selectedLanguage;
        return changed;
    }

    String text(String key) {
        return text(key, false);
    }

    String text(String key, boolean pocMode) {
        return resolve(catalog, language, key, pocMode);
    }

    static String resolve(Map<String, Map<String, String>> catalog, String language,
                          String key, boolean pocMode) {
        return UiTextResolver.resolve(catalog, language, key, pocMode);
    }

    String languageName(String languageCode) {
        if ("en".equals(languageCode)) {
            return text("settings.language_english");
        }
        if ("fi".equals(languageCode)) {
            return text("settings.language_finnish");
        }
        return languageCode;
    }

    String[] languageCodes() {
        List<String> codes = new ArrayList<>();
        codes.addAll(catalog.keySet());
        Collections.sort(codes);
        return codes.toArray(new String[0]);
    }
}
