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
        QCOMPARE(c.confirmArgs, QString::fromUtf8(firewall::kConfirmArgs).replace(QStringLiteral("{SYSDIR}"), sys).replace(QStringLiteral("{INSTDIR}"), inst));   // the installer's check; the app confirms through COM (161)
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
    /// Ruling 161: a rule counts only for this install's own programs; a rule of the same name for another folder does not.
    void onlyThisInstallsProgramsCount_data() {
        QTest::addColumn<QString>("inst");
        QTest::addColumn<QStringList>("programs");
        QTest::addColumn<bool>("ok");
        const QString inst = QStringLiteral("C:\\Users\\imam\\AppData\\Local\\Mithnah");
        const QString arabic = QStringLiteral("C:\\Users\\") + QString::fromUtf8("\xd8\xb9\xd8\xa8\xd8\xaf \xd8\xa7\xd9\x84\xd9\x84\xd9\x87") +
                               QStringLiteral("\\AppData\\Local\\Mithnah");
        auto both = [](const QString& i) { return QStringList{i + QStringLiteral("\\app\\mithnah.exe"), i + QStringLiteral("\\app.old\\mithnah.exe")}; };
        QTest::newRow("this install") << inst << both(inst) << true;
        QTest::newRow("another folder (another user, an old /D=)") << inst << both(QStringLiteral("C:\\Users\\other\\AppData\\Local\\Mithnah")) << false;
        QTest::newRow("both installs") << inst << (both(QStringLiteral("D:\\Old\\Mithnah")) + both(inst)) << true;
        QTest::newRow("only app\\, not app.old\\") << inst << QStringList{inst + QStringLiteral("\\app\\mithnah.exe")} << false;
        QTest::newRow("a folder that only ends like ours") << inst << both(QStringLiteral("X:\\x") + inst.mid(2)) << false;
        QTest::newRow("a longer folder") << inst << both(inst + QStringLiteral("2")) << false;
        QTest::newRow("case differs") << inst << both(inst.toUpper()) << true;
        QTest::newRow("forward slashes, spaces around") << inst
                                                         << QStringList{QStringLiteral(" C:/Users/imam/AppData/Local/Mithnah/app/mithnah.exe "),
                                                                        QStringLiteral("c:\\users\\imam\\appdata\\local\\mithnah\\APP.OLD\\MITHNAH.EXE")} << true;
        QTest::newRow("spaces in the folder") << QStringLiteral("C:\\Program Files (x86)\\Mithnah") << both(QStringLiteral("C:\\Program Files (x86)\\Mithnah")) << true;
        QTest::newRow("spaces: the folder without them") << QStringLiteral("C:\\Program Files (x86)\\Mithnah") << both(QStringLiteral("C:\\ProgramFiles(x86)\\Mithnah")) << false;
        QTest::newRow("Arabic user name") << arabic << both(arabic) << true;
        QTest::newRow("Arabic user name, another user") << arabic << both(QStringLiteral("C:\\Users\\") + QString::fromUtf8("\xd8\xb9\xd8\xa8\xd8\xaf") + QStringLiteral("\\AppData\\Local\\Mithnah")) << false;
        QTest::newRow("Arabic user name read through a code page") << arabic << both(QStringLiteral("C:\\Users\\??? ????\\AppData\\Local\\Mithnah")) << false;
        QTest::newRow("trailing backslash on the install folder") << inst + QStringLiteral("\\") << both(inst) << true;
        QTest::newRow("no rule") << inst << QStringList() << false;
        QTest::newRow("a rule for any program (empty path)") << inst << QStringList{QString(), QString()} << false;
        QTest::newRow("no install folder") << QString() << both(QString()) << false;
    }
    void onlyThisInstallsProgramsCount() {
        QFETCH(QString, inst);
        QFETCH(QStringList, programs);
        QFETCH(bool, ok);
        QCOMPARE(firewallProgramsCoverInstall(programs, inst), ok);
    }
    /// Windows: the rules are readable unelevated through COM (an answer, maybe an empty list). Elsewhere: nothing to read, never "present".
    void theRulesAreReadable() {
#ifdef Q_OS_WIN
        QVERIFY(firewallRuleProgramsNow(QString::fromUtf8(firewall::kRuleName)).has_value());
#else
        QVERIFY(!firewallRuleProgramsNow(QString::fromUtf8(firewall::kRuleName)));
#endif
        QVERIFY(!firewallRulePresentNow(QStringLiteral("C:\\no such install")));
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
