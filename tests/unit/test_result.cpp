#include <QtTest>

#include <memory>
#include <string>

#include "common/result.h"

using namespace mithnah::common;

namespace {
Result<int> parsePositive(int v) {
    if (v <= 0) return Error{"test.not_positive", "value must be positive"};
    return v;
}
Status check(bool good) {
    if (!good) return Error{"test.bad", "bad"};
    return Status::success();
}
}  // namespace

class TestResult : public QObject {
    Q_OBJECT
private slots:
    void successCarriesValue() {
        const Result<int> r = parsePositive(5);
        QVERIFY(r.ok());
        QVERIFY(static_cast<bool>(r));
        QCOMPARE(r.value(), 5);
        QCOMPARE(r.valueOr(-1), 5);
    }

    void failureCarriesError() {
        const Result<int> r = parsePositive(0);
        QVERIFY(!r.ok());
        QVERIFY(!static_cast<bool>(r));
        QCOMPARE(QString::fromStdString(r.error().code), QStringLiteral("test.not_positive"));
        QCOMPARE(QString::fromStdString(r.error().message), QStringLiteral("value must be positive"));
        QCOMPARE(r.valueOr(-1), -1);
    }

    void factories() {
        const auto good = Result<std::string>::success("x");
        QVERIFY(good.ok());
        QCOMPARE(good.value(), std::string("x"));
        const auto bad = Result<std::string>::failure("a.b", "msg");
        QVERIFY(!bad.ok());
        QCOMPARE(bad.error(), (Error{"a.b", "msg"}));
    }

    void statusSpecialisation() {
        QVERIFY(check(true).ok());
        const Status bad = check(false);
        QVERIFY(!bad.ok());
        QCOMPARE(QString::fromStdString(bad.error().code), QStringLiteral("test.bad"));
        QVERIFY(Status::failure("c", "m").error() == (Error{"c", "m"}));
        QVERIFY(Status().ok());
    }

    void movesOutOfAnRvalueResult() {
        Result<std::unique_ptr<int>> r(std::make_unique<int>(7));
        QVERIFY(r.ok());
        std::unique_ptr<int> p = std::move(r).value();
        QVERIFY(p != nullptr);
        QCOMPARE(*p, 7);
    }

    void mutableAccess() {
        Result<std::string> r(std::string("a"));
        r.value() += "b";
        QCOMPARE(r.value(), std::string("ab"));
    }

    // Misuse (reading the value of a failure, or the error of a success) must stop the process: no exception, no garbage read.
    // Checked in a child process (this same binary with a marker argument).
    void misuseAbortsTheProcess_data() {
        QTest::addColumn<QString>("mode");
        QTest::newRow("value-of-failure") << "--misuse-value";
        QTest::newRow("error-of-success") << "--misuse-error";
        QTest::newRow("error-of-void-success") << "--misuse-void-error";
    }
    void misuseAbortsTheProcess() {
        QFETCH(QString, mode);
        QProcess child;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("ASAN_OPTIONS"), QStringLiteral("detect_leaks=0"));
        child.setProcessEnvironment(env);
        child.start(QCoreApplication::applicationFilePath(), {mode});
        QVERIFY(child.waitForFinished(30000));
        const bool cleanExit = child.exitStatus() == QProcess::NormalExit && child.exitCode() == 0;
        QVERIFY2(!cleanExit, "misuse returned normally");
    }
};

int main(int argc, char** argv) {
    if (argc > 1) {
        const std::string mode = argv[1];
        if (mode == "--misuse-value") {
            Result<int> r = Error{"x.y", "z"};
            return r.value();
        }
        if (mode == "--misuse-error") {
            Result<int> r = 3;
            return static_cast<int>(r.error().code.size());
        }
        if (mode == "--misuse-void-error") {
            Status s = Status::success();
            return static_cast<int>(s.error().code.size());
        }
    }
    QCoreApplication app(argc, argv);
    TestResult t;
    return QTest::qExec(&t, argc, argv);
}
#include "test_result.moc"
