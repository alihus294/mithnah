// JavaScript Number()/Math.round/trim semantics the old coerce() depends on. Every expected value below was printed by node 24
// (Number(x), Math.round(x)) for the same input.
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QtTest>

#include <cmath>
#include <limits>

#include "legacy_import/detail/js_value.h"

using namespace mithnah::legacy_import::detail;

namespace {
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();

bool same(double a, double b) { return (std::isnan(a) && std::isnan(b)) || a == b; }

QJsonValue parse(const char* json) {
    // Wrap so scalars parse too.
    const QJsonDocument d = QJsonDocument::fromJson(QByteArray("[") + json + "]");
    return d.array().at(0);
}
}  // namespace

class TestJsValue : public QObject {
    Q_OBJECT
private slots:
    void stringToNumber_data() {
        QTest::addColumn<QString>("in");
        QTest::addColumn<double>("out");
        QTest::newRow("spaces") << QStringLiteral(" 7 ") << 7.0;
        QTest::newRow("empty") << QString() << 0.0;
        QTest::newRow("blank") << QStringLiteral("  ") << 0.0;
        QTest::newRow("hex") << QStringLiteral("0x1F") << 31.0;
        QTest::newRow("HEX") << QStringLiteral("0X1f") << 31.0;
        QTest::newRow("bin") << QStringLiteral("0b101") << 5.0;
        QTest::newRow("oct") << QStringLiteral("0o17") << 15.0;
        QTest::newRow("signed hex") << QStringLiteral("-0x10") << kNaN;
        QTest::newRow("plus") << QStringLiteral("+5") << 5.0;
        QTest::newRow("exp") << QStringLiteral("-5.5e2") << -550.0;
        QTest::newRow("leading dot") << QStringLiteral(".5") << 0.5;
        QTest::newRow("trailing dot") << QStringLiteral("5.") << 5.0;
        QTest::newRow("overflow") << QStringLiteral("1e400") << kInf;
        QTest::newRow("-overflow") << QStringLiteral("-1e400") << -kInf;
        QTest::newRow("underflow") << QStringLiteral("1e-400") << 0.0;
        QTest::newRow("Infinity") << QStringLiteral("Infinity") << kInf;
        QTest::newRow("-Infinity") << QStringLiteral("-Infinity") << -kInf;
        QTest::newRow("+Infinity") << QStringLiteral("+Infinity") << kInf;
        QTest::newRow("infinity") << QStringLiteral("infinity") << kNaN;
        QTest::newRow("separator") << QStringLiteral("1_000") << kNaN;
        QTest::newRow("suffix") << QStringLiteral("12px") << kNaN;
        QTest::newRow("nbsp bom") << QStringLiteral("  3 ﻿") << 3.0;
        QTest::newRow("line sep") << QStringLiteral("  4") << 4.0;
        QTest::newRow("NEL is not JS space") << QStringLiteral("\u0085 5") << kNaN;
        QTest::newRow("1e") << QStringLiteral("1e") << kNaN;
        QTest::newRow("e5") << QStringLiteral("e5") << kNaN;
        QTest::newRow("--1") << QStringLiteral("--1") << kNaN;
        QTest::newRow("0x") << QStringLiteral("0x") << kNaN;
        QTest::newRow("1.2.3") << QStringLiteral("1.2.3") << kNaN;
        QTest::newRow("zeros") << QStringLiteral("00012") << 12.0;
        QTest::newRow("small") << QStringLiteral("0.0000001") << 1e-7;
    }
    void stringToNumber() {
        QFETCH(QString, in);
        QFETCH(double, out);
        const double got = jsStringToNumber(in);
        QVERIFY2(same(got, out), qPrintable(QStringLiteral("got %1").arg(got)));
    }

    void number_data() {
        QTest::addColumn<QByteArray>("json");
        QTest::addColumn<double>("out");
        QTest::newRow("[]") << QByteArray("[]") << 0.0;
        QTest::newRow("[null]") << QByteArray("[null]") << 0.0;
        QTest::newRow("[[]]") << QByteArray("[[]]") << 0.0;
        QTest::newRow("[\" 8 \"]") << QByteArray("[\" 8 \"]") << 8.0;
        QTest::newRow("[true]") << QByteArray("[true]") << kNaN;
        QTest::newRow("[{}]") << QByteArray("[{}]") << kNaN;
        QTest::newRow("[1,2]") << QByteArray("[1,2]") << kNaN;
        QTest::newRow("[[[9]]]") << QByteArray("[[[9]]]") << 9.0;
        QTest::newRow("{}") << QByteArray("{}") << kNaN;
        QTest::newRow("null") << QByteArray("null") << 0.0;
        QTest::newRow("true") << QByteArray("true") << 1.0;
        QTest::newRow("false") << QByteArray("false") << 0.0;
        QTest::newRow("number") << QByteArray("-12.5") << -12.5;
    }
    void number() {
        QFETCH(QByteArray, json);
        QFETCH(double, out);
        const double got = jsNumber(parse(json.constData()));
        QVERIFY2(same(got, out), qPrintable(QStringLiteral("got %1").arg(got)));
    }
    void numberOfUndefined() { QVERIFY(std::isnan(jsNumber(QJsonValue(QJsonValue::Undefined)))); }

    void round_data() {
        QTest::addColumn<double>("in");
        QTest::addColumn<double>("out");
        QTest::newRow("2.5") << 2.5 << 3.0;
        QTest::newRow("-2.5") << -2.5 << -2.0;
        QTest::newRow("0.49999999999999994") << 0.49999999999999994 << 0.0;
        QTest::newRow("-0.5") << -0.5 << 0.0;
        QTest::newRow("1.5") << 1.5 << 2.0;
        QTest::newRow("-1.5") << -1.5 << -1.0;
        QTest::newRow("2^52-0.5") << 4503599627370495.5 << 4503599627370496.0;
        QTest::newRow("1e300") << 1e300 << 1e300;
    }
    void round() {
        QFETCH(double, in);
        QFETCH(double, out);
        QCOMPARE(jsRound(in), out);
    }

    void trim() {
        QCOMPARE(jsTrim(QStringLiteral("﻿　 a b \t")), QStringLiteral("a b"));
        QCOMPARE(jsTrim(QStringLiteral("​x​")), QStringLiteral("​x​"));  // ZWSP is not whitespace in JS
        QCOMPARE(jsTrim(QStringLiteral("\u0085x")), QStringLiteral("\u0085x"));
    }
};

QTEST_APPLESS_MAIN(TestJsValue)
#include "test_legacy_import_js_value.moc"
