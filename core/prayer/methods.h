// The 15 calculation methods of the old app (src/main/prayer-times/methods.js) as adhan 4.4.3 CalculationParameters, plus the "Auto"
// sentinel. The parameters live in code, not in content/data/methods.json, because that file does not record two values that change
// results: adhan's method string ("MoonsightingCommittee" switches on its special rules; JafariWide's string is "Jafari") and the
// rounding (Singapore rounds up). tests/unit/prayer checks every number here against methods.json and the golden fixture headers.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "prayer/adhan_port.h"

namespace mithnah::prayer {

/// "Auto": resolve the method from the coordinates (regions.h). Not a calculation method itself.
extern const char* const kAutoMethodId;

/// The 15 concrete method ids in the old app's display order (Jafari first).
const std::vector<std::string>& concreteMethodIds();
/// True for "Auto" and the 15 concrete ids (case-sensitive, like the old isValidMethodId).
bool isValidMethodId(const std::string& id);
/// Fresh parameters of a concrete method (the old factory output: madhab Shafi, no user adjustments), or nothing for an unknown id or
/// "Auto".
std::optional<adhan::CalculationParameters> methodParameters(const std::string& id);

}  // namespace mithnah::prayer
