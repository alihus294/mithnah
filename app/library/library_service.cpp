#include "library/library_service.h"

#include "library/atomic_write.h"

#include <QDateTime>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>

#include <array>

#include "content/deck_builder.h"
#include "storage/file_ops.h"

namespace mithnah::library {

namespace {
constexpr int kAll = 100000;

QByteArray readFile(const QString& path, bool* ok) {
    QFile f(path);
    *ok = f.open(QIODevice::ReadOnly);
    return *ok ? f.readAll() : QByteArray();
}

content::CustomTab tabOf(int tab) { return content::kCustomTabs[static_cast<size_t>(std::max(0, std::min(2, tab)))]; }
}  // namespace

LibraryService::LibraryService(ServiceDeps deps, ContentPaths paths, QObject* parent)
    : QObject(parent),
      d_(deps),
      paths_(std::move(paths)),
      custom_(*deps.files, deps.dataDir + QStringLiteral("/custom-content.json")),
      prefs_(*deps.files, deps.dataDir + QStringLiteral("/ui-prefs.json")) {}

LibraryService::~LibraryService() = default;

void LibraryService::note(const QString& what, const common::Error& e) {
    problems_ << QString::fromStdString(e.code);
    if (d_.logger) d_.logger->warning(QStringLiteral("library"), QStringLiteral("%1: %2").arg(what, QString::fromStdString(e.code)));
}

common::Status LibraryService::updatePrefs(const std::function<void(UiPrefs&)>& edit) {
    const QString before = prefs_.lastGoodIssue();
    const common::Status s = prefs_.update(edit);
    if (s.ok() && prefs_.lastGoodIssue() != before && d_.logger) {
        d_.logger->warning(QStringLiteral("library"), QStringLiteral("prefs last-good: %1").arg(prefs_.lastGoodIssue().isEmpty() ? QStringLiteral("ok") : prefs_.lastGoodIssue()));
    }
    return s;
}

void LibraryService::ensureLoaded() {
    if (loaded_) return;
    loaded_ = true;
    if (const common::Status s = prefs_.load(); !s.ok()) note(QStringLiteral("prefs"), s.error());
    if (const common::Status s = custom_.load(); !s.ok()) note(QStringLiteral("custom"), s.error());

    auto pack = content::PackReader::openFile(paths_.pack());
    if (pack.ok()) {
        pack_.emplace(std::move(pack).value());
        index_.setPack(&*pack_);
    } else {
        note(QStringLiteral("pack"), pack.error());
    }
    bool ok = false;
    QByteArray bytes = readFile(paths_.data(QStringLiteral("display-order.json")), &ok);
    if (ok) {
        auto order = content::parseDisplayOrderJson(bytes);
        if (order.ok()) index_.setDisplayOrder(order.value());
        else note(QStringLiteral("display-order"), order.error());
    }
    bytes = readFile(paths_.data(QStringLiteral("aliases.json")), &ok);
    if (ok) {
        auto aliases = content::parseAliasesJson(bytes);
        if (aliases.ok()) index_.setAliases(aliases.value());
        else note(QStringLiteral("aliases"), aliases.error());
    }
    bytes = readFile(paths_.data(QStringLiteral("tasbih.json")), &ok);
    if (ok) {
        auto t = content::parseTasbihJson(bytes);
        if (t.ok()) tasbih_ = t.value();
        else note(QStringLiteral("tasbih"), t.error());
    }
    index_.setTasbih(tasbih_);
    rebuildIndex();
    if (!todayProvider_ && d_.osClock && d_.config) {
        todaySource_ = std::make_unique<TodayDuaSource>(*d_.osClock, *d_.config, paths_);
        if (maghribFn_) todaySource_->setMaghribProvider(maghribFn_);
        todayProvider_ = [this] { return todaySource_->pick(); };
    }
    emit loaded();
}

void LibraryService::setMaghribProvider(TodayDuaSource::MaghribFn fn) {
    maghribFn_ = fn;
    if (todaySource_) todaySource_->setMaghribProvider(std::move(fn));
}

void LibraryService::rebuildIndex() {
    std::array<QVector<content::CustomItem>, 3> tabs;
    customOfDeckId_.clear();
    for (int t = 0; t < kTabCount; ++t) {
        tabs[static_cast<size_t>(t)] = custom_.items(tabOf(t));
        for (const content::CustomItem& item : tabs[static_cast<size_t>(t)]) customOfDeckId_.insert(content::customDeckIdFor(item.id), qMakePair(t, item.id));
    }
    index_.setCustomItems(tabs);
}

Row LibraryService::rowFor(const content::LibraryEntry& e) const {
    Row r;
    r.entry = e;
    if (e.kind == content::DeckKind::Custom) {
        const auto it = customOfDeckId_.constFind(e.id);
        if (it != customOfDeckId_.constEnd()) {
            r.customTab = it->first;
            r.storeId = it->second;
        }
    }
    return r;
}

QVector<Row> LibraryService::rows(int tab, const QString& query) const {
    const content::LibraryPage page = query.trimmed().isEmpty() ? index_.browse(std::nullopt, 0, kAll) : index_.search(query, std::nullopt, 0, kAll);
    QVector<Row> own, shipped;
    for (const content::LibraryEntry& e : page.items) {
        const Row r = rowFor(e);
        const int t = r.tab();
        if (t != tab) continue;
        (e.kind == content::DeckKind::Custom ? own : shipped).append(r);
    }
    own += shipped;
    return own;
}

std::optional<Row> LibraryService::rowForKey(const QString& key) const {
    const int colon = key.indexOf(QLatin1Char(':'));
    if (colon <= 0) return std::nullopt;
    const auto kind = content::parseDeckKind(key.left(colon));
    if (!kind || *kind == content::DeckKind::Tasbih) return std::nullopt;
    const content::LibraryEntry* e = index_.find(*kind, key.mid(colon + 1));
    if (!e) return std::nullopt;
    return rowFor(*e);
}

QVector<Row> LibraryService::favouriteRows() const {
    QVector<Row> out;
    for (const QString& k : prefs_.prefs().favourites)
        if (auto r = rowForKey(k)) out.append(*r);
    return out;
}

QVector<Row> LibraryService::recentRows() const {
    QVector<Row> out;
    for (const QString& k : prefs_.prefs().recents)
        if (auto r = rowForKey(k)) out.append(*r);
    return out;
}

bool LibraryService::isFavourite(const Row& row) const { return prefs_.prefs().favourites.contains(row.key()); }

std::optional<Row> LibraryService::todaysDua() {
    if (!todayProvider_) return std::nullopt;
    const std::optional<events::DeckRef> ref = todayProvider_();
    if (!ref) return std::nullopt;
    const auto kind = content::parseDeckKind(QString::fromStdString(ref->kind));
    if (!kind) return std::nullopt;
    const QString id = QString::fromStdString(ref->id);
    const content::LibraryEntry* e = index_.find(*kind, id);
    if (!e) e = index_.find(*kind, index_.resolveAlias(id));   // the shipped table may name a legacy id
    if (!e) return std::nullopt;
    return rowFor(*e);
}

common::Status LibraryService::open(const Row& row) {
    ensureLoaded();
    common::Result<content::Deck> deck = index_.open(row.entry.kind, row.entry.id);
    if (!deck.ok()) return deck.error();
    const appstate::CommandResult r = d_.state->openDeck(std::move(deck).value());
    if (!r.accepted()) return common::Error{r.errorCode.empty() ? std::string("slideshow.bad_deck") : r.errorCode, "open rejected"};
    const QString key = row.key();
    const common::Status s = updatePrefs([&](UiPrefs& p) {
        p.recents.removeAll(key);
        p.recents.prepend(key);
    });
    if (s.ok()) emit changed();   // a failed prefs write must not stop a deck from opening
    return common::Status::success();
}

std::optional<int> LibraryService::pageCount(const Row& row) const {
    if (!d_.paginator) return std::nullopt;
    const common::Result<content::Deck> deck = index_.open(row.entry.kind, row.entry.id);
    if (!deck.ok()) return std::nullopt;
    return static_cast<int>(d_.paginator->paginate(deck.value()).size());
}

std::optional<int> LibraryService::pageCountById(const QString& deckId) const {
    const content::LibraryEntry* e = index_.findVisibleById(deckId);
    if (!e || !d_.paginator) return std::nullopt;
    const common::Result<content::Deck> deck = index_.loadDeck(*e);
    if (!deck.ok()) return std::nullopt;
    const int n = static_cast<int>(d_.paginator->paginate(deck.value()).size());
    return n > 0 ? std::optional<int>(n) : std::nullopt;
}

bool LibraryService::openById(const QString& deckId, int page) {
    const content::LibraryEntry* e = index_.findVisibleById(deckId);
    if (!e) return false;
    common::Result<content::Deck> deck = index_.loadDeck(*e);
    if (!deck.ok()) return false;
    return d_.state->openDeck(std::move(deck).value(), page).accepted();
}

common::Status LibraryService::toggleFavourite(const Row& row) {
    const QString key = row.key();
    const common::Status s = updatePrefs([&](UiPrefs& p) {
        if (!p.favourites.removeAll(key)) p.favourites.prepend(key);
    });
    if (s.ok()) emit changed();
    return s;
}

common::Result<content::CustomItem> LibraryService::addCustom(int tab, const QString& title, const QString& source, const QString& body) {
    content::CustomItem item;
    item.title = title;
    item.source = source;
    item.body = body;
    auto r = custom_.add(tabOf(tab), item);
    if (!r.ok()) return r;
    rebuildIndex();
    emit changed();
    return r;
}

common::Status LibraryService::updateCustom(int tab, const QString& storeId, const QString& title, const QString& source, const QString& body) {
    content::CustomItem item;
    item.id = storeId;
    item.title = title;
    item.source = source;
    item.body = body;
    const common::Status s = custom_.update(tabOf(tab), item);
    if (!s.ok()) return s;
    rebuildIndex();
    emit changed();
    return s;
}

common::Status LibraryService::removeCustom(int tab, const QString& storeId) {
    const common::Status s = custom_.remove(tabOf(tab), storeId);
    if (!s.ok()) return s;
    const QString key = deckKey(QStringLiteral("custom"), content::customDeckIdFor(storeId));
    updatePrefs([&](UiPrefs& p) {
        p.favourites.removeAll(key);
        p.recents.removeAll(key);
    });
    rebuildIndex();
    emit changed();
    return s;
}

std::optional<content::CustomItem> LibraryService::customItem(const Row& row) const {
    if (row.customTab < 0) return std::nullopt;
    for (const content::CustomItem& it : custom_.items(tabOf(row.customTab)))
        if (it.id == row.storeId) return it;
    return std::nullopt;
}

QByteArray LibraryService::exportBytes() const {
    QJsonObject root;
    root.insert(QStringLiteral("format"), QStringLiteral("mithnah.custom-content"));
    root.insert(QStringLiteral("version"), 2);
    root.insert(QStringLiteral("exportedAt"), QDateTime::fromMSecsSinceEpoch(d_.osClock->nowUtc().ms, Qt::UTC).toString(Qt::ISODateWithMs));
    for (int t = 0; t < kTabCount; ++t) {
        QJsonArray arr;
        for (const content::CustomItem& it : custom_.items(tabOf(t))) {
            QJsonObject o;
            o.insert(QStringLiteral("id"), it.id);
            o.insert(QStringLiteral("title_ar"), it.title);
            o.insert(QStringLiteral("source"), it.source);
            o.insert(QStringLiteral("body"), it.body);
            arr.append(o);
        }
        root.insert(QString::fromLatin1(content::customTabKey(tabOf(t))), arr);
    }
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

common::Status LibraryService::exportToFile(const QString& path) {
    // the atomic, synced write (ruling 119): a failed export leaves an earlier file of the same name whole and no half file
    storage::FileOps& ops = d_.fileOps ? *d_.fileOps : storage::platformFileOps();
    if (!writeFileAtomically(ops, path, exportBytes()).ok()) return common::Error{storage::kErrIo, "cannot write export file"};
    return common::Status::success();
}

common::Result<content::ImportReport> LibraryService::importFromFile(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return common::Error{storage::kErrIo, "cannot open import file"};
    if (f.size() > content::kImportMaxBytes) return common::Error{content::kErrImportTooLarge, "import file too large"};
    const QByteArray bytes = f.readAll();
    auto r = custom_.importLegacyExport(bytes);
    if (!r.ok()) return r;
    rebuildIndex();
    emit changed();
    return r;
}

// ---- the settings backup --------------------------------------------------------------------------------------------------------------

QJsonObject LibraryService::backupMembers() const {
    QJsonObject custom;
    for (int t = 0; t < kTabCount; ++t) {
        QJsonArray arr;
        for (const content::CustomItem& it : custom_.items(tabOf(t))) {
            QJsonObject o;
            o.insert(QStringLiteral("id"), it.id);
            o.insert(QStringLiteral("title_ar"), it.title);
            o.insert(QStringLiteral("source"), it.source);
            o.insert(QStringLiteral("body"), it.body);
            arr.append(o);
        }
        custom.insert(QString::fromLatin1(content::customTabKey(tabOf(t))), arr);
    }
    QJsonArray favs;
    for (const QString& k : prefs_.prefs().favourites) favs.append(k);
    QJsonObject out;
    out.insert(QStringLiteral("custom"), custom);
    out.insert(QStringLiteral("favourites"), favs);
    return out;
}

common::Result<LibraryService::BackupData> LibraryService::parseBackupMembers(const QJsonValue& custom, const QJsonValue& favourites) {
    const auto bad = [](const char* why) { return common::Error{kErrBackupInvalid, why}; };
    if (!custom.isObject() || !favourites.isArray()) return bad("custom must be an object and favourites an array");
    BackupData out;
    const QJsonObject c = custom.toObject();
    for (int t = 0; t < kTabCount; ++t) {
        const QJsonValue v = c.value(QString::fromLatin1(content::customTabKey(tabOf(t))));
        if (!v.isArray()) return bad("a tab of the own items is missing");
        for (const QJsonValue& e : v.toArray()) {
            const QJsonObject o = e.toObject();
            if (!e.isObject() || !o.value(QStringLiteral("id")).isString() || !o.value(QStringLiteral("title_ar")).isString() ||
                !o.value(QStringLiteral("body")).isString() || (o.contains(QStringLiteral("source")) && !o.value(QStringLiteral("source")).isString()))
                return bad("an own item is not an object of strings");
            content::CustomItem item;
            item.id = o.value(QStringLiteral("id")).toString();
            item.title = o.value(QStringLiteral("title_ar")).toString();
            item.source = o.value(QStringLiteral("source")).toString();
            item.body = o.value(QStringLiteral("body")).toString();
            out.tabs[static_cast<size_t>(t)].append(content::normalizedItem(item));
        }
    }
    // every limit of the stores in one place: the validator the file itself is judged by (item rules, 100 a tab, unique ids)
    if (content::CustomStore::judge(content::CustomStore::serialize(out.tabs)) != storage::Verdict::Intact) return bad("the own items break a limit of the store");
    const QJsonArray f = favourites.toArray();
    if (f.size() > kMaxFavourites) return bad("too many favourites");
    for (const QJsonValue& k : f) {
        if (!k.isString() || !k.toString().contains(QLatin1Char(':')) || k.toString().size() > 200) return bad("a favourite is not a deck key");
        if (out.favourites.contains(k.toString())) return bad("a favourite twice");
        out.favourites << k.toString();
    }
    return out;
}

common::Status LibraryService::canRestoreBackup() const {
    if (!loaded_) return common::Error{storage::kErrReadOnly, "the library is not loaded"};
    if (custom_.readOnly()) return common::Error{storage::kErrReadOnly, "the own items cannot be saved"};
    if (prefs_.readOnly()) return common::Error{storage::kErrReadOnly, "the favourites cannot be saved"};
    return common::Status::success();
}

common::Status LibraryService::writeBackupFiles(const BackupData& data) {
    // The items file is replaced whole by one durable write (CustomStore itself only adds, edits, removes and merges an old export), then
    // the store reads it back, so what it holds is what is on disk.
    QString issue;
    const common::Status w = d_.files->writeDurable(d_.dataDir + QStringLiteral("/custom-content.json"), content::CustomStore::serialize(data.tabs),
                                                    &content::CustomStore::judge, std::nullopt, storage::StuckLastGood::Skip, &issue);
    if (!w.ok()) return w;
    if (const common::Status r = custom_.load(); !r.ok()) return r;
    const common::Status s = updatePrefs([&](UiPrefs& p) { p.favourites = data.favourites; });
    rebuildIndex();
    emit changed();
    return s;
}

common::Result<LibraryService::BackupData> LibraryService::restoreBackup(const BackupData& next, bool* rolledBack) {
    if (rolledBack) *rolledBack = true;   // refused before any write: nothing to put back
    if (const common::Status s = canRestoreBackup(); !s.ok()) return s.error();
    BackupData before;
    for (int t = 0; t < kTabCount; ++t) before.tabs[static_cast<size_t>(t)] = custom_.items(tabOf(t));
    before.favourites = prefs_.prefs().favourites;
    if (const common::Status s = writeBackupFiles(next); !s.ok()) {
        const common::Status back = putBackBackup(before);   // the first write may have gone through: the old items back (the error shown is the first one)
        if (rolledBack) *rolledBack = back.ok();
        return s.error();
    }
    return before;
}

common::Status LibraryService::putBackBackup(const BackupData& previous) { return writeBackupFiles(previous); }

common::Status LibraryService::saveFontScale(double scale) {
    return updatePrefs([&](UiPrefs& p) { p.fontScale = scale; });
}

}  // namespace mithnah::library
