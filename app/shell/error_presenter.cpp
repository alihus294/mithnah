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

int ErrorPresenter::readingTimeMs(const QString& title, const QString& hint, const QString& footer, const QString& note) {
    const int words = wordCount(title) + wordCount(hint) + wordCount(footer) + wordCount(note);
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
    // D3: and, on a second line, who to call (an empty or blank contact is "none registered"). Ruling 559: then the line says to call whoever
    // installed the device, and the sentence about where to write a contact follows as the quieter note.
    const QString contact = supportContact.trimmed();
    if (contact.isEmpty()) {
        s.footer += QLatin1Char('\n') + strings::supportContactAskInstaller();
        s.note = strings::supportContactNone();
    } else {
        s.footer += QLatin1Char('\n') + strings::supportContactLine(contact);
    }
    s.durationMs = durationMs >= 0 ? durationMs : readingTimeMs(s.title, s.hint, s.footer, s.note);
    return s;
}

}  // namespace mithnah::shell
