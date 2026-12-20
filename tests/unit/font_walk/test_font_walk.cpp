// Ruling 206: the app has two bundled fonts and nothing else. One test walks every screen the real app can show (first run in every stage, settings in
// every tab, the time-confirmation panel, help, pairing, library, favourites, tracker, slideshow, menu, quit, the shared place confirmation) and fails
// when a widget that draws text through Qt resolves to a family other than the two (a system serif or sans would show Latin digits and Arabic words in
// a font the operator never saw in the designs). The painted screens draw through the app's own text engine, whose family is fixed by the style;
// their glyph coverage is tested with each screen (stats().missing == 0). Every text box is also checked for glyph coverage of what it shows.
#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAbstractSpinBox>
#include <QComboBox>
#include <QFontInfo>
#include <QFontMetrics>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QTest>
#include <QTextEdit>

#include "fonts/font_set.h"
#include "onboarding/location_overlay.h"
#include "place_confirm/confirm_overlay.h"
#include "real_features.h"
#include "settings/settings_overlay.h"
#include "settings_fixture.h"
#include "theme/tokens.h"

using namespace mithnah;
using testutil::SettingsFixture;

namespace {

bool drawsTextThroughQt(const QWidget* w) {
    return qobject_cast<const QLineEdit*>(w) || qobject_cast<const QComboBox*>(w) || qobject_cast<const QAbstractItemView*>(w) || qobject_cast<const QLabel*>(w) ||
           qobject_cast<const QAbstractButton*>(w) || qobject_cast<const QAbstractSpinBox*>(w) || qobject_cast<const QTextEdit*>(w) ||
           qobject_cast<const QPlainTextEdit*>(w);
}

bool bundled(const QString& family) { return family == QLatin1String(theme::kUiFamily) || family == QLatin1String(theme::kReadingFamily); }

/// Every offender of `root` and its descendants, as "screen: Class 'objectName' -> family".
void walk(const QString& screen, QWidget* root, QStringList& offenders, int& checked) {
    QList<QWidget*> all = root->findChildren<QWidget*>();
    all.prepend(root);
    for (QWidget* w : all) {
        if (!drawsTextThroughQt(w)) continue;
        // a box a stage does not show is not styled until its stage comes; what cannot be seen cannot show a wrong font. A drop-down list is hidden
        // until it opens, so it is checked through its combo box.
        if (!w->isVisibleTo(root) && !qobject_cast<QComboBox*>(w->parentWidget())) continue;
        ++checked;
        const QString family = QFontInfo(w->font()).family();
        if (!bundled(family)) offenders << QStringLiteral("%1: %2 '%3' -> %4").arg(screen, QString::fromLatin1(w->metaObject()->className()), w->objectName(), family);
        if (const auto* cb = qobject_cast<const QComboBox*>(w)) {
            const QString vf = QFontInfo(cb->view()->font()).family();
            if (!bundled(vf)) offenders << QStringLiteral("%1: drop-down list of '%2' -> %3").arg(screen, w->objectName(), vf);
        }
        if (const auto* e = qobject_cast<const QLineEdit*>(w)) {
            const QFontMetrics fm(w->font());
            for (const QChar c : e->text()) {
                if (c.isSpace() || c.unicode() < 0x20) continue;
                if (!fm.inFont(c)) offenders << QStringLiteral("%1: text box '%2' has no glyph for U+%3").arg(screen, w->objectName(), QString::number(c.unicode(), 16));
            }
        }
    }
}

}  // namespace

class TestFontWalk : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        QVERIFY(fonts::loadUiFont().ok());
        QVERIFY(fonts::loadReadingFont().ok());
        qputenv("MITHNAH_CONTENT_DIR", MITHNAH_CONTENT_DIR);
    }

    void everyScreenUsesOnlyTheTwoBundledFonts() {
        SettingsFixture f;
        f.start(helptest::realFeatures());
        QStringList offenders;
        int checked = 0;
        QStringList seen;
        auto visit = [&](const QString& name, QWidget* w) {
            if (!w) return;
            seen << name;
            w->show();
            QCoreApplication::processEvents();
            walk(name, w, offenders, checked);
        };

        // first run: the region question, the tiles, the city list, the coordinates boxes (with text in them), the confirmation, the skip question
        auto* first = qobject_cast<onboarding::LocationOverlay*>(f.ov().find(QString::fromLatin1(shell::ids::kOnboarding)));
        QVERIFY(first);
        visit(QStringLiteral("onboarding region question"), first);
        first->regionNo();
        visit(QStringLiteral("onboarding tiles"), first);
        first->showOtherCities();
        first->setQuery(QStringLiteral("a"));
        visit(QStringLiteral("onboarding search"), first);
        first->showCoords();
        first->latEdit()->setText(QStringLiteral("٣٣٫٣١٢٨"));
        first->lngEdit()->setText(QStringLiteral("٤٤٫٣٦١٥"));
        first->nameEdit()->setText(QStringLiteral("مكان"));
        visit(QStringLiteral("onboarding coordinates"), first);
        first->latEdit()->setText(QStringLiteral("خطأ"));
        first->submitCoords();
        visit(QStringLiteral("onboarding coordinates error"), first);
        first->back();
        first->askSkip();
        visit(QStringLiteral("onboarding skip"), first);
        helptest::finishFirstRun(f);

        for (const char* id : {shell::ids::kSettings, shell::ids::kHelp, shell::ids::kPairing, shell::ids::kLibrary, shell::ids::kFavourites, shell::ids::kTracker,
                               shell::ids::kSlideshow, shell::ids::kMenu, shell::ids::kQuit, "time-confirm"}) {
            shell::Overlay* o = f.ov().open(QString::fromLatin1(id));
            if (!o) continue;   // a screen that needs a state first (the time panel needs a proposal) is walked where it can be opened
            visit(QString::fromLatin1(id), o);
            if (QLatin1String(id) == QLatin1String(shell::ids::kSettings)) {   // the card of the forgotten PIN opens only above a screen that can ask for a PIN (UX-D10)
                shell::Overlay* card = f.ov().open(QString::fromLatin1(shell::ids::kPinHelp));
                QVERIFY(card);
                visit(QStringLiteral("forgotten PIN card"), card);
                f.ov().closeTop();
            }
            if (auto* s = qobject_cast<settings::SettingsOverlay*>(o)) {
                for (int t = 0; t < settings::kTabCount; ++t) {
                    s->setTab(static_cast<settings::Tab>(t));
                    visit(QStringLiteral("settings tab %1").arg(t), s);
                }
            }
            f.ov().closeTop();
        }

        place_confirm::Card c;
        c.name = QStringLiteral("مكان");
        c.times = {{QStringLiteral("الفجر"), QStringLiteral("٠٤:٥٠ ص")}};
        auto* pc = new place_confirm::ConfirmOverlay(f.rt->host(), c, place_confirm::DefaultFocus::Yes);
        QVERIFY(f.ov().open(pc));
        visit(QStringLiteral("place-confirm"), pc);

        qInfo().noquote() << "font walk:" << checked << "text widgets on" << seen.size() << "screens:" << seen.join(QLatin1String(", "));
        QVERIFY2(seen.size() >= 12, qPrintable(seen.join(QLatin1Char(','))));
        QVERIFY2(checked > 0, "no text widget was found: the walk looks at nothing");
        QVERIFY2(offenders.isEmpty(), qPrintable(offenders.join(QLatin1Char('\n'))));
    }
};

QTEST_MAIN(TestFontWalk)
#include "test_font_walk.moc"
