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
    /// Windows' own netsh.exe itself and one plain command: no cmd.exe, no loop, nothing deleted. A folder with spaces and Arabic letters stays
    /// one quoted argument.
    void theCommandIsTheInstallersForThisProgram() {
        const QString sys = QStringLiteral("C:\\Windows\\System32");
        const QString program = QStringLiteral("C:\\Users\\مسجد النور\\AppData\\Local\\Programs\\Mithnah\\app\\mithnah.exe");
        const FirewallCommands c = firewallCommands(sys, program);
        QCOMPARE(c.exe, sys + QStringLiteral("\\netsh.exe"));
        QVERIFY(c.args.startsWith(QStringLiteral("advfirewall firewall add rule name=\"")));
        QVERIFY(c.args.contains(QStringLiteral(" program=\"") + program + QStringLiteral("\" ")));
        QVERIFY(c.args.contains(QStringLiteral("remoteip=LocalSubnet")));
        for (const char* no : {"{", "cmd", "delete", "&", "|", ">", "%"}) QVERIFY2(!c.args.contains(QLatin1String(no)), no);
        QCOMPARE(QString(c.args).replace(program, QStringLiteral("{PROGRAM}")), QString::fromUtf8(firewall::kAddArgs));
    }
    /// A folder with a percent sign or a quote gets no command at all (the step then answers "no" and the screen stays as it was).
    void aFolderWithAPercentOrAQuoteGetsNoCommand() {
        for (const char* bad : {"C:\\100%PATH%\\Mithnah\\app\\mithnah.exe", "C:\\a\"b\\mithnah.exe", ""}) {
            const FirewallCommands c = firewallCommands(QStringLiteral("C:\\Windows\\System32"), QString::fromUtf8(bad));
            QVERIFY(c.exe.isEmpty() && c.args.isEmpty());
            QVERIFY(!addFirewallRuleNow(QString::fromUtf8(bad)));
        }
    }
    void theOldTreeIsKnownByItsFolder() {
        QVERIFY(isOldTree(QStringLiteral("C:\\M\\app.old\\mithnah.exe")));
        QVERIFY(isOldTree(QStringLiteral("C:/M/APP.OLD/mithnah.exe")));
        QVERIFY(!isOldTree(QStringLiteral("C:\\M\\app\\mithnah.exe")));
        QVERIFY(!isOldTree(QStringLiteral("C:\\app.old\\Mithnah\\app\\mithnah.exe")));
        QVERIFY(!isOldTree(QString()));
    }
    /// Ruling 161: a rule counts only for the running program itself; a rule of the same name for another folder does not.
    void onlyThisProgramCounts_data() {
        QTest::addColumn<QString>("program");
        QTest::addColumn<QStringList>("programs");
        QTest::addColumn<bool>("ok");
        auto app = [](const QString& i) { return i + QStringLiteral("\\app\\mithnah.exe"); };
        auto old = [](const QString& i) { return i + QStringLiteral("\\app.old\\mithnah.exe"); };
        const QString inst = QStringLiteral("C:\\Users\\imam\\AppData\\Local\\Mithnah");
        const QString arabic = QStringLiteral("C:\\Users\\عبد الله\\AppData\\Local\\Mithnah");
        const QString other = QStringLiteral("C:\\Users\\other\\AppData\\Local\\Mithnah");
        QTest::newRow("its own rule") << app(inst) << QStringList{app(inst)} << true;
        QTest::newRow("the two rules of an install before 1.0.14") << app(inst) << QStringList{app(inst), old(inst)} << true;
        QTest::newRow("running from app.old\\, both rules") << old(inst) << QStringList{app(inst), old(inst)} << true;
        QTest::newRow("running from app.old\\, only the app\\ rule") << old(inst) << QStringList{app(inst)} << false;
        QTest::newRow("only the app.old\\ rule") << app(inst) << QStringList{old(inst)} << false;
        QTest::newRow("another folder (another user, an old /D=)") << app(inst) << QStringList{app(other)} << false;
        QTest::newRow("both installs") << app(inst) << QStringList{app(other), app(inst)} << true;
        QTest::newRow("a longer name") << app(inst) << QStringList{app(inst) + QStringLiteral(".bak")} << false;
        QTest::newRow("case differs") << app(inst) << QStringList{app(inst).toUpper()} << true;
        QTest::newRow("forward slashes, spaces around") << app(inst) << QStringList{QStringLiteral(" C:/Users/imam/AppData/Local/Mithnah/app/mithnah.exe ")} << true;
        QTest::newRow("spaces in the folder") << app(QStringLiteral("C:\\Program Files (x86)\\M")) << QStringList{app(QStringLiteral("C:\\Program Files (x86)\\M"))} << true;
        QTest::newRow("Arabic user name") << app(arabic) << QStringList{app(arabic)} << true;
        QTest::newRow("Arabic user name read through a code page") << app(arabic) << QStringList{app(QStringLiteral("C:\\Users\\??? ????\\AppData\\Local\\Mithnah"))} << false;
        QTest::newRow("no rule") << app(inst) << QStringList() << false;
        QTest::newRow("a rule for any program (empty path)") << app(inst) << QStringList{QString()} << false;
        QTest::newRow("no program") << QString() << QStringList{QString()} << false;
    }
    void onlyThisProgramCounts() {
        QFETCH(QString, program);
        QFETCH(QStringList, programs);
        QFETCH(bool, ok);
        QCOMPARE(firewallProgramsHold(programs, program), ok);
    }
    /// Windows: the rules are readable unelevated through COM (an answer, maybe an empty list). Elsewhere: nothing to read, never "present".
    void theRulesAreReadable() {
#ifdef Q_OS_WIN
        QVERIFY(firewallRuleProgramsNow(QString::fromUtf8(firewall::kRuleName)).has_value());
#else
        QVERIFY(!firewallRuleProgramsNow(QString::fromUtf8(firewall::kRuleName)));
#endif
        QVERIFY(!firewallRulePresentNow(QStringLiteral("C:\\no such install\\app\\mithnah.exe")));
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
