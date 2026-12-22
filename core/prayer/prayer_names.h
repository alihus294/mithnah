// The Arabic names of the prayer times, in ONE table (ruling 854 D9; GLOSSARY.md G41 and G11): the wall, the settings, the place card, the tracker and
// the change list (core/config/diff.cpp) take their words from here. The phone page keeps its own tables (remote/web/app.js, PRAYER_AR and
// TRACKER_PRAYER_AR); section prayerNames of remote/protocol/vectors.json holds both sides to the same words. Only the names are here: a sentence
// that mentions a prayer keeps its own text, and the weekday «الجمعة» belongs to the lists of weekdays.
// Plain UTF-8, header-only, no Qt: a reader makes its own QString (QString::fromUtf8). Each reader names the prayers it shows; it does not walk this file.
#pragma once

namespace mithnah::prayer::names {

struct Name {
    const char* key;      ///< the key of the config, the wall and the protocol
    const char* ar;       ///< the full name
    const char* shortAr;  ///< a shorter form for a narrow cell; nullptr when there is none
};

inline constexpr Name kFajr{"fajr", "الفجر", nullptr};
inline constexpr Name kSunrise{"sunrise", "الشروق", nullptr};
inline constexpr Name kDhuhr{"dhuhr", "الظهر", nullptr};
inline constexpr Name kAsr{"asr", "العصر", nullptr};
inline constexpr Name kMaghrib{"maghrib", "المغرب", nullptr};
inline constexpr Name kIsha{"isha", "العشاء", nullptr};
inline constexpr Name kMidnight{"midnight", "منتصف الليل", "الليل"};   // the wall's seventh cell shows the short form (G11; the glossary lint's exemption is keyed on this line's number)
inline constexpr Name kJumuah{"jumuah", "الجمعة", nullptr};             // the tracker's Friday prayer

/// Every name, for the tests that hold the table to the shared vectors.
inline constexpr Name kAll[] = {kFajr, kSunrise, kDhuhr, kAsr, kMaghrib, kIsha, kMidnight, kJumuah};

}  // namespace mithnah::prayer::names
