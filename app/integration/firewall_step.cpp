#include "integration/firewall_step.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSaveFile>

#include "packaging/nsis/firewall_rule.h"

#ifdef Q_OS_WIN
#include <windows.h>
#include <objbase.h>
#include <oleauto.h>
#include <shellapi.h>
#endif

namespace mithnah::integration {

namespace {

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

bool firewallProgramsHold(const QStringList& programs, const QString& program) {
    const QString want = pathKey(program);
    if (want.isEmpty()) return false;
    for (const QString& p : programs)
        if (QString::compare(pathKey(p), want, Qt::CaseInsensitive) == 0) return true;
    return false;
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

FirewallCommands firewallCommands(const QString& systemDir, const QString& program) {
    // a quote would end the argument; a folder with a percent sign is one the installer refuses (ruling 163): no command, the step says "no"
    for (const QString& p : {systemDir, program})
        if (p.isEmpty() || p.contains(QLatin1Char('%')) || p.contains(QLatin1Char('"'))) return {};
    FirewallCommands c;
    c.exe = QString::fromUtf8(firewall::kElevatedExe).replace(QLatin1String(firewall::kSysdirPlaceholder), systemDir);
    c.args = QString::fromUtf8(firewall::kAddArgs).replace(QLatin1String(firewall::kProgramPlaceholder), pathKey(program));
    return c;
}

QString thisProgram() { return QDir::toNativeSeparators(QCoreApplication::applicationFilePath()); }

bool isOldTree(const QString& program) {
    return pathKey(program).section(QLatin1Char('\\'), -2, -2).compare(QLatin1String("app.old"), Qt::CaseInsensitive) == 0;
}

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

bool addFirewallRuleNow(const QString& program) {
#ifdef Q_OS_WIN
    const FirewallCommands c = firewallCommands(systemDir(), program);
    if (c.exe.isEmpty()) return false;
    const std::wstring file = c.exe.toStdWString();
    const std::wstring params = c.args.toStdWString();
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
    info.nShow = SW_SHOWMINNOACTIVE;   // in the taskbar, not over the wall
    if (!ShellExecuteExW(&info) || !info.hProcess) return false;   // ERROR_CANCELLED: the operator said no
    WaitForSingleObject(info.hProcess, 120000);
    DWORD code = 1;
    const bool got = GetExitCodeProcess(info.hProcess, &code) != 0;
    CloseHandle(info.hProcess);
    if (!got || code != 0) return false;
    // confirmed by looking at the rules, unelevated, as the installer does
    return firewallRulePresentNow(program);
#else
    Q_UNUSED(program)
    return false;
#endif
}

bool firewallRulePresentNow(const QString& program) {
    const std::optional<QStringList> programs = firewallRuleProgramsNow(QString::fromUtf8(firewall::kRuleName));
    return programs && firewallProgramsHold(*programs, program);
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
