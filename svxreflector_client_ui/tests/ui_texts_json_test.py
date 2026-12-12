import json
import pathlib
import sys


class DuplicateKeyError(ValueError):
    pass


def reject_duplicate_keys(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise DuplicateKeyError(f"duplicate JSON object key: {key}")
        result[key] = value
    return result


def load_strict(text):
    return json.loads(text, object_pairs_hook=reject_duplicate_keys)


def main():
    duplicate_fixture = '{"en":{"history.play":"PLAY","history.play":"PLAY"}}'
    try:
        load_strict(duplicate_fixture)
    except DuplicateKeyError:
        pass
    else:
        raise AssertionError("duplicate-key fixture was silently accepted")

    catalog_path = pathlib.Path(sys.argv[1])
    catalog = load_strict(catalog_path.read_text(encoding="utf-8"))
    if set(catalog) != {"en", "fi"}:
        raise AssertionError("catalog must contain exactly en and fi")
    if set(catalog["en"]) != set(catalog["fi"]):
        raise AssertionError("English and Finnish catalog keys differ")
    for locale in ("en", "fi"):
        if any(not isinstance(value, str) or not value.strip()
               for value in catalog[locale].values()):
            raise AssertionError(f"empty or non-text translation in {locale}")

    expected = {
        "en": {
            "history.title": "VOICE HISTORY",
            "history.play": "PLAY",
            "history.pause": "PAUSE",
            "history.stop": "STOP",
            "main.connect": "Connect",
            "main.disconnect": "Disconnect",
            "main.tx_timeout": "TX TIMEOUT",
            "status.connecting": "CONNECTING",
            "status.transmitting": "TRANSMITTING",
            "main.another_station_active": "ANOTHER STATION ACTIVE",
            "main.talker_prefix": "TALKER: ",
            "main.settings_accessibility": "Settings",
            "poc.history.latest": "LIST.LAST.",
        },
        "fi": {
            "history.title": "PUHEHISTORIA",
            "history.play": "TOISTA",
            "history.pause": "TAUKO",
            "history.stop": "PYSÄYTÄ",
            "main.connect": "Yhdistä",
            "main.disconnect": "Katkaise yhteys",
            "main.tx_timeout": "TX-AIKA LOPPUI",
            "status.connecting": "YHDISTETÄÄN",
            "status.transmitting": "LÄHETTÄÄ",
            "main.another_station_active": "TOINEN ASEMA PUHUU",
            "main.talker_prefix": "PUHUJA: ",
            "main.settings_accessibility": "Asetukset",
            "poc.history.latest": "KUUNT.VIIM.",
        },
    }
    for locale, entries in expected.items():
        for key, value in entries.items():
            if catalog[locale].get(key) != value:
                raise AssertionError(f"unexpected {locale}.{key} translation")


if __name__ == "__main__":
    main()
