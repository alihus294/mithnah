"""A configuration for the acceptance runs: a finished first run (no onboarding on top of the wall), method Auto, a city whose name the phone's city
search also finds. Every field core/config/schema.cpp writes is given, so the lenient parser has nothing to correct."""
import json
import os


def config(method="Auto", city=None):
    city = city or {"lat": 26.5196, "lng": 50.0115, "name": "القطيف"}
    return {
        "schemaVersion": 3,
        "location": city,
        "zone": "Asia/Riyadh",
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


def write(data_dir, **kw):
    """Writes config.json into the data folder and returns what was written."""
    c = config(**kw)
    os.makedirs(data_dir, exist_ok=True)
    with open(os.path.join(data_dir, "config.json"), "w", encoding="utf-8") as f:
        json.dump(c, f, ensure_ascii=False, indent=1)
    return c
