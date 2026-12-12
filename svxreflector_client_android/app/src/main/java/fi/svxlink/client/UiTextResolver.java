package fi.svxlink.client;

import java.util.Map;

final class UiTextResolver {
    static final String DEFAULT_LANGUAGE = "en";

    private UiTextResolver() {}

    static String resolve(Map<String, Map<String, String>> catalog, String language,
                          String key, boolean pocMode) {
        Map<String, String> selected = catalog.get(language);
        String value = pocMode ? value(selected, "poc." + key) : null;
        if (value == null) value = value(selected, key);
        if (value == null) value = value(catalog.get(DEFAULT_LANGUAGE), key);
        return value == null ? key : value;
    }

    private static String value(Map<String, String> translations, String key) {
        if (translations == null || key == null) return null;
        String value = translations.get(key);
        return value == null || value.isEmpty() ? null : value;
    }
}
