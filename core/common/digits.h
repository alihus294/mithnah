// The digits of the three scripts a keyboard here can give, read and written in one place.
#pragma once

#include <QString>

namespace mithnah::common {

/// The value 0-9 of an ASCII, Arabic-Indic (U+0660..) or Persian/Urdu (U+06F0..) digit; -1: not a digit.
constexpr int digitValue(char32_t u) {
    if (u >= U'0' && u <= U'9') return static_cast<int>(u - U'0');
    if (u >= 0x0660 && u <= 0x0669) return static_cast<int>(u - 0x0660);
    if (u >= 0x06F0 && u <= 0x06F9) return static_cast<int>(u - 0x06F0);
    return -1;
}

/// ASCII '0'-'9' become U+0660..U+0669; every other character is kept (Latin letters, ':' '/' and so on).
inline QString toArabicIndic(QString text) {
    for (QChar& c : text)
        if (c.unicode() >= '0' && c.unicode() <= '9') c = QChar(0x0660 + (c.unicode() - '0'));
    return text;
}

}  // namespace mithnah::common
