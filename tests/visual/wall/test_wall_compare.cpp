// The compare sheets of the wall (M-G2 plan section 5, addendum section 5.4): «اليوم» | «المقترح», the picture as it was against the picture the code draws now.
// Skipped unless MITHNAH_WALL_COMPARE=1. The "today" side is read from the folder MITHNAH_WALL_COMPARE_TODAY, which the ci host step fills with the goldens of the
// commit of record (`git archive <commit> tests/visual/wall/golden`; the test cannot `git show` inside the image, addendum section 5.1); a picture missing there
// leaves its half empty. The sheets go to MITHNAH_WALL_COMPARE_OUT (default: the temp folder) and are never committed.
//
// Written: one `<scene>-<w>x<h>-compare.png` per golden, and the six owner sheets at 1920x1080 and 1366x768 (1280x720 for the reviewer): everyday, textsizes,
// warnings, worst (Q1: the clock floor 150 with the emergency 132, against 132 everywhere), colon (Q5: plain spaced runs against the dimmed colon) and
// next-and-shahadah. No golden ever uses a variant.
#include <QtTest>

#include <QDir>
#include <QFile>
#include <QPainter>

#include "fonts/font_set.h"
#include "wall/wall_layout.h"
#include "wall_scenes.h"

using namespace mithnah;
using namespace wallscenes;

namespace {

struct Panel {
    QString caption;
    QImage image;   ///< null: nothing to show (a scene with no picture of record yet)
};

constexpr int kCaptionPx = 56;

/// The panels side by side, each under its caption; an empty panel keeps its place at `size`.
QImage sheet(const QVector<Panel>& panels, const QSize& size) {
    QImage out(size.width() * panels.size(), size.height() + kCaptionPx, QImage::Format_ARGB32_Premultiplied);
    out.fill(QColor(0x10, 0x10, 0x10));
    QPainter p(&out);
    QFont f = p.font();
    f.setPixelSize(kCaptionPx / 2);
    p.setFont(f);
    p.setPen(Qt::white);
    for (int i = 0; i < panels.size(); ++i) {
        const QRect cap(i * size.width(), 0, size.width(), kCaptionPx);
        p.drawText(cap, Qt::AlignCenter, panels[i].caption);
        if (!panels[i].image.isNull()) p.drawImage(QPoint(i * size.width(), kCaptionPx), panels[i].image.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
        p.fillRect(QRect(i * size.width(), 0, 2, out.height()), QColor(0x60, 0x60, 0x60));
    }
    p.end();
    return out;
}

const Scene* find(const QVector<Scene>& scenes, const QString& name, const QSize& size) {
    for (const Scene& s : scenes)
        if (s.name == name && (!s.goldenSize.isValid() || s.goldenSize == size)) return &s;
    return nullptr;
}

QString today() { return QStringLiteral("اليوم"); }
QString proposed() { return QStringLiteral("المقترح"); }

}  // namespace

class TestWallCompare : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        if (qEnvironmentVariableIntValue("MITHNAH_WALL_COMPARE") != 1) QSKIP("the compare sheets are drawn only with MITHNAH_WALL_COMPARE=1 (ci's wall_compare input)");
        QVERIFY(fonts::loadUiFont().ok());
        out_ = qEnvironmentVariableIsSet("MITHNAH_WALL_COMPARE_OUT") ? qEnvironmentVariable("MITHNAH_WALL_COMPARE_OUT") : QDir::tempPath() + QStringLiteral("/mithnah-wall-compare");
        before_ = qEnvironmentVariable("MITHNAH_WALL_COMPARE_TODAY");
        QVERIFY(QDir().mkpath(out_));
    }

    /// One sheet per golden: the picture of record and the one drawn now.
    void everySceneAgainstItsPictureOfRecord() {
        int written = 0;
        const QVector<Scene> occ = occasionScenes();
        for (const Scene& s : occ)
            for (const QSize& sz : goldenSizes()) written += pair(s, sz);
        const QVector<Scene> extra = extraScenes();
        const QSize sizes[] = {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)};
        for (int i = 0; i < extra.size(); ++i) written += pair(extra[i], extra[i].goldenSize.isValid() ? extra[i].goldenSize : sizes[i % 3]);
        QVERIFY(written > 0);
        qInfo("%d compare images in %s", written, qPrintable(out_));
    }

    /// The six owner sheets (addendum section 5.4), at 1080p and 1366x768, and 720p for the reviewer.
    void theOwnerSheets() {
        const QVector<Scene> occ = occasionScenes(), extra = extraScenes();
        for (const QSize& sz : goldenSizes()) {
            const QString at = QStringLiteral("-%1x%2.png").arg(sz.width()).arg(sz.height());
            const Scene* normal = find(occ, QStringLiteral("normal"), sz);
            QVERIFY(normal);
            // 1 everyday: B8, B14, the tile band
            save(QStringLiteral("1-everyday") + at, sheet({{today(), recordOf(QStringLiteral("normal"), sz)}, {proposed(), render(*normal, sz)}}, sz));
            // 2 textsizes: the three settings side by side (B9)
            QVector<Panel> sizes;
            for (double scale : {1.0, 1.25, 1.5}) {
                Scene s = *normal;
                s.textScale = scale;
                sizes << Panel{QString::number(scale), render(s, sz)};
            }
            save(QStringLiteral("2-textsizes") + at, sheet(sizes, sz));
            // 3 warnings: the one-row wall of every update day, and the wall of the three rows (B10)
            QVector<Panel> warnings;
            for (const QString& name : {QStringLiteral("updated"), QStringLiteral("security-file-crowded")})
                if (const Scene* s = find(extra, name, sz)) warnings << Panel{name, render(*s, sz)};
            save(QStringLiteral("3-warnings") + at, sheet(warnings, sz));
            // 4 worst, Q1: R4's corner with the clock floor 150 and the emergency 132 (recommended), and with 132 everywhere
            if (const Scene* worst = find(extra, QStringLiteral("menu-faded"), sz)) {
                Scene everywhere = *worst;
                everywhere.clockMinDesignPx = wall::kClockEmergencyDesignPx;
                everywhere.clockEmergencyDesignPx = wall::kClockEmergencyDesignPx;
                save(QStringLiteral("4-worst") + at, sheet({{QStringLiteral("Q1: 150 / 132"), render(*worst, sz)}, {QStringLiteral("Q1: 132"), render(everywhere, sz)}}, sz));
            }
            // 5 colon, Q5: the zeros in plain spaced runs and with the dimmed colon
            if (const Scene* zeros = find(extra, QStringLiteral("zeros"), sz)) {
                Scene dim = *zeros;
                dim.colon = wall::WallPainter::ClockColon::SpacedDim;
                save(QStringLiteral("5-colon") + at, sheet({{QStringLiteral("Q5: plain"), render(*zeros, sz)}, {QStringLiteral("Q5: dim"), render(dim, sz)}}, sz));
            }
            // 6 next and shahadah: B16's two times (wording in 1.0.5 with Q4, ruling 871 A), B13's text tokens on the red day, row 25's notice colours
            QVector<Panel> six;
            for (const QString& name : {QStringLiteral("next-sunrise"), QStringLiteral("next-midnight"), QStringLiteral("notice-shahadah")})
                if (const Scene* s = find(extra, name, sz)) six << Panel{name, render(*s, sz)};
            if (const Scene* s = find(occ, QStringLiteral("shahadah"), sz)) six << Panel{QStringLiteral("shahadah"), render(*s, sz)};
            save(QStringLiteral("6-next-and-shahadah") + at, sheet(six, sz));
        }
    }

private:
    QImage recordOf(const QString& name, const QSize& sz) const {
        if (before_.isEmpty()) return QImage();
        return QImage(QStringLiteral("%1/%2-%3x%4.png").arg(before_, name).arg(sz.width()).arg(sz.height()));
    }
    int pair(const Scene& s, const QSize& sz) {
        save(QStringLiteral("%1-%2x%3-compare.png").arg(s.name).arg(sz.width()).arg(sz.height()), sheet({{today(), recordOf(s.name, sz)}, {proposed(), render(s, sz)}}, sz));
        return 1;
    }
    void save(const QString& file, const QImage& img) { QVERIFY2(img.save(out_ + QLatin1Char('/') + file, "PNG"), qPrintable(file)); }

    QString out_;
    QString before_;
};

QTEST_MAIN(TestWallCompare)
#include "test_wall_compare.moc"
