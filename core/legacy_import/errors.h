// Error and notice codes of core/legacy_import (stable "area.reason" strings; 3D's catalogue maps them to Arabic text).
#pragma once

namespace mithnah::legacy_import {

// --- errors: the legacy file is not imported (it is never modified either) ------------------------------------------------------
/// The legacy file is larger than the old app accepted (1 MiB of text): the old app reset to defaults, so nothing is imported.
inline constexpr const char kErrTooLarge[] = "legacy_import.too_large";
/// Not JSON, or JSON whose top level is not an object.
inline constexpr const char kErrCorrupt[] = "legacy_import.corrupt";
/// schemaVersion above 2: written by an old-app build newer than any we know. Nothing is imported.
inline constexpr const char kErrFutureSchema[] = "legacy_import.future_schema";
/// The legacy file could not be read because of a passing OS condition (lock, antivirus). Retry later: NOT "no legacy file".
inline constexpr const char kErrTransient[] = "legacy_import.transient";
/// The legacy file could not be read for another OS reason.
inline constexpr const char kErrIo[] = "legacy_import.io";
/// cities.json could not be parsed (programming/packaging error; the caller still has its defaults).
inline constexpr const char kErrCityTable[] = "legacy_import.city_table";

// --- notices: the file was imported, but something the old app showed or stored did not come over unchanged --------------------
/// The old settings PIN hash was dropped (scrypt hashes cannot be verified by the new app); the operator sets a new PIN.
inline constexpr const char kNoticePinDropped[] = "legacy_import.pin_dropped";
/// Kiosk lock was on; it is turned off because no PIN came over (a lock without a PIN could not be opened).
inline constexpr const char kNoticeKioskLockOff[] = "legacy_import.kiosk_lock_off";
/// A non-zero global Hijri day offset (calendarDayOffset) was dropped (DIRECTOR-VERDICT: replaced by the per-month correction).
inline constexpr const char kNoticeHijriOffsetDropped[] = "legacy_import.hijri_offset_dropped";
/// A dropped calendar id was mapped to its equivalent (intl-islamic -> jafari). The displayed day does not move.
inline constexpr const char kNoticeCalendarRemapped[] = "legacy_import.calendar_remapped";
/// islamic-tbla was mapped to islamic-civil: the displayed Hijri day is one LESS than before (hijri/calendar_id.h).
inline constexpr const char kNoticeCalendarDayShift[] = "legacy_import.calendar_day_shift";
/// The location was outside the new bounds (lat +-90, lng +-180, not (0,0)): the default location is used and onboarding reruns.
inline constexpr const char kNoticeLocationInvalid[] = "legacy_import.location_invalid";
/// The location name was not displayable text; the nearest city's name is used instead.
inline constexpr const char kNoticeLocationNameReplaced[] = "legacy_import.location_name_replaced";
/// The time zone was taken from the nearest city in the offline city table (informational: the old file had no zone).
inline constexpr const char kNoticeZoneFromCity[] = "legacy_import.zone_from_nearest_city";
/// A prayer-time adjustment outside +-60 minutes was reset to 0.
inline constexpr const char kNoticeAdjustmentReset[] = "legacy_import.adjustment_reset";
/// A free text held characters the wall may not show (controls, bidi/format characters, lone surrogates): they were removed or,
/// for line breaks and tabs, replaced by a space.
inline constexpr const char kNoticeTextCleaned[] = "legacy_import.text_cleaned";
/// A free text had nothing displayable left: the field's default is used (or the imam list entry is dropped).
inline constexpr const char kNoticeTextDropped[] = "legacy_import.text_dropped";
/// The marja id is not in the shipped marja list: no marja is selected.
inline constexpr const char kNoticeMarjaUnknown[] = "legacy_import.marja_unknown";
/// A GPS provenance field (locationAccuracyMeters/Source/FixedAt) was outside the new rules and was dropped.
inline constexpr const char kNoticeGpsProvenanceDropped[] = "legacy_import.gps_provenance_dropped";

}  // namespace mithnah::legacy_import
