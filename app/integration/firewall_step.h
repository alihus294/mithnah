// The firewall rule for the phone remote, made from the wall when the installer could not (rulings 120, 130). Nothing of ours runs elevated:
// Windows' own cmd.exe is started by its full path with "runas" (one UAC prompt, the operator at the wall), with exactly the line the
// installer's elevated step uses (packaging/nsis/firewall_rule.h, generated from firewall.json, so the two cannot drift). The elevated
// process reads no file. Then the rules are confirmed unelevated, as the installer does, and install-info.ini is written again.
//
// {INSTDIR} comes from the app's own location only (the folder above app\ or app.old\), never from a file or the config.
#pragma once

#include <QString>

#include <optional>

namespace mithnah::integration {

struct FirewallCommands {
    QString program;        ///< <SYSDIR>\cmd.exe
    QString elevatedArgs;   ///< kElevatedArgsPrefix + kAddLine + kElevatedArgsSuffix, placeholders replaced
    QString confirmArgs;    ///< kConfirmArgs, placeholders replaced; passed unchanged (native arguments)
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

/// Unelevated: both rules exist now (the confirmation command alone). False on any error and on every platform but Windows. Blocking.
bool firewallRulePresentNow(const FirewallCommands& commands);

/// Sets [install] firewall=ok in install-info.ini, keeping every other line (the installer's diagnostics). False when it cannot be written.
bool recordFirewallOk(const QString& installInfoFile);

}  // namespace mithnah::integration
