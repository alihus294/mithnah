#include "hijri/calendar_id.h"

namespace mithnah::hijri {

const char* calendarIdToString(CalendarId id) {
    switch (id) {
    case CalendarId::Jafari: return "jafari";
    case CalendarId::UmmAlQura: return "umm-al-qura";
    case CalendarId::IslamicCivil: return "islamic-civil";
    }
    return "jafari";
}

std::optional<ParsedCalendarId> parseCalendarId(const std::string& text) {
    if (text == "jafari") return ParsedCalendarId{CalendarId::Jafari, false};
    if (text == "umm-al-qura") return ParsedCalendarId{CalendarId::UmmAlQura, false};
    if (text == "islamic-civil") return ParsedCalendarId{CalendarId::IslamicCivil, false};
    if (text == "intl-islamic" || text == "islamic" || text == "astronomical") return ParsedCalendarId{CalendarId::Jafari, true};
    if (text == "islamic-tbla") return ParsedCalendarId{CalendarId::IslamicCivil, true};
    return std::nullopt;
}

QString monthNameAr(int month) {
    switch (month) {
    case 1: return QStringLiteral("محرم");
    case 2: return QStringLiteral("صفر");
    case 3: return QStringLiteral("ربيع الأول");
    case 4: return QStringLiteral("ربيع الآخر");
    case 5: return QStringLiteral("جمادى الأولى");
    case 6: return QStringLiteral("جمادى الآخرة");
    case 7: return QStringLiteral("رجب");
    case 8: return QStringLiteral("شعبان");
    case 9: return QStringLiteral("رمضان");
    case 10: return QStringLiteral("شوال");
    case 11: return QStringLiteral("ذو القعدة");
    case 12: return QStringLiteral("ذو الحجة");
    default: return QString();
    }
}

}  // namespace mithnah::hijri
