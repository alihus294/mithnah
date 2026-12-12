// Golden-image comparison shared by the 4-4 screenshot tests (tests/visual/{settings,onboarding,pairing,help}).
//
// The goldens are PNGs of one overlay at 1280x720 rendered through QWidget::grab() on the offscreen platform with the bundled fonts, so
// they do not depend on the machine's fonts or screen. They were produced on Linux (docker image mithnah-qt-dev); font rasterisation on
// Windows (DirectWrite-free FreeType path of the offscreen plugin is the same, but this was NOT verified there), so the tests are skipped
// on Windows until a Windows run has produced and checked its own goldens.
//
// Tolerance: a channel may differ by 2 (rounding in the compositor), and at most 0.1 % of the pixels may differ at all.
// Regenerate with MITHNAH_UPDATE_GOLDENS=1 (writes into the source tree: look at the images before committing them).
#pragma once

#include <QDir>
#include <QImage>
#include <QString>
#include <QTest>

#include <cstdlib>

namespace testutil {

inline bool updateGoldens() { return qEnvironmentVariableIsSet("MITHNAH_UPDATE_GOLDENS"); }

/// Compares `actual` with <goldenDir>/<name>.png. Returns an empty string when it matches, else why not.
inline QString compareGolden(const QImage& actualIn, const QString& goldenDir, const QString& name) {
    const QImage actual = actualIn.convertToFormat(QImage::Format_RGB32);
    const QString path = goldenDir + QLatin1Char('/') + name + QStringLiteral(".png");
    if (updateGoldens()) {
        QDir().mkpath(goldenDir);
        return actual.save(path) ? QString() : QStringLiteral("cannot write ") + path;
    }
    QImage golden(path);
    if (golden.isNull()) return QStringLiteral("golden missing: ") + path + QStringLiteral(" (run with MITHNAH_UPDATE_GOLDENS=1 and look at it)");
    golden = golden.convertToFormat(QImage::Format_RGB32);
    auto saveActual = [&] {
        const QString out = QDir::tempPath() + QStringLiteral("/mithnah-golden-actual-") + name + QStringLiteral(".png");
        actual.save(out);
        return out;
    };
    if (golden.size() != actual.size())
        return QStringLiteral("%1: size %2x%3, golden %4x%5 (actual saved to %6)")
            .arg(name).arg(actual.width()).arg(actual.height()).arg(golden.width()).arg(golden.height()).arg(saveActual());
    qint64 differing = 0;
    for (int y = 0; y < actual.height(); ++y) {
        const QRgb* a = reinterpret_cast<const QRgb*>(actual.constScanLine(y));
        const QRgb* g = reinterpret_cast<const QRgb*>(golden.constScanLine(y));
        for (int x = 0; x < actual.width(); ++x) {
            const int dr = std::abs(qRed(a[x]) - qRed(g[x])), dg = std::abs(qGreen(a[x]) - qGreen(g[x])), db = std::abs(qBlue(a[x]) - qBlue(g[x]));
            if (dr > 2 || dg > 2 || db > 2) ++differing;
        }
    }
    const qint64 allowed = static_cast<qint64>(actual.width()) * actual.height() / 1000;
    if (differing > allowed)
        return QStringLiteral("%1: %2 pixels differ (allowed %3); actual saved to %4").arg(name).arg(differing).arg(allowed).arg(saveActual());
    return QString();
}

}  // namespace testutil

#ifdef Q_OS_WIN
#define MITHNAH_SKIP_GOLDEN_ON_WINDOWS() QSKIP("goldens were produced on Linux and are not verified on Windows")
#else
#define MITHNAH_SKIP_GOLDEN_ON_WINDOWS() do {} while (0)
#endif

#define MITHNAH_VERIFY_GOLDEN(image, dir, name)                                           \
    do {                                                                                  \
        const QString why_ = testutil::compareGolden((image), (dir), QStringLiteral(name)); \
        QVERIFY2(why_.isEmpty(), qPrintable(why_));                                       \
    } while (0)
