#include "shell/error_presenter.h"

#include "errors/catalogue.h"
#include "shell/strings_ar.h"
#include "text/arabic_digits.h"

namespace mithnah::shell {

ToastSpec ErrorPresenter::specFor(const std::string& code, int durationMs) {
    const errors::ErrorInfo info = errors::describe(code);
    ToastSpec s;
    s.key = QString::fromStdString(code);
    s.kind = ToastSpec::Kind::Error;
    s.title = info.title;
    s.hint = info.hint;
    // The support number stays in Latin digits (the catalogue's rule) inside an LTR isolate so it reads as one number in RTL text.
    s.footer = strings::supportCodeLabel() + QStringLiteral(": ") + text::ltrIsolate(errors::supportNumberText(info.supportNumber));
    s.durationMs = durationMs;
    return s;
}

}  // namespace mithnah::shell
