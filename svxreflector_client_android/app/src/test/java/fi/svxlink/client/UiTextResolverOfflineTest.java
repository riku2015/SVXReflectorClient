package fi.svxlink.client;

import java.util.HashMap;
import java.util.Map;

public final class UiTextResolverOfflineTest {
    private static void expect(String expected, String actual, String name) {
        if (!expected.equals(actual)) {
            throw new AssertionError(name + ": expected <" + expected + ">, got <" + actual + ">");
        }
    }

    public static void main(String[] args) {
        Map<String, Map<String, String>> catalog = new HashMap<>();
        Map<String, String> en = new HashMap<>();
        en.put("common", "Common English");
        en.put("poc.common", "Compact English");
        en.put("englishOnly", "English fallback");
        Map<String, String> fi = new HashMap<>();
        fi.put("common", "Yhteinen suomi");
        fi.put("poc.common", "POC suomeksi");
        fi.put("englishOnly", "Valitun kielen arvo");
        catalog.put("en", en);
        catalog.put("fi", fi);

        expect("POC suomeksi", UiTextResolver.resolve(catalog, "fi", "common", true),
                "Finnish POC override");
        expect("Compact English", UiTextResolver.resolve(catalog, "en", "common", true),
                "English POC override");
        expect("Yhteinen suomi", UiTextResolver.resolve(catalog, "fi", "common", false),
                "Full uses common selected-locale text");
        fi.remove("poc.common");
        expect("Yhteinen suomi", UiTextResolver.resolve(catalog, "fi", "common", true),
                "Missing POC key uses common selected-locale text");
        expect("Valitun kielen arvo", UiTextResolver.resolve(catalog, "fi", "englishOnly", true),
                "Selected-locale common text precedes English");
        fi.remove("englishOnly");
        expect("English fallback", UiTextResolver.resolve(catalog, "fi", "englishOnly", true),
                "Missing selected-locale common text falls back to English");
        expect("unknown.key", UiTextResolver.resolve(catalog, "fi", "unknown.key", false),
                "Unknown key remains identifiable");
    }
}
