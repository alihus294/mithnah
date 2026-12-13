// The firewall step's command lines (app/integration/firewall_step.h, ruling 130) and the one switch that may change what the app does for a
// test (--test-hooks, ruling 128).
#include <QtTest>

#include <QDirIterator>
#include <QTemporaryDir>

#include "integration/firewall_step.h"
#include "packaging/nsis/firewall_rule.h"

using namespace mithnah;
using namespace mithnah::integration;

class TestIntFirewall : public QObject {
    Q_OBJECT
private slots:
    /// The installer's own line, with the two placeholders filled; a folder with spaces and Arabic letters stays one quoted argument.
    void theCommandsAreTheInstallersWithThisFolder() {
        const QString sys = QStringLiteral("C:\\Windows\\System32");
        const QString inst = QStringLiteral("C:\\Users\\مسجد النور\\AppData\\Local\\Programs\\Mithnah");
        const FirewallCommands c = firewallCommands(sys, inst + QStringLiteral("\\"));
        QCOMPARE(c.program, sys + QStringLiteral("\\cmd.exe"));
        QVERIFY(c.elevatedArgs.startsWith(QStringLiteral("/c \"for %p in (\"") + inst + QStringLiteral("\\app\\mithnah.exe\" \"") + inst + QStringLiteral("\\app.old\\mithnah.exe\")")));
        QVERIFY(c.elevatedArgs.endsWith(QStringLiteral("\"")));
        QVERIFY(c.elevatedArgs.contains(QStringLiteral("\"") + sys + QStringLiteral("\\netsh.exe\" advfirewall firewall add rule")));
        QVERIFY(!c.elevatedArgs.contains(QStringLiteral("{")) && !c.confirmArgs.contains(QStringLiteral("{")));
        QVERIFY(c.confirmArgs.contains(QStringLiteral("\"") + sys + QStringLiteral("\\find.exe\"")));
        QCOMPARE(c.confirmArgs, QString::fromUtf8(firewall::kConfirmArgs).replace(QStringLiteral("{SYSDIR}"), sys));
        // nothing but the two placeholders differs from the generated line
        QString back = c.elevatedArgs;
        back.replace(inst, QStringLiteral("{INSTDIR}")).replace(sys, QStringLiteral("{SYSDIR}"));
        QCOMPARE(back, QString::fromUtf8(firewall::kElevatedArgsPrefix) + QString::fromUtf8(firewall::kAddLine) + QString::fromUtf8(firewall::kElevatedArgsSuffix));
    }
    /// A folder cmd would change gets no command at all (the step then answers "no" and the screen stays as it was).
    void aFolderWithAPercentOrAQuoteGetsNoCommand() {
        for (const char* bad : {"C:\\100%PATH%\\Mithnah", "C:\\a\"b", ""}) {
            const FirewallCommands c = firewallCommands(QStringLiteral("C:\\Windows\\System32"), QString::fromUtf8(bad));
            QVERIFY(c.program.isEmpty() && c.elevatedArgs.isEmpty() && c.confirmArgs.isEmpty());
            QVERIFY(!addFirewallRuleNow(c));
        }
    }
    void theRecordIsRewrittenKeepingTheRest() {
        QTemporaryDir d;
        const QString f = d.filePath(QStringLiteral("install-info.ini"));
        {
            QFile w(f);
            QVERIFY(w.open(QIODevice::WriteOnly));
            w.write("[install]\r\nversion=1.2.0\r\nfirewall=skipped\r\nfirewall_show_exit=1\r\n[other]\r\nfirewall=no\r\n");
        }
        QVERIFY(recordFirewallOk(f));
        QFile r(f);
        QVERIFY(r.open(QIODevice::ReadOnly));
        const QByteArray b = r.readAll();
        QVERIFY(b.contains("version=1.2.0") && b.contains("firewall=ok") && b.contains("firewall_show_exit=1") && b.contains("[other]\r\nfirewall=no"));
        QVERIFY(!b.contains("skipped"));
        QVERIFY(recordFirewallOk(d.filePath(QStringLiteral("new.ini"))));   // no record yet: one is made
    }
    /// Rulings 128 and 137: the switch is read in main.cpp and acted on in integration.* only. Every file under app/, core/, remote/ and
    /// launcher/ is looked at (sources, scripts, build files, web pages), only documentation (*.md) and binary assets are not.
    void onlyTheIntegrationReadsTheTestHooks() {
        const QStringList allowed{QStringLiteral("app/main.cpp"), QStringLiteral("app/integration/integration.cpp"), QStringLiteral("app/integration/integration.h")};
        QStringList found;
        int scanned = 0;
        for (const char* root : {"app", "core", "launcher", "remote"}) {
            QDirIterator it(QStringLiteral(MITHNAH_SOURCE_DIR "/") + QLatin1String(root), QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                const QString path = it.next();
                static const QStringList skipped{QStringLiteral("md"), QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("ico"),
                                                 QStringLiteral("ttf"), QStringLiteral("otf"), QStringLiteral("woff2"), QStringLiteral("svg")};
                if (skipped.contains(QFileInfo(path).suffix().toLower())) continue;
                ++scanned;
                QFile f(path);
                if (!f.open(QIODevice::ReadOnly)) continue;
                const QByteArray b = f.readAll();
                if (b.contains("test-hooks") || b.contains("testHooks")) found << path.mid(int(qstrlen(MITHNAH_SOURCE_DIR)) + 1);
            }
        }
        QVERIFY(scanned > 500);   // the whole tree was there
        found.sort();
        QStringList want = allowed;
        want.sort();
        QCOMPARE(found, want);
    }
};

QTEST_GUILESS_MAIN(TestIntFirewall)
#include "test_int_firewall.moc"
