// Counted nouns with Arabic number agreement (G48, rulings 458 and 466; GLOSSARY.md, "Day-count strings"). The ONE place that builds "after N days" and
// "N minutes": neither the wall nor the phone page concatenates «يوم» or «دقيقة» after a number itself (the phone page twin is fed from the same rows of
// remote/protocol/vectors.json, section dayCount). Digits are Eastern Arabic; the tanween of the accusative follows rule R-TAN («اً»).
#pragma once

#include <QString>

namespace mithnah::common {

/// The line that says when an occasion comes: n at most 0 «اليوم»; 1 «غداً»; 2 «بعد يومين»; for n above 2 take r = n mod 100 when n is 100 or more, else r = n:
/// r = 0, 1 or 2 «بعد N يوم», r = 3 to 10 «بعد N أيام», r = 11 to 99 «بعد N يوماً» (so 100 is «بعد ١٠٠ يوم», 103 «بعد ١٠٣ أيام», 111 «بعد ١١١ يوماً»).
QString dayCountText(int n);

/// A length of time in minutes, as the object of a verb («انتظر ...»): n at most 1 «دقيقة واحدة»; 2 «دقيقتين»; for n above 2 the same r as above:
/// r = 3 to 10 «N دقائق», otherwise «N دقيقة» (so 5 is «٥ دقائق», 15 is «١٥ دقيقة»).
QString minutesText(int n);

}  // namespace mithnah::common
