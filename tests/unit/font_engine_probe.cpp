// Proves which font engine really renders text, using the SAME font policy code as the app (app/font_policy.h). This is the only place
// that touches Qt private headers (QFontEngine type): it is a test tool, never shipped; the production exe uses public API only
// (Phase 2 ruling 6, CI greps app/ and core/). Exit 0 and prints `engine=Freetype hinting=none platform=<name>` when the policy holds.
//   font_engine_probe            asserts the FreeType engine (what Windows must show, and Linux fontconfig always does)
// On Windows this runs on the real "windows" platform plugin; on Linux CI on "offscreen".
#include <QApplication>
#include <QFont>
#include <QRawFont>
#include <QTextStream>

#include <private/qfontengine_p.h>
#include <private/qrawfont_p.h>

#include <vector>

#include "font_policy.h"

namespace {
const char* engineName(QFontEngine::Type t) {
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
}  // namespace

int main(int argc, char** argv) {
    std::vector<char> storage;
    bool pinned = false;
    std::vector<char*> args = mithnah::fontpolicy::pinnedArguments(argc, argv, &storage, &pinned);
    int qtArgc = int(args.size()) - 1;
    QApplication app(qtArgc, args.data());
    mithnah::fontpolicy::applyHintingPolicy();

    QFont f;
    f.setFamilies({QStringLiteral("Segoe UI"), QStringLiteral("Tahoma"), QStringLiteral("Arial"), QStringLiteral("DejaVu Sans")});
    f.setPixelSize(40);
    f.setHintingPreference(QFont::PreferNoHinting);
    const QRawFont raw = QRawFont::fromFont(f);
    QFontEngine* fe = QRawFontPrivate::get(raw)->fontEngine;
    if (fe && fe->type() == QFontEngine::Multi) fe = static_cast<QFontEngineMulti*>(fe)->engine(0);
    const QString engine = fe ? QString::fromLatin1(engineName(fe->type())) : QStringLiteral("none");
    const bool noHinting = QApplication::font().hintingPreference() == QFont::PreferNoHinting;

    QTextStream out(stdout);
    out << "engine=" << engine << " hinting=" << (noHinting ? "none" : "other") << " platform=" << QGuiApplication::platformName()
        << " pinned=" << (pinned ? "yes" : "no") << "\n";
    out.flush();
    if (engine != QLatin1String("Freetype")) {
        QTextStream(stderr) << "FAIL: the font engine is not FreeType\n";
        return 1;
    }
    if (!noHinting) {
        QTextStream(stderr) << "FAIL: application font hinting is not 'none'\n";
        return 1;
    }
    return 0;
}
