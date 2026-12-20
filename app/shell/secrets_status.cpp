#include "shell/secrets_status.h"

#include "shell/error_presenter.h"

namespace mithnah::shell {

std::string secretsUnavailableCode(security::SecretsStore* secrets) { return secrets->unavailableCode(); }

QString secretsUnavailableMessage(security::SecretsStore* secrets, const QString& supportContact) {
    const std::string code = secrets->unavailableCode();
    if (code.empty()) return QString();
    // the title and the hint, then the support code and whom to call (ruling 651: the contact line follows every hint; ruling 753 leaves it out under a
    // hint that says nothing needs doing)
    return ErrorPresenter::panelText(code, ErrorPresenter::Help::CallSupport, supportContact);
}

}  // namespace mithnah::shell
