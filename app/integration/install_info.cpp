#include "integration/install_info.h"

#include <QDir>
#include <QFile>

#include "integration/environment.h"

namespace mithnah::integration {

pairing::FirewallStatus firewallStatus(const QString& installInfoFile) {
    using S = pairing::FirewallStatus;
    QFile f(installInfoFile);
    if (!f.open(QIODevice::ReadOnly)) return S::Unknown;
    // ASCII keys and words; read by hand because QSettings would also create lock files next to it
    bool inSection = false;
    for (const QByteArray& raw : f.read(64 * 1024).split('\n')) {
        const QByteArray line = raw.trimmed().toLower();
        if (line.startsWith('[')) {
            inSection = line == "[install]";
            continue;
        }
        const int eq = line.indexOf('=');
        if (!inSection || eq < 0 || line.left(eq).trimmed() != "firewall") continue;
        const QByteArray value = line.mid(eq + 1).trimmed();
        if (value == "ok") return S::Allowed;
        if (value == "declined" || value == "unconfirmed" || value == "skipped") return S::Blocked;
        return S::Unknown;
    }
    return S::Unknown;
}

QString installInfoPath() { return QDir::cleanPath(executableDir() + QStringLiteral("/../install-info.ini")); }

}  // namespace mithnah::integration
