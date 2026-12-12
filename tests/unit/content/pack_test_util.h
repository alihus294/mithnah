// Builds content packs in memory with the layout of tools/content/pack.py (its docstring is the spec), so reader tests can make
// valid packs of a few decks and then damage them in controlled ways.
#pragma once

#include <QByteArray>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QVector>

#include <algorithm>
#include <functional>

#include "content/search.h"

namespace packtest {

struct TestDeck {
    QString id;
    QString category = QStringLiteral("dua");
    QString title;
    QString subtitle;
    bool hidden = false;
    QString hiddenReason;
    bool reviewed = false;
    QByteArray raw;  ///< the deck file bytes
};

struct Options {
    int version = 1;
    int flags = 0;
    int foldVersion = 2;
    std::function<void(QJsonObject&)> mutateIndex;  ///< edit the index before it is compressed (contentSha256 is computed before)
    bool recomputeContentSha = true;
};

inline QByteArray u32le(quint32 v) {
    QByteArray b(4, 0);
    for (int i = 0; i < 4; ++i) b[i] = static_cast<char>((v >> (8 * i)) & 0xFF);
    return b;
}
inline QByteArray u64le(quint64 v) {
    QByteArray b(8, 0);
    for (int i = 0; i < 8; ++i) b[i] = static_cast<char>((v >> (8 * i)) & 0xFF);
    return b;
}
inline QByteArray u16le(quint16 v) {
    QByteArray b(2, 0);
    b[0] = static_cast<char>(v & 0xFF);
    b[1] = static_cast<char>(v >> 8);
    return b;
}

/// A deck file's bytes: compact JSON in the shape of content/schema/deck.schema.json.
inline QByteArray deckJson(const QString& id, const QString& category, const QString& title, const QStringList& texts,
                           const QString& subtitle = QString(), bool hidden = false) {
    QJsonObject o;
    o.insert(QStringLiteral("id"), id);
    o.insert(QStringLiteral("title"), title);
    if (!subtitle.isEmpty()) o.insert(QStringLiteral("subtitle"), subtitle);
    o.insert(QStringLiteral("source"), QStringLiteral("مفاتيح الجنان"));
    o.insert(QStringLiteral("fiqh"), QStringLiteral("shia"));
    o.insert(QStringLiteral("category"), category);
    if (hidden) o.insert(QStringLiteral("hidden"), true);
    QJsonObject review;
    review.insert(QStringLiteral("reviewed"), false);
    review.insert(QStringLiteral("source"), QStringLiteral("x.json"));
    review.insert(QStringLiteral("notes"), QJsonArray());
    o.insert(QStringLiteral("review"), review);
    QJsonArray slides;
    QJsonObject t;
    t.insert(QStringLiteral("kind"), QStringLiteral("title"));
    t.insert(QStringLiteral("ar"), title);
    slides.append(t);
    for (const QString& s : texts) {
        QJsonObject x;
        x.insert(QStringLiteral("kind"), QStringLiteral("text"));
        x.insert(QStringLiteral("ar"), s);
        slides.append(x);
    }
    o.insert(QStringLiteral("slides"), slides);
    return QJsonDocument(o).toJson(QJsonDocument::Compact);
}

inline QByteArray hexSha(const QByteArray& d) { return QCryptographicHash::hash(d, QCryptographicHash::Sha256).toHex(); }

inline QByteArray build(QVector<TestDeck> decks, const Options& opt = Options()) {
    std::sort(decks.begin(), decks.end(), [](const TestDeck& a, const TestDeck& b) { return a.id < b.id; });
    QByteArray body;
    QJsonArray recs;
    QCryptographicHash content(QCryptographicHash::Sha256);
    qint64 offset = 32;
    for (const TestDeck& d : decks) {
        const QByteArray blob = qCompress(d.raw, 9);
        QJsonObject r;
        r.insert(QStringLiteral("id"), d.id);
        r.insert(QStringLiteral("category"), d.category);
        r.insert(QStringLiteral("title"), d.title);
        if (!d.subtitle.isEmpty()) r.insert(QStringLiteral("subtitle"), d.subtitle);
        r.insert(QStringLiteral("titleFolded"), mithnah::content::foldForSearch(d.title + QLatin1Char(' ') + d.subtitle));
        r.insert(QStringLiteral("slides"), 1);
        r.insert(QStringLiteral("hidden"), d.hidden);
        if (d.hidden) r.insert(QStringLiteral("hiddenReason"), d.hiddenReason);
        r.insert(QStringLiteral("reviewed"), d.reviewed);
        r.insert(QStringLiteral("offset"), static_cast<double>(offset));
        r.insert(QStringLiteral("size"), blob.size());
        r.insert(QStringLiteral("rawSize"), d.raw.size());
        r.insert(QStringLiteral("rawSha256"), QString::fromLatin1(hexSha(d.raw)));
        recs.append(r);
        content.addData((d.id + QLatin1Char('\n') + QString::fromLatin1(hexSha(d.raw)) + QLatin1Char('\n')).toUtf8());
        body += blob;
        offset += blob.size();
    }
    QJsonObject idx;
    idx.insert(QStringLiteral("format"), 1);
    idx.insert(QStringLiteral("flags"), 0);
    idx.insert(QStringLiteral("foldVersion"), opt.foldVersion);
    idx.insert(QStringLiteral("contentSha256"), QString::fromLatin1(content.result().toHex()));
    idx.insert(QStringLiteral("decks"), recs);
    if (opt.mutateIndex) opt.mutateIndex(idx);
    const QByteArray iblob = qCompress(QJsonDocument(idx).toJson(QJsonDocument::Compact), 9);
    QByteArray header = QByteArray("MPCK") + u16le(static_cast<quint16>(opt.version)) + u16le(static_cast<quint16>(opt.flags)) +
                        u32le(static_cast<quint32>(decks.size())) + u32le(0) + u64le(static_cast<quint64>(offset)) +
                        u64le(static_cast<quint64>(iblob.size()));
    return header + body + iblob;
}

}  // namespace packtest
