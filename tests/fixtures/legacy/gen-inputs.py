#!/usr/bin/env python3
"""Writes the legacy prayer-config.json input fixtures (prayer-config/*.input.json). Deterministic; run with python3 -I.

The files are what the old Electron app wrote (2-space JSON, schema 2), plus hand-edited and damaged variants. Expected outputs are
NOT generated here: *.old-view.json comes from the old app's own code (gen-old-views.sh), *.expected.json is written by hand from the
mapping table in core/legacy_import/config_mapping.h."""
import hashlib
import json
import os

HERE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "prayer-config")

# A fake PIN hash in the real old format salt(32 hex)$scrypt(128 hex); the leak test checks no part of it ever appears in an output.
SALT = hashlib.sha256(b"mithnah-test-salt").hexdigest()[:32]
HASH = hashlib.sha512(b"mithnah-test-scrypt").hexdigest()
PIN_HASH = SALT + "$" + HASH


def features(**over):
    f = {"maghribPivot": True, "announcementBanner": False, "ramadanCountdown": True, "qiblaDisplay": False,
         "autoContentToday": False, "autoLaunch": False, "kioskLock": False, "settingsPin": False, "configBackup": True,
         "largeText": True}
    f.update(over)
    return f


def defaults():
    # src/main/prayer-times/defaults.js defaultConfig(), as save() wrote it on first run.
    return {"schemaVersion": 2, "location": {"lat": 32.0256, "lng": 44.3269, "name": "Najaf"}, "method": "Jafari",
            "madhab": "Shafi", "fiqh": "shia", "marja": None, "onboardingCompleted": False, "locationAccuracyMeters": None,
            "locationSource": None, "locationFixedAt": None, "calendar": "jafari", "calendarDayOffset": 0,
            "maghribDelayMinutes": 0, "mosqueName": "مئذنة", "hideAsr": False, "hideIsha": False, "occasionOverride": "auto",
            "clockFormat": "12", "adjustmentsMinutes": {"fajr": 0, "sunrise": 0, "dhuhr": 0, "asr": 0, "maghrib": 0, "isha": 0},
            "announcementText": "", "announcementAutoHideSeconds": 0, "settingsPinHash": None, "supportContact": "",
            "imamName": "", "imamList": [], "features": features()}


def write(name, obj):
    with open(os.path.join(HERE, name + ".input.json"), "w", encoding="utf-8", newline="\n") as f:
        f.write(json.dumps(obj, ensure_ascii=False, indent=2) + "\n")


def main():
    os.makedirs(HERE, exist_ok=True)
    write("defaults-v2", defaults())

    t = defaults()
    t.update({"location": {"lat": 25.3833, "lng": 49.5833, "name": "الأحساء"}, "method": "JafariWide", "marja": "sistani",
              "onboardingCompleted": True, "locationAccuracyMeters": 35, "locationSource": "phone-gps",
              "locationFixedAt": "2026-03-01T18:20:00.000Z", "calendar": "intl-islamic", "calendarDayOffset": 1,
              "maghribDelayMinutes": 10, "mosqueName": "حسينية الإمام الحسن", "hideIsha": True, "clockFormat": "12",
              "adjustmentsMinutes": {"fajr": 2, "sunrise": 0, "dhuhr": 3, "asr": 0, "maghrib": 4, "isha": -2},
              "announcementText": "مجلس العزاء بعد صلاة العشاء", "announcementAutoHideSeconds": 600,
              "settingsPinHash": PIN_HASH, "supportContact": "أبو علي 0551234567", "imamName": "الشيخ محمد",
              "imamList": ["الشيخ محمد", "السيد حسن"],
              "features": features(announcementBanner=True, kioskLock=True, settingsPin=True, autoLaunch=True)})
    write("typical-v2", t)

    v1 = defaults()
    v1.update({"schemaVersion": 1, "calendar": "islamic-tbla", "onboardingCompleted": True,
               "location": {"lat": 33.3152, "lng": 44.3661, "name": "Baghdad"}, "features": features(largeText=False)})
    write("schema1", v1)

    # A 0.1.x file: no schemaVersion, few fields (coerce fills the rest).
    write("schema0", {"location": {"lat": 32.6160, "lng": 44.0249, "name": "Karbala"}, "method": "Jafari",
                      "mosqueName": "  مسجد الكوفة  ", "features": {"largeText": False, "qiblaDisplay": True}})

    hi = defaults()
    hi.update({"location": {"lat": 90, "lng": 180, "name": "N" * 120}, "maghribDelayMinutes": 60,
               "announcementAutoHideSeconds": 3600, "clockFormat": "24", "occasionOverride": "eid", "hideAsr": True,
               "madhab": "Hanafi", "fiqh": "sunni", "method": "MoonsightingCommittee", "calendar": "islamic-civil",
               "adjustmentsMinutes": {k: 60 for k in ["fajr", "sunrise", "dhuhr", "asr", "maghrib", "isha"]},
               "mosqueName": "م" * 120, "announcementText": "ع" * 240, "supportContact": "ص" * 200, "imamName": "إ" * 120,
               "imamList": ["إمام " + str(i) for i in range(1, 42)], "locationAccuracyMeters": 1000000,
               "locationSource": "manual", "locationFixedAt": "x" * 40,
               "features": features(maghribPivot=False, ramadanCountdown=False, configBackup=False, largeText=False,
                                    qiblaDisplay=True, autoContentToday=True)})
    write("bounds-max", hi)

    lo = defaults()
    lo.update({"location": {"lat": -90, "lng": -180, "name": "S"}, "maghribDelayMinutes": 0, "announcementAutoHideSeconds": 0,
               "adjustmentsMinutes": {k: -60 for k in ["fajr", "sunrise", "dhuhr", "asr", "maghrib", "isha"]},
               "occasionOverride": "normal", "calendar": "umm-al-qura", "method": "Auto", "locationAccuracyMeters": 0})
    write("bounds-min", lo)

    # Hand-edited past every bound; values in the forms JavaScript's Number() accepts.
    ob = defaults()
    ob.update({"location": {"lat": 91, "lng": 44.0, "name": "Nowhere"}, "maghribDelayMinutes": "75",
               "announcementAutoHideSeconds": 99999, "calendarDayOffset": -2, "method": "MWL", "marja": "unknown-marja",
               "adjustmentsMinutes": {"fajr": 61, "sunrise": -61, "dhuhr": 1e300, "asr": " 7 ", "maghrib": True, "isha": [3]},
               "mosqueName": "م" * 130, "announcementText": "ع" * 250, "supportContact": "ص" * 210, "imamName": "إ" * 130,
               "imamList": ["أحمد", "احمد", "أحمد", "", 5, "  علي  "], "locationAccuracyMeters": 1000001,
               "locationSource": "satellite", "locationFixedAt": "٢٠٢٦", "clockFormat": 12, "hideAsr": "true",
               "settingsPinHash": "0" * 64, "features": features(settingsPin=True, unknownFlag=True)})
    ob["retiredKey"] = {"fridayKhutbahTimer": True}
    write("out-of-bounds", ob)

    z = defaults()
    z.update({"location": {"lat": 0, "lng": 0, "name": "Null Island"}, "onboardingCompleted": True})
    write("zero-location", z)

    w = defaults()
    w.update({"mosqueName": "​​", "announcementText": "a" * 239 + "\U0001F54C", "imamName": "‫الشيخ‬",
              "supportContact": "سطر1\nسطر2", "location": {"lat": 32.0256, "lng": 44.3269, "name": ""},
              "imamList": ["‎", "حسن‏", "حسن"], "onboardingCompleted": True})
    write("wall-text", w)

    # Near the antimeridian: the nearest city is across +-180 degrees (Fiji/Tonga region).
    a = defaults()
    a.update({"location": {"lat": -18.1, "lng": -179.99, "name": "Antimeridian"}, "onboardingCompleted": True})
    write("antimeridian", a)

    # The remaining edges: the old app's one unbounded string (location.name, 121 units), the imam list's 16 KB budget (40 names of
    # 120 characters: len*4 = 480 each, so the old coerce stops after 34), a locationFixedAt one over the new 40-character limit.
    be = defaults()
    be.update({"location": {"lat": 33.0, "lng": 44.0, "name": "L" * 121}, "onboardingCompleted": True,
               "imamList": [("%02d" % i) + "ب" * 118 for i in range(1, 41)], "locationSource": "timezone",
               "locationFixedAt": "y" * 41})
    write("bounds-extra", be)

    fs = defaults()
    fs["schemaVersion"] = 3
    write("future-schema", fs)

    s2 = defaults()
    s2["schemaVersion"] = "2"
    s2["features"] = features(largeText=False)
    write("schema-string", s2)


if __name__ == "__main__":
    main()
