#include "theme/theme_controller.h"

namespace mithnah::theme {

Occasion ThemeController::occasion() const { return autoMode_ ? auto_ : override_; }

void ThemeController::setOverride(const QString& occasionOverride) {
    const Occasion before = occasion();
    const bool known = occasionOverride == QLatin1String("normal") || occasionOverride == QLatin1String("shahadah") ||
                       occasionOverride == QLatin1String("wiladah") || occasionOverride == QLatin1String("eid");
    autoMode_ = !known;
    override_ = known ? parseOccasion(occasionOverride) : Occasion::Normal;
    if (before != occasion()) emit changed();
}

void ThemeController::setAutoOccasion(Occasion occasion) {
    const Occasion before = this->occasion();
    auto_ = occasion;
    if (before != this->occasion()) emit changed();
}

void ThemeController::setTextSize(const QString& textSize) {
    const double before = textScale();
    textSize_ = (textSize == QLatin1String("normal") || textSize == QLatin1String("x-large")) ? textSize : QStringLiteral("large");
    if (before != textScale()) emit changed();
}

}  // namespace mithnah::theme
