#include "content/custom_store.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QLoggingCategory>
#include <QSet>
#include <QUuid>

#include <utility>

#include "storage/file_ops.h"

namespace mithnah::content {

namespace {

const QString kStoreFormat = QStringLiteral("mithnah.custom-content-store");
constexpr int kStoreSchema = 1;

Q_LOGGING_CATEGORY(lcCustom, "mithnah.content")

common::Error err(const char* code, const std::string& message) { return common::Error{code, message}; }

// JavaScript String.prototype.trim (the old save trimmed title and body this way).
bool isJsWhitespace(char16_t c) {
    switch (c) {
    case 0x0009: case 0x000A: case 0x000B: case 0x000C: case 0x000D: case 0x0020: case 0x00A0: case 0x1680:
    case 0x2028: case 0x2029: case 0x202F: case 0x205F: case 0x3000: case 0xFEFF:
        return true;
    default:
        return c >= 0x2000 && c <= 0x200A;
    }
}

QString jsTrim(const QString& s) {
    int begin = 0;
    int end = s.size();
    while (begin < end && isJsWhitespace(s[begin].unicode())) ++begin;
    while (end > begin && isJsWhitespace(s[end - 1].unicode())) --end;
    return s.mid(begin, end - begin);
}

// No lone UTF-16 surrogate: one cannot be written to the UTF-8 store file unchanged, so storing it would alter the text silently.
bool isWellFormedUtf16(const QString& s) {
    for (int i = 0; i < s.size(); ++i) {
        if (s[i].isHighSurrogate() && i + 1 < s.size() && s[i + 1].isLowSurrogate()) {
            ++i;
        } else if (s[i].isSurrogate()) {
            return false;
        }
    }
    return true;
}

QJsonObject itemToJson(const CustomItem& it) {
    return QJsonObject{{QStringLiteral("id"), it.id},
                       {QStringLiteral("title"), it.title},
                       {QStringLiteral("source"), it.source},
                       {QStringLiteral("body"), it.body}};
}

// Parses the store file. Returns false on any structural, type or limit problem.
bool parseStore(const QJsonObject& root, std::array<QVector<CustomItem>, 3>* tabs) {
    for (CustomTab tab : kCustomTabs) {
        const QJsonValue list = root.value(QLatin1String(customTabKey(tab)));
        if (!list.isArray()) return false;
        const QJsonArray a = list.toArray();
        if (a.size() > kItemsPerTab) return false;
        QSet<QString> ids;
        QVector<CustomItem>& out = (*tabs)[static_cast<int>(tab)];
        for (const QJsonValue& v : a) {
            const QJsonObject o = v.toObject();
            const QJsonValue id = o.value(QLatin1String("id"));
            const QJsonValue title = o.value(QLatin1String("title"));
            const QJsonValue source = o.value(QLatin1String("source"));
            const QJsonValue body = o.value(QLatin1String("body"));
            if (!v.isObject() || !id.isString() || !title.isString() || !source.isString() || !body.isString()) return false;
            CustomItem item{id.toString(), title.toString(), source.toString(), body.toString()};
            if (!validateCustomItem(item).ok() || !(normalizedItem(item) == item) || ids.contains(item.id)) return false;
            ids.insert(item.id);
            out.append(item);
        }
    }
    return true;
}

}  // namespace

const char* customTabKey(CustomTab tab) {
    switch (tab) {
    case CustomTab::Duas:
        return "duas";
    case CustomTab::Ziyarat:
        return "ziyarat";
    case CustomTab::Taqibat:
        return "taqibat";
    }
    return "duas";
}

QString defaultCustomSource() { return QStringLiteral("مضاف من القائم"); }

common::Status validateCustomItem(const CustomItem& item) {
    if (!isWellFormedUtf16(item.id) || !isWellFormedUtf16(item.title) || !isWellFormedUtf16(item.source)
        || !isWellFormedUtf16(item.body)) {
        return err(kErrItemInvalid, "custom item text holds a lone UTF-16 surrogate");
    }
    if (item.id.size() <= 7 || !item.id.startsWith(QLatin1String("custom:")) || item.id.size() > kIdMax) {
        return err(kErrIdInvalid, "custom item id must be \"custom:...\" of at most " + std::to_string(kIdMax) + " units, has "
                                      + std::to_string(item.id.size()));
    }
    if (item.title.isEmpty()) return err(kErrTitleEmpty, "custom item title is empty");
    if (item.title.size() > kTitleMax) {
        return err(kErrTitleTooLong, "custom item title has " + std::to_string(item.title.size()) + " units, limit "
                                         + std::to_string(kTitleMax));
    }
    if (item.source.size() > kSourceMax) {
        return err(kErrSourceTooLong, "custom item source has " + std::to_string(item.source.size()) + " units, limit "
                                          + std::to_string(kSourceMax));
    }
    if (item.body.isEmpty()) return err(kErrBodyEmpty, "custom item body is empty");
    if (item.body.size() > kBodyMax) {
        return err(kErrBodyTooLong, "custom item body has " + std::to_string(item.body.size()) + " units, limit "
                                        + std::to_string(kBodyMax));
    }
    return common::Status::success();
}

CustomItem normalizedItem(CustomItem item) {
    item.title = jsTrim(item.title);
    item.body = jsTrim(item.body);
    if (item.source.isEmpty()) item.source = defaultCustomSource();
    return item;
}

QString newCustomId() { return QStringLiteral("custom:") + QUuid::createUuid().toString(QUuid::WithoutBraces); }

int ImportReport::added() const {
    int n = 0;
    for (const ImportEntry& e : entries) n += e.outcome == ImportEntry::Outcome::Added ? 1 : 0;
    return n;
}

int ImportReport::skipped() const {
    int n = 0;
    for (const ImportEntry& e : entries) {
        n += (e.outcome == ImportEntry::Outcome::SkippedExisting || e.outcome == ImportEntry::Outcome::SkippedDuplicate) ? 1 : 0;
    }
    return n;
}

int ImportReport::rejected() const {
    int n = 0;
    for (const ImportEntry& e : entries) n += e.outcome == ImportEntry::Outcome::Rejected ? 1 : 0;
    return n;
}

CustomStore::CustomStore(storage::DurableFiles& files, QString path) : files_(files), path_(std::move(path)) {}

QByteArray CustomStore::serialize(const std::array<QVector<CustomItem>, 3>& tabs) {
    QJsonObject root;
    root.insert(QStringLiteral("format"), kStoreFormat);
    root.insert(QStringLiteral("schema"), kStoreSchema);
    for (CustomTab tab : kCustomTabs) {
        QJsonArray a;
        for (const CustomItem& it : tabs[static_cast<int>(tab)]) a.append(itemToJson(it));
        root.insert(QLatin1String(customTabKey(tab)), a);
    }
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

storage::Verdict CustomStore::judge(const QByteArray& bytes) {
    QJsonParseError pe{};
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) return storage::Verdict::Corrupt;
    const QJsonObject root = doc.object();
    if (root.value(QLatin1String("format")) != QJsonValue(kStoreFormat)) return storage::Verdict::Corrupt;
    const QJsonValue schema = root.value(QLatin1String("schema"));
    if (!schema.isDouble()) return storage::Verdict::Corrupt;
    if (schema.toDouble() > kStoreSchema) return storage::Verdict::KeepUntouched;
    if (schema.toDouble() != kStoreSchema) return storage::Verdict::Corrupt;
    std::array<QVector<CustomItem>, 3> tabs;
    return parseStore(root, &tabs) ? storage::Verdict::Intact : storage::Verdict::Corrupt;
}

common::Status CustomStore::load() {
    loaded_ = false;
    readOnly_ = false;
    unreadable_ = false;
    for (QVector<CustomItem>& t : tabs_) t.clear();
    lastGoodIssue_ = files_.lastGoodProblem(path_);
    common::Result<storage::DurableRead> r = files_.readDurable(path_, &CustomStore::judge);
    if (!r) {
        const std::string& code = r.error().code;
        if (code == storage::kErrNotFound || code == storage::kErrCorrupt) {
            loaded_ = true;  // nothing intact to lose; the damaged bytes were copied aside by the storage module
            return code == storage::kErrNotFound ? common::Status::success() : common::Status(r.error());
        }
        unreadable_ = true;
        return r.error();  // transient / io: keep refusing changes, a save now would replace data we could not read
    }
    const storage::DurableRead& read = r.value();
    readOnly_ = read.readOnly;
    loaded_ = true;
    if (readOnly_) return common::Status::success();  // newer schema: shown as empty here, never overwritten
    const QJsonObject root = QJsonDocument::fromJson(read.bytes).object();
    std::array<QVector<CustomItem>, 3> tabs;
    if (!parseStore(root, &tabs)) return err(storage::kErrCorrupt, "custom store judged intact but did not parse");  // unreachable
    tabs_ = std::move(tabs);
    return common::Status::success();
}

common::Status CustomStore::writable() const {
    if (!loaded_) return err(kErrNotLoaded, "custom store was not loaded; refusing to save over unread data");
    if (readOnly_) return err(storage::kErrReadOnly, "custom store was written by a newer app version");
    return common::Status::success();
}

common::Status CustomStore::save(const std::array<QVector<CustomItem>, 3>& next) {
    // Skip is safe: nothing is saved unless load() read the file (writable()), so memory is the newest there is.
    common::Status s = files_.writeDurable(path_, serialize(next), &CustomStore::judge, std::nullopt, storage::StuckLastGood::Skip,
                                           &lastGoodIssue_);
    if (!lastGoodIssue_.isEmpty()) qCWarning(lcCustom) << "event=custom.last_good result=stuck code=" << lastGoodIssue_;
    if (!s) return s;
    tabs_ = next;
    return common::Status::success();
}

common::Result<CustomItem> CustomStore::add(CustomTab tab, CustomItem item) {
    if (common::Status w = writable(); !w) return w.error();
    if (item.id.isEmpty()) item.id = newCustomId();
    item = normalizedItem(std::move(item));
    if (common::Status v = validateCustomItem(item); !v) return v.error();
    const QVector<CustomItem>& list = tabs_[static_cast<int>(tab)];
    for (const CustomItem& x : list) {
        if (x.id == item.id) return err(kErrIdExists, "custom item id already in this tab");
    }
    if (list.size() >= kItemsPerTab) {
        return err(kErrTabFull, "custom tab already holds " + std::to_string(kItemsPerTab) + " items");
    }
    std::array<QVector<CustomItem>, 3> next = tabs_;
    next[static_cast<int>(tab)].prepend(item);
    if (common::Status s = save(next); !s) return s.error();
    return item;
}

common::Status CustomStore::update(CustomTab tab, CustomItem item) {
    if (common::Status w = writable(); !w) return w;
    item = normalizedItem(std::move(item));
    if (common::Status v = validateCustomItem(item); !v) return v;
    std::array<QVector<CustomItem>, 3> next = tabs_;
    QVector<CustomItem>& list = next[static_cast<int>(tab)];
    for (CustomItem& x : list) {
        if (x.id == item.id) {
            x = item;
            return save(next);
        }
    }
    return err(kErrNotFound, "no custom item with this id in this tab");
}

common::Status CustomStore::remove(CustomTab tab, const QString& id) {
    if (common::Status w = writable(); !w) return w;
    std::array<QVector<CustomItem>, 3> next = tabs_;
    QVector<CustomItem>& list = next[static_cast<int>(tab)];
    for (int i = 0; i < list.size(); ++i) {
        if (list[i].id == id) {
            list.remove(i);
            return save(next);
        }
    }
    return err(kErrNotFound, "no custom item with this id in this tab");
}

common::Result<ImportReport> CustomStore::importLegacyExport(const QByteArray& bytes) {
    if (common::Status w = writable(); !w) return w.error();
    if (bytes.size() > kImportMaxBytes) {
        return err(kErrImportTooLarge, "custom export is " + std::to_string(bytes.size()) + " bytes, limit "
                                           + std::to_string(kImportMaxBytes));
    }
    QJsonParseError pe{};
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) return err(kErrImportInvalid, "custom export is not a JSON object");
    const QJsonObject root = doc.object();
    const QJsonValue format = root.value(QLatin1String("format"));
    const bool v2 = format == QJsonValue(QStringLiteral("mithnah.custom-content"));
    const bool v1 = format == QJsonValue(QStringLiteral("mithnah.custom-duas"));
    if (!v2 && !v1) return err(kErrImportInvalid, "not a Mithnah custom-content export");
    const QJsonValue version = root.value(QLatin1String("version"));
    if (!version.isUndefined() && version != QJsonValue(v2 ? 2 : 1)) {
        return err(kErrImportVersion, std::string("unsupported ") + (v2 ? "custom-content" : "custom-duas") + " export version");
    }
    for (CustomTab tab : kCustomTabs) {
        if (v1 && tab != CustomTab::Duas) continue;
        const QJsonValue list = root.value(QLatin1String(customTabKey(tab)));
        if (!list.isUndefined() && !list.isNull() && !list.isArray()) {
            return err(kErrImportInvalid, std::string("export key \"") + customTabKey(tab) + "\" is not an array");
        }
    }

    ImportReport report;
    std::array<QVector<CustomItem>, 3> next = tabs_;
    for (CustomTab tab : kCustomTabs) {
        if (v1 && tab != CustomTab::Duas) continue;
        const QJsonArray list = root.value(QLatin1String(customTabKey(tab))).toArray();
        const QVector<CustomItem>& existing = tabs_[static_cast<int>(tab)];
        QSet<QString> existingIds;
        for (const CustomItem& x : existing) existingIds.insert(x.id);
        QSet<QString> seenInFile;
        QVector<CustomItem> added;
        for (int i = 0; i < list.size(); ++i) {
            ImportEntry entry;
            entry.tab = tab;
            entry.index = i;
            const QJsonObject o = list.at(i).toObject();
            const QJsonValue id = o.value(QLatin1String("id"));
            const QJsonValue title = o.value(QLatin1String("title_ar"));
            const QJsonValue body = o.value(QLatin1String("body"));
            const QJsonValue source = o.value(QLatin1String("source"));
            if (id.isString()) entry.id = id.toString();
            if (!list.at(i).isObject() || !id.isString() || !title.isString() || !body.isString()) {
                entry.errorCode = QLatin1String(kErrItemInvalid);
                report.entries.append(entry);
                continue;
            }
            if (existingIds.contains(entry.id)) {
                entry.outcome = ImportEntry::Outcome::SkippedExisting;
                report.entries.append(entry);
                continue;
            }
            if (seenInFile.contains(entry.id)) {
                entry.outcome = ImportEntry::Outcome::SkippedDuplicate;
                report.entries.append(entry);
                continue;
            }
            const CustomItem item = normalizedItem(
                CustomItem{entry.id, title.toString(), source.isString() ? source.toString() : QString(), body.toString()});
            if (common::Status v = validateCustomItem(item); !v) {
                entry.errorCode = QString::fromStdString(v.error().code);
                report.entries.append(entry);
                continue;
            }
            seenInFile.insert(entry.id);
            if (existing.size() + added.size() >= kItemsPerTab) {
                entry.errorCode = QLatin1String(kErrTabFull);
                report.entries.append(entry);
                continue;
            }
            added.append(item);
            entry.outcome = ImportEntry::Outcome::Added;
            report.entries.append(entry);
        }
        next[static_cast<int>(tab)] = added + existing;
    }
    if (report.added() > 0) {
        if (common::Status s = save(next); !s) return s.error();
    }
    return report;
}

}  // namespace mithnah::content
