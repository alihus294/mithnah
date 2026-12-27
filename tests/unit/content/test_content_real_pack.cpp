// The reader against the REAL pack: tools/content/pack.py pack content/decks (built by CMake into the build directory, see
// CMakeLists.txt). Every deck read back through the C++ reader equals its source file byte for byte; the index agrees with the files;
// the C++ fold equals the Python fold for every title (the pack stores Python's titleFolded); contentSha256 recomputes; opening
// reads only the header and the index.
#include <QtTest>

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include <map>

#include "content/pack_reader.h"
#include "content/search.h"

using namespace mithnah::content;

namespace {
const QString kPackPath = QStringLiteral(MITHNAH_REAL_PACK);
const QString kDecksDir = QStringLiteral(MITHNAH_SOURCE_DIR "/content/decks");
}  // namespace

class TestRealPack : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { qInstallMessageHandler([](QtMsgType, const QMessageLogContext&, const QString&) {}); }

    void roundTripEveryDeckByteExact() {
        auto r = PackReader::openFile(kPackPath);
        QVERIFY2(r.ok(), r.ok() ? "" : r.error().message.c_str());
        const PackReader& p = r.value();
        const QFileInfoList files = QDir(kDecksDir).entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Name);
        QCOMPARE(files.size(), 560);
        QCOMPARE(p.records().size(), files.size());
        QCOMPARE(p.foldVersion(), kFoldVersion);

        std::map<QString, QString> shaById;  // contentSha256 hashes in ASCENDING ID order (file-name order differs: "a-b.json" vs "a.json")
        int hiddenFile = 0;
        std::map<QString, int> perKind;
        for (const QFileInfo& fi : files) {
            const QString id = fi.completeBaseName();
            QFile f(fi.filePath());
            QVERIFY(f.open(QIODevice::ReadOnly));
            const QByteArray src = f.readAll();
            auto bytes = p.loadRaw(id);
            QVERIFY2(bytes.ok(), qPrintable(id));
            QVERIFY2(bytes.value() == src, qPrintable(id));

            const PackRecord* rec = p.find(id);
            QVERIFY2(rec, qPrintable(id));
            QCOMPARE(rec->rawSize, qint64(src.size()));
            const QByteArray sha = QCryptographicHash::hash(src, QCryptographicHash::Sha256).toHex();
            QCOMPARE(rec->rawSha256, QString::fromLatin1(sha));
            shaById[id] = QString::fromLatin1(sha);

            auto deck = p.loadDeck(id);
            QVERIFY2(deck.ok(), qPrintable(id));
            QCOMPARE(deck.value().slides.size(), rec->slides);
            QCOMPARE(deck.value().kind, rec->kind);
            QCOMPARE(deck.value().title, rec->title);
            QCOMPARE(deck.value().subtitle, rec->subtitle);
            QVERIFY(!deck.value().slides.isEmpty());

            // the C++ fold equals the Python fold the pack stored
            const QString folded = foldForSearch(rec->title + QLatin1Char(' ') + rec->subtitle);
            if (folded != rec->titleFolded) QFAIL(qPrintable(QStringLiteral("fold mismatch for %1: C++ '%2' vs pack '%3'").arg(id, folded, rec->titleFolded)));

            // protocol DeckId ($defs/DeckId) and DeckKindIdRule: ids are path-safe and "custom-" is reserved for custom decks
            static const QRegularExpression deckId(QStringLiteral("^[A-Za-z0-9](?:[A-Za-z0-9-]{0,78}[A-Za-z0-9])?$"));
            QVERIFY2(deckId.match(id).hasMatch() && !id.startsWith(QLatin1String("custom-")), qPrintable(id));

            // a file's own hidden flag implies the effective flag; the reason is "incomplete" or (ruling 13) "missing-glyph"
            const QJsonObject o = QJsonDocument::fromJson(src).object();
            if (o.value(QStringLiteral("hidden")).toBool()) {
                ++hiddenFile;
                QVERIFY2(rec->hidden && (rec->hiddenReason == QLatin1String("incomplete") || rec->hiddenReason == QLatin1String("missing-glyph")), qPrintable(id));
            }
            if (rec->hidden) {
                QVERIFY2(rec->hiddenReason == QLatin1String("incomplete") || rec->hiddenReason == QLatin1String("missing-glyph") ||
                         rec->hiddenReason == QLatin1String("pending-quran-text-review"), qPrintable(id));
            } else {
                QVERIFY2(rec->hiddenReason.isEmpty(), qPrintable(id));
            }
            ++perKind[QString::fromLatin1(deckKindName(rec->kind))];
        }
        QCryptographicHash content(QCryptographicHash::Sha256);
        for (const auto& kv : shaById) content.addData((kv.first + QLatin1Char('\n') + kv.second + QLatin1Char('\n')).toUtf8());
        QCOMPARE(QString::fromLatin1(content.result().toHex()), p.contentSha256());
        QCOMPARE(perKind[QStringLiteral("dua")], 426);
        QCOMPARE(perKind[QStringLiteral("ziyarah")], 103);
        QCOMPARE(perKind[QStringLiteral("taqib")], 31);
        QVERIFY(hiddenFile >= 1);
        // the whole point of the exercise, for the log
        int hidden = 0;
        for (const PackRecord& rec : p.records()) hidden += rec.hidden ? 1 : 0;
        qInfo("real pack: %d decks, %d hidden (%d by their own flag), %lld bytes", int(p.records().size()), hidden, hiddenFile,
              static_cast<long long>(p.packSize()));
    }

    void openReadsOnlyHeaderAndIndex() {
        auto r = PackReader::openFile(kPackPath);
        QVERIFY(r.ok());
        const PackReader& p = r.value();
        const qint64 afterOpen = p.bytesRead();
        // index = one blob at the end of the file: everything read at open is 32 bytes + that blob
        QVERIFY2(afterOpen < p.packSize() / 5, qPrintable(QStringLiteral("opened with %1 of %2 bytes").arg(afterOpen).arg(p.packSize())));
        auto d = p.loadDeck(QStringLiteral("kumayl"));
        QVERIFY(d.ok());
        QCOMPARE(p.bytesRead(), afterOpen + p.find(QStringLiteral("kumayl"))->size);
        qInfo("open read %lld of %lld bytes; loading kumayl read %lld more", static_cast<long long>(afterOpen),
              static_cast<long long>(p.packSize()), static_cast<long long>(p.find(QStringLiteral("kumayl"))->size));
    }
};

QTEST_APPLESS_MAIN(TestRealPack)
#include "test_content_real_pack.moc"
