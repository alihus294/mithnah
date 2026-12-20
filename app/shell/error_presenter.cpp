#include "shell/error_presenter.h"

#include <algorithm>

#include "errors/catalogue.h"
#include "shell/strings_ar.h"
#include "text/arabic_digits.h"

namespace mithnah::shell {

int ErrorPresenter::wordCount(const QString& text) {
    const QString t = text.simplified();
    return t.isEmpty() ? 0 : static_cast<int>(t.count(QLatin1Char(' '))) + 1;
}

int ErrorPresenter::readingTimeMs(const QString& title, const QString& hint, const QString& footer) {
    const int words = wordCount(title) + wordCount(hint) + wordCount(footer);
    return std::max(kReadMinMs, std::min(kReadMaxMs, kReadBaseMs + kReadPerWordMs * words));
}

ToastSpec ErrorPresenter::specFor(const std::string& code, int durationMs, const QString& supportContact) {
    const errors::ErrorInfo info = errors::describe(code);
    ToastSpec s;
    s.key = QString::fromStdString(code);
    s.kind = ToastSpec::Kind::Error;
    s.title = info.title;
    s.hint = info.hint;
    // The support number stays in Latin digits (the catalogue's rule) inside an LTR isolate so it reads as one number in RTL text.
    s.footer = strings::supportCodeLabel() + QStringLiteral(": ") + text::ltrIsolate(errors::supportNumberText(info.supportNumber));
    // D3: and, on a second line, who to call (an empty or blank contact is "none registered"): the support line when a contact is written, else
    // (ruling 559) the line that says to call whoever installed the device. Always after a hint (ruling 651): it is the line that carries the
    // number, even where the hint itself says «تواصل مع الدعم» (45 hints, reworded in 1.0.4 with the other shipped strings, ruling 461). One
    // exception (ruling 753): where the entry needs no action, «اتصل ...» must not stand under «لا تحتاج إلى فعل شيء», so with no contact written
    // there is no second line; the line with a written contact stays, since it only says where help is.
    const QString contact = supportContact.trimmed();
    if (!contact.isEmpty())
        s.footer += QLatin1Char('\n') + strings::supportContactLine(contact);
    else if (!info.needsNoAction)
        s.footer += QLatin1Char('\n') + strings::supportContactAskInstaller();
    s.durationMs = durationMs >= 0 ? durationMs : readingTimeMs(s.title, s.hint, s.footer);
    return s;
}

}  // namespace mithnah::shell
