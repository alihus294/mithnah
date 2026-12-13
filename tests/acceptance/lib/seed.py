"""A configuration for the acceptance runs: a finished first run (no onboarding on top of the wall), method Auto, a city whose name the phone's city
search also finds. Every field core/config/schema.cpp writes is given, so the lenient parser has nothing to correct."""
import base64
import hashlib
import json
import os
import time

# Offset (seconds east of UTC) -> a zone of the bundled content/tz that has that offset all year. The wall reads Windows' clock fields AS the config's zone
# (core/time/time_source.cpp deriveFromOs): a seed zone that is not the machine's own zone makes the time 3 hours wrong on a UTC runner, before the build
# time, and the wall shows the clock-date warning (kTimeWarningBeforeBuild) on a correct date. The runs seed the zone the machine is really in.
ZONES_BY_OFFSET = {0: "UTC", 10800: "Asia/Riyadh", 14400: "Asia/Dubai"}


def machine_zone():
    off = time.localtime().tm_gmtoff or 0
    if off in ZONES_BY_OFFSET:
        return ZONES_BY_OFFSET[off]
    return "Asia/Riyadh"      # a machine in some other zone: the seed keeps the mosque default and the wall then (rightly) warns


def config(method="Auto", city=None, zone=None):
    city = city or {"lat": 26.5196, "lng": 50.0115, "name": "القطيف"}
    return {
        "schemaVersion": 3,
        "location": city,
        "zone": zone or machine_zone(),
        "method": method,
        "madhab": "Shafi",
        "fiqh": "shia",
        "marja": None,
        "onboardingCompleted": True,
        "locationAccuracyMeters": None,
        "locationSource": "city",
        "locationFixedAt": None,
        "calendar": "jafari",
        "hijriCorrection": None,
        "maghribDelayMinutes": 0,
        "mosqueName": "مسجد الاختبار",
        "hideAsr": False,
        "hideIsha": False,
        "occasionOverride": "auto",
        "clockFormat": "24",
        "adjustmentsMinutes": {"fajr": 0, "sunrise": 0, "dhuhr": 0, "asr": 0, "maghrib": 0, "isha": 0},
        "announcementText": "",
        "announcementAutoHideSeconds": 0,
        "supportContact": "",
        "imamName": "",
        "imamList": [],
        "textSize": "large",
        "update": {"auto": True},
        "features": {"maghribPivot": True, "ramadanCountdown": True, "configBackup": True, "announcementBanner": True, "qiblaDisplay": True,
                     "autoContentToday": True, "autoLaunch": False, "kioskLock": False},
    }


def write_time_store(data_dir, last_seen_utc_ms, correction_ms=0):
    """time.json (core/time/file_time_store.h): a CONFIRMED time store (no "unconfirmed" flag, an intact main file), last seen at the given instant.
    lastSeen in the future makes the wall warn about its clock on purpose (kTimeWarningBeforeLastSeen)."""
    os.makedirs(data_dir, exist_ok=True)
    with open(os.path.join(data_dir, "time.json"), "w", encoding="utf-8") as f:
        json.dump({"schema": 1, "lastSeenUtcMs": int(last_seen_utc_ms), "correctionMs": int(correction_ms)}, f)


def write_pin(data_dir, pin="2468"):
    """secrets.json with a settings PIN (core/security/secrets_store.h; PBKDF2-HMAC-SHA256 over the UTF-8 digits, 120000 iterations, 16-byte salt) and
    nothing else: the settings and pairing screens then show their PIN gate. Test value only."""
    salt = os.urandom(16)
    h = hashlib.pbkdf2_hmac("sha256", pin.encode("utf-8"), salt, 120000, 32)
    doc = {"schema": 1, "seq": 1, "pin": {"kdf": "pbkdf2-hmac-sha256", "iterations": 120000, "salt": base64.b64encode(salt).decode("ascii"),
                                           "hash": base64.b64encode(h).decode("ascii")}}
    os.makedirs(data_dir, exist_ok=True)
    with open(os.path.join(data_dir, "secrets.json"), "w", encoding="utf-8") as f:
        json.dump(doc, f)


def write(data_dir, **kw):
    """Writes config.json into the data folder and returns what was written."""
    c = config(**kw)
    os.makedirs(data_dir, exist_ok=True)
    with open(os.path.join(data_dir, "config.json"), "w", encoding="utf-8") as f:
        json.dump(c, f, ensure_ascii=False, indent=1)
    return c
