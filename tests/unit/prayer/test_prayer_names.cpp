// The one table of prayer names (core/prayer/prayer_names.h; ruling 854 D9, row 74) equals the rows of remote/protocol/vectors.json, section prayerNames,
// which the phone page's own tables are held to (tests/e2e/unit/core.test.mjs), so the wall and the phone cannot drift. The words each screen shows are
// written out in that screen's own test (thePrayerNamesAreTheseWords in test_wall_strings, test_settings_ui, test_place_confirm, test_tracker_ui,
// test_config_undo).
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtTest>

#include <iterator>

#include "prayer/prayer_names.h"

using namespace mithnah;

class TestPrayerNames : public QObject {
    Q_OBJECT
private slots:
    void theTableEqualsTheSharedRows() {
        QFile f(QStringLiteral(MITHNAH_SOURCE_DIR "/remote/protocol/vectors.json"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QJsonArray rows = QJsonDocument::fromJson(f.readAll()).object().value(QStringLiteral("prayerNames")).toObject().value(QStringLiteral("vectors")).toArray();
        QCOMPARE(rows.size(), static_cast<int>(std::size(prayer::names::kAll)));
        for (int i = 0; i < rows.size(); ++i) {
            const QJsonObject row = rows.at(i).toObject();
            const prayer::names::Name& n = prayer::names::kAll[i];
            QCOMPARE(QString::fromUtf8(n.key), row.value(QStringLiteral("name")).toString());
            QCOMPARE(QString::fromUtf8(n.ar), row.value(QStringLiteral("text")).toString());
            QCOMPARE(n.shortAr != nullptr, row.contains(QStringLiteral("short")));
            if (n.shortAr) QCOMPARE(QString::fromUtf8(n.shortAr), row.value(QStringLiteral("short")).toString());
        }
    }

    /// Both forms of the night and Friday's prayer, written out: the wall's cell is short, the phone and the documents say it in full (G11).
    void theNightHasTwoFormsAndFridayItsOwnName() {
        QCOMPARE(QString::fromUtf8(prayer::names::kMidnight.ar), QStringLiteral("منتصف الليل"));
        QCOMPARE(QString::fromUtf8(prayer::names::kMidnight.shortAr), QStringLiteral("الليل"));
        QCOMPARE(QString::fromUtf8(prayer::names::kJumuah.ar), QStringLiteral("الجمعة"));
    }
};

QTEST_APPLESS_MAIN(TestPrayerNames)
#include "test_prayer_names.moc"
