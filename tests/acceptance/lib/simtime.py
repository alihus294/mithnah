"""The time of day the update stages show the app (rulings 223-225): the app's quiet-time policy (core/update/quiet_time.h) never applies an update within
[prayer - 10 min, prayer + 30 min] of any of the five prayers, for ANY trigger, so a stage that waits for an update on the runner's real clock is red for
about 40 minutes around every prayer (the CI run 49179349352 usb-full: 01:58-02:13 UTC, Fajr in Qatif that day was 01:57 UTC).

The stages therefore choose WHEN the wall thinks it is: the time store's `correctionMs` (core/time/time_source.cpp: the wall's UTC is the OS time plus the stored
correction) shifts the app's clock FORWARD by less than a day, to a time of day picked here. Forward only: the store's last-seen stamp stays behind the new time, so
the wall shows no clock warning, and the build date stays behind it too. The launcher's own arming marker uses the raw OS clock and is not shifted.

Two targets, both in UTC (a prayer is an absolute instant; the seed zone only changes how it is written):
  SAFE_UTC_MINUTE   05:00 UTC = 08:00 in Riyadh: after sunrise (>= 03:20 UTC in the seeded city all year, Fajr + 30 min is before that) and before Dhuhr - 10 min
                    (>= 08:14 UTC all year): outside every prayer window for the whole run.
  inside_window_minute(date, lng)   Dhuhr + 3 min. Dhuhr is solar noon, estimated from the longitude and the equation of time (Spencer's series, about a minute);
                    a window is 40 minutes wide, so the estimate is always inside it with a wide margin on both sides.
Both are checked against the app's own decideQuiet for every day of a year by tests/acceptance/test_acceptance_lib.py's pinned values and by the probe the
ruling-224 report quotes; and a stage proves its own choice: the "inside" case fails if the update is applied, the "outside" case fails if it is not."""
import datetime
import math

SAFE_UTC_MINUTE = 5 * 60
INSIDE_AFTER_DHUHR_MIN = 3
DAY_MS = 24 * 3600 * 1000


def equation_of_time_min(day_of_year):
    """Minutes the sun is ahead of the mean sun (Spencer 1971, as used by every solar-noon table): +16.4 early November, -14.2 mid February."""
    b = 2 * math.pi * (day_of_year - 81) / 364.0
    return 9.87 * math.sin(2 * b) - 7.53 * math.cos(b) - 1.5 * math.sin(b)


def dhuhr_utc_minute(date, lng):
    """Solar noon of a calendar day at longitude `lng` (degrees east), minutes after 00:00 UTC (a float)."""
    return 720.0 - 4.0 * lng - equation_of_time_min(date.timetuple().tm_yday)


def inside_window_minute(date, lng):
    """A UTC minute of `date` that is inside the Dhuhr window of that day."""
    return int(round(dhuhr_utc_minute(date, lng))) + INSIDE_AFTER_DHUHR_MIN


def next_utc_minute(now_ms, minute_of_day_for):
    """The first instant (ms, UTC) at or after `now_ms` whose time of day is the minute `minute_of_day_for(date)` gives for its own date.
    Looks at today and tomorrow, so the answer is less than 24 hours ahead."""
    now = datetime.datetime.fromtimestamp(now_ms / 1000.0, tz=datetime.timezone.utc)
    for add in (0, 1):
        day = (now + datetime.timedelta(days=add)).date()
        t = datetime.datetime(day.year, day.month, day.day, tzinfo=datetime.timezone.utc) + datetime.timedelta(minutes=minute_of_day_for(day))
        ms = int(t.timestamp() * 1000)
        if ms >= now_ms:
            return ms
    raise AssertionError("unreachable: tomorrow's minute is always ahead")


def store_for(now_ms, target_ms):
    """(lastSeenUtcMs, correctionMs) for seed.write_time_store: the wall reads `target_ms` now, last seen one minute earlier than that."""
    corr = target_ms - now_ms
    if not 0 <= corr < DAY_MS:
        raise ValueError("the shift must be forward and less than a day: %d ms" % corr)
    return target_ms - 60000, corr


def safe_target(now_ms):
    return next_utc_minute(now_ms, lambda _day: SAFE_UTC_MINUTE)


def inside_window_target(now_ms, lng):
    return next_utc_minute(now_ms, lambda day: inside_window_minute(day, lng))
