// UX-D9 part two, first commit (ruling 662): the fit test ALONE. The keys are not built yet. This test prints what the real font gives (the line pitch of
// the title, the small text and the body, and which font model that is: A = hhea, pitch about 2.203 x the pixel size; B = win, about 2.539 x), and it asserts the
// layout of ruling 662 on those numbers at the nine combinations (three window sizes, three text sizes): with the keys open the hint is not drawn, the message
// slot is two lines, «حفظ» and «إلغاء» are keys of the bottom row, and the key height is what is left of the window. The card must be inside the window, and
// every key at least 48 px high and wide. What ci prints here decides whether the keys are built (the report of this commit says so).
#include <QDebug>
#include <QSize>
#include <QString>
#include <QTest>

#include <algorithm>

#include "fonts/font_set.h"
#include "settings/kit.h"
#include "settings/strings_ar.h"
#include "settings_fixture.h"
#include "theme/tokens.h"

using namespace mithnah;
using namespace mithnah::settings;
using testutil::SettingsFixture;

namespace {

constexpr int kMinKey = 48;      ///< the floor of ruling 662, in pixels (height and width of every key)
constexpr int kKeyRows = 5;
constexpr int kKeysInWidestRow = 12;

const char* modelOf(double ratio) {
    if (ratio >= 2.15 && ratio <= 2.27) return "A (hhea)";
    if (ratio >= 2.50 && ratio <= 2.62) return "B (win)";
    return "neither (see the numbers)";
}

}  // namespace

class TestTextDialogKeysFit : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { QVERIFY(fonts::loadUiFont().ok() && fonts::loadReadingFont().ok()); }

    void theKeysOpenLayoutFitsAtEveryWindowAndTextSize_data() {
        QTest::addColumn<QSize>("size");
        QTest::addColumn<QByteArray>("textSizeName");
        for (const QSize size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)})
            for (const char* text : {"normal", "large", "x-large"})
                QTest::newRow(qPrintable(QStringLiteral("%1x%2 %3").arg(size.width()).arg(size.height()).arg(QString::fromLatin1(text)))) << size << QByteArray(text);
    }
    void theKeysOpenLayoutFitsAtEveryWindowAndTextSize() {
        QFETCH(QSize, size);
        QFETCH(QByteArray, textSizeName);
        SettingsFixture f;
        f.startSettings();
        f.win().resize(size);
        f.rt->host().theme.setTextSize(QString::fromLatin1(textSizeName));
        const kit::Look look(&f.rt->host().theme, size);

        // what Qt gives: one line of each size the dialog uses
        const int titlePx = look.textPx(theme::type::kTitle * 0.75), smallPx = look.textPx(theme::type::kSmall), bodyPx = look.textPx(theme::type::kBody);
        const int titlePitch = kit::linePitch(look, theme::type::kTitle * 0.75), smallPitch = kit::linePitch(look, theme::type::kSmall), bodyPitch = kit::linePitch(look, theme::type::kBody);
        const int fieldPitch = kit::linePitch(look, 40);
        const double ratio = static_cast<double>(smallPitch) / smallPx;
        // the layout of ruling 662, row by row (the rows of the dialog today: dialogs.cpp computeLayout)
        const int pad = look.px(theme::space::k5), half = pad / 2, gap = look.px(8);
        const int cardW = std::min(size.width() - 2 * pad, look.px(1100));
        const int inner = cardW - 2 * pad;
        const int titleH = titlePitch;                     // one line of the dialog's title
        const int fieldH = fieldPitch + look.px(16);
        const int slotH = 2 * smallPitch;                  // the message slot, two lines, reserved while the keys are open
        const int above = pad + titleH + half + fieldH + slotH + half + half;   // everything over the keys, with the pad below the title block and above the keys
        const int bottomPad = pad;
        const int keysArea = size.height() - above - bottomPad;
        const int keyH = (keysArea - (kKeyRows - 1) * gap) / kKeyRows;           // the key height is what is left of the window
        const int keyW = (inner - (kKeysInWidestRow - 1) * gap) / kKeysInWidestRow;   // the widest row, 12 keys
        const int total = above + kKeyRows * keyH + (kKeyRows - 1) * gap + bottomPad;
        const int cardTop = std::max(0, std::min((size.height() - total) / 3, size.height() - total));
        const QRect card(( size.width() - cardW) / 2, cardTop, cardW, total);

        const QString report = QStringLiteral("%1x%2 %3: pitch title %4 px (size %5), small %6 px (size %7), body %8 px (size %9), field line %10; small/px = %11 -> model %12; "
                                              "above the keys %13, key %14 high x %15 wide, card %16 high at y %17 (window %18 high)")
                                   .arg(size.width()).arg(size.height()).arg(QString::fromLatin1(textSizeName)).arg(titlePitch).arg(titlePx).arg(smallPitch).arg(smallPx).arg(bodyPitch).arg(bodyPx)
                                   .arg(fieldPitch).arg(ratio, 0, 'f', 3).arg(QString::fromLatin1(modelOf(ratio))).arg(above).arg(keyH).arg(keyW).arg(total).arg(cardTop).arg(size.height());
        qInfo().noquote() << "KEYSFIT" << report;

        QVERIFY2(QRect(QPoint(0, 0), size).contains(card), qPrintable(report + QStringLiteral(" -- the card is not inside the window")));
        QVERIFY2(keyH >= kMinKey, qPrintable(report + QStringLiteral(" -- a key is lower than 48 px")));
        QVERIFY2(keyW >= kMinKey, qPrintable(report + QStringLiteral(" -- a key is narrower than 48 px")));
        QVERIFY2(cardW > 0 && inner > 0, qPrintable(report));
    }
};

QTEST_MAIN(TestTextDialogKeysFit)
#include "test_text_dialog_keys_fit.moc"
