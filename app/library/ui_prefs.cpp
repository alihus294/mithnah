#include "library/ui_prefs.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <cmath>


namespace mithnah::library {

double clampReadingScale(double v) {
    if (!(v == v)) return 1.0;
    if (v < 0.7) v = 0.7;
    if (v > 2.0) v = 2.0;
    return std::round(v * 100.0) / 100.0;
}

QString deckKey(const QString& kind, const QString& id) { return kind + QLatin1Char(':') + id; }

namespace {
QStringList readKeys(const QJsonValue& v, int max) {
    QStringList out;
    if (!v.isArray()) return out;
    for (const QJsonValue& e : v.toArray()) {
        if (!e.isString()) continue;
        const QString s = e.toString();
        if (s.isEmpty() || s.size() > 300 || !s.contains(QLatin1Char(':')) || out.contains(s)) continue;
        out << s;
        if (out.size() >= max) break;
    }
    return out;
}
QJsonArray toArray(const QStringList& l) {
    QJsonArray a;
    for (const QString& s : l) a.append(s);
    return a;
}
}  // namespace

QByteArray serializePrefs(const UiPrefs& p) {
    QJsonObject o;
    o.insert(QStringLiteral("schema"), kUiPrefsSchema);
    o.insert(QStringLiteral("favourites"), toArray(p.favourites));
    o.insert(QStringLiteral("recents"), toArray(p.recents));
    o.insert(QStringLiteral("slideshowFontScale"), p.fontScale);
    if (p.screensSwapped) o.insert(QStringLiteral("screensSwapped"), true);
    return QJsonDocument(o).toJson(QJsonDocument::Compact);
}

UiPrefs parsePrefs(const QByteArray& bytes, int* schema) {
    UiPrefs p;
    if (schema) *schema = 0;
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return p;
    const QJsonObject o = doc.object();
    const QJsonValue sv = o.value(QStringLiteral("schema"));
    if (schema && sv.isDouble() && sv.toDouble() == std::floor(sv.toDouble()) && sv.toDouble() >= 1 && sv.toDouble() < 1e6) *schema = static_cast<int>(sv.toDouble());
    p.favourites = readKeys(o.value(QStringLiteral("favourites")), kMaxFavourites);
    p.recents = readKeys(o.value(QStringLiteral("recents")), kMaxRecents);
    const QJsonValue fs = o.value(QStringLiteral("slideshowFontScale"));
    p.fontScale = fs.isDouble() ? clampReadingScale(fs.toDouble()) : 1.0;
    p.screensSwapped = o.value(QStringLiteral("screensSwapped")).toBool(false);
    return p;
}

storage::Verdict judgePrefs(const QByteArray& bytes) {
    int schema = 0;
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return storage::Verdict::Corrupt;
    parsePrefs(bytes, &schema);
    if (schema < 1) return storage::Verdict::Corrupt;
    return schema > kUiPrefsSchema ? storage::Verdict::KeepUntouched : storage::Verdict::Intact;
}

common::Status PrefsStore::load() {
    loaded_ = false;
    readOnly_ = false;
    prefs_ = UiPrefs();
    const auto r = files_.readDurable(path_, &judgePrefs);
    if (!r.ok()) {
        const std::string& code = r.error().code;
        if (code == storage::kErrNotFound || code == storage::kErrCorrupt) {
            loaded_ = true;
            return common::Status::success();
        }
        return r.error();
    }
    readOnly_ = r.value().readOnly;
    loaded_ = true;
    if (!readOnly_) prefs_ = parsePrefs(r.value().bytes);
    return common::Status::success();
}

common::Status PrefsStore::update(const std::function<void(UiPrefs&)>& edit) {
    if (!loaded_ || readOnly_) return common::Status::failure(storage::kErrReadOnly, "prefs not loaded or read-only");
    UiPrefs next = prefs_;
    edit(next);
    next.favourites = next.favourites.mid(0, kMaxFavourites);
    next.recents = next.recents.mid(0, kMaxRecents);
    next.fontScale = clampReadingScale(next.fontScale);
    if (next == prefs_) return common::Status::success();
    // Ruling 77 (the same rule as 60): ui-prefs.json is written when it is itself writable, even if its last-good copy is stuck. The
    // issue is kept for the log; a favourite or a font size is not worth refusing for a second copy of these few lines.
    const common::Status s = files_.writeDurable(path_, serializePrefs(next), &judgePrefs, std::nullopt, storage::StuckLastGood::Skip, &lastGoodIssue_);
    if (s.ok()) prefs_ = next;
    return s;
}

}  // namespace mithnah::library
