#include "content/library_index.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

#include <algorithm>

#include "content/search.h"

namespace mithnah::content {

namespace {

constexpr DeckKind kKindOrder[] = {DeckKind::Dua, DeckKind::Ziyarah, DeckKind::Taqib, DeckKind::Tasbih, DeckKind::Custom};

common::Error notFound(const QString& id) {
    return common::Error{library_errors::kNotFound, QStringLiteral("no visible deck ").append(id.left(80)).toStdString()};
}

}  // namespace

common::Result<QStringList> parseDisplayOrderJson(const QByteArray& json) {
    const QJsonDocument doc = QJsonDocument::fromJson(json);
    const QJsonValue v = doc.object().value(QLatin1String("legacyOrder"));
    if (!doc.isObject() || !v.isArray()) return common::Error{library_errors::kBadData, "display order"};
    QStringList ids;
    for (const QJsonValue& e : v.toArray()) {
        if (!e.isString() || e.toString().isEmpty()) return common::Error{library_errors::kBadData, "display order entry"};
        ids.append(e.toString());
    }
    return ids;
}

common::Result<QHash<QString, QString>> parseAliasesJson(const QByteArray& json) {
    const QJsonDocument doc = QJsonDocument::fromJson(json);
    const QJsonValue v = doc.object().value(QLatin1String("duaIdAliases"));
    if (!doc.isObject() || !v.isObject()) return common::Error{library_errors::kBadData, "aliases"};
    QHash<QString, QString> map;
    const QJsonObject o = v.toObject();
    for (auto it = o.begin(); it != o.end(); ++it) {
        if (!it.value().isString() || it.value().toString().isEmpty()) return common::Error{library_errors::kBadData, "alias entry"};
        map.insert(it.key(), it.value().toString());
    }
    return map;
}

void LibraryIndex::setPack(const PackReader* pack) {
    pack_ = pack;
    rebuild();
}
void LibraryIndex::setCustomItems(const std::array<QVector<CustomItem>, 3>& tabs) {
    customTabs_ = tabs;
    rebuild();
}
void LibraryIndex::setTasbih(std::optional<TasbihData> tasbih) {
    tasbih_ = std::move(tasbih);
    rebuild();
}
void LibraryIndex::setDisplayOrder(QStringList ids) {
    displayOrder_ = std::move(ids);
    rebuild();
}
void LibraryIndex::setAliases(QHash<QString, QString> aliases) {
    aliases_ = std::move(aliases);
    rebuild();
}

void LibraryIndex::rebuild() {
    entries_.clear();
    customItems_.clear();

    // Pack decks per kind: display-order ids first, then the rest by id.
    QHash<QString, const PackRecord*> byId;
    if (pack_) {
        for (const PackRecord& r : pack_->records()) byId.insert(r.id, &r);
    }
    QSet<QString> used;
    auto fromRecord = [](const PackRecord& r) {
        LibraryEntry e;
        e.kind = r.kind;
        e.id = r.id;
        e.title = r.title;
        e.subtitle = r.subtitle;
        e.titleFolded = r.titleFolded;
        e.slides = r.slides;
        e.reviewed = r.reviewed;
        e.hidden = r.hidden;
        e.hiddenReason = r.hiddenReason;
        return e;
    };
    for (DeckKind kind : kKindOrder) {
        if (kind == DeckKind::Tasbih) {
            if (tasbih_) {
                LibraryEntry e;
                e.kind = DeckKind::Tasbih;
                e.id = tasbih_->id;
                e.title = tasbih_->title;
                e.subtitle = tasbih_->subtitle;
                e.titleFolded = foldForSearch(e.title + QLatin1Char(' ') + e.subtitle);
                e.slides = 2;
                entries_.append(e);
            }
            continue;
        }
        if (kind == DeckKind::Custom) {
            QSet<QString> ids;
            for (const QVector<CustomItem>& tab : customTabs_) {
                for (const CustomItem& item : tab) {
                    QString id = customDeckIdFor(item.id);
                    if (ids.contains(id)) {
                        const QByteArray salt = (item.id + QLatin1Char('|') + QString::number(customItems_.size())).toUtf8();
                        id = QStringLiteral("custom-") +
                             QString::fromLatin1(QCryptographicHash::hash(salt, QCryptographicHash::Sha256).toHex()).left(32);
                    }
                    if (ids.contains(id)) continue;
                    ids.insert(id);
                    LibraryEntry e;
                    e.kind = DeckKind::Custom;
                    e.id = id;
                    e.title = item.title.trimmed();
                    e.titleFolded = foldForSearch(e.title);
                    e.slides = 1;
                    for (const QString& line : item.body.split(QLatin1Char('\n'))) {
                        if (!line.trimmed().isEmpty()) ++e.slides;
                    }
                    e.customIndex = customItems_.size();
                    customItems_.append(item);
                    entries_.append(e);
                }
            }
            continue;
        }
        QVector<const PackRecord*> rest;
        QVector<const PackRecord*> first;
        for (const QString& id : displayOrder_) {
            auto it = byId.constFind(id);
            if (it != byId.constEnd() && it.value()->kind == kind && !used.contains(id)) {
                first.append(it.value());
                used.insert(id);
            }
        }
        if (pack_) {
            for (const PackRecord& r : pack_->records()) {
                if (r.kind == kind && !used.contains(r.id)) rest.append(&r);
            }
        }
        std::sort(rest.begin(), rest.end(), [](const PackRecord* a, const PackRecord* b) { return a->id < b->id; });
        for (const PackRecord* r : first) entries_.append(fromRecord(*r));
        for (const PackRecord* r : rest) entries_.append(fromRecord(*r));
    }
}

QVector<int> LibraryIndex::matching(std::optional<DeckKind> kind) const {
    QVector<int> out;
    for (int i = 0; i < entries_.size(); ++i) {
        const LibraryEntry& e = entries_.at(i);
        if (!e.hidden && (!kind || e.kind == *kind)) out.append(i);
    }
    return out;
}

int LibraryIndex::visibleCount(std::optional<DeckKind> kind) const { return matching(kind).size(); }

namespace {
LibraryPage slice(const QVector<LibraryEntry>& all, const QVector<int>& order, int offset, int limit) {
    LibraryPage page;
    page.total = order.size();
    if (offset < 0) offset = 0;
    if (limit < 0) limit = 0;
    for (int i = offset; i < order.size() && page.items.size() < limit; ++i) page.items.append(all.at(order.at(i)));
    return page;
}
}  // namespace

LibraryPage LibraryIndex::browse(std::optional<DeckKind> kind, int offset, int limit) const {
    return slice(entries_, matching(kind), offset, limit);
}

LibraryPage LibraryIndex::search(const QString& query, std::optional<DeckKind> kind, int offset, int limit) const {
    const SearchQuery q = makeSearchQuery(query);
    QVector<QPair<int, int>> hits;  // rank, entry index
    if (!q.isEmpty()) {
        for (int i : matching(kind)) {
            const LibraryEntry& e = entries_.at(i);
            const int rank = searchRank(e.titleFolded + QLatin1Char(' ') + e.id.toLower(), q);
            if (rank >= 0) hits.append(qMakePair(rank, i));
        }
    }
    std::stable_sort(hits.begin(), hits.end(), [](const QPair<int, int>& a, const QPair<int, int>& b) { return a.first < b.first; });
    QVector<int> order;
    order.reserve(hits.size());
    for (const auto& h : hits) order.append(h.second);
    return slice(entries_, order, offset, limit);
}

QString LibraryIndex::resolveAlias(const QString& id) const { return aliases_.value(id, id); }

const LibraryEntry* LibraryIndex::findAny(DeckKind kind, const QString& id) const {
    const QString real = kind == DeckKind::Dua ? resolveAlias(id) : id;
    for (const LibraryEntry& e : entries_) {
        if (e.kind == kind && e.id == real) return &e;
    }
    return nullptr;
}

const LibraryEntry* LibraryIndex::find(DeckKind kind, const QString& id) const {
    const LibraryEntry* e = findAny(kind, id);
    return e && !e->hidden ? e : nullptr;
}

const LibraryEntry* LibraryIndex::findVisibleById(const QString& id) const {
    const QString real = resolveAlias(id);
    for (const LibraryEntry& e : entries_) {
        if (!e.hidden && (e.id == real || e.id == id)) return &e;
    }
    return nullptr;
}

common::Result<Deck> LibraryIndex::loadDeck(const LibraryEntry& entry) const {
    switch (entry.kind) {
        case DeckKind::Dua:
        case DeckKind::Ziyarah:
        case DeckKind::Taqib:
            if (!pack_) return notFound(entry.id);
            return pack_->loadDeck(entry.id);
        case DeckKind::Tasbih:
            if (!tasbih_) return notFound(entry.id);
            return buildTasbihDeck(*tasbih_);
        case DeckKind::Custom: {
            if (entry.customIndex < 0 || entry.customIndex >= customItems_.size()) return notFound(entry.id);
            common::Result<Deck> d = buildCustomDeck(customItems_.at(entry.customIndex));
            if (d.ok()) d.value().id = entry.id;  // the collision-proof id of this library
            return d;
        }
    }
    return notFound(entry.id);
}

common::Result<Deck> LibraryIndex::open(DeckKind kind, const QString& id) const {
    const LibraryEntry* e = find(kind, id);
    if (!e) return notFound(id);
    return loadDeck(*e);
}

}  // namespace mithnah::content
