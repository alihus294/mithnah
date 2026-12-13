// The real exe as a process. Offscreen on every platform (`-platform offscreen`; the child never shows a window).
//  - installed layout (a `platforms` folder next to the exe): a poisoned environment changes nothing and no plugin comes from outside;
//  - build tree: the same exe without that folder still starts;
//  - two starts on one data folder; a hung first instance; exit codes 0 and 2.
#include <QtTest>

#include <QFileInfo>
#include <QImage>
#include <QProcess>
#include <QTemporaryDir>

#ifdef Q_OS_UNIX
#include <signal.h>
#endif

namespace {

const char* const kPoison[] = {"QT_PLUGIN_PATH", "QT_QPA_PLATFORM_PLUGIN_PATH", "QT_QPA_PLATFORM", "QT_QPA_FONTDIR", "QT_STYLE_OVERRIDE", "QT_FONT_DPI",
                               "QT_SCALE_FACTOR", "QT_AUTO_SCREEN_SCALE_FACTOR", "QT_SCREEN_SCALE_FACTORS", "QT_ENABLE_HIGHDPI_SCALING"};

QProcessEnvironment cleanEnvironment() {
    QProcessEnvironment e = QProcessEnvironment::systemEnvironment();
    for (const char* v : kPoison) e.remove(QLatin1String(v));
    return e;
}

struct Run {
    int code = -1;
    QByteArray err;
};

}  // namespace

class TestAppProcess : public QObject {
    Q_OBJECT
    QTemporaryDir installed_;   // app\ with the exe, platforms\ and content-less
    QString exe_;
    QString marker_;   // an empty file next to it

    QStringList args(const QTemporaryDir& data, const QStringList& more) {
        return QStringList{QStringLiteral("-platform"), QStringLiteral("offscreen"), QStringLiteral("--data-dir"), data.path(), QStringLiteral("--size"),
                           QStringLiteral("800x600")} + more;
    }
    static Run run(const QString& exe, const QStringList& arguments, const QProcessEnvironment& env, int timeoutMs = 60000) {
        QProcess p;
        p.setProcessEnvironment(env);
        p.start(exe, arguments);
        Run r;
        if (!p.waitForFinished(timeoutMs)) {
            p.kill();
            p.waitForFinished();
            r.err = "timeout";
            return r;
        }
        r.code = p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -2;
        r.err = p.readAllStandardError();
        return r;
    }

private slots:
    void initTestCase() {
        QVERIFY(QFile::exists(QStringLiteral(MITHNAH_OFFSCREEN_PLUGIN)));
        exe_ = installed_.filePath(QFileInfo(QStringLiteral(MITHNAH_EXE)).fileName());
        QVERIFY(QFile::copy(QStringLiteral(MITHNAH_EXE), exe_));
        QVERIFY(QDir(installed_.path()).mkpath(QStringLiteral("platforms")));
        marker_ = QStringLiteral("marker-") + QFileInfo(installed_.path()).fileName();
        QFile marker(installed_.filePath(marker_));
        QVERIFY(marker.open(QIODevice::WriteOnly));
        QVERIFY(QFile::copy(QStringLiteral(MITHNAH_OFFSCREEN_PLUGIN),
                            installed_.filePath(QStringLiteral("platforms/") + QFileInfo(QStringLiteral(MITHNAH_OFFSCREEN_PLUGIN)).fileName())));
    }

    void aPoisonedEnvironmentChangesNothing_data() {
        QTest::addColumn<bool>("installed");
        QTest::newRow("installed") << true;
        QTest::newRow("build tree") << false;
    }
    void aPoisonedEnvironmentChangesNothing() {
        QFETCH(bool, installed);
        // a foreign plugin folder with a plugin Qt would happily load
        QTemporaryDir evil;
        QVERIFY(QDir(evil.path()).mkpath(QStringLiteral("platforms")));
        const QString plugin = QFileInfo(QStringLiteral(MITHNAH_OFFSCREEN_PLUGIN)).fileName();
        QVERIFY(QFile::copy(QStringLiteral(MITHNAH_OFFSCREEN_PLUGIN), evil.filePath(QStringLiteral("platforms/") + plugin)));
        QVERIFY(QFile::copy(QStringLiteral(MITHNAH_OFFSCREEN_PLUGIN), evil.filePath(plugin)));

        QProcessEnvironment env = cleanEnvironment();
        if (installed) {
            env.insert(QStringLiteral("QT_PLUGIN_PATH"), evil.path());
            env.insert(QStringLiteral("QT_QPA_PLATFORM_PLUGIN_PATH"), evil.path());
        }
        env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("nonsense"));
        env.insert(QStringLiteral("QT_STYLE_OVERRIDE"), QStringLiteral("nonsense"));
        env.insert(QStringLiteral("QT_SCALE_FACTOR"), QStringLiteral("2"));
        env.insert(QStringLiteral("QT_FONT_DPI"), QStringLiteral("300"));
        env.insert(QStringLiteral("QT_DEBUG_PLUGINS"), QStringLiteral("1"));   // not on the list: tells where plugins come from
        // Windows: a GUI program without a console sends Qt's messages to the debugger, and every check of r.err would pass unseen
        env.insert(QStringLiteral("QT_FORCE_STDERR_LOGGING"), QStringLiteral("1"));
        QTemporaryDir data, out;
        const QString shot = out.filePath(QStringLiteral("shot.png"));
        const Run r = run(installed ? exe_ : QStringLiteral(MITHNAH_EXE),
                          args(data, {QStringLiteral("--exit-after-first-paint"), QStringLiteral("2"), QStringLiteral("--screenshot"), shot}), env);
        QVERIFY2(r.code == 0, (QByteArray::number(r.code) + r.err.right(1500)).constData());
        QCOMPARE(QImage(shot).size(), QSize(800, 600));   // 1600x1200 with the foreign scale factor
        // The folder's own name only: Windows may write the way to it in another form (RUNNER~1, \\ or /).
        QVERIFY2(!r.err.contains(QFileInfo(evil.path()).fileName().toLocal8Bit()), r.err.constData());
        if (installed) {
            int loaded = 0;
            for (const QByteArray& line : r.err.split('\n')) {
                if (!line.contains("loaded library")) continue;
                ++loaded;
                // from <installed>/platforms, whichever way the path is written: the marker lies in <installed>
                const QString file = QString::fromLocal8Bit(line.mid(line.indexOf('"') + 1)).section(QLatin1Char('"'), 0, 0)
                                         .replace(QLatin1String("\\\\"), QLatin1String("/")).replace(QLatin1Char('\\'), QLatin1Char('/'));
                QVERIFY2(QFile::exists(QFileInfo(file).path() + QStringLiteral("/../") + marker_), line.constData());
            }
            QVERIFY2(loaded > 0, ("no plugin line in: " + r.err).constData());
        }
    }

    void aBadCommandLineIsCodeTwo() {
        QTemporaryDir data;
        QCOMPARE(run(exe_, args(data, {QStringLiteral("--no-such-option")}), cleanEnvironment()).code, 2);
    }

    void aSecondStartLeavesAtOnceAlsoWhenTheFirstIsHung() {
        QTemporaryDir data, other;
        QProcess first;
        first.setProcessEnvironment(cleanEnvironment());
        const QString started = data.filePath(QStringLiteral("tick.csv"));
        first.start(exe_, args(data, {QStringLiteral("--tick-log"), started}));
        QVERIFY(first.waitForStarted());
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(started + QStringLiteral(".startup")), 60000);   // its first paint is done

        QCOMPARE(run(exe_, args(data, {}), cleanEnvironment(), 20000).code, 0);   // no --exit-after: only the guard can end it
        QCOMPARE(first.state(), QProcess::Running);
        // another data folder is another wall
        QCOMPARE(run(exe_, args(other, {QStringLiteral("--exit-after-first-paint"), QStringLiteral("0.2"), QStringLiteral("--tick-log"),
                                        other.filePath(QStringLiteral("t.csv"))}), cleanEnvironment()).code, 0);
        QVERIFY(QFile::exists(other.filePath(QStringLiteral("t.csv.startup"))));
#ifdef Q_OS_UNIX
        QCOMPARE(::kill(static_cast<pid_t>(first.processId()), SIGSTOP), 0);
        QCOMPARE(run(exe_, args(data, {}), cleanEnvironment(), 20000).code, 0);
        ::kill(static_cast<pid_t>(first.processId()), SIGCONT);
#endif
        // a killed wall leaves no lock behind
        first.kill();
        QVERIFY(first.waitForFinished());
        QFile::remove(started + QStringLiteral(".startup"));
        QCOMPARE(run(exe_, args(data, {QStringLiteral("--exit-after-first-paint"), QStringLiteral("0.2"), QStringLiteral("--tick-log"), started}), cleanEnvironment()).code, 0);
        QVERIFY(QFile::exists(started + QStringLiteral(".startup")));
    }
};

QTEST_GUILESS_MAIN(TestAppProcess)
#include "test_app_process.moc"
