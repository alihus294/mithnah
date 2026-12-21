#include "shell/error_presenter.h"

#include <QStringList>

#include <algorithm>

#include "errors/catalogue.h"
#include "shell/strings_ar.h"
#include "storage/file_ops.h"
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

QString ErrorPresenter::contactLine(const QString& supportContact, bool needsNoAction) {
    // D3: who to call (an empty or blank contact is "none registered"): the support line when a contact is written, else (ruling 559) the line that says to
    // call whoever installed the device. Always after a hint (ruling 651): it is the line that carries the number, even where the hint itself says
    // «تواصل مع الدعم» (45 hints, reworded in 1.0.4 with the other shipped strings, ruling 461). One exception (ruling 753): where the entry needs no action,
    // «اتصل ...» must not stand under «لا تحتاج إلى فعل شيء», so with no contact written there is no line; the line with a written contact stays, since it only
    // says where help is.
    const QString contact = supportContact.trimmed();
    if (!contact.isEmpty()) return strings::supportContactLine(contact);
    return needsNoAction ? QString() : strings::supportContactAskInstaller();
}

QString ErrorPresenter::supportFooter(const std::string& code, const QString& supportContact) {
    // «The file is busy» mends itself within a minute: nobody is sent to the support for it, in a toast or a panel, and by the code, not by the words. The one place
    // of the rule (reviewer, UX-D1).
    if (code == storage::kErrTransient) return QString();
    const errors::ErrorInfo info = errors::describe(code);
    // The support number stays in Latin digits (the catalogue's rule) inside an LTR isolate so it reads as one number in RTL text.
    QString footer = strings::supportCodeLabel() + QStringLiteral(": ") + text::ltrIsolate(errors::supportNumberText(info.supportNumber));
    const QString line = contactLine(supportContact, info.needsNoAction);
    if (!line.isEmpty()) footer += QLatin1Char('\n') + line;
    return footer;
}

QString ErrorPresenter::panelText(const std::string& code, Help help, const QString& supportContact, const QString& titleExtra) {
    const errors::ErrorInfo info = errors::describe(code);
    QString out = titleExtra.isEmpty() ? info.title : info.title + QStringLiteral(" — ") + titleExtra;
    if (!info.hint.isEmpty()) out += QLatin1Char('\n') + info.hint;
    if (help == Help::CallSupport) {
        const QString footer = supportFooter(code, supportContact);   // empty for the one code that mends itself
        if (!footer.isEmpty()) out += QLatin1Char('\n') + footer;
    }
    return out;
}

QString ErrorPresenter::panelTextGivingWay(const QString& text, int dropped) {
    if (dropped <= 0) return text;
    const QStringList parts = text.split(QLatin1Char('\n'));
    if (dropped >= parts.size() - 1) return parts.first();
    QStringList kept{parts.first()};
    for (int i = 1 + dropped; i < parts.size(); ++i) kept << parts.at(i);
    return kept.join(QLatin1Char('\n'));
}

ToastSpec ErrorPresenter::specFor(const std::string& code, int durationMs, const QString& supportContact) {
    const errors::ErrorInfo info = errors::describe(code);
    ToastSpec s;
    s.key = QString::fromStdString(code);
    s.kind = ToastSpec::Kind::Error;
    s.title = info.title;
    s.hint = info.hint;
    s.footer = supportFooter(code, supportContact);
    s.durationMs = durationMs >= 0 ? durationMs : readingTimeMs(s.title, s.hint, s.footer);
    return s;
}

}  // namespace mithnah::shell
