#include "shell/secrets_status.h"

#include "errors/catalogue.h"

namespace mithnah::shell {

std::string secretsUnavailableCode(security::SecretsStore* secrets) { return secrets->unavailableCode(); }

QString secretsUnavailableMessage(security::SecretsStore* secrets) {
    const std::string code = secrets->unavailableCode();
    return code.empty() ? QString() : errors::describe(code).title;
}

}  // namespace mithnah::shell
