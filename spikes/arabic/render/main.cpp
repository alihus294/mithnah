// arabic-render: Phase 0a spike. For every (font, string) it
//   1. lays the string out with QTextLayout (RTL paragraph, no wrapping) and dumps what Qt shaped, item by item:
//      glyph ids, clusters (QTextEngine::logClusters), advances, offsets, script, bidi level, font engine type;
//   2. renders the string wrapped at a fixed width (natural.png) and every wrapped line alone on a padded band
//      (bands.png) so a checker can measure ink outside each QTextLine rectangle from pixels;
//   3. writes everything to <out>/glyphs.json.
// Qt private API (QTextEngine, QFontEngine) is used on purpose: public API has no cluster map and no engine type.
#include <QCoreApplication>
#include <QColor>
#include <cmath>
#ifdef USE_APP_HARFBUZZ
#include <hb.h>
#endif
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QPainter>
#include <QSet>
#include <QTextLayout>
#include <QTextLine>
#include <QTextOption>
#include <QTextStream>
#include <QGlyphRun>
#include <QRawFont>
#include <private/qfontengine_p.h>
#include <private/qrawfont_p.h>
#include <private/qtextengine_p.h>

namespace {

QTextStream& err() { static QTextStream s(stderr); return s; }

const char* scriptName(int s) {
    switch (s) {
    case QChar::Script_Unknown: return "Unknown";
    case QChar::Script_Inherited: return "Inherited";
    case QChar::Script_Common: return "Common";
    case QChar::Script_Latin: return "Latin";
    case QChar::Script_Arabic: return "Arabic";
    case QChar::Script_Hebrew: return "Hebrew";
    case QChar::Script_Syriac: return "Syriac";
    case QChar::Script_Thaana: return "Thaana";
    default: return "Other";
    }
}

const char* engineTypeName(int t) {
    switch (t) {
    case QFontEngine::Box: return "Box";
    case QFontEngine::Multi: return "Multi";
    case QFontEngine::Win: return "Win(GDI)";
    case QFontEngine::DirectWrite: return "DirectWrite";
    case QFontEngine::Freetype: return "Freetype";
    case QFontEngine::QPF2: return "QPF2";
    default: return "Other";
    }
}

QByteArray readFile(const QString& p) {
    QFile f(p);
    if (!f.open(QIODevice::ReadOnly)) { err() << "cannot read " << p << "\n"; err().flush(); exit(2); }
    return f.readAll();
}

// Machine-readable copy of a Grayscale8 image: PGM (P5) bytes, zlib-compressed (qCompress minus its 4-byte length prefix is a plain
// zlib stream). compare.py decodes this with zlib only; the PNG next to it is for humans (and compare.py spot-checks they agree).
bool saveGrayZ(const QImage& img, const QString& path) {
    QByteArray pgm = QStringLiteral("P5\n%1 %2\n255\n").arg(img.width()).arg(img.height()).toLatin1();
    for (int y = 0; y < img.height(); ++y) pgm.append(reinterpret_cast<const char*>(img.constScanLine(y)), img.width());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    f.write(qCompress(pgm, 9));
    return true;
}

QString sha256Hex(const QByteArray& b) { return QString::fromLatin1(QCryptographicHash::hash(b, QCryptographicHash::Sha256).toHex()); }
uint tag(const char* t) { return (uint(uchar(t[0])) << 24) | (uint(uchar(t[1])) << 16) | (uint(uchar(t[2])) << 8) | uint(uchar(t[3])); }

// Vertical/horizontal extents the FONT declares, read from its own tables (hhea, OS/2, head). Nothing here is fitted to test strings.
//   ascent  = max(hhea.ascender, OS/2.sTypoAscender, OS/2.usWinAscent)         (font units, positive up)
//   descent = max(-hhea.descender, -OS/2.sTypoDescender, OS/2.usWinDescent)    (font units, positive down)
//   lineGap = max(hhea.lineGap, OS/2.sTypoLineGap)                              (spacing between line boxes, not part of the box)
//   side    = hhea.minLeftSideBearing / minRightSideBearing overhang beyond the advance box (left = max(0,-minLSB), right = max(0,-minRSB))
struct FontExtents {
    bool ok = false;
    int upem = 1000, hheaAsc = 0, hheaDesc = 0, hheaGap = 0, typoAsc = 0, typoDesc = 0, typoGap = 0, winAsc = 0, winDesc = 0;
    int minLsb = 0, minRsb = 0, headYMax = 0, headYMin = 0;
    int ascUnits() const { return qMax(hheaAsc, qMax(typoAsc, winAsc)); }
    int descUnits() const { return qMax(-hheaDesc, qMax(-typoDesc, winDesc)); }
    int gapUnits() const { return qMax(hheaGap, typoGap); }
    int leftUnits() const { return qMax(0, -minLsb); }
    int rightUnits() const { return qMax(0, -minRsb); }
};
int be16(const QByteArray& t, int off) { return off + 2 <= t.size() ? int(qint16((uchar(t[off]) << 8) | uchar(t[off + 1]))) : 0; }
int beu16(const QByteArray& t, int off) { return off + 2 <= t.size() ? int((uchar(t[off]) << 8) | uchar(t[off + 1])) : 0; }
FontExtents readExtents(const QFont& f) {
    FontExtents e;
    const QRawFont raw = QRawFont::fromFont(f);
    const QByteArray head = raw.fontTable("head"), hhea = raw.fontTable("hhea"), os2 = raw.fontTable("OS/2");
    if (head.size() < 54 || hhea.size() < 36 || os2.size() < 78) return e;
    e.upem = beu16(head, 18);
    e.headYMin = be16(head, 38); e.headYMax = be16(head, 42);
    e.hheaAsc = be16(hhea, 4); e.hheaDesc = be16(hhea, 6); e.hheaGap = be16(hhea, 8);
    e.minLsb = be16(hhea, 12); e.minRsb = be16(hhea, 14);
    e.typoAsc = be16(os2, 68); e.typoDesc = be16(os2, 70); e.typoGap = be16(os2, 72);
    e.winAsc = beu16(os2, 74); e.winDesc = beu16(os2, 76);
    e.ok = e.upem > 0;
    return e;
}

struct Font {
    QString key;       // file base name, e.g. "Amiri-Regular"
    QString file;
    QString family;
    QFont font;
};

struct Options {
    QString strings, fontsDir, out, policy, shaper = QStringLiteral("qt"), label = QStringLiteral("run");
    QString lineBox = QStringLiteral("native");    // native: QTextLine box; policy: + room from --policy file; extents: from the font's own hhea / OS/2 / head tables; measured: extents + the real glyph bounds of each line
    QString setName = QStringLiteral("main");     // which string set this run renders (main = strings.json, heldout = heldout_strings.json): compare.py groups by it
    bool hintingNone = true;
    int pixelSize = 56;
    int wrapWidth = 1600;
    int margin = 24;      // natural.png margin
    int pad = 48;         // bands.png padding around each line rectangle
    int sheetPer = 6;     // strings per contact sheet
    QString onlyFont;     // when set, only fonts whose file base name starts with this are rendered
};

QJsonObject dumpItems(QTextLayout& tl, QJsonObject* engineInfo, QSet<QString>* missing) {
    QJsonObject res;
    QTextEngine* e = tl.engine();
    QJsonArray items;
    for (int i = 0; i < e->layoutData->items.size(); ++i) {
        QScriptItem& si = e->layoutData->items[i];
        if (si.num_glyphs == 0) e->shape(i);
        const int len = e->length(i);
        QFontEngine* fe = e->fontEngine(si);
        QJsonObject it;
        it["start"] = si.position;
        it["length"] = len;
        it["script"] = scriptName(si.analysis.script);
        it["script_enum"] = int(si.analysis.script);
        it["bidi_level"] = int(si.analysis.bidiLevel);
        it["flags"] = int(si.analysis.flags);
        it["engine_type"] = fe ? engineTypeName(fe->type()) : "null";
        it["engine_family"] = fe ? fe->fontDef.family : QString();
        QGlyphLayout g = e->shapedGlyphs(&si);
        const unsigned short* lc = e->logClusters(&si);
        QJsonArray glyphs, adv, offx, offy, cstart, lcl;
        bool fallback = false;
        for (int k = 0; k < si.num_glyphs; ++k) {
            glyphs.append(int(g.glyphs[k]));
            adv.append(g.advances[k].toReal());
            offx.append(g.offsets[k].x.toReal());
            offy.append(g.offsets[k].y.toReal());
            cstart.append(int(g.attributes[k].clusterStart));
            if ((g.glyphs[k] >> 24) != 0) fallback = true;
        }
        for (int k = 0; k < len; ++k) lcl.append(int(lc[k]));
        it["glyphs"] = glyphs;
        it["advances"] = adv;
        it["offsets_x"] = offx;
        it["offsets_y"] = offy;
        it["cluster_start"] = cstart;
        it["log_clusters"] = lcl;
        it["fallback_engine_used"] = fallback;
        items.append(it);
        if (engineInfo && fe && engineInfo->isEmpty() && fe->type() != QFontEngine::Multi) {
            // identity of the font data Qt really loaded: hash of cmap+GSUB+GPOS (compare.py hashes the same tables of the TTF)
            QByteArray t;
            t += fe->getSfntTable(tag("cmap"));
            t += fe->getSfntTable(tag("GSUB"));
            t += fe->getSfntTable(tag("GPOS"));
            engineInfo->insert("tables_sha256", sha256Hex(t));
            engineInfo->insert("type", engineTypeName(fe->type()));
            engineInfo->insert("type_enum", int(fe->type()));
            engineInfo->insert("family", fe->fontDef.family);
            engineInfo->insert("pixel_size", fe->fontDef.pixelSize);
            engineInfo->insert("ascent", fe->ascent().toReal());
            engineInfo->insert("descent", fe->descent().toReal());
            engineInfo->insert("leading", fe->leading().toReal());
            engineInfo->insert("subpixel_positions", fe->supportsSubPixelPositions());
        }
        if (missing && fe) {
            const QString text = tl.text().mid(si.position, len);
            for (QChar c : text) {
                if (c.unicode() < 0x80 || c.unicode() == 0x200f) continue;
                if (fe->type() != QFontEngine::Multi && fe->glyphIndex(c.unicode()) == 0)
                    missing->insert(QStringLiteral("U+%1").arg(c.unicode(), 4, 16, QLatin1Char('0')).toUpper());
            }
        }
    }
    res["items"] = items;
    return res;
}


#ifdef USE_APP_HARFBUZZ
// ---------------------------------------------------------------------------------------------------------------------
// Path B: the application owns the shaper. Qt only itemizes (bidi + script), then every item is shaped by the HarfBuzz linked
// into this executable (same recipe as the Python reference: kern=on, no language, no context, RTL iff level odd), lines are
// ordered visually (UAX #9 L2 on the item levels) and drawn with QPainter::drawGlyphRun / QRawFont. Single line, no wrapping.
struct HbCtx {
    QByteArray data;
    hb_blob_t* blob = nullptr;
    hb_face_t* face = nullptr;
    hb_font_t* font = nullptr;
    int upem = 1000;
    QRawFont raw;
};

QString hbScriptTag(const QString& qtName) {
    if (qtName == "Arabic") return "Arab";
    if (qtName == "Common") return "Zyyy";
    if (qtName == "Inherited") return "Zinh";
    if (qtName == "Latin") return "Latn";
    if (qtName == "Hebrew") return "Hebr";
    if (qtName == "Syriac") return "Syrc";
    if (qtName == "Thaana") return "Thaa";
    return "Zzzz";
}

// the cluster fix-up loop of QTextEngine::shapeTextWithHarfbuzzNG (qtbase v5.15.2), glyphs in logical order
void qtClusterMap(const QVector<uint>& clusters, int length, QVector<int>* lc, QVector<int>* cs) {
    lc->fill(0, length);
    cs->fill(0, clusters.size());
    uint lastCluster = ~0u;
    int strPos = 0, lastGlyphPos = 0;
    for (int i = 0; i < clusters.size(); ++i) {
        const uint c = clusters[i];
        if (lastCluster != c) {
            (*cs)[i] = 1;
            while (lastCluster++ < c && strPos < length) (*lc)[strPos++] = lastGlyphPos;
            lastGlyphPos = i;
            lastCluster = c;
        }
    }
    while (strPos < length) (*lc)[strPos++] = lastGlyphPos;
}

struct HbItem {
    int start, length, level;
    QVector<uint> glyphs, clusters;
    QVector<double> adv, offx, offy;
    double width = 0;
};

void hbRenderString(const Options& o, HbCtx& hc, const QString& text, QJsonObject& shape, int extraTop, int extraBottom, int extraSide,
                    QImage* nat, QImage* bands, QJsonArray* lineArr) {
    const double k = double(o.pixelSize) / hc.upem;
    QVector<HbItem> items;
    QJsonArray itemsJson;
    const QJsonArray qtItems = shape.value("items").toArray();
    for (const QJsonValue& v : qtItems) {
        const QJsonObject qi = v.toObject();
        HbItem it;
        it.start = qi.value("start").toInt();
        it.length = qi.value("length").toInt();
        it.level = qi.value("bidi_level").toInt();
        const QString sub = text.mid(it.start, it.length);
        hb_buffer_t* buf = hb_buffer_create();
        hb_buffer_add_utf16(buf, sub.utf16(), sub.size(), 0, sub.size());
        hb_buffer_set_direction(buf, it.level % 2 ? HB_DIRECTION_RTL : HB_DIRECTION_LTR);
        hb_buffer_set_script(buf, hb_script_from_string(hbScriptTag(qi.value("script").toString()).toLatin1().constData(), -1));
        const hb_feature_t kern = {HB_TAG('k', 'e', 'r', 'n'), 1, 0, uint(-1)};
        hb_shape(hc.font, buf, &kern, 1);
        if (it.level % 2) hb_buffer_reverse(buf);
        unsigned n = 0;
        const hb_glyph_info_t* gi = hb_buffer_get_glyph_infos(buf, &n);
        const hb_glyph_position_t* gp = hb_buffer_get_glyph_positions(buf, &n);
        for (unsigned i = 0; i < n; ++i) {
            it.glyphs << gi[i].codepoint;
            it.clusters << gi[i].cluster;
            it.adv << gp[i].x_advance * k;
            it.offx << gp[i].x_offset * k;
            it.offy << gp[i].y_offset * k;
            it.width += gp[i].x_advance * k;
        }
        hb_buffer_destroy(buf);
        items << it;

        QVector<int> lc, cs;
        qtClusterMap(it.clusters, it.length, &lc, &cs);
        QJsonObject j = qi;   // keeps start/length/script/bidi_level/flags
        QJsonArray ga, aa, xa, ya, ca, la;
        for (int i = 0; i < it.glyphs.size(); ++i) { ga << int(it.glyphs[i]); aa << it.adv[i]; xa << it.offx[i]; ya << -it.offy[i]; ca << cs[i]; }
        for (int c : lc) la << c;
        j["glyphs"] = ga; j["advances"] = aa; j["offsets_x"] = xa; j["offsets_y"] = ya;   // offsets_y: Qt convention (y down), as in the Qt dump
        j["cluster_start"] = ca; j["log_clusters"] = la;
        j["engine_type"] = engineTypeName(QRawFontPrivate::get(hc.raw)->fontEngine->type());
        j["engine_family"] = hc.raw.familyName();
        j["fallback_engine_used"] = false;
        itemsJson << j;
    }
    shape["items"] = itemsJson;
    shape["shaper"] = "app-harfbuzz";

    // visual order of the items: UAX #9 rule L2 on the item levels
    QVector<int> order(items.size());
    for (int i = 0; i < order.size(); ++i) order[i] = i;
    int maxLevel = 0, minOdd = 1000;
    for (const HbItem& it : items) { maxLevel = qMax(maxLevel, it.level); if (it.level % 2) minOdd = qMin(minOdd, it.level); }
    for (int lvl = maxLevel; lvl >= minOdd && lvl >= 1; --lvl) {
        for (int i = 0; i < order.size();) {
            if (items[order[i]].level < lvl) { ++i; continue; }
            int j = i;
            while (j < order.size() && items[order[j]].level >= lvl) ++j;
            std::reverse(order.begin() + i, order.begin() + j);
            i = j;
        }
    }
    double total = 0;
    for (const HbItem& it : items) total += it.width;

    const int ascent = int(std::ceil(hc.raw.ascent())), descent = int(std::ceil(hc.raw.descent()));
    const int lineH = ascent + descent;
    const int boxH = lineH + extraTop + extraBottom;
    const int innerW = qMax(o.wrapWidth, int(std::ceil(total)));
    const double x0 = innerW - total;       // right aligned in the box [0, innerW]

    auto drawLine = [&](QPainter& p, double ox, double baselineY) {
        double pen = 0;
        for (int idx : order) {
            const HbItem& it = items[idx];
            QGlyphRun run;
            run.setRawFont(hc.raw);
            QVector<quint32> gids;
            QVector<QPointF> pos;
            const int n = it.glyphs.size();
            for (int q = 0; q < n; ++q) {
                const int g = it.level % 2 ? n - 1 - q : q;      // an RTL item is drawn from its last logical glyph
                gids << it.glyphs[g];
                pos << QPointF(pen + it.offx[g], -it.offy[g]);
                pen += it.adv[g];
            }
            run.setGlyphIndexes(gids);
            run.setPositions(pos);
            p.drawGlyphRun(QPointF(ox, baselineY), run);
        }
    };

    *nat = QImage(innerW + 2 * o.margin, boxH + 2 * o.margin, QImage::Format_Grayscale8);
    nat->fill(255);
    {
        QPainter p(nat);
        p.setRenderHint(QPainter::TextAntialiasing, true);
        p.setPen(Qt::black);
        drawLine(p, o.margin + x0, o.margin + extraTop + ascent);
    }
    *bands = QImage(innerW + 2 * o.pad, boxH + 2 * o.pad, QImage::Format_Grayscale8);
    bands->fill(255);
    {
        QPainter p(bands);
        p.setRenderHint(QPainter::TextAntialiasing, true);
        p.setPen(Qt::black);
        drawLine(p, o.pad + x0, o.pad + extraTop + ascent);
    }
    QJsonObject lo;
    lo["text_start"] = 0;
    lo["text_length"] = text.size();
    lo["box_x"] = o.pad - extraSide;
    lo["box_y"] = o.pad;
    lo["box_w"] = innerW + 2 * extraSide;
    lo["box_h"] = boxH;
    lo["band_y"] = 0;
    lo["band_h"] = boxH + 2 * o.pad;
    lo["line_x"] = x0;
    lo["line_ascent"] = ascent;
    lo["line_descent"] = descent;
    lo["natural_width"] = total;
    lineArr->append(lo);
}
#endif  // USE_APP_HARFBUZZ

}  // namespace

int main(int argc, char** argv) {
    // the raw command line, including Qt's own "-platform windows:fontengine=freetype": recorded in glyphs.json as proof of what was requested
    QStringList args;
    for (int i = 0; i < argc; ++i) args << QString::fromLocal8Bit(argv[i]);
    QGuiApplication app(argc, argv);
    Options o;
    for (int i = 1; i < args.size(); ++i) {
        const QString& a = args[i];
        if (a == "-platform") { ++i; continue; }
        auto next = [&]() { return i + 1 < args.size() ? args[++i] : QString(); };
        if (a == "--strings") o.strings = next();
        else if (a == "--fonts") o.fontsDir = next();
        else if (a == "--out") o.out = next();
        else if (a == "--label") o.label = next();
        else if (a == "--policy") o.policy = next();
        else if (a == "--line-box") o.lineBox = next();   // native (default) | extents (needs no --policy); --policy alone means "policy"
        else if (a == "--set") o.setName = next();
        else if (a == "--shaper") o.shaper = next();   // qt (default): QTextLayout + the HarfBuzz 1.7.4 inside Qt;  hb: HarfBuzz linked into this app, drawn with QGlyphRun
        else if (a == "--hinting") o.hintingNone = (next() == "none");
        else if (a == "--size") o.pixelSize = next().toInt();
        else if (a == "--width") o.wrapWidth = next().toInt();
        else if (a == "--only-font") o.onlyFont = next();
        else if (a == "--sheet-per") o.sheetPer = qMax(1, next().toInt());
        else { err() << "unknown argument " << a << "\n"; err().flush(); return 2; }
    }
    if (o.strings.isEmpty() || o.fontsDir.isEmpty() || o.out.isEmpty()) {
        err() << "argc=" << argc << " args=[" << args.join(" | ") << "] strings=" << o.strings << " fonts=" << o.fontsDir << " out=" << o.out << "\n";
        err() << "usage: arabic-render --strings strings.json --fonts DIR --out DIR [--label L] [--hinting none|default] [--size 56] [--width 1600] [--policy line-box-policy.json | --line-box native|policy|extents|measured] [--set main|heldout] [--sheet-per 6] [--only-font KEYPREFIX]\n";
        err().flush();
        return 2;
    }
    if (!o.policy.isEmpty() && o.lineBox == "native") o.lineBox = "policy";
    if (o.lineBox != "native" && o.lineBox != "policy" && o.lineBox != "extents" && o.lineBox != "measured") { err() << "--line-box must be native, policy, extents or measured\n"; err().flush(); return 2; }
    if (o.lineBox == "policy" && o.policy.isEmpty()) { err() << "--line-box policy needs --policy FILE\n"; err().flush(); return 2; }
    QDir().mkpath(o.out);

    // fonts: every *.ttf in the directory is registered; nothing else is used (NoFontMerging below)
    QVector<Font> fonts;
    const QStringList ttfs = QDir(o.fontsDir).entryList({QStringLiteral("*.ttf")}, QDir::Files, QDir::Name);
    for (const QString& f : ttfs) {
        if (!o.onlyFont.isEmpty() && !QFileInfo(f).completeBaseName().startsWith(o.onlyFont)) continue;
        const int id = QFontDatabase::addApplicationFont(QDir(o.fontsDir).filePath(f));
        if (id < 0) { err() << "addApplicationFont failed: " << f << "\n"; err().flush(); return 3; }
        Font ft;
        ft.key = QFileInfo(f).completeBaseName();
        ft.file = f;
        ft.family = QFontDatabase::applicationFontFamilies(id).value(0);
        ft.font = QFont(ft.family);
        ft.font.setPixelSize(o.pixelSize);
        ft.font.setStyleStrategy(QFont::StyleStrategy(QFont::NoFontMerging | QFont::NoSubpixelAntialias));
        ft.font.setHintingPreference(o.hintingNone ? QFont::PreferNoHinting : QFont::PreferDefaultHinting);
        ft.font.setKerning(true);
        fonts.append(ft);
    }
    const bool useHb = o.shaper == "hb";
    if (useHb && (o.lineBox == "extents" || o.lineBox == "measured")) { err() << "--line-box extents/measured are implemented for the Qt path (--shaper qt) only\n"; err().flush(); return 2; }
#ifndef USE_APP_HARFBUZZ
    if (useHb) { err() << "this build has no app HarfBuzz (configure with -DHARFBUZZ_SRC=...)\n"; err().flush(); return 2; }
#endif
#ifdef USE_APP_HARFBUZZ
    QMap<QString, HbCtx> hbFonts;
#endif
    if (fonts.isEmpty()) { err() << "no .ttf in " << o.fontsDir << "\n"; err().flush(); return 3; }

    // line-box policy: extra room above/below the QTextLine box, per font, in em (0 when no policy file is given)
    QJsonObject policy;
    if (!o.policy.isEmpty()) policy = QJsonDocument::fromJson(readFile(o.policy)).object().value("fonts").toObject();

    const QJsonDocument sdoc = QJsonDocument::fromJson(readFile(o.strings));
    const QJsonArray strings = sdoc.object().value("strings").toArray();

    QJsonObject root;
    QJsonObject meta;
    meta["label"] = o.label;
    meta["qt_version"] = QString::fromLatin1(qVersion());
    meta["platform"] = QGuiApplication::platformName();
    meta["command_line"] = args.join(' ');
    meta["env_QT_QPA_PLATFORM"] = QString::fromLocal8Bit(qgetenv("QT_QPA_PLATFORM"));
    meta["hinting"] = o.hintingNone ? "none" : "default";
    meta["shaper"] = useHb ? "app-harfbuzz" : "qt-bundled-harfbuzz";
#ifdef USE_APP_HARFBUZZ
    meta["app_harfbuzz_version"] = QString::fromLatin1(hb_version_string());
#endif
    meta["pixel_size"] = o.pixelSize;
    meta["wrap_width"] = o.wrapWidth;
    meta["margin"] = o.margin;
    meta["pad"] = o.pad;
    meta["locale_bcp47"] = QLocale().bcp47Name();
    meta["application_font_dir"] = o.fontsDir;
    // meta.policy names the line-box rule of a "policy" run for compare.py (G2 gate): a policy file, or "font-extents"
    meta["policy"] = o.lineBox == "extents" ? QStringLiteral("font-extents") : (o.lineBox == "measured" ? QStringLiteral("font-extents+measured") : (o.policy.isEmpty() ? QString() : QFileInfo(o.policy).fileName()));
    meta["line_box"] = o.lineBox;
    meta["set"] = o.setName;
    meta["strings_file"] = QFileInfo(o.strings).fileName();
    {
        // hash of the strings file with CRLF normalised to LF: a Windows checkout with autocrlf must give the same value as Linux
        QByteArray sb = readFile(o.strings);
        sb.replace("\r\n", "\n");
        meta["strings_sha256"] = sha256Hex(sb);
    }
    root["meta"] = meta;

    QJsonArray fontOut;
    QJsonArray results;
    QDir(o.out).mkpath("png");

    for (const Font& ft : fonts) {
        QJsonObject fo;
        fo["key"] = ft.key;
        fo["file"] = ft.file;
        fo["file_sha256"] = sha256Hex(readFile(QDir(o.fontsDir).filePath(ft.file)));
        fo["family"] = ft.family;
        QDir(o.out).mkpath("png/" + ft.key);
        QJsonObject engineInfo;
        QSet<QString> missing;
#ifdef USE_APP_HARFBUZZ
        if (useHb) {
            HbCtx& hc = hbFonts[ft.key];
            hc.data = readFile(QDir(o.fontsDir).filePath(ft.file));
            hc.blob = hb_blob_create(hc.data.constData(), hc.data.size(), HB_MEMORY_MODE_READONLY, nullptr, nullptr);
            hc.face = hb_face_create(hc.blob, 0);
            hc.font = hb_font_create(hc.face);
            hc.upem = int(hb_face_get_upem(hc.face));
            hb_font_set_scale(hc.font, hc.upem, hc.upem);
            hc.raw = QRawFont(QDir(o.fontsDir).filePath(ft.file), o.pixelSize, o.hintingNone ? QFont::PreferNoHinting : QFont::PreferDefaultHinting);
            if (!hc.raw.isValid()) { err() << "QRawFont invalid for " << ft.file << "\n"; err().flush(); return 5; }
            QFontEngine* fe = QRawFontPrivate::get(hc.raw)->fontEngine;
            QByteArray t = fe->getSfntTable(tag("cmap")) + fe->getSfntTable(tag("GSUB")) + fe->getSfntTable(tag("GPOS"));
            engineInfo["tables_sha256"] = sha256Hex(t);
            engineInfo["type"] = engineTypeName(fe->type());
            engineInfo["type_enum"] = int(fe->type());
            engineInfo["family"] = fe->fontDef.family;
            engineInfo["pixel_size"] = fe->fontDef.pixelSize;
            engineInfo["ascent"] = fe->ascent().toReal();
            engineInfo["descent"] = fe->descent().toReal();
            engineInfo["leading"] = fe->leading().toReal();
            engineInfo["subpixel_positions"] = fe->supportsSubPixelPositions();
        }
#endif
        int extraTop = int(std::ceil(policy.value(ft.key).toObject().value("top_em").toDouble() * o.pixelSize));
        int extraBottom = int(std::ceil(policy.value(ft.key).toObject().value("bottom_em").toDouble() * o.pixelSize));
        int extraSide = int(std::ceil(policy.value(ft.key).toObject().value("side_em").toDouble() * o.pixelSize));
        // line box from the font's own extents (o.lineBox == "extents"): box ascent/descent/side/lineGap from hhea, OS/2, head (see FontExtents)
        const bool extents = o.lineBox == "extents" || o.lineBox == "measured";   // measured starts from the font extents
        int extAsc = 0, extDesc = 0, gapPx = 0;
        if (extents) {
            const FontExtents fx = readExtents(ft.font);
            if (!fx.ok) { err() << "cannot read hhea/OS/2/head of " << ft.file << "\n"; err().flush(); return 6; }
            const double k = double(o.pixelSize) / fx.upem;
            extAsc = int(std::ceil(fx.ascUnits() * k));
            extDesc = int(std::ceil(fx.descUnits() * k));
            gapPx = int(std::ceil(fx.gapUnits() * k));
            extraSide = int(std::ceil(qMax(fx.leftUnits(), fx.rightUnits()) * k));
            extraTop = extraBottom = 0;
            QJsonObject lb;
            lb["upem"] = fx.upem;
            lb["hhea"] = QJsonArray{fx.hheaAsc, fx.hheaDesc, fx.hheaGap};
            lb["typo"] = QJsonArray{fx.typoAsc, fx.typoDesc, fx.typoGap};
            lb["win"] = QJsonArray{fx.winAsc, fx.winDesc};
            lb["head_ymin_ymax"] = QJsonArray{fx.headYMin, fx.headYMax};
            lb["hhea_min_lsb_rsb"] = QJsonArray{fx.minLsb, fx.minRsb};
            lb["ascent_px"] = extAsc; lb["descent_px"] = extDesc; lb["line_gap_px"] = gapPx; lb["side_px"] = extraSide;
            lb["rule"] = "ascent=max(hhea.asc,typo.asc,win.asc) descent=max(-hhea.desc,-typo.desc,win.desc) gap=max(hhea.gap,typo.gap) side=max(0,-minLSB,-minRSB); px = ceil(units*size/upem)";
            fo["line_box"] = lb;
        }
        // measured = extents + the real glyph bounds of each wrapped line (QGlyphRun glyph boxes, GPOS mark offsets included), per line
        const bool measured = o.lineBox == "measured";
        // per-line room above/below/beside the QTextLine so that the box is [baseline - ascent, baseline + descent] x [-sideL, W + sideR] of the chosen rule
        auto lineExtra = [&](const QTextLine& l, int* top, int* bottom, int* sideL, int* sideR) {
            *sideL = *sideR = extraSide;
            if (!extents && !measured) { *top = extraTop; *bottom = extraBottom; return; }
            const int lh = int(l.height() + 0.999), qa = int(std::ceil(l.ascent() - 1e-6));
            int asc = qMax(extAsc, qa), desc = qMax(extDesc, lh - qa);
            if (measured) {
                // glyph boxes relative to the baseline (y down): top = min(y + box.top), bottom = max(y + box.bottom)
                const double baseY = l.y() + l.ascent();
                double minY = 0, maxY = 0, minX = 0, maxX = 0;
                const QList<QGlyphRun> runs = l.glyphRuns();
                for (const QGlyphRun& gr : runs) {
                    const QRawFont rf = gr.rawFont();
                    const QVector<quint32> gids = gr.glyphIndexes();
                    const QVector<QPointF> pos = gr.positions();
                    for (int i = 0; i < gids.size(); ++i) {
                        const QRectF b = rf.boundingRect(gids[i]);
                        if (b.isEmpty()) continue;
                        minY = qMin(minY, pos[i].y() - baseY + b.top());
                        maxY = qMax(maxY, pos[i].y() - baseY + b.bottom());
                        minX = qMin(minX, pos[i].x() + b.left());
                        maxX = qMax(maxX, pos[i].x() + b.right());
                    }
                }
                asc = qMax(asc, int(std::ceil(-minY)));
                desc = qMax(desc, int(std::ceil(maxY)));
                *sideL = qMax(0, int(std::ceil(-minX)));
                *sideR = qMax(0, int(std::ceil(maxX - o.wrapWidth)));
            }
            *top = asc - qa; *bottom = desc - (lh - qa);
        };
        fo["extra_side_px"] = extraSide;
        fo["extra_top_px"] = extraTop;
        fo["extra_bottom_px"] = extraBottom;
        QVector<QImage> sheetImages;
        QStringList sheetLabels;

        for (const QJsonValue& sv : strings) {
            const QJsonObject s = sv.toObject();
            const QString id = s.value("id").toString();
            const QString text = s.value("text").toString();
            QJsonObject r;
            r["font"] = ft.key;
            r["id"] = id;

            // (1) unwrapped layout: the shaping dump
            {
                QTextLayout tl(text, ft.font);
                QTextOption opt;
                opt.setTextDirection(Qt::RightToLeft);
                tl.setTextOption(opt);
                tl.setCacheEnabled(true);   // keeps QTextEngine::layoutData alive after endLayout()
                tl.beginLayout();
                QTextLine line = tl.createLine();
                line.setLineWidth(1e7);
                tl.endLayout();
                QJsonObject d = dumpItems(tl, &engineInfo, &missing);
                d["natural_width"] = line.naturalTextWidth();
                d["line_height"] = line.height();
                d["line_ascent"] = line.ascent();
                d["line_descent"] = line.descent();
                r["shape"] = d;
            }

            QImage nat, bands;
            QJsonArray lineArr;
            if (!useHb) {
                // (2) wrapped layout: natural.png + bands.png
                QTextLayout tl(text, ft.font);
                QTextOption opt;
                opt.setTextDirection(Qt::RightToLeft);
                opt.setAlignment(Qt::AlignRight | Qt::AlignAbsolute);
                opt.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
                tl.setTextOption(opt);
                QVector<QTextLine> lines;
                qreal y = 0;
                tl.beginLayout();
                for (;;) {
                    QTextLine line = tl.createLine();
                    if (!line.isValid()) break;
                    line.setLineWidth(o.wrapWidth);
                    int et, eb, sl, sr;
                    lineExtra(line, &et, &eb, &sl, &sr);
                    line.setPosition(QPointF(0, y + et));
                    y += line.height() + et + eb + gapPx;
                    lines.append(line);
                }
                tl.endLayout();
                const int H = int(y + 0.999);

                nat = QImage(o.wrapWidth + 2 * o.margin, H + 2 * o.margin, QImage::Format_Grayscale8);
                nat.fill(255);
                {
                    QPainter p(&nat);
                    p.setRenderHint(QPainter::TextAntialiasing, true);
                    p.setPen(Qt::black);
                    tl.draw(&p, QPointF(o.margin, o.margin));
                }
                int bandsH = 0;
                for (const QTextLine& l : lines) { int et, eb, sl, sr; lineExtra(l, &et, &eb, &sl, &sr); bandsH += int(l.height() + 0.999) + et + eb + 2 * o.pad; }
                bands = QImage(o.wrapWidth + 2 * o.pad, bandsH, QImage::Format_Grayscale8);
                bands.fill(255);
                {
                    QPainter p(&bands);
                    p.setRenderHint(QPainter::TextAntialiasing, true);
                    p.setPen(Qt::black);
                    int by = 0;
                    for (const QTextLine& l : lines) {
                        const int lh = int(l.height() + 0.999);       // QTextLine height; the line box adds the policy room above/below
                        int extraTopL, extraBottomL, sideL, sideR;
                        lineExtra(l, &extraTopL, &extraBottomL, &sideL, &sideR);
                        const int boxH = lh + extraTopL + extraBottomL;
                        // line box = [pad, pad+W] x [by+pad, by+pad+lh]; QTextLine::draw adds the line's own position, so cancel it
                        l.draw(&p, QPointF(o.pad - l.x(), by + o.pad + extraTopL - l.y()));
                        QJsonObject lo;
                        lo["text_start"] = l.textStart();
                        lo["text_length"] = l.textLength();
                        lo["box_x"] = o.pad - sideL;
                        lo["box_y"] = by + o.pad;
                        lo["box_w"] = o.wrapWidth + sideL + sideR;
                        lo["box_h"] = boxH;
                        lo["band_y"] = by;
                        lo["band_h"] = boxH + 2 * o.pad;
                        lo["line_x"] = l.x();
                        lo["line_ascent"] = l.ascent();
                        lo["line_descent"] = l.descent();
                        lo["natural_width"] = l.naturalTextWidth();
                        lineArr.append(lo);
                        by += boxH + 2 * o.pad;
                    }
                }
            } else {
#ifdef USE_APP_HARFBUZZ
                HbCtx& hc = hbFonts[ft.key];
                QJsonObject shape = r["shape"].toObject();
                hbRenderString(o, hc, text, shape, extraTop, extraBottom, extraSide, &nat, &bands, &lineArr);
                r["shape"] = shape;
#endif
            }
            const QString natPath = "png/" + ft.key + "/" + id + ".png";
            nat.save(QDir(o.out).filePath(natPath), "PNG");
            saveGrayZ(nat, QDir(o.out).filePath("png/" + ft.key + "/" + id + ".gray.z"));
            r["natural_png"] = natPath;
            r["natural_gray"] = "png/" + ft.key + "/" + id + ".gray.z";
            r["natural_size"] = QJsonArray{nat.width(), nat.height()};
            const QString bandPath = "png/" + ft.key + "/" + id + ".bands.png";
            bands.save(QDir(o.out).filePath(bandPath), "PNG");
            saveGrayZ(bands, QDir(o.out).filePath("png/" + ft.key + "/" + id + ".bands.gray.z"));
            r["bands_png"] = bandPath;
            r["bands_gray"] = "png/" + ft.key + "/" + id + ".bands.gray.z";
            r["lines"] = lineArr;
            results.append(r);
            sheetImages.append(nat);
            sheetLabels.append(QStringLiteral("%1  [%2]  %3  %4 px").arg(id, s.value("category").toArray().at(0).toString(), ft.key, QString::number(o.pixelSize)));
        }
        // contact sheets for the human/vision review: 6 strings per sheet, natural.png pixels untouched
        {
            const int per = o.sheetPer, labelH = 22;
            QJsonArray sheetFiles;
            QFont labelFont(QStringLiteral("sans-serif"));
            labelFont.setPixelSize(15);
            for (int first = 0, n = 0; first < sheetImages.size(); first += per, ++n) {
                int h = 0, w = 0;
                for (int k = first; k < qMin(first + per, sheetImages.size()); ++k) { h += sheetImages[k].height() + labelH; w = qMax(w, sheetImages[k].width()); }
                QImage sheet(w, h, QImage::Format_Grayscale8);
                sheet.fill(255);
                QPainter p(&sheet);
                p.setFont(labelFont);
                p.setPen(QColor(90, 90, 90));
                int yy = 0;
                for (int k = first; k < qMin(first + per, sheetImages.size()); ++k) {
                    p.drawText(QPointF(6, yy + 16), sheetLabels[k] + "   " + engineInfo.value("type").toString());
                    yy += labelH;
                    p.drawImage(0, yy, sheetImages[k]);
                    p.setPen(QColor(200, 200, 200));
                    p.drawLine(0, yy + sheetImages[k].height() - 1, w, yy + sheetImages[k].height() - 1);
                    p.setPen(QColor(90, 90, 90));
                    yy += sheetImages[k].height();
                }
                p.end();
                const QString sp = QStringLiteral("sheets/%1-%2.png").arg(ft.key).arg(n + 1, 2, 10, QLatin1Char('0'));
                QDir(o.out).mkpath("sheets");
                sheet.save(QDir(o.out).filePath(sp), "PNG");
                sheetFiles.append(sp);
            }
            fo["sheets"] = sheetFiles;
        }
        fo["engine"] = engineInfo;
        QJsonArray miss;
        QStringList ml = QStringList(missing.begin(), missing.end());
        ml.sort();
        for (const QString& m : ml) miss.append(m);
        fo["missing_codepoints"] = miss;
        fontOut.append(fo);
    }
    root["fonts"] = fontOut;
    root["results"] = results;

    QFile out(QDir(o.out).filePath("glyphs.json"));
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) { err() << "cannot write glyphs.json\n"; err().flush(); return 4; }
    out.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    out.close();
    QTextStream(stdout) << "arabic-render: " << fonts.size() << " fonts x " << strings.size() << " strings, platform=" << QGuiApplication::platformName()
                        << ", label=" << o.label << " -> " << o.out << "\n";
    return 0;
}
