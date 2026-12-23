#include "fonts/font_set.h"

#include <QFile>
#include <QFontDatabase>
#include <QStringList>

#include "theme/tokens.h"

// Must be called outside any namespace (it declares an extern function).
static void initFontResources() { Q_INIT_RESOURCE(fonts); }

namespace mithnah::fonts {

namespace {

struct Slot {
    const char* file;
    const char* family;
    const char* licence;
    bool loaded = false;
};

Slot& uiSlot() {
    static Slot s{"NotoNaskhArabic-Regular.ttf", theme::kUiFamily, "OFL-NotoNaskhArabic.txt"};
    return s;
}
/// The family's own bold cut (ruling 887): a second file of the same family, never a synthesised weight.
Slot& uiBoldSlot() {
    static Slot s{"NotoNaskhArabic-Bold.ttf", theme::kUiFamily, "OFL-NotoNaskhArabic.txt"};
    return s;
}
Slot& readingSlot() {
    static Slot s{"ScheherazadeNew-Regular.ttf", theme::kReadingFamily, "OFL-ScheherazadeNew.txt"};
    return s;
}

common::Status load(Slot& slot) {
    if (slot.loaded) return common::Status::success();
    const QByteArray bytes = resourceBytes(QString::fromLatin1(slot.file));
    if (bytes.isEmpty()) return common::Status::failure(errors::kMissing, std::string("embedded font missing: ") + slot.file);
    const int id = QFontDatabase::addApplicationFontFromData(bytes);
    if (id < 0) return common::Status::failure(errors::kRejected, std::string("Qt rejected ") + slot.file);
    const QStringList families = QFontDatabase::applicationFontFamilies(id);
    if (!families.contains(QString::fromLatin1(slot.family))) {
        QFontDatabase::removeApplicationFont(id);
        return common::Status::failure(errors::kWrongFamily, std::string("unexpected family in ") + slot.file);
    }
    slot.loaded = true;
    return common::Status::success();
}

}  // namespace

QByteArray resourceBytes(const QString& fileName) {
    initFontResources();
    QFile f(QStringLiteral(":/mithnah/fonts/") + fileName);
    if (!f.open(QIODevice::ReadOnly)) return QByteArray();
    return f.readAll();
}

common::Status loadUiFont() {
    auto regular = load(uiSlot());
    if (!regular.ok()) return regular;
    return load(uiBoldSlot());   // without its file Qt would draw a synthesised bold: a missing one is an error like any other
}
common::Status loadReadingFont() { return load(readingSlot()); }
bool uiFontLoaded() { return uiSlot().loaded && uiBoldSlot().loaded; }
bool readingFontLoaded() { return readingSlot().loaded; }

common::Status ensureLoaded(const QString& family) {
    if (family == QLatin1String(theme::kUiFamily)) return loadUiFont();
    if (family == QLatin1String(theme::kReadingFamily)) return loadReadingFont();
    return common::Status::failure(errors::kUnknown, "not a bundled family");
}

QString licenceText(const QString& family) {
    const char* file = family == QLatin1String(theme::kReadingFamily) ? readingSlot().licence
                       : family == QLatin1String(theme::kUiFamily)    ? uiSlot().licence
                                                                      : nullptr;
    if (!file) return QString();
    return QString::fromUtf8(resourceBytes(QString::fromLatin1(file)));
}

}  // namespace mithnah::fonts
