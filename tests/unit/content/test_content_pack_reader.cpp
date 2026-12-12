// PackReader on small packs built in memory with the layout of tools/content/pack.py: lazy reading (bytes read), verbatim bytes,
// effective hidden flag, fold-version handling and a negative case for every check the reader makes (it must be total under ASan).
#include <QtTest>

#include <QFile>
#include <QTemporaryDir>

#include "content/pack_reader.h"
#include "content/search.h"
#include "miniz.h"
#include "pack_test_util.h"

#ifdef Q_OS_LINUX
#include <sys/resource.h>
#endif

using namespace mithnah::content;
using packtest::TestDeck;

namespace {

QByteArray raw(const QString& id, const QString& category, const QString& title, bool hidden = false) {
    return packtest::deckJson(id, category, title, {QStringLiteral("سطر ١"), QStringLiteral("سطر ٢")}, QString(), hidden);
}

TestDeck deck(const QString& id, const QString& title, const QString& category = QStringLiteral("dua")) {
    TestDeck d;
    d.id = id;
    d.category = category;
    d.title = title;
    d.raw = raw(id, category, title);
    return d;
}

QVector<TestDeck> sample() {
    TestDeck hidden = deck(QStringLiteral("zz-hidden"), QStringLiteral("دعاء ناقص"));
    hidden.hidden = true;
    hidden.hiddenReason = QStringLiteral("incomplete");
    TestDeck zi = deck(QStringLiteral("ashura"), QStringLiteral("زيارة عاشوراء"), QStringLiteral("ziyarah"));
    zi.reviewed = true;
    return {deck(QStringLiteral("kumayl"), QStringLiteral("دعاء كُميل")), zi, hidden};
}

/// A qCompress() blob that declares `declared` bytes and inflates to `real` spaces. Streamed: the test itself never holds them.
QByteArray bomb(quint32 declared, qint64 real) {
    QByteArray out;
    for (int shift : {24, 16, 8, 0}) out.append(static_cast<char>((declared >> shift) & 0xFF));
    mz_stream z = {};
    if (mz_deflateInit(&z, MZ_BEST_COMPRESSION) != MZ_OK) return QByteArray();
    const QByteArray chunk(1 << 20, ' ');
    QByteArray packed(1 << 16, 0);
    int rc = MZ_OK;
    for (qint64 left = real; rc != MZ_STREAM_END;) {
        if (z.avail_in == 0 && left > 0) {
            const qint64 n = qMin<qint64>(left, chunk.size());
            z.next_in = reinterpret_cast<const unsigned char*>(chunk.constData());
            z.avail_in = static_cast<unsigned int>(n);
            left -= n;
        }
        z.next_out = reinterpret_cast<unsigned char*>(packed.data());
        z.avail_out = static_cast<unsigned int>(packed.size());
        rc = mz_deflate(&z, left == 0 ? MZ_FINISH : MZ_NO_FLUSH);
        if (rc != MZ_OK && rc != MZ_STREAM_END) return QByteArray();
        out.append(packed.constData(), packed.size() - static_cast<int>(z.avail_out));
    }
    mz_deflateEnd(&z);
    return out;
}

QString code(const mithnah::common::Error& e) { return QString::fromStdString(e.code); }

}  // namespace

class TestPackReader : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        // qUncompress warns on every damaged blob; the negative tests below make hundreds.
        qInstallMessageHandler([](QtMsgType, const QMessageLogContext&, const QString&) {});
    }

    void roundTripVerbatim() {
        const QVector<TestDeck> decks = sample();
        auto r = PackReader::fromBytes(packtest::build(decks));
        QVERIFY2(r.ok(), r.ok() ? "" : r.error().message.c_str());
        const PackReader& p = r.value();
        QCOMPARE(p.records().size(), 3);
        QCOMPARE(p.foldVersion(), 2);
        // index order is ascending id
        QCOMPARE(p.records().at(0).id, QStringLiteral("ashura"));
        QCOMPARE(p.records().at(1).id, QStringLiteral("kumayl"));
        QCOMPARE(p.records().at(2).id, QStringLiteral("zz-hidden"));
        for (const TestDeck& d : decks) {
            auto bytes = p.loadRaw(d.id);
            QVERIFY(bytes.ok());
            QCOMPARE(bytes.value(), d.raw);
        }
        const PackRecord* k = p.find(QStringLiteral("kumayl"));
        QVERIFY(k);
        QCOMPARE(k->kind, DeckKind::Dua);
        QCOMPARE(k->titleFolded, QStringLiteral("دعاء كميل"));
        QVERIFY(!k->hidden);
        QVERIFY(!k->reviewed);
        QVERIFY(p.find(QStringLiteral("ashura"))->reviewed);
        QCOMPARE(p.find(QStringLiteral("ashura"))->kind, DeckKind::Ziyarah);
        const PackRecord* h = p.find(QStringLiteral("zz-hidden"));
        QVERIFY(h->hidden);
        QCOMPARE(h->hiddenReason, QStringLiteral("incomplete"));
        QVERIFY(!p.find(QStringLiteral("nope")));
    }

    void loadDeckParses() {
        auto r = PackReader::fromBytes(packtest::build(sample()));
        QVERIFY(r.ok());
        auto d = r.value().loadDeck(QStringLiteral("kumayl"));
        QVERIFY(d.ok());
        QCOMPARE(d.value().id, QStringLiteral("kumayl"));
        QCOMPARE(d.value().kind, DeckKind::Dua);
        QCOMPARE(d.value().title, QStringLiteral("دعاء كُميل"));
        QCOMPARE(d.value().slides.size(), 3);
        QCOMPARE(d.value().slides.at(0).kind, QStringLiteral("title"));
        QCOMPARE(d.value().slides.at(2).ar, QStringLiteral("سطر ٢"));
        QCOMPARE(d.value().source, QStringLiteral("مفاتيح الجنان"));
        auto z = r.value().loadDeck(QStringLiteral("ashura"));
        QVERIFY(z.ok());
        QCOMPARE(z.value().kind, DeckKind::Ziyarah);
        QVERIFY(z.value().reviewed == false);  // the FILE's review flag; the index record says reviewed
        auto missing = r.value().loadDeck(QStringLiteral("nope"));
        QVERIFY(!missing.ok());
        QCOMPARE(code(missing.error()), QString(pack_errors::kNotFound));
    }

    // open reads the header and the index only; a deck is read when asked for, one blob per call.
    void lazyFileReads() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QVector<TestDeck> decks;
        for (int i = 0; i < 40; ++i) {
            QStringList lines;
            for (int j = 0; j < 400; ++j) lines << QStringLiteral("سطر رقم %1 من الدعاء الطويل %2").arg(j).arg(i);
            TestDeck d;
            d.id = QStringLiteral("deck-%1").arg(i, 3, 10, QLatin1Char('0'));
            d.title = QStringLiteral("دعاء %1").arg(i);
            d.raw = packtest::deckJson(d.id, QStringLiteral("dua"), d.title, lines);
            decks.append(d);
        }
        const QByteArray bytes = packtest::build(decks);
        const QString path = dir.filePath(QStringLiteral("x.pack"));
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(bytes);
        f.close();

        auto r = PackReader::openFile(path);
        QVERIFY(r.ok());
        const PackReader& p = r.value();
        QCOMPARE(p.packSize(), qint64(bytes.size()));
        const qint64 afterOpen = p.bytesRead();
        const PackRecord* last = p.find(QStringLiteral("deck-039"));
        QVERIFY(last);
        const qint64 indexSize = bytes.size() - last->offset - last->size;
        QCOMPARE(afterOpen, 32 + indexSize);  // header + index, nothing else
        QVERIFY(afterOpen < p.packSize() / 4);
        auto d = p.loadDeck(QStringLiteral("deck-020"));
        QVERIFY(d.ok());
        QCOMPARE(d.value().slides.size(), 401);
        QCOMPARE(p.bytesRead(), afterOpen + p.find(QStringLiteral("deck-020"))->size);
    }

    void openFileErrors() {
        auto r = PackReader::openFile(QStringLiteral("/nonexistent/dir/x.pack"));
        QVERIFY(!r.ok());
        QCOMPARE(code(r.error()), QString(pack_errors::kIo));
        // the file vanishing after open: a load fails with an I/O error, nothing crashes
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("x.pack"));
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(packtest::build(sample()));
        f.close();
        auto ok = PackReader::openFile(path);
        QVERIFY(ok.ok());
        QVERIFY(QFile::remove(path));
        auto gone = ok.value().loadRaw(QStringLiteral("kumayl"));
        QVERIFY(!gone.ok());
        QCOMPARE(code(gone.error()), QString(pack_errors::kIo));
    }

    // --- foldVersion ------------------------------------------------------------------------------------------------------------------
    void foreignFoldVersionRecomputesTitles() {
        packtest::Options o;
        o.foldVersion = 1;
        o.mutateIndex = [](QJsonObject& idx) {
            QJsonArray decks = idx.value(QStringLiteral("decks")).toArray();
            for (int i = 0; i < decks.size(); ++i) {
                QJsonObject d = decks.at(i).toObject();
                d.insert(QStringLiteral("titleFolded"), QStringLiteral("STALE"));
                decks.replace(i, d);
            }
            idx.insert(QStringLiteral("decks"), decks);
        };
        auto r = PackReader::fromBytes(packtest::build(sample(), o));
        QVERIFY(r.ok());
        QCOMPARE(r.value().foldVersion(), 1);
        QCOMPARE(r.value().find(QStringLiteral("kumayl"))->titleFolded, QStringLiteral("دعاء كميل"));
        // current version: the stored string is trusted as written
        packtest::Options same;
        same.mutateIndex = o.mutateIndex;
        auto s = PackReader::fromBytes(packtest::build(sample(), same));
        QVERIFY(s.ok());
        QCOMPARE(s.value().find(QStringLiteral("kumayl"))->titleFolded, QStringLiteral("STALE"));
    }

    // --- negative cases ----------------------------------------------------------------------------------------------------------------
    void badHeader_data() {
        QTest::addColumn<QByteArray>("bytes");
        QTest::addColumn<QString>("code");
        const QByteArray good = packtest::build(sample());
        auto patched = [&](int pos, const QByteArray& v) {
            QByteArray b = good;
            b.replace(pos, v.size(), v);
            return b;
        };
        QTest::newRow("empty") << QByteArray() << QString(pack_errors::kBadHeader);
        QTest::newRow("short header") << good.left(31) << QString(pack_errors::kBadHeader);
        QTest::newRow("bad magic") << patched(0, "XPCK") << QString(pack_errors::kBadHeader);
        QTest::newRow("version 2") << patched(4, packtest::u16le(2)) << QString(pack_errors::kBadHeader);
        QTest::newRow("flags 1") << patched(6, packtest::u16le(1)) << QString(pack_errors::kBadFlags);
        QTest::newRow("count mismatch") << patched(8, packtest::u32le(4)) << QString(pack_errors::kBadIndex);
        QTest::newRow("count huge") << patched(8, packtest::u32le(0xFFFFFFFFu)) << QString(pack_errors::kBadIndex);
        QTest::newRow("index offset past eof") << patched(16, packtest::u64le(quint64(good.size()) + 100)) << QString(pack_errors::kBadIndex);
        QTest::newRow("index offset huge") << patched(16, packtest::u64le(0xFFFFFFFFFFFFFFF0ull)) << QString(pack_errors::kBadIndex);
        QTest::newRow("index size huge") << patched(24, packtest::u64le(0xFFFFFFFFFFFFFFF0ull)) << QString(pack_errors::kBadIndex);
        QTest::newRow("index size zero") << patched(24, packtest::u64le(0)) << QString(pack_errors::kBadIndex);
        QTest::newRow("index offset inside header") << patched(16, packtest::u64le(8)) << QString(pack_errors::kBadIndex);
        QTest::newRow("truncated") << good.left(good.size() - 10) << QString(pack_errors::kBadIndex);
        QTest::newRow("trailing garbage") << (good + QByteArray(5, 'x')) << QString(pack_errors::kBadIndex);
        QByteArray corrupt = good;
        corrupt[corrupt.size() - 8] = static_cast<char>(corrupt[corrupt.size() - 8] ^ 0x55);
        QTest::newRow("index blob corrupt") << corrupt << QString(pack_errors::kBadIndex);
        QTest::newRow("index length prefix huge") << [&] {
            QByteArray b = good;
            quint64 off = 0;
            for (int i = 7; i >= 0; --i) off = (off << 8) | static_cast<quint8>(good.at(16 + i));
            b[static_cast<int>(off)] = static_cast<char>(0x7F);  // prefix = 0x7Fxxxxxx
            return b;
        }() << QString(pack_errors::kBadIndex);
    }
    void badHeader() {
        QFETCH(QByteArray, bytes);
        QFETCH(QString, code);
        auto r = PackReader::fromBytes(bytes);
        QVERIFY(!r.ok());
        QCOMPARE(::code(r.error()), code);
    }

    void badIndex_data() {
        QTest::addColumn<QString>("what");
        QTest::addColumn<QString>("code");
        QTest::newRow("format 2") << "format" << QString(pack_errors::kBadIndex);
        QTest::newRow("index flags") << "flags" << QString(pack_errors::kBadIndex);
        QTest::newRow("content sha wrong") << "sha" << QString(pack_errors::kBadIndex);
        QTest::newRow("no decks") << "nodecks" << QString(pack_errors::kBadIndex);
        QTest::newRow("record not object") << "recnotobj" << QString(pack_errors::kBadRecord);
        QTest::newRow("duplicate id") << "dup" << QString(pack_errors::kBadRecord);
        QTest::newRow("id with slash") << "slashid" << QString(pack_errors::kBadRecord);
        QTest::newRow("id with dot") << "dotid" << QString(pack_errors::kBadRecord);
        QTest::newRow("id empty") << "emptyid" << QString(pack_errors::kBadRecord);
        QTest::newRow("category tasbih") << "cattasbih" << QString(pack_errors::kBadRecord);
        QTest::newRow("category unknown") << "catx" << QString(pack_errors::kBadRecord);
        QTest::newRow("offset in header") << "offhdr" << QString(pack_errors::kBadRecord);
        QTest::newRow("offset past deck area") << "offend" << QString(pack_errors::kBadRecord);
        QTest::newRow("size past deck area") << "sizeend" << QString(pack_errors::kBadRecord);
        QTest::newRow("size overflowing") << "sizebig" << QString(pack_errors::kBadRecord);
        QTest::newRow("negative offset") << "negoff" << QString(pack_errors::kBadRecord);
        QTest::newRow("rawSize over cap") << "rawcap" << QString(pack_errors::kBadRecord);
        QTest::newRow("sha not hex") << "shahex" << QString(pack_errors::kBadRecord);
        QTest::newRow("hidden not bool") << "hiddenstr" << QString(pack_errors::kBadRecord);
        QTest::newRow("title not string") << "titlenum" << QString(pack_errors::kBadRecord);
        QTest::newRow("fractional offset") << "fracoff" << QString(pack_errors::kBadRecord);
    }
    void badIndex() {
        QFETCH(QString, what);
        QFETCH(QString, code);
        packtest::Options o;
        o.mutateIndex = [&](QJsonObject& idx) {
            QJsonArray decks = idx.value(QStringLiteral("decks")).toArray();
            QJsonObject d0 = decks.at(0).toObject();
            auto setRec = [&](const char* k, const QJsonValue& v) {
                d0.insert(QLatin1String(k), v);
                decks.replace(0, d0);
                idx.insert(QStringLiteral("decks"), decks);
            };
            if (what == QLatin1String("format")) idx.insert(QStringLiteral("format"), 2);
            else if (what == QLatin1String("flags")) idx.insert(QStringLiteral("flags"), 1);
            else if (what == QLatin1String("sha")) idx.insert(QStringLiteral("contentSha256"), QString(64, QLatin1Char('0')));
            else if (what == QLatin1String("nodecks")) idx.remove(QStringLiteral("decks"));
            else if (what == QLatin1String("recnotobj")) { decks.replace(0, 5); idx.insert(QStringLiteral("decks"), decks); }
            else if (what == QLatin1String("dup")) { decks.replace(1, d0); idx.insert(QStringLiteral("decks"), decks); }
            else if (what == QLatin1String("slashid")) setRec("id", QStringLiteral("../x"));
            else if (what == QLatin1String("dotid")) setRec("id", QStringLiteral("a.b"));
            else if (what == QLatin1String("emptyid")) setRec("id", QString());
            else if (what == QLatin1String("cattasbih")) setRec("category", QStringLiteral("tasbih"));
            else if (what == QLatin1String("catx")) setRec("category", QStringLiteral("x"));
            else if (what == QLatin1String("offhdr")) setRec("offset", 4);
            else if (what == QLatin1String("offend")) setRec("offset", 1e9);
            else if (what == QLatin1String("sizeend")) setRec("size", 100000);
            else if (what == QLatin1String("sizebig")) setRec("size", 9e18);
            else if (what == QLatin1String("negoff")) setRec("offset", -1);
            else if (what == QLatin1String("rawcap")) setRec("rawSize", 1e12);
            else if (what == QLatin1String("shahex")) setRec("rawSha256", QString(64, QLatin1Char('g')));
            else if (what == QLatin1String("hiddenstr")) setRec("hidden", QStringLiteral("no"));
            else if (what == QLatin1String("titlenum")) setRec("title", 7);
            else if (what == QLatin1String("fracoff")) setRec("offset", 32.5);
        };
        o.recomputeContentSha = true;
        auto r = PackReader::fromBytes(packtest::build(sample(), o));
        QVERIFY2(!r.ok(), qPrintable(what));
        QCOMPARE(::code(r.error()), code);
    }

    void deckBlobDamage() {
        const QVector<TestDeck> decks = sample();
        const QByteArray good = packtest::build(decks);
        auto opened = PackReader::fromBytes(good);
        QVERIFY(opened.ok());
        const PackRecord rec = *opened.value().find(QStringLiteral("kumayl"));

        { // flipped byte inside the blob
            QByteArray b = good;
            b[static_cast<int>(rec.offset + rec.size / 2)] = static_cast<char>(b[static_cast<int>(rec.offset + rec.size / 2)] ^ 0xFF);
            auto r = PackReader::fromBytes(b);
            QVERIFY(r.ok());  // the index is intact: the damage shows when the deck is loaded
            auto d = r.value().loadRaw(QStringLiteral("kumayl"));
            QVERIFY(!d.ok());
            QCOMPARE(code(d.error()), QString(pack_errors::kBadDeck));
            QVERIFY(r.value().loadRaw(QStringLiteral("ashura")).ok());  // others unaffected
        }
        { // length prefix says 2 GB: must be refused before inflating anything
            QByteArray b = good;
            b[static_cast<int>(rec.offset)] = static_cast<char>(0x7F);
            auto r = PackReader::fromBytes(b);
            QVERIFY(r.ok());
            auto d = r.value().loadRaw(QStringLiteral("kumayl"));
            QVERIFY(!d.ok());
            QCOMPARE(code(d.error()), QString(pack_errors::kBadDeck));
        }
        { // prefix differs from the index' rawSize by one
            QByteArray b = good;
            b[static_cast<int>(rec.offset + 3)] = static_cast<char>(b[static_cast<int>(rec.offset + 3)] + 1);
            auto r = PackReader::fromBytes(b);
            QVERIFY(r.ok());
            QVERIFY(!r.value().loadRaw(QStringLiteral("kumayl")).ok());
        }
        { // an index whose rawSha256 is not the blob's: the checksum catches it
            packtest::Options o;
            o.mutateIndex = [](QJsonObject& idx) {
                QJsonArray ds = idx.value(QStringLiteral("decks")).toArray();
                QJsonObject d1 = ds.at(1).toObject();  // kumayl
                d1.insert(QStringLiteral("rawSha256"), QString(64, QLatin1Char('a')));
                ds.replace(1, d1);
                idx.insert(QStringLiteral("decks"), ds);
                // contentSha256 no longer matches the index: the reader refuses the whole pack at open, which is the stronger guard
            };
            auto r = PackReader::fromBytes(packtest::build(decks, o));
            QVERIFY(!r.ok());
            QCOMPARE(code(r.error()), QString(pack_errors::kBadIndex));
        }
        { // same, but with a consistent contentSha256 (a pack from a buggy tool): the per-deck SHA-256 catches it at load
            QVector<TestDeck> wrong = decks;
            const QByteArray realRaw = wrong[1].raw;
            wrong[1].raw = realRaw + " ";  // index will hold the sha of this, blob will hold the same bytes ...
            QByteArray b = packtest::build(wrong);
            auto r = PackReader::fromBytes(b);
            QVERIFY(r.ok());
            QVERIFY(r.value().loadRaw(QStringLiteral("kumayl")).ok());  // consistent pack: loads
            // ... now swap the stored blob for another valid blob of identical compressed size is impractical, so damage the data
            // inside a stored (uncompressed) zlib block instead: flip a payload byte of a blob that inflates but changes content.
            QByteArray c = b;
            const PackRecord rr = *r.value().find(QStringLiteral("kumayl"));
            // zlib stream: 4 prefix + 2 header; the deflate payload of tiny JSON uses literals: flip a late payload byte
            const int pos = static_cast<int>(rr.offset + rr.size - 7);
            c[pos] = static_cast<char>(c[pos] ^ 0x01);
            auto r2 = PackReader::fromBytes(c);
            QVERIFY(r2.ok());
            auto d = r2.value().loadRaw(QStringLiteral("kumayl"));
            QVERIFY(!d.ok());
            QCOMPARE(code(d.error()), QString(pack_errors::kBadDeck));
        }
    }

    void deckThatIsNotADeck() {
        QVector<TestDeck> v = sample();
        v[0].raw = QByteArray("not json");
        auto r = PackReader::fromBytes(packtest::build(v));
        QVERIFY(r.ok());
        auto d = r.value().loadDeck(v[0].id);
        QVERIFY(!d.ok());
        QCOMPARE(code(d.error()), QString(deck_errors::kBadJson));
        // valid JSON whose id disagrees with the index record
        v = sample();
        v[1].raw = raw(QStringLiteral("other"), QStringLiteral("dua"), QStringLiteral("x"));
        auto r2 = PackReader::fromBytes(packtest::build(v));
        QVERIFY(r2.ok());
        QVERIFY(!r2.value().loadDeck(v[1].id).ok());
    }

    // Review A: a small blob that declares an honest-looking size and inflates to 256 MB. Refused without ever holding that much.
    void inflationIsBoundedByTheDeclaredSize() {
        constexpr qint64 kReal = 256LL << 20;
        const QVector<TestDeck> decks = sample();
        const QByteArray blob = bomb(static_cast<quint32>(decks[0].raw.size()), kReal);
        QVERIFY(blob.size() > 1000 && blob.size() < (1 << 20));
        // One deck whose record is true except for what the stream does: the header, the bomb, the index.
        const auto packWith = [&](const QByteArray& deckBlob) {
            packtest::Options o;
            o.mutateIndex = [&](QJsonObject& idx) {
                QJsonArray recs = idx.value(QStringLiteral("decks")).toArray();
                QJsonObject r = recs.at(0).toObject();
                r.insert(QStringLiteral("size"), deckBlob.size());
                recs.replace(0, r);
                idx.insert(QStringLiteral("decks"), recs);
            };
            const QByteArray built = packtest::build({decks[0]}, o);
            const int oldBlob = qCompress(decks[0].raw, 9).size();
            QByteArray pack = built.left(32) + deckBlob + built.mid(32 + oldBlob);
            pack.replace(16, 8, packtest::u64le(static_cast<quint64>(32 + deckBlob.size())));
            return pack;
        };
        auto good = PackReader::fromBytes(packWith(qCompress(decks[0].raw, 9)));
        QVERIFY(good.ok() && good.value().loadDeck(decks[0].id).ok());  // the construction itself is sound
        auto r = PackReader::fromBytes(packWith(blob));
        QVERIFY(r.ok());
#ifdef Q_OS_LINUX
        struct rusage before = {};
        getrusage(RUSAGE_SELF, &before);
#endif
        QVERIFY(!r.value().loadDeck(decks[0].id).ok());
#ifdef Q_OS_LINUX
        struct rusage after = {};
        getrusage(RUSAGE_SELF, &after);
        const long grownMb = (after.ru_maxrss - before.ru_maxrss) / 1024;
        QVERIFY2(grownMb < 32, qPrintable(QStringLiteral("peak memory grew by %1 MB").arg(grownMb)));
#endif
        // the index blob goes through the same door
        const QByteArray index = bomb(1000, kReal);
        const QByteArray pack = QByteArray("MPCK") + packtest::u16le(1) + packtest::u16le(0) + packtest::u32le(0) + packtest::u32le(0) +
                                packtest::u64le(32) + packtest::u64le(static_cast<quint64>(index.size())) + index;
        QVERIFY(!PackReader::fromBytes(pack).ok());
        // a claim deflate cannot reach (1032:1) gets no buffer
        QByteArray liar = qCompress(QByteArray("{}"), 9);
        liar.replace(0, 4, QByteArray("\x00\x7f\x00\x00", 4));
        const QByteArray liarPack = QByteArray("MPCK") + packtest::u16le(1) + packtest::u16le(0) + packtest::u32le(0) + packtest::u32le(0) +
                                    packtest::u64le(32) + packtest::u64le(static_cast<quint64>(liar.size())) + liar;
        QVERIFY(!PackReader::fromBytes(liarPack).ok());
#ifdef Q_OS_LINUX
        getrusage(RUSAGE_SELF, &after);
        QVERIFY((after.ru_maxrss - before.ru_maxrss) / 1024 < 32);
#endif
    }

    void fuzzedBytesNeverCrash() {
        const QByteArray good = packtest::build(sample());
        quint32 seed = 12345;
        auto rnd = [&seed]() { seed = seed * 1664525u + 1013904223u; return seed >> 8; };
        for (int round = 0; round < 400; ++round) {
            QByteArray b = good;
            const int flips = 1 + static_cast<int>(rnd() % 4);
            for (int i = 0; i < flips; ++i) b[static_cast<int>(rnd() % static_cast<quint32>(b.size()))] = static_cast<char>(rnd() & 0xFF);
            if (rnd() % 5 == 0) b.truncate(static_cast<int>(rnd() % static_cast<quint32>(b.size())));
            auto r = PackReader::fromBytes(b);
            if (!r.ok()) continue;
            for (const PackRecord& rec : r.value().records()) {
                (void)r.value().loadDeck(rec.id);
            }
        }
    }
};

QTEST_APPLESS_MAIN(TestPackReader)
#include "test_content_pack_reader.moc"
