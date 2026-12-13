// The firewall rule for the phone remote, made from the wall when the installer could not (rulings 120, 130). Nothing of ours runs elevated:
// Windows' own cmd.exe is started by its full path with "runas" (one UAC prompt, the operator at the wall), with exactly the line the
// installer's elevated step uses (packaging/nsis/firewall_rule.h, generated from firewall.json, so the two cannot drift). The elevated
// process reads no file. Then the rules are confirmed unelevated by their program paths (ruling 161, read through the firewall's COM object)
// and install-info.ini is written again.
//
// {INSTDIR} comes from the app's own location only (the folder above app\ or app.old\), never from a file or the config.
#pragma once

#include <QString>
#include <QStringList>

#include <optional>

namespace mithnah::integration {

struct FirewallCommands {
    QString program;        ///< <SYSDIR>\cmd.exe
    QString elevatedArgs;   ///< kElevatedArgsPrefix + kAddLine + kElevatedArgsSuffix, placeholders replaced
    QString confirmArgs;    ///< kConfirmArgs, placeholders replaced (the installer's own check; the app confirms through COM, ruling 161)
};

/// The two command lines for this system folder and install folder (backslashes, no trailing one). All empty when a folder is empty or holds
/// '%' or '"' (cmd would change the line).
FirewallCommands firewallCommands(const QString& systemDir, const QString& installDir);

/// The install folder of the running app, from its own path: the parent of app\ (or app.old\), native separators.
QString installDirOfThisApp();

/// Windows: the system folder (GetSystemDirectoryW). Elsewhere empty.
QString systemDir();

/// Blocking (the prompt waits for the operator): run it off the UI thread. The elevated step and then the unelevated confirmation; true only
/// when both said yes. False when the prompt was declined, on any error, and on every platform but Windows.
bool addFirewallRuleNow(const FirewallCommands& commands);

/// Ruling 161: `programs` (the program paths of the firewall rules named kRuleName) hold one equal to {installDir}\app\mithnah.exe and one
/// equal to {installDir}\app.old\mithnah.exe, case-insensitive, separators either way. A rule of the same name for another folder (another
/// Windows user, an old /D= install) does not count.
bool firewallProgramsCoverInstall(const QStringList& programs, const QString& installDir);

/// Windows: the program paths of every firewall rule named `ruleName`, read in-process through the firewall's COM object (HNetCfg.FwPolicy2,
/// late-bound through IDispatch: Unicode, no cmd, no code page, no elevation). nullopt on any COM error and on every platform but Windows.
/// Blocking: call it off the UI thread.
std::optional<QStringList> firewallRuleProgramsNow(const QString& ruleName);

/// Unelevated: both rules exist now for this install (firewallRuleProgramsNow, firewallProgramsCoverInstall). The confirmation command line
/// in FirewallCommands is the installer's (it stays on netsh); the app does not run it. False on any error and on every platform but Windows. False on any error and on every platform but Windows. Blocking.
bool firewallRulePresentNow(const QString& installDir);

/// Sets [install] firewall=ok in install-info.ini, keeping every other line (the installer's diagnostics). False when it cannot be written.
bool recordFirewallOk(const QString& installInfoFile);

}  // namespace mithnah::integration
