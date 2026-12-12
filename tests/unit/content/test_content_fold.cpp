// foldForSearch against the shared vector file of tools/content/fold.py (tests/content/fold_vectors.json), plus the properties the
// Python module documents (idempotent, ordinary punctuation kept) and the title matcher.
#include <QtTest>

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include "content/search.h"

using namespace mithnah::content;

class TestFold : public QObject {
    Q_OBJECT
private:
    static QJsonArray vectors() {
        QFile f(QStringLiteral(MITHNAH_SOURCE_DIR "/tests/content/fold_vectors.json"));
        if (!f.open(QIODevice::ReadOnly)) return QJsonArray();
        return QJsonDocument::fromJson(f.readAll()).array();
    }

private slots:
    void sharedVectors_data() {
        QTest::addColumn<QString>("in");
        QTest::addColumn<QString>("out");
        const QJsonArray v = vectors();
        QVERIFY2(v.size() >= 41, "fold_vectors.json missing or short");
        int n = 0;
        for (const QJsonValue& e : v) {
            const QJsonObject o = e.toObject();
            QTest::newRow(qPrintable(QStringLiteral("%1 %2").arg(n++).arg(o.value(QStringLiteral("note")).toString())))
                << o.value(QStringLiteral("in")).toString() << o.value(QStringLiteral("out")).toString();
        }
    }
    void sharedVectors() {
        QFETCH(QString, in);
        QFETCH(QString, out);
        QCOMPARE(foldForSearch(in), out);
        QCOMPARE(foldForSearch(out), out);  // idempotent
    }

    void version() { QCOMPARE(kFoldVersion, 2); }

    void punctuationKeptAndEmpty() {
        QCOMPARE(foldForSearch(QString()), QString());
        QCOMPARE(foldForSearch(QStringLiteral("   \t ")), QString());
        QCOMPARE(foldForSearch(QStringLiteral("(دعاء) – الصباح، ١٢.")), QStringLiteral("(دعاء) – الصباح، 12."));
        QCOMPARE(foldForSearch(QStringLiteral("ؐ")), QString());  // only a mark
    }

    void urduFullStopAndAstral() {
        QCOMPARE(foldForSearch(QStringLiteral("آخر۔")), QStringLiteral("اخر."));
        // a supplementary-plane letter survives (code points, not UTF-16 units) and mathematical bold folds under NFKC
        QCOMPARE(foldForSearch(QString::fromUtf8("\xF0\x9D\x90\x80")), QStringLiteral("a"));
        QCOMPARE(foldForSearch(QString::fromUtf8("\xF0\x90\x80\x80")), QString::fromUtf8("\xF0\x90\x80\x80"));
    }

    void whitespaceKinds() {
        // C0 separators, NBSP, NEL and ideographic space all count as white space, like Python's \s
        QCOMPARE(foldForSearch(QString(QChar(0x1F)) + QStringLiteral("أ") + QChar(0xA0) + QChar(0x85) + QChar(0x3000) + QStringLiteral("ب")),
                 QStringLiteral("ا ب"));
        // ZWSP and ZWNJ are Cf: deleted, they do not separate
        QCOMPARE(foldForSearch(QStringLiteral("ك") + QChar(0x200B) + QStringLiteral("ل") + QChar(0x200C) + QStringLiteral("م")),
                 QStringLiteral("كلم"));
    }

    void queryAndRank() {
        const SearchQuery q = makeSearchQuery(QStringLiteral("  كُميل  "));
        QCOMPARE(q.whole, QStringLiteral("كميل"));
        QCOMPARE(q.tokens, QStringList{QStringLiteral("كميل")});
        QVERIFY(makeSearchQuery(QStringLiteral(" \t")).isEmpty());
        QCOMPARE(searchRank(QStringLiteral("دعاء كميل"), SearchQuery()), -1);

        const QString title = foldForSearch(QStringLiteral("دُعَاءُ كُمَيْلٍ مفاتيح الجنان"));
        QCOMPARE(searchRank(title, makeSearchQuery(QStringLiteral("دعاء كميل"))), 0);        // starts with the query
        QCOMPARE(searchRank(title, makeSearchQuery(QStringLiteral("مفاتيح كميل"))), 1);     // words at word starts, any order
        QCOMPARE(searchRank(title, makeSearchQuery(QStringLiteral("جنان"))), 2);              // inside a word
        QCOMPARE(searchRank(title, makeSearchQuery(QStringLiteral("كميل زيارة"))), -1);      // every word must occur
    }
};

QTEST_APPLESS_MAIN(TestFold)
#include "test_content_fold.moc"
