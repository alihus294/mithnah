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
#include <private/qfontengine_p.h>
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

struct Font {
    QString key;       // file base name, e.g. "Amiri-Regular"
    QString file;
    QString family;
    QFont font;
};

struct Options {
    QString strings, fontsDir, out, policy, label = QStringLiteral("run");
    bool hintingNone = true;
    int pixelSize = 56;
    int wrapWidth = 1600;
    int margin = 24;      // natural.png margin
    int pad = 48;         // bands.png padding around each line rectangle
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
        else if (a == "--hinting") o.hintingNone = (next() == "none");
        else if (a == "--size") o.pixelSize = next().toInt();
        else if (a == "--width") o.wrapWidth = next().toInt();
        else { err() << "unknown argument " << a << "\n"; err().flush(); return 2; }
    }
    if (o.strings.isEmpty() || o.fontsDir.isEmpty() || o.out.isEmpty()) {
        err() << "usage: arabic-render --strings strings.json --fonts DIR --out DIR [--label L] [--hinting none|default] [--size 56] [--width 1600] [--policy line-box-policy.json]\n";
        err().flush();
        return 2;
    }
    QDir().mkpath(o.out);

    // fonts: every *.ttf in the directory is registered; nothing else is used (NoFontMerging below)
    QVector<Font> fonts;
    const QStringList ttfs = QDir(o.fontsDir).entryList({QStringLiteral("*.ttf")}, QDir::Files, QDir::Name);
    for (const QString& f : ttfs) {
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
    meta["pixel_size"] = o.pixelSize;
    meta["wrap_width"] = o.wrapWidth;
    meta["margin"] = o.margin;
    meta["pad"] = o.pad;
    meta["locale_bcp47"] = QLocale().bcp47Name();
    meta["application_font_dir"] = o.fontsDir;
    meta["policy"] = o.policy.isEmpty() ? QString() : QFileInfo(o.policy).fileName();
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
        const int extraTop = int(std::ceil(policy.value(ft.key).toObject().value("top_em").toDouble() * o.pixelSize));
        const int extraBottom = int(std::ceil(policy.value(ft.key).toObject().value("bottom_em").toDouble() * o.pixelSize));
        const int extraSide = int(std::ceil(policy.value(ft.key).toObject().value("side_em").toDouble() * o.pixelSize));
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
                line.setPosition(QPointF(0, y + extraTop));
                y += line.height() + extraTop + extraBottom;
                lines.append(line);
            }
            tl.endLayout();
            const int H = int(y + 0.999);

            QImage nat(o.wrapWidth + 2 * o.margin, H + 2 * o.margin, QImage::Format_Grayscale8);
            nat.fill(255);
            {
                QPainter p(&nat);
                p.setRenderHint(QPainter::TextAntialiasing, true);
                p.setPen(Qt::black);
                tl.draw(&p, QPointF(o.margin, o.margin));
            }
            const QString natPath = "png/" + ft.key + "/" + id + ".png";
            nat.save(QDir(o.out).filePath(natPath), "PNG");
            saveGrayZ(nat, QDir(o.out).filePath("png/" + ft.key + "/" + id + ".gray.z"));
            r["natural_png"] = natPath;
            r["natural_gray"] = "png/" + ft.key + "/" + id + ".gray.z";
            r["natural_size"] = QJsonArray{nat.width(), nat.height()};

            int bandsH = 0;
            for (const QTextLine& l : lines) bandsH += int(l.height() + 0.999) + extraTop + extraBottom + 2 * o.pad;
            QImage bands(o.wrapWidth + 2 * o.pad, bandsH, QImage::Format_Grayscale8);
            bands.fill(255);
            QJsonArray lineArr;
            {
                QPainter p(&bands);
                p.setRenderHint(QPainter::TextAntialiasing, true);
                p.setPen(Qt::black);
                int by = 0;
                for (const QTextLine& l : lines) {
                    const int lh = int(l.height() + 0.999);       // QTextLine height; the line box adds the policy room above/below
                    const int boxH = lh + extraTop + extraBottom;
                    // line box = [pad, pad+W] x [by+pad, by+pad+lh]; QTextLine::draw adds the line's own position, so cancel it
                    l.draw(&p, QPointF(o.pad - l.x(), by + o.pad + extraTop - l.y()));
                    QJsonObject lo;
                    lo["text_start"] = l.textStart();
                    lo["text_length"] = l.textLength();
                    lo["box_x"] = o.pad - extraSide;
                    lo["box_y"] = by + o.pad;
                    lo["box_w"] = o.wrapWidth + 2 * extraSide;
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
            const int per = 6, labelH = 22;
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
