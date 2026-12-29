// The firewall rule for the phone remote, made from the wall when the installer could not (rulings 120, 130). Nothing of ours runs elevated:
// Windows' own netsh.exe is started by its full path with "runas" (one UAC prompt, the operator at the wall), with the plain command of the
// installer's step (packaging/nsis/firewall_rule.h, generated from firewall.json, so the two cannot drift). The elevated process reads no
// file. Then the rule is confirmed unelevated by its program path (ruling 161, read through the firewall's COM object) and install-info.ini
// is written again.
//
// The rule is for the program that is running, by its own path, never one from a file or the config: app\ as a rule, app.old\ while a blocked
// update keeps the old version there (launcher/README.md section 6).
#pragma once

#include <QString>
#include <QStringList>

#include <optional>

namespace mithnah::integration {

struct FirewallCommands {
    QString exe;    ///< <SYSDIR>\netsh.exe
    QString args;   ///< its whole command line after the program: one rule is added
};

/// The command for this system folder and this program file. Both empty when either is empty or holds '%' or '"'.
FirewallCommands firewallCommands(const QString& systemDir, const QString& program);

/// The running program's own file, native separators.
QString thisProgram();

/// `program` lies in app.old\: the installer's record in install-info.ini speaks of app\ and says nothing about it.
bool isOldTree(const QString& program);

/// Windows: the system folder (GetSystemDirectoryW). Elsewhere empty.
QString systemDir();

/// Blocking (the prompt waits for the operator): run it off the UI thread. The elevated step and then the unelevated confirmation for
/// `program`; true only when both said yes. False when the prompt was declined, on any error, and on every platform but Windows.
bool addFirewallRuleNow(const QString& program);

/// Ruling 161: `programs` (the program paths of the firewall rules named kRuleName) hold `program`, case-insensitive, separators either way.
/// A rule of the same name for another folder (another Windows user, an old /D= install) does not count.
bool firewallProgramsHold(const QStringList& programs, const QString& program);

/// Windows: the program paths of every firewall rule named `ruleName`, read in-process through the firewall's COM object (HNetCfg.FwPolicy2,
/// late-bound through IDispatch: Unicode, no cmd, no code page, no elevation). nullopt on any COM error and on every platform but Windows.
/// Blocking: call it off the UI thread.
std::optional<QStringList> firewallRuleProgramsNow(const QString& ruleName);

/// Unelevated: an enabled rule for `program` exists now (firewallRuleProgramsNow, firewallProgramsHold). False on any error and on every
/// platform but Windows. Blocking.
bool firewallRulePresentNow(const QString& program);

/// Sets [install] firewall=ok in install-info.ini, keeping every other line (the installer's diagnostics). False when it cannot be written.
bool recordFirewallOk(const QString& installInfoFile);

}  // namespace mithnah::integration
