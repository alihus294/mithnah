#include "integration/firewall_step.h"

#include <QDir>
#include <QFile>
#include <QSaveFile>

#include "integration/environment.h"
#include "packaging/nsis/firewall_rule.h"

#ifdef Q_OS_WIN
#include <windows.h>
#include <objbase.h>
#include <oleauto.h>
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

#ifdef Q_OS_WIN
/// One IDispatch property read or method call by name (late binding: no netfw.h, only ole32/oleaut32). `out` is VariantClear'ed by the caller.
bool dispCall(IDispatch* obj, const wchar_t* name, WORD flags, VARIANT* args, UINT nargs, VARIANT* out) {
    if (!obj) return false;
    DISPID id = 0;
    LPOLESTR n = const_cast<LPOLESTR>(name);
    if (FAILED(obj->GetIDsOfNames(IID_NULL, &n, 1, LOCALE_USER_DEFAULT, &id))) return false;
    DISPPARAMS params = {args, nullptr, nargs, 0};
    VariantInit(out);
    return SUCCEEDED(obj->Invoke(id, IID_NULL, LOCALE_USER_DEFAULT, flags, &params, out, nullptr, nullptr));
}
QString variantString(const VARIANT& v) {
    if (v.vt != VT_BSTR || !v.bstrVal) return QString();
    return QString::fromWCharArray(v.bstrVal, static_cast<int>(SysStringLen(v.bstrVal)));
}
struct ComPtrRelease {
    IUnknown* p;
    ~ComPtrRelease() { if (p) p->Release(); }
};
struct VariantGuard {
    VARIANT v;
    VariantGuard() { VariantInit(&v); }
    ~VariantGuard() { VariantClear(&v); }
};
#endif

QString pathKey(const QString& p) { return p.trimmed().replace(QLatin1Char('/'), QLatin1Char('\\')); }   // Windows paths on any build

}  // namespace

bool firewallProgramsCoverInstall(const QStringList& programs, const QString& installDir) {
    const QString inst = noTrailingSlash(installDir);
    if (inst.isEmpty()) return false;
    for (const char* rel : firewall::kProgramsRelative) {
        const QString want = inst + QLatin1Char('\\') + QString::fromUtf8(rel);
        bool found = false;
        for (const QString& p : programs)
            if (QString::compare(pathKey(p), want, Qt::CaseInsensitive) == 0) found = true;
        if (!found) return false;
    }
    return true;
}

std::optional<QStringList> firewallRuleProgramsNow(const QString& ruleName) {
#ifdef Q_OS_WIN
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    struct ComGuard {
        bool on;
        ~ComGuard() { if (on) CoUninitialize(); }
    } comGuard{SUCCEEDED(com)};
    CLSID clsid;
    if (FAILED(CLSIDFromProgID(L"HNetCfg.FwPolicy2", &clsid))) return std::nullopt;
    IDispatch* policy = nullptr;
    if (FAILED(CoCreateInstance(clsid, nullptr, CLSCTX_INPROC_SERVER, IID_IDispatch, reinterpret_cast<void**>(&policy))) || !policy) return std::nullopt;
    ComPtrRelease policyGuard{policy};
    VariantGuard rules;
    if (!dispCall(policy, L"Rules", DISPATCH_PROPERTYGET, nullptr, 0, &rules.v) || rules.v.vt != VT_DISPATCH || !rules.v.pdispVal) return std::nullopt;
    VariantGuard enumVar;
    {   // _NewEnum is a restricted member: invoked by its fixed DISPID, not looked up by name
        DISPPARAMS none = {nullptr, nullptr, 0, 0};
        if (FAILED(rules.v.pdispVal->Invoke(DISPID_NEWENUM, IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_METHOD | DISPATCH_PROPERTYGET, &none, &enumVar.v,
                                            nullptr, nullptr)))
            return std::nullopt;
    }
    IUnknown* unk = enumVar.v.vt == VT_UNKNOWN ? enumVar.v.punkVal : enumVar.v.vt == VT_DISPATCH ? enumVar.v.pdispVal : nullptr;
    if (!unk) return std::nullopt;
    IEnumVARIANT* it = nullptr;
    if (FAILED(unk->QueryInterface(IID_IEnumVARIANT, reinterpret_cast<void**>(&it))) || !it) return std::nullopt;
    ComPtrRelease itGuard{it};
    QStringList programs;
    for (;;) {
        VariantGuard item;
        ULONG got = 0;
        if (it->Next(1, &item.v, &got) != S_OK || got != 1) break;
        if (item.v.vt != VT_DISPATCH || !item.v.pdispVal) continue;
        VariantGuard name, app, enabled;
        if (!dispCall(item.v.pdispVal, L"Name", DISPATCH_PROPERTYGET, nullptr, 0, &name.v)) continue;
        if (QString::compare(variantString(name.v), ruleName, Qt::CaseInsensitive) != 0) continue;
        // a rule that is switched off lets no phone in: it is not there, as for the installer (ConfirmFirewallRules)
        if (dispCall(item.v.pdispVal, L"Enabled", DISPATCH_PROPERTYGET, nullptr, 0, &enabled.v) && enabled.v.vt == VT_BOOL && enabled.v.boolVal == VARIANT_FALSE) continue;
        if (dispCall(item.v.pdispVal, L"ApplicationName", DISPATCH_PROPERTYGET, nullptr, 0, &app.v)) programs << variantString(app.v);
    }
    return programs;
#else
    Q_UNUSED(ruleName)
    return std::nullopt;
#endif
}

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
    return firewallRulePresentNow(installDirOfThisApp());
#else
    Q_UNUSED(c)
    return false;
#endif
}

bool firewallRulePresentNow(const QString& installDir) {
    const std::optional<QStringList> programs = firewallRuleProgramsNow(QString::fromUtf8(firewall::kRuleName));
    return programs && firewallProgramsCoverInstall(*programs, installDir);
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
