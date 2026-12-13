// The coordinate-text parser (phase 7 ruling 192) against the vectors it shares with the phone page's parser
// (tests/data/coordinate_text_vectors.json), plus the plus-code decoder on its own.
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtTest>

#include <cmath>

#include "geo/coordinate_text.h"

using namespace mithnah;

namespace {

QJsonObject vectorsFile() {
    QFile f(QStringLiteral(MITHNAH_SOURCE_DIR "/tests/data/coordinate_text_vectors.json"));
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}

}  // namespace

class TestGeoCoordinateText : public QObject {
    Q_OBJECT

private slots:
    void theVectorsAreThere() {
        const QJsonObject v = vectorsFile();
        QCOMPARE(v.value(QStringLiteral("schema")).toString(), QStringLiteral("mithnah-coordinate-text-vectors/1"));
        QVERIFY(v.value(QStringLiteral("vectors")).toArray().size() >= 50);
    }

    void sharedVectors_data() {
        QTest::addColumn<QString>("input");
        QTest::addColumn<QJsonObject>("expected");
        const QJsonArray vectors = vectorsFile().value(QStringLiteral("vectors")).toArray();
        for (int i = 0; i < vectors.size(); ++i) {
            const QJsonObject o = vectors.at(i).toObject();
            QTest::newRow(qPrintable(QStringLiteral("%1: %2").arg(i).arg(o.value(QStringLiteral("input")).toString().left(60))))
                << o.value(QStringLiteral("input")).toString() << o;
        }
    }
    void sharedVectors() {
        QFETCH(QString, input);
        QFETCH(QJsonObject, expected);
        const double tolerance = vectorsFile().value(QStringLiteral("tolerance")).toDouble();
        const common::Result<geo::LatLng> r = geo::parseCoordinateText(input);
        if (expected.contains(QStringLiteral("error"))) {
            QVERIFY2(!r.ok(), qPrintable(r.ok() ? QStringLiteral("parsed as %1, %2").arg(r.value().lat, 0, 'g', 12).arg(r.value().lng, 0, 'g', 12)
                                                : QString()));
            QCOMPARE(QString::fromStdString(r.error().code), expected.value(QStringLiteral("error")).toString());
        } else {
            QVERIFY2(r.ok(), r.ok() ? "" : r.error().code.c_str());
            QVERIFY2(std::fabs(r.value().lat - expected.value(QStringLiteral("lat")).toDouble()) <= tolerance,
                     qPrintable(QString::number(r.value().lat, 'g', 15)));
            QVERIFY2(std::fabs(r.value().lng - expected.value(QStringLiteral("lng")).toDouble()) <= tolerance,
                     qPrintable(QString::number(r.value().lng, 'g', 15)));
        }
    }

    void plusCodeEdges() {
        QCOMPARE(QString::fromStdString(geo::decodePlusCode(QStringLiteral("7HQF9H7Q+V")).error().code), QStringLiteral("geo.no_coordinates"));
        QCOMPARE(QString::fromStdString(geo::decodePlusCode(QStringLiteral("7HQ09H7Q+V3")).error().code), QStringLiteral("geo.no_coordinates"));
        QCOMPARE(QString::fromStdString(geo::decodePlusCode(QStringLiteral("XHQF9H7Q+V3")).error().code), QStringLiteral("geo.out_of_range"));
        QCOMPARE(QString::fromStdString(geo::decodePlusCode(QStringLiteral("9H7Q+V3")).error().code), QStringLiteral("geo.short_plus_code"));
        const auto north = geo::decodePlusCode(QStringLiteral("CFX3X2X2+X2"));  // the top row: the centre is clipped to 90
        QVERIFY(north.ok());
        QVERIFY(north.value().lat <= 90);
    }

    void neverAnythingButAnAnswer() {
        // Garbage of every kind gives an answer, never a crash (ASan/UBSan run this).
        const QStringList junk = {QStringLiteral("geo:"), QStringLiteral("https://"), QStringLiteral("@,"), QStringLiteral("+"),
                                  QStringLiteral("!3d!4d"), QStringLiteral("#map=//"), QString(10000, QLatin1Char('9')),
                                  QStringLiteral("٫٫٫،،،"), QStringLiteral("geo:?q="), QStringLiteral("https://x.y/?q=&ll=&mlat=")};
        for (const QString& s : junk) {
            const auto r = geo::parseCoordinateText(s);
            QVERIFY2(!r.ok() || (std::fabs(r.value().lat) <= 90 && std::fabs(r.value().lng) <= 180), qPrintable(s.left(40)));
        }
    }
};

QTEST_GUILESS_MAIN(TestGeoCoordinateText)
#include "test_geo_coordinate_text.moc"
