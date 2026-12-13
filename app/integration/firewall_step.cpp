#include "integration/firewall_step.h"

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QSaveFile>

#include "integration/environment.h"
#include "packaging/nsis/firewall_rule.h"

#ifdef Q_OS_WIN
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#endif

namespace mithnah::integration {

namespace {

QString fill(const char* templ, const QString& systemDir, const QString& installDir) {
    QString s = QString::fromUtf8(templ);
    s.replace(QLatin1String(firewall::kSysdirPlaceholder), systemDir);
    s.replace(QLatin1String(firewall::kInstdirPlaceholder), installDir);
    return s;
}

QString noTrailingSlash(QString p) {
    p = QDir::toNativeSeparators(p);
    while (p.size() > 3 && (p.endsWith(QLatin1Char('\\')) || p.endsWith(QLatin1Char('/')))) p.chop(1);
    return p;
}

}  // namespace

FirewallCommands firewallCommands(const QString& systemDir, const QString& installDir) {
    const QString sys = noTrailingSlash(systemDir);
    const QString inst = noTrailingSlash(installDir);
    FirewallCommands c;
    // cmd would expand %…% inside the line and a quote would end the argument: such a folder gets no command (the step reports "no")
    for (const QString& p : {sys, inst})
        if (p.isEmpty() || p.contains(QLatin1Char('%')) || p.contains(QLatin1Char('"'))) return c;
    c.program = sys + QString::fromUtf8(firewall::kCmdExeRelative);
    c.elevatedArgs = QString::fromUtf8(firewall::kElevatedArgsPrefix) + fill(firewall::kAddLine, sys, inst) + QString::fromUtf8(firewall::kElevatedArgsSuffix);
    c.confirmArgs = fill(firewall::kConfirmArgs, sys, inst);
    return c;
}

QString installDirOfThisApp() { return noTrailingSlash(QDir::cleanPath(executableDir() + QStringLiteral("/.."))); }

QString systemDir() {
#ifdef Q_OS_WIN
    wchar_t buf[MAX_PATH + 1] = {};
    const UINT n = GetSystemDirectoryW(buf, MAX_PATH);
    if (n == 0 || n > MAX_PATH) return QString();
    return QString::fromWCharArray(buf, static_cast<int>(n));
#else
    return QString();
#endif
}

bool addFirewallRuleNow(const FirewallCommands& c) {
#ifdef Q_OS_WIN
    if (c.program.isEmpty()) return false;
    const std::wstring file = c.program.toStdWString();
    const std::wstring params = c.elevatedArgs.toStdWString();
    // ShellExecuteEx may use COM (shell extensions); this is a worker thread of our own
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    struct ComGuard {
        bool on;
        ~ComGuard() { if (on) CoUninitialize(); }
    } comGuard{SUCCEEDED(com)};
    SHELLEXECUTEINFOW info = {};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    info.lpVerb = L"runas";
    info.lpFile = file.c_str();
    info.lpParameters = params.c_str();
    info.nShow = SW_HIDE;
    if (!ShellExecuteExW(&info) || !info.hProcess) return false;   // ERROR_CANCELLED: the operator said no
    WaitForSingleObject(info.hProcess, 120000);
    DWORD code = 1;
    const bool got = GetExitCodeProcess(info.hProcess, &code) != 0;
    CloseHandle(info.hProcess);
    if (!got || code != 0) return false;
    // confirmed by looking at the rules, unelevated, as the installer does
    return firewallRulePresentNow(c);
#else
    Q_UNUSED(c)
    return false;
#endif
}

bool firewallRulePresentNow(const FirewallCommands& c) {
#ifdef Q_OS_WIN
    if (c.program.isEmpty()) return false;
    QProcess p;
    p.setProgram(c.program);
    p.setNativeArguments(c.confirmArgs);
    p.start();
    if (!p.waitForFinished(30000)) {
        p.kill();
        p.waitForFinished(1000);
        return false;
    }
    return p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
#else
    Q_UNUSED(c)
    return false;
#endif
}

bool recordFirewallOk(const QString& installInfoFile) {
    QByteArray old;
    {
        QFile f(installInfoFile);
        if (f.open(QIODevice::ReadOnly)) old = f.read(64 * 1024);
    }
    QList<QByteArray> out;
    bool inSection = false, sectionSeen = false, written = false;
    for (const QByteArray& raw : old.split('\n')) {
        const QByteArray line = raw.trimmed();
        if (line.startsWith('[')) {
            if (inSection && !written) {
                out << "firewall=ok\r";
                written = true;
            }
            inSection = line.toLower() == "[install]";
            sectionSeen = sectionSeen || inSection;
        } else if (inSection) {
            const int eq = line.indexOf('=');
            if (eq > 0 && line.left(eq).trimmed().toLower() == "firewall") {
                if (!written) out << "firewall=ok\r";
                written = true;
                continue;
            }
        }
        out << raw;
    }
    while (!out.isEmpty() && out.last().trimmed().isEmpty()) out.removeLast();
    if (!written) {
        if (!sectionSeen) out << "[install]\r";
        out << "firewall=ok\r";
    }
    QSaveFile f(installInfoFile);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(out.join('\n') + '\n');
    return f.commit();
}

}  // namespace mithnah::integration
