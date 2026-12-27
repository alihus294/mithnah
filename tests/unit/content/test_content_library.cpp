// LibraryIndex: display order, aliases, hidden decks, browse paging, folded search ranking, custom items, Tasbih, loading; then the
// same against the real pack and the real data files (display-order.json, aliases.json, tasbih.json).
#include <QtTest>

#include <optional>

#include <QElapsedTimer>
#include <QFile>
#include <QRegularExpression>

#include "content/library_index.h"
#include "content/search.h"
#include "pack_test_util.h"

using namespace mithnah::content;
using packtest::TestDeck;

namespace {

TestDeck deck(const QString& id, const QString& title, const QString& category = QStringLiteral("dua"), const QString& subtitle = QString()) {
    TestDeck d;
    d.id = id;
    d.category = category;
    d.title = title;
    d.subtitle = subtitle;
    d.raw = packtest::deckJson(id, category, title, {QStringLiteral("نص ") + id}, subtitle);
    return d;
}

QByteArray readFile(const QString& path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

QStringList ids(const LibraryPage& p) {
    QStringList out;
    for (const LibraryEntry& e : p.items) out << e.id;
    return out;
}

// A small pack: duas alpha..echo plus a hidden one, two ziyarat, one taqib.
struct Small {
    QByteArray bytes;
    std::optional<PackReader> reader;
    static Small make() {
        TestDeck hidden = deck(QStringLiteral("hidden-dua"), QStringLiteral("دعاء مخفي"));
        hidden.hidden = true;
        hidden.hiddenReason = QStringLiteral("incomplete");
        TestDeck reviewed = deck(QStringLiteral("kumayl"), QStringLiteral("دعاء كُميل"), QStringLiteral("dua"), QStringLiteral("مفاتيح الجنان"));
        reviewed.reviewed = true;
        const QVector<TestDeck> decks = {
            deck(QStringLiteral("alpha"), QStringLiteral("دعاء الصباح")),
            deck(QStringLiteral("bravo"), QStringLiteral("دعاء المساء")),
            reviewed,
            deck(QStringLiteral("delta"), QStringLiteral("دعاء الفرج")),
            deck(QStringLiteral("echo"), QStringLiteral("مناجاة كميل الصغرى")),
            hidden,
            deck(QStringLiteral("ashura"), QStringLiteral("زيارة عاشوراء"), QStringLiteral("ziyarah")),
            deck(QStringLiteral("warith"), QStringLiteral("زيارة وارث"), QStringLiteral("ziyarah")),
            deck(QStringLiteral("fajr"), QStringLiteral("تعقيب الفجر"), QStringLiteral("taqib")),
        };
        Small s;
        s.bytes = packtest::build(decks);
        auto r = PackReader::fromBytes(s.bytes);
        Q_ASSERT(r.ok());
        s.reader = r.value();
        return s;
    }
};

}  // namespace

class TestLibrary : public QObject {
    Q_OBJECT
private slots:
    // --- order ------------------------------------------------------------------------------------------------------------------------
    void displayOrderThenIdOrder() {
        Small s = Small::make();
        LibraryIndex lib;
        lib.setPack(&*s.reader);
        // no list: pure id order within a kind, kinds grouped
        QCOMPARE(ids(lib.browse(DeckKind::Dua, 0, 100)),
                 (QStringList{"alpha", "bravo", "delta", "echo", "kumayl"}));
        lib.setDisplayOrder({QStringLiteral("kumayl"), QStringLiteral("nonexistent"), QStringLiteral("echo"), QStringLiteral("ashura"),
                             QStringLiteral("kumayl")});
        QCOMPARE(ids(lib.browse(DeckKind::Dua, 0, 100)), (QStringList{"kumayl", "echo", "alpha", "bravo", "delta"}));
        // a listed id of another kind is ignored for this kind and used for its own
        QCOMPARE(ids(lib.browse(DeckKind::Ziyarah, 0, 100)), (QStringList{"ashura", "warith"}));
        QCOMPARE(ids(lib.browse(DeckKind::Taqib, 0, 100)), (QStringList{"fajr"}));
        // all kinds: dua, ziyarah, taqib in that order
        QCOMPARE(ids(lib.browse(std::nullopt, 0, 100)),
                 (QStringList{"kumayl", "echo", "alpha", "bravo", "delta", "ashura", "warith", "fajr"}));
    }

    void hiddenDecksNeverOffered() {
        Small s = Small::make();
        LibraryIndex lib;
        lib.setPack(&*s.reader);
        QCOMPARE(lib.visibleCount(), 8);
        QCOMPARE(lib.entries().size(), 9);
        QVERIFY(!ids(lib.browse(DeckKind::Dua, 0, 100)).contains(QStringLiteral("hidden-dua")));
        QCOMPARE(lib.search(QStringLiteral("مخفي"), std::nullopt, 0, 10).total, 0);
        QCOMPARE(lib.search(QStringLiteral("hidden-dua"), std::nullopt, 0, 10).total, 0);
        QVERIFY(!lib.find(DeckKind::Dua, QStringLiteral("hidden-dua")));
        QVERIFY(lib.findAny(DeckKind::Dua, QStringLiteral("hidden-dua")));
        QVERIFY(!lib.open(DeckKind::Dua, QStringLiteral("hidden-dua")).ok());
        QCOMPARE(QString::fromStdString(lib.open(DeckKind::Dua, QStringLiteral("hidden-dua")).error().code), QString(library_errors::kNotFound));
        // unknown looks the same
        QCOMPARE(QString::fromStdString(lib.open(DeckKind::Dua, QStringLiteral("nope")).error().code), QString(library_errors::kNotFound));
        QVERIFY(!lib.findVisibleById(QStringLiteral("hidden-dua")));
    }

    void kindMismatchIsNotFound() {
        Small s = Small::make();
        LibraryIndex lib;
        lib.setPack(&*s.reader);
        QVERIFY(lib.find(DeckKind::Dua, QStringLiteral("alpha")));
        QVERIFY(!lib.find(DeckKind::Ziyarah, QStringLiteral("alpha")));
        QVERIFY(!lib.find(DeckKind::Tasbih, QStringLiteral("alpha")));
        QVERIFY(lib.findVisibleById(QStringLiteral("ashura")));
    }

    void aliases() {
        Small s = Small::make();
        LibraryIndex lib;
        lib.setPack(&*s.reader);
        lib.setAliases({{QStringLiteral("dua-kumail"), QStringLiteral("kumayl")}});
        QCOMPARE(lib.resolveAlias(QStringLiteral("dua-kumail")), QStringLiteral("kumayl"));
        QCOMPARE(lib.resolveAlias(QStringLiteral("alpha")), QStringLiteral("alpha"));
        const LibraryEntry* e = lib.find(DeckKind::Dua, QStringLiteral("dua-kumail"));
        QVERIFY(e);
        QCOMPARE(e->id, QStringLiteral("kumayl"));
        QVERIFY(lib.findVisibleById(QStringLiteral("dua-kumail")));
        auto d = lib.open(DeckKind::Dua, QStringLiteral("dua-kumail"));
        QVERIFY(d.ok());
        QCOMPARE(d.value().id, QStringLiteral("kumayl"));
        // aliases are for duas only
        QVERIFY(!lib.find(DeckKind::Ziyarah, QStringLiteral("dua-kumail")));
    }

    // --- browse -----------------------------------------------------------------------------------------------------------------------
    void browsePaging() {
        Small s = Small::make();
        LibraryIndex lib;
        lib.setPack(&*s.reader);
        LibraryPage p = lib.browse(DeckKind::Dua, 0, 2);
        QCOMPARE(p.total, 5);
        QCOMPARE(ids(p), (QStringList{"alpha", "bravo"}));
        p = lib.browse(DeckKind::Dua, 4, 60);
        QCOMPARE(ids(p), (QStringList{"kumayl"}));
        p = lib.browse(DeckKind::Dua, 5, 60);
        QCOMPARE(p.total, 5);
        QVERIFY(p.items.isEmpty());
        p = lib.browse(DeckKind::Dua, -3, -1);
        QVERIFY(p.items.isEmpty());
        QCOMPARE(p.total, 5);
        QCOMPARE(lib.browse(DeckKind::Custom, 0, 10).total, 0);
        // entries carry what the phone needs
        const LibraryEntry k = lib.browse(DeckKind::Dua, 4, 1).items.first();
        QCOMPARE(k.title, QStringLiteral("دعاء كُميل"));
        QCOMPARE(k.subtitle, QStringLiteral("مفاتيح الجنان"));
        QVERIFY(k.reviewed);
        QVERIFY(!lib.browse(DeckKind::Dua, 0, 1).items.first().reviewed);
    }

    // --- search -----------------------------------------------------------------------------------------------------------------------
    void foldedSearchAndRanking() {
        Small s = Small::make();
        LibraryIndex lib;
        lib.setPack(&*s.reader);
        // "كميل" finds the vowelled title; "مناجاة كميل الصغرى" matches too but later (title starts with the query = rank 0 first)
        LibraryPage p = lib.search(QStringLiteral("كميل"), std::nullopt, 0, 10);
        QCOMPARE(ids(p), (QStringList{"echo", "kumayl"}));  // both rank 1 (word start): display (id) order
        p = lib.search(QStringLiteral("كُمَيْل"), std::nullopt, 0, 10);
        QCOMPARE(ids(p), (QStringList{"echo", "kumayl"}));
        p = lib.search(QStringLiteral("دعاء كميل"), std::nullopt, 0, 10);
        QCOMPARE(ids(p), (QStringList{"kumayl"}));
        p = lib.search(QStringLiteral("دعاء"), std::nullopt, 0, 10);
        QCOMPARE(p.total, 4);
        // rank 1 before rank 2: "ميل" is inside a word of kumayl and echo only; "جنان" is in the subtitle of kumayl
        QCOMPARE(ids(lib.search(QStringLiteral("جنان"), std::nullopt, 0, 10)), (QStringList{"kumayl"}));
        QCOMPARE(ids(lib.search(QStringLiteral("ميل"), std::nullopt, 0, 10)), (QStringList{"echo", "kumayl"}));
        // the id is searchable
        QCOMPARE(ids(lib.search(QStringLiteral("KUMAYL"), std::nullopt, 0, 10)), (QStringList{"kumayl"}));
        // kind filter
        QCOMPARE(ids(lib.search(QStringLiteral("زيارة"), DeckKind::Dua, 0, 10)), QStringList());
        QCOMPARE(ids(lib.search(QStringLiteral("زيارة"), DeckKind::Ziyarah, 0, 10)), (QStringList{"ashura", "warith"}));
        // empty / blank query matches nothing, paging applies
        QCOMPARE(lib.search(QString(), std::nullopt, 0, 10).total, 0);
        QCOMPARE(lib.search(QStringLiteral("  "), std::nullopt, 0, 10).total, 0);
        p = lib.search(QStringLiteral("دعاء"), std::nullopt, 3, 10);
        QCOMPARE(p.total, 4);
        QCOMPARE(p.items.size(), 1);
    }

    void rankingOrder() {
        QVector<TestDeck> decks = {
            deck(QStringLiteral("a-inside"), QStringLiteral("مقدمة الكميلية")),         // "كميل" inside a word -> rank 2
            deck(QStringLiteral("b-word"), QStringLiteral("دعاء كميل")),                // word start -> rank 1
            deck(QStringLiteral("c-prefix"), QStringLiteral("كميل الصغرى")),            // starts with the query -> rank 0
        };
        auto r = PackReader::fromBytes(packtest::build(decks));
        QVERIFY(r.ok());
        LibraryIndex lib;
        lib.setPack(&r.value());
        QCOMPARE(ids(lib.search(QStringLiteral("كميل"), std::nullopt, 0, 10)), (QStringList{"c-prefix", "b-word", "a-inside"}));
    }

    // --- custom, tasbih ---------------------------------------------------------------------------------------------------------------
    void customAndTasbihEntries() {
        Small s = Small::make();
        LibraryIndex lib;
        lib.setPack(&*s.reader);
        auto tasbih = parseTasbihJson(readFile(QStringLiteral(MITHNAH_CONTENT_DIR "/data/tasbih.json")));
        QVERIFY(tasbih.ok());
        lib.setTasbih(tasbih.value());
        std::array<QVector<CustomItem>, 3> tabs;
        tabs[0] = {CustomItem{QStringLiteral("custom:1733900000000"), QStringLiteral("دعاء الأسرة"), QString(), QStringLiteral("سطر أ\nسطر ب")}};
        tabs[1] = {CustomItem{QStringLiteral("custom:3F2504E0-4F89-11D3-9A0C-0305E82C3301"), QStringLiteral("زيارة خاصة"), QString(), QStringLiteral("زيارة")}};
        tabs[2] = {};
        lib.setCustomItems(tabs);

        QCOMPARE(ids(lib.browse(DeckKind::Custom, 0, 10)),
                 (QStringList{"custom-1733900000000", "custom-3f2504e04f8911d39a0c0305e82c3301"}));
        const LibraryEntry* c = lib.find(DeckKind::Custom, QStringLiteral("custom-1733900000000"));
        QVERIFY(c);
        QCOMPARE(c->slides, 3);  // title + two lines
        QVERIFY(!c->reviewed);
        auto d = lib.open(DeckKind::Custom, QStringLiteral("custom-1733900000000"));
        QVERIFY(d.ok());
        QCOMPARE(d.value().kind, DeckKind::Custom);
        QCOMPARE(d.value().slides.size(), 3);
        // the store's own id form does not address a deck: only the protocol id does
        QVERIFY(!lib.find(DeckKind::Custom, QStringLiteral("custom:1733900000000")));

        QCOMPARE(ids(lib.browse(DeckKind::Tasbih, 0, 10)), (QStringList{"tasbih-zahra"}));
        auto t = lib.open(DeckKind::Tasbih, QStringLiteral("tasbih-zahra"));
        QVERIFY(t.ok());
        QCOMPARE(t.value().slides.size(), 2);
        // custom items are searchable too, and listed after the pack kinds
        QCOMPARE(ids(lib.search(QStringLiteral("الاسره"), std::nullopt, 0, 10)), (QStringList{"custom-1733900000000"}));  // ة -> ه
        QCOMPARE(lib.browse(std::nullopt, 0, 100).items.last().kind, DeckKind::Custom);
    }

    void customIdCollisionsStayUnique() {
        LibraryIndex lib;
        std::array<QVector<CustomItem>, 3> tabs;
        // both map to custom-ab1
        tabs[0] = {CustomItem{QStringLiteral("custom:AB-1"), QStringLiteral("أول"), QString(), QStringLiteral("x")}};
        tabs[1] = {CustomItem{QStringLiteral("custom:ab1"), QStringLiteral("ثان"), QString(), QStringLiteral("y")}};
        lib.setCustomItems(tabs);
        const LibraryPage p = lib.browse(DeckKind::Custom, 0, 10);
        QCOMPARE(p.total, 2);
        QVERIFY(p.items.at(0).id != p.items.at(1).id);
        static const QRegularExpression re(QStringLiteral("^custom-[a-z0-9]{1,73}$"));
        for (const LibraryEntry& e : p.items) {
            QVERIFY(re.match(e.id).hasMatch());
            auto d = lib.open(DeckKind::Custom, e.id);
            QVERIFY(d.ok());
            QCOMPARE(d.value().id, e.id);
            QCOMPARE(d.value().title, e.title);
        }
    }

    void loadWithoutSources() {
        LibraryIndex lib;
        QCOMPARE(lib.entries().size(), 0);
        QVERIFY(!lib.open(DeckKind::Dua, QStringLiteral("x")).ok());
        LibraryEntry e;
        e.kind = DeckKind::Dua;
        e.id = QStringLiteral("x");
        QVERIFY(!lib.loadDeck(e).ok());
        e.kind = DeckKind::Tasbih;
        QVERIFY(!lib.loadDeck(e).ok());
        e.kind = DeckKind::Custom;
        e.customIndex = 3;
        QVERIFY(!lib.loadDeck(e).ok());
    }

    void dataFileParsers() {
        QVERIFY(!parseDisplayOrderJson(QByteArray("x")).ok());
        QVERIFY(!parseDisplayOrderJson(QByteArray("{\"legacyOrder\":[1]}")).ok());
        QVERIFY(!parseDisplayOrderJson(QByteArray("{\"legacyOrder\":[\"\"]}")).ok());
        QVERIFY(!parseAliasesJson(QByteArray("[]")).ok());
        QVERIFY(!parseAliasesJson(QByteArray("{\"duaIdAliases\":{\"a\":3}}")).ok());
        auto o = parseDisplayOrderJson(readFile(QStringLiteral(MITHNAH_CONTENT_DIR "/data/display-order.json")));
        QVERIFY(o.ok());
        QCOMPARE(o.value().size(), 51);
        QCOMPARE(o.value().first(), QStringLiteral("kumayl"));
        auto a = parseAliasesJson(readFile(QStringLiteral(MITHNAH_CONTENT_DIR "/data/aliases.json")));
        QVERIFY(a.ok());
        QCOMPARE(a.value().size(), 10);
        QCOMPARE(a.value().value(QStringLiteral("dua-thumali")), QStringLiteral("abu-hamza"));
    }

    // --- the real pack and data files -------------------------------------------------------------------------------------------------
    void realLibrary() {
        qInstallMessageHandler([](QtMsgType, const QMessageLogContext&, const QString&) {});
        auto pack = PackReader::openFile(QStringLiteral(MITHNAH_REAL_PACK));
        QVERIFY(pack.ok());
        LibraryIndex lib;
        lib.setPack(&pack.value());
        auto order = parseDisplayOrderJson(readFile(QStringLiteral(MITHNAH_CONTENT_DIR "/data/display-order.json")));
        auto aliases = parseAliasesJson(readFile(QStringLiteral(MITHNAH_CONTENT_DIR "/data/aliases.json")));
        auto tasbih = parseTasbihJson(readFile(QStringLiteral(MITHNAH_CONTENT_DIR "/data/tasbih.json")));
        QVERIFY(order.ok() && aliases.ok() && tasbih.ok());
        lib.setDisplayOrder(order.value());
        lib.setAliases(aliases.value());
        lib.setTasbih(tasbih.value());

        int hidden = 0;
        for (const PackRecord& r : pack.value().records()) hidden += r.hidden ? 1 : 0;
        QCOMPARE(lib.entries().size(), 560 + 1);  // + tasbih
        QCOMPARE(lib.visibleCount(), 560 + 1 - hidden);
        QCOMPARE(lib.browse(std::nullopt, 0, 1000).items.size(), 560 + 1 - hidden);

        // the legacy order is first, for the ids that exist AND are visible
        const LibraryPage duas = lib.browse(DeckKind::Dua, 0, 1000);
        QStringList expectedHead;
        for (const QString& id : order.value()) {
            const LibraryEntry* e = lib.findAny(DeckKind::Dua, id);
            if (e && !e->hidden) expectedHead << id;
        }
        QVERIFY(expectedHead.size() >= 40);
        QCOMPARE(ids(duas).mid(0, expectedHead.size()), expectedHead);
        QCOMPARE(duas.items.first().id, QStringLiteral("kumayl"));
        // the rest is in id order
        QStringList rest = ids(duas).mid(expectedHead.size());
        QStringList sorted = rest;
        std::sort(sorted.begin(), sorted.end());
        QCOMPARE(rest, sorted);

        // every alias resolves to a deck of the pack; an alias is an old id of a dua, so it does not reach a deck that is now on the
        // ziyarah tab (monday-ziarat): no shipped file and no saved item of this app uses that old id
        for (auto it = aliases.value().begin(); it != aliases.value().end(); ++it) {
            if (it.key() == QLatin1String("monday-ziarat")) {
                QVERIFY(lib.findAny(DeckKind::Ziyarah, it.value()));
                continue;
            }
            QVERIFY2(lib.findAny(DeckKind::Dua, it.value()), qPrintable(it.value()));
            QVERIFY2(lib.findAny(DeckKind::Dua, it.key()) == lib.findAny(DeckKind::Dua, it.value()), qPrintable(it.key()));
        }
        QCOMPARE(lib.find(DeckKind::Dua, QStringLiteral("dua-kumail"))->id, QStringLiteral("kumayl"));

        // كميل (without vowels) and كُمَيْل (with) find kumayl first
        for (const QString& q : {QStringLiteral("كميل"), QStringLiteral("كُمَيْل"), QStringLiteral("دعاء كميل")}) {
            const LibraryPage p = lib.search(q, std::nullopt, 0, 60);
            QVERIFY(p.total >= 1);
            QCOMPARE(p.items.first().id, QStringLiteral("kumayl"));
        }
        // Persian letters in the source (the corpus has them) are found through the folded form
        QCOMPARE(lib.search(QStringLiteral("زيارة عاشوراء"), DeckKind::Ziyarah, 0, 5).items.first().id, QStringLiteral("ashura"));

        // every visible deck opens and has pages' worth of slides; hidden ones do not open
        int opened = 0;
        for (const LibraryEntry& e : lib.entries()) {
            auto d = lib.open(e.kind, e.id);
            if (e.hidden) {
                QVERIFY2(!d.ok(), qPrintable(e.id));
            } else {
                QVERIFY2(d.ok(), qPrintable(e.id));
                QCOMPARE(d.value().id, e.id);
                ++opened;
            }
        }
        QCOMPARE(opened, 560 + 1 - hidden);

        // 150 ms budget for a folded search over the whole library (spec 4-3); measured over repeated queries
        QElapsedTimer t;
        t.start();
        for (int i = 0; i < 20; ++i) (void)lib.search(QStringLiteral("دعاء الصباح"), std::nullopt, 0, 60);
        const qint64 ms = t.elapsed();
        qInfo("20 searches over %d entries: %lld ms total", int(lib.entries().size()), static_cast<long long>(ms));
        QVERIFY2(ms / 20 < 150, qPrintable(QString::number(ms)));
    }
};

QTEST_APPLESS_MAIN(TestLibrary)
#include "test_content_library.moc"
