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
    // (ruling 559) the line that says to call whoever installed the device. Ruling 631: one instruction in a message, so a hint that already
    // says whom to contact (about 25 of the catalogue's, until the 1.0.4 pass over the shipped strings, ruling 461) gets no second line.
    if (!errors::hintNamesWhomToContact(info.hint)) {
        const QString contact = supportContact.trimmed();
        s.footer += QLatin1Char('\n') + (contact.isEmpty() ? strings::supportContactAskInstaller() : strings::supportContactLine(contact));
    }
    s.durationMs = durationMs >= 0 ? durationMs : readingTimeMs(s.title, s.hint, s.footer);
    return s;
}

}  // namespace mithnah::shell
