// M-G5 Phase 3, rulings 691 and 706: the question and its answers are in view at every window and text size, for a doubt about one time and about two. These are
// the heavy cells of the settings tests, in their own executable so that each has its own time limit (test_settings_ui keeps the rest).
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFontMetricsF>
#include <QRegularExpression>
#include <QSet>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QSignalSpy>
#include <QFileInfo>
#include <QStorageInfo>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "config/diff.h"
#include "config/schema.h"
#include "legacy_import/city_index.h"
#include "legacy_import/config_v3.h"
#include "legacy_import/errors.h"
#include "library/library_service.h"
#include "shell/secrets_status.h"
#include "shell/strings_ar.h"
#include "storage/memory_file_ops.h"
#include "time/time_source.h"
#include "time/zone.h"
#include "wall/wall_strings.h"
#include "fonts/font_set.h"
#include "settings/dialogs.h"
#include "settings/file_chooser.h"
#include "shell/place_text.h"
#include "settings/pin_flow.h"
#include "settings/pin_gate.h"
#include "settings/restore_marker.h"
#include "settings/strings_ar.h"
#include "settings/time_confirm.h"
#include "settings/time_port.h"
#include "settings_fixture.h"
#include "settings/kit.h"
#include "text/arabic_digits.h"
#include "text/ink.h"
#include "text/text_layout.h"
#include "text/text_style.h"

#include "time_tab_support.h"

using testutil::SettingsFixture;

class TestSettingsFit : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { QVERIFY(loadTestFonts()); }
    // the time of each cell and of each test function is printed (TIMING lines): the next run shows where it goes, even when a time limit stops it
    void init() { timing_.begin(); }
    void cleanup() { timing_.end(); }
    void cleanupTestCase() { timing_.print(); }

    // ---- ruling 691 (the assertions) and 706 (what yields, in order): the question and its answers in view when the tab opens -------------------------
    // Nine combinations (three window sizes, three text sizes), each with and without the zone warning on top, and with the zone-change question that carries the
    // line of the time before (the reviewer's M7). A failure prints every row (top and bottom against the viewport) and which of (a) (b) (c) were applied.
    // The assertions of 691 are not relaxed: where one is red the director has the numbers (706 e).

    // Doubt with ONE time: the question, the date and the time, both answers; at normal and large text the first step as well (not with the zone warning on
    // top: its step is first below the view, 706 c). The long note under the launcher is not required in view.
    void aDoubtWithOneTimeShowsTheQuestionTheTimeAndBothAnswersAtEveryWindowAndTextSize_data() { fitData(false); }
    void aDoubtWithOneTimeShowsTheQuestionTheTimeAndBothAnswersAtEveryWindowAndTextSize() {
        QFETCH(int, variantIndex);
        QFETCH(QSize, size);
        QFETCH(QByteArray, textSizeName);
        const FitVariant variant = static_cast<FitVariant>(variantIndex);
        const char* textSize = textSizeName.constData();
        {
            const QString where = fitWhere(variant, false, size, textSize);
            SettingsFixture f;
            f.startSettings();
            QVERIFY(f.secrets().addDevice(QStringLiteral("هاتف الإمام")).ok());   // a paired phone: its step stands in words
            f.win().resize(size);
            f.rt->host().theme.setTextSize(QString::fromLatin1(textSize));
            FakePort port;
            port.reading = fitReading(variant, false, true);
            SettingsOverlay* s = f.openSettings();
            s->model()->setTimePort(&port);
            s->setTab(Tab::Time);
            s->grab();
            const QString report = fitReport(s, where);
            QVERIFY2(s->scrollOffset() == 0, qPrintable(report));
            QVERIFY2(s->focusedRowId() == QStringLiteral("time.no"), qPrintable(report));
            const QRect view = s->rowsViewport();
            const QRect q = s->rowRect(QStringLiteral("time.question")), clock = s->rowRect(QStringLiteral("time.clock")), no = s->rowRect(QStringLiteral("time.no")),
                        yes = s->rowRect(QStringLiteral("time.confirm"));
            QVERIFY2(!q.isEmpty() && !clock.isEmpty() && !no.isEmpty() && !yes.isEmpty(), qPrintable(report));
            QVERIFY2(no.top() == yes.top() && no.left() > yes.left() && !no.intersects(yes), qPrintable(report));   // one line, «no» at the right
            for (const QRect& r : {q, clock, no, yes}) QVERIFY2(view.contains(r), qPrintable(report + QStringLiteral(" -- a row of the question is not fully in view")));
            const QString mark = markProblem(s);
            QVERIFY2(mark.isEmpty(), qPrintable(report + QStringLiteral(" -- ") + mark));
            if (variant != FitVariant::ZoneWarning && QByteArray(textSize) != "x-large")
                QVERIFY2(view.contains(s->rowRect(QStringLiteral("time.set"))), qPrintable(report + QStringLiteral(" -- the first step is not fully in view")));
            const QRect phone = s->rowRect(variant == FitVariant::ZoneWarning ? QStringLiteral("time.fixphone") : QStringLiteral("time.fix"));
            QVERIFY2(!phone.isEmpty(), qPrintable(report));
            if (!view.contains(phone)) QVERIFY2(s->moreLiesBelow(), qPrintable(report + QStringLiteral(" -- the phone's step lies below and nothing says so")));
            // every control is reachable at every size: focusing it brings it fully into view, whole and not over another row
            for (const char* id : {"time.no", "time.confirm", "time.set", "time.open"}) {
                s->focusRow(QString::fromLatin1(id));
                s->grab();
                QVERIFY2(s->rowsViewport().contains(s->rowRect(QString::fromLatin1(id))), qPrintable(report + QStringLiteral(" -- cannot reach ") + QString::fromLatin1(id)));
            }
            s->activateRow(QStringLiteral("time.no"));   // «no» goes to the first step; the buttons stay reachable
            s->focusRow(QStringLiteral("time.no"));
            s->grab();
            QVERIFY2(s->rowsViewport().contains(s->rowRect(QStringLiteral("time.no"))), qPrintable(report));
        }
    }

    // The same doubt with no paired phone (1.0.6, E-5): the button «إقران الجوال» stands where the phone's step does, after «اضبط التاريخ والوقت هنا», which
    // is the first step now (E-1b) and what ruling 691 keeps in view.
    void aDoubtWithNoPairedPhoneShowsThePairingButtonAfterTheFirstStep_data() {
        QTest::addColumn<QSize>("size");
        QTest::addColumn<QByteArray>("textSizeName");
        for (const QSize size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)})
            for (const char* textSize : {"normal", "large", "x-large"})
                QTest::addRow("%dx%d %s", size.width(), size.height(), textSize) << size << QByteArray(textSize);
    }
    void aDoubtWithNoPairedPhoneShowsThePairingButtonAfterTheFirstStep() {
        QFETCH(QSize, size);
        QFETCH(QByteArray, textSizeName);
        SettingsFixture f;
        f.startSettings();
        f.win().resize(size);
        f.rt->host().theme.setTextSize(QString::fromLatin1(textSizeName));
        FakePort port;
        port.reading = fitReading(FitVariant::Plain, false, true);
        SettingsOverlay* s = f.openSettings();
        s->model()->setTimePort(&port);
        s->setTab(Tab::Time);
        s->grab();
        const QString report = fitReport(s, fitWhere(FitVariant::Plain, false, size, textSizeName.constData()));
        QVERIFY2(s->scrollOffset() == 0 && s->focusedRowId() == QStringLiteral("time.no"), qPrintable(report));
        const QRect view = s->rowsViewport();
        for (const char* id : {"time.question", "time.clock", "time.no", "time.confirm"}) {
            const QRect r = s->rowRect(QString::fromLatin1(id));
            QVERIFY2(!r.isEmpty() && view.contains(r), qPrintable(report + QStringLiteral(" -- not fully in view: ") + QString::fromLatin1(id)));
        }
        const QRect pair = s->rowRect(QStringLiteral("time.pair"));
        const QRect set = s->rowRect(QStringLiteral("time.set"));
        QVERIFY2(!pair.isEmpty() && set.bottom() < pair.top(), qPrintable(report));
        if (textSizeName != "x-large") QVERIFY2(view.contains(set), qPrintable(report + QStringLiteral(" -- the first step is not fully in view")));
        if (!view.contains(pair)) QVERIFY2(s->moreLiesBelow(), qPrintable(report + QStringLiteral(" -- «إقران الجوال» lies below and nothing says so")));
        s->focusRow(QStringLiteral("time.pair"));
        s->grab();
        QVERIFY2(s->rowsViewport().contains(s->rowRect(QStringLiteral("time.pair"))), qPrintable(report));
    }

    // The ordinary screen (the time trusted, one time): the date and time, the question and «نعم، صحيحان» whole in view when the tab opens, at every window and
    // text size. On 1366x768 at the largest text the button was cut at its bottom.
    void theTrustedTimeShowsItsButtonWholeAtEveryWindowAndTextSize_data() {
        QTest::addColumn<QSize>("size");
        QTest::addColumn<QByteArray>("textSizeName");
        for (const QSize size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)})
            for (const char* textSize : {"normal", "large", "x-large"})
                QTest::addRow("%dx%d %s", size.width(), size.height(), textSize) << size << QByteArray(textSize);
    }
    void theTrustedTimeShowsItsButtonWholeAtEveryWindowAndTextSize() {
        QFETCH(QSize, size);
        QFETCH(QByteArray, textSizeName);
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.secrets().addDevice(QStringLiteral("هاتف الإمام")).ok());   // a paired phone: its step stands in words
        f.win().resize(size);
        f.rt->host().theme.setTextSize(QString::fromLatin1(textSizeName));
        FakePort port;
        port.reading = readingOf(wallAt(12, 0), 0, time::TimeQuestion::None);
        SettingsOverlay* s = f.openSettings();
        s->model()->setTimePort(&port);
        s->setTab(Tab::Time);
        s->grab();
        const QString report = fitReport(s, QStringLiteral("trusted %1x%2 %3").arg(size.width()).arg(size.height()).arg(QString::fromLatin1(textSizeName)));
        QVERIFY2(s->scrollOffset() == 0, qPrintable(report));
        for (const char* id : {"time.clock", "time.question", "time.confirm"}) {
            const QRect r = s->rowRect(QString::fromLatin1(id));
            QVERIFY2(!r.isEmpty() && s->rowsViewport().contains(r), qPrintable(report + QStringLiteral(" -- not fully in view: ") + QString::fromLatin1(id)));
        }
    }

    // Two times: the question with the date in its own line, both times with their labels, ALL THREE answers; «كلاهما خاطئ» keeps the default focus and the
    // opening on it does not scroll the question out. The two «is right» answers stand beside each other (the third below them, or in the same row when 706 b
    // applied). The assertion that all three answers are in view stays in even where it is red.
    void theTwoTimesAndAllThreeAnswersAreInViewAtEveryWindowAndTextSize_data() { fitData(true); }
    void theTwoTimesAndAllThreeAnswersAreInViewAtEveryWindowAndTextSize() {
        QFETCH(int, variantIndex);
        QFETCH(QSize, size);
        QFETCH(QByteArray, textSizeName);
        QFETCH(bool, sameDay);
        const FitVariant variant = static_cast<FitVariant>(variantIndex);
        const char* textSize = textSizeName.constData();
        {
            const QString where = fitWhere(variant, true, size, textSize) + (sameDay ? QStringLiteral(", one day") : QStringLiteral(", two days"));
            SettingsFixture f;
            f.startSettings();
            QVERIFY(f.secrets().addDevice(QStringLiteral("هاتف الإمام")).ok());   // a paired phone: its step stands in words
            f.win().resize(size);
            f.rt->host().theme.setTextSize(QString::fromLatin1(textSize));
            FakePort port;
            port.reading = fitReading(variant, true, sameDay);
            SettingsOverlay* s = f.openSettings();
            s->model()->setTimePort(&port);
            s->setTab(Tab::Time);
            s->grab();
            const QString report = fitReport(s, where);
            // ruling 691: the tab opens at its top on «كلاهما خاطئ» and does not scroll to it, so the question stays in view
            QVERIFY2(s->scrollOffset() == 0, qPrintable(report));
            QVERIFY2(s->focusedRowId() == QStringLiteral("time.no"), qPrintable(report));
            const QRect view = s->rowsViewport();
            const QRect q = s->rowRect(QStringLiteral("time.question")), a = s->rowRect(QStringLiteral("time.clock")), b = s->rowRect(QStringLiteral("time.windowsclock")),
                        ba = s->rowRect(QStringLiteral("time.confirm")), bb = s->rowRect(QStringLiteral("time.windows")), bn = s->rowRect(QStringLiteral("time.no"));
            QVERIFY2(!q.isEmpty() && !a.isEmpty() && !b.isEmpty() && !ba.isEmpty() && !bb.isEmpty() && !bn.isEmpty(), qPrintable(report));
            QVERIFY2(!a.intersects(b) && !ba.intersects(bb) && !ba.intersects(bn) && !bb.intersects(bn) && !a.intersects(ba) && !b.intersects(bb), qPrintable(report));
            QVERIFY2(ba.top() == bb.top(), qPrintable(report + QStringLiteral(" -- the two «is right» answers are not beside each other")));
            if (s->fitLevel() >= 2) QVERIFY2(bn.top() == ba.top() && ba.left() > bb.left() && bb.left() > bn.left(), qPrintable(report + QStringLiteral(" -- the one-row form is not right to left")));
            else QVERIFY2(bn.top() > ba.bottom(), qPrintable(report + QStringLiteral(" -- the third answer is not below them")));
            QVERIFY2(q.top() < a.top(), qPrintable(report));
            for (const QRect& r : {q, a, b, ba, bb, bn}) QVERIFY2(view.contains(r), qPrintable(report + QStringLiteral(" -- a row is not fully in view")));
            if (sameDay) QVERIFY2(view.contains(s->rowRect(QStringLiteral("time.date"))), qPrintable(report + QStringLiteral(" -- the date line is not in view")));
            const QString mark = markProblem(s);
            QVERIFY2(mark.isEmpty(), qPrintable(report + QStringLiteral(" -- ") + mark));
            for (const char* id : {"time.confirm", "time.windows", "time.no", "time.set", "time.open"}) {
                s->focusRow(QString::fromLatin1(id));
                s->grab();
                QVERIFY2(s->rowsViewport().contains(s->rowRect(QString::fromLatin1(id))), qPrintable(report + QStringLiteral(" -- cannot reach ") + QString::fromLatin1(id)));
            }
        }
    }

    // ---- ruling 663 (UX-D9 part one): the text dialog measures itself ------------------------------------------------------------------------
    // Nine combinations (three window sizes, three text sizes), with the longest hint (the announcement's, in its Latin-letters form, with the longest phone line)
    // and then with the longest message beside the field. In every one the card is inside the window, the field and both buttons are whole and inside the
    // card, the message stays, and the hint has lost lines only when one more would not fit. Runs with the real font (loadTestFonts).
    void theTextDialogFitsTheWindowAtEveryWindowAndTextSize_data() {
        QTest::addColumn<QSize>("size");
        QTest::addColumn<QByteArray>("textSizeName");
        for (const QSize size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)})
            for (const char* text : {"normal", "large", "x-large"})
                QTest::newRow(qPrintable(QStringLiteral("%1x%2 %3").arg(size.width()).arg(size.height()).arg(QString::fromLatin1(text)))) << size << QByteArray(text);
    }
    void theTextDialogFitsTheWindowAtEveryWindowAndTextSize() {
        QFETCH(QSize, size);
        QFETCH(QByteArray, textSizeName);
        const QString where = QStringLiteral("%1x%2, %3 text").arg(size.width()).arg(size.height()).arg(QString::fromLatin1(textSizeName));
        // the claims of the test, so that it measures the longest ones: the message is the longest sentence the dialog says, the phone line the longest of its three
        for (const Str other : {Str::LimitReached, Str::TextBadChars, Str::TextNoLetter, Str::NameEmpty}) QVERIFY(str(Str::TextChanged).size() >= str(other).size());
        for (const Str other : {Str::PhoneHintNone, Str::PhoneHintOffline}) QVERIFY(str(Str::PhoneHintConnected).size() >= str(other).size());
        QVERIFY(str(Str::TypeHintLatin).size() >= str(Str::TypeHint).size());
        SettingsFixture f;
        f.startSettings();
        f.win().resize(size);
        // the text size through the config: every saved change sets the theme's size from it, so a size given to the theme alone is gone with this save
        QVERIFY(f.cfg().update([&](config::Config& c) {
            c.textSize = QString::fromLatin1(textSizeName);
            c.features.announcementBanner = true;
            c.announcementText = QStringLiteral("الإعلان الأول");
        }).ok());
        const auto paired = f.secrets().addDevice(QStringLiteral("هاتف الإمام"));
        QVERIFY(paired.ok());
        const QSet<QString> connected{paired.value().info.id};
        f.hub->services.connectedDevices = [connected] { return connected; };   // the announcement's hint then has its longest phone line
        SettingsOverlay* s = f.openSettings();
        s->activateRow(QStringLiteral("announcementText"));
        auto* d = qobject_cast<TextDialog*>(f.ov().top());
        QVERIFY(d);
        QCoreApplication::processEvents();
        QCOMPARE(d->size(), f.win().size());
        d->edit()->setText(QStringLiteral("Friday prayer is at one"));   // Latin letters only: the longer form of the layout line
        QVERIFY(d->shownHint().startsWith(str(Str::TypeHintLatin)) && d->shownHint().contains(str(Str::PhoneHintConnected)));
        const kit::Look look(&f.rt->host().theme, size);
        const int pitch = kit::linePitch(look, theme::type::kSmall);
        const int fieldH = kit::linePitch(look, 40) + look.px(16);
        const int buttonH = kit::linePitch(look, theme::type::kBody) + look.px(24);
        const auto check = [&](const QString& what) {
            const TextDialog::Geometry g = d->measured();
            const QString report = where + QStringLiteral(", ") + what + QStringLiteral(": window ") + QString::number(d->width()) + QLatin1Char('x') + QString::number(d->height()) +
                                   QStringLiteral(", card y ") + QString::number(g.card.top()) + QStringLiteral("..") + QString::number(g.card.bottom()) + QStringLiteral(" (") +
                                   QString::number(g.card.height()) + QStringLiteral(" high), hint lines ") + QString::number(g.hintLines) + QLatin1Char('/') + QString::number(g.hintLinesFull) +
                                   QStringLiteral(", message lines ") + QString::number(g.messageLines) + (g.slotReserved ? QStringLiteral(", slot RESERVED") : QStringLiteral(", slot not reserved")) + QStringLiteral(", small line ") + QString::number(pitch) + QStringLiteral(" px");
            qInfo().noquote() << "TEXTDIALOG" << report;
            QVERIFY2(d->rect().contains(g.card), qPrintable(report + QStringLiteral(" -- the card is not inside the window")));
            for (const QRect& r : {g.field, g.save, g.cancel}) QVERIFY2(g.card.contains(r), qPrintable(report + QStringLiteral(" -- the field or a button is outside the card")));
            QVERIFY2(d->rect().contains(g.save) && d->rect().contains(g.cancel), qPrintable(report + QStringLiteral(" -- a button is outside the window")));
            QVERIFY2(g.field.height() >= fieldH && g.save.height() >= buttonH && g.cancel.height() >= buttonH, qPrintable(report + QStringLiteral(" -- the field or a button is cut")));
            QVERIFY2(!g.save.intersects(g.cancel) && g.save.top() > g.field.bottom(), qPrintable(report + QStringLiteral(" -- the buttons are not below the field, side by side")));
            // the hint gives way last line first, and only when one more line would not fit
            QVERIFY2(g.hintLines <= g.hintLinesFull && g.hintLines >= 0, qPrintable(report));
            // (with no message: with one, the hint also gives up the room the message takes, ruling 793)
            if (g.messageLines == 0 && g.hintLines < g.hintLinesFull)
                QVERIFY2(g.card.height() + pitch > d->height(), qPrintable(report + QStringLiteral(" -- a hint line was dropped that would have fitted")));
        };
        check(QStringLiteral("no message"));
        const TextDialog::Geometry none = d->measured();
        QVERIFY(none.messageLines == 0);
        // the Arabic form of the layout line instead of the Latin one: nothing moves (the room of the hint is the longer of its two forms)
        d->edit()->setText(QStringLiteral("صلاة الجمعة في الساعة الواحدة"));
        QVERIFY(d->shownHint().startsWith(str(Str::TypeHint)));
        const TextDialog::Geometry arabic = d->measured();
        QVERIFY2(arabic.card == none.card && arabic.field == none.field && arabic.save == none.save && arabic.cancel == none.cancel,
                 qPrintable(where + QStringLiteral(": the layout moved with the other form of the hint")));
        d->edit()->setText(QStringLiteral("Friday prayer is at one"));
        // a phone writes the announcement while this one is typed: the first save says it in the longest sentence of the dialog and keeps everything
        QVERIFY(f.cfg().update([](config::Config& c) { c.announcementText = QStringLiteral("إعلان من الجوال"); }).ok());
        d->submit();
        QCOMPARE(d->error(), str(Str::TextChanged));
        QVERIFY(d->measured().messageLines > 0);
        check(QStringLiteral("longest message"));
        QVERIFY2(d->measured().messageLines > 0, "the message stays whatever the hint gives up");
        // ruling 793: «حفظ» and «إلغاء» (and the card) stand where they stood when the message came; where the slot is kept free the field does too
        const TextDialog::Geometry with = d->measured();
        QVERIFY2(with.save == none.save && with.cancel == none.cancel && with.card == none.card,
                 qPrintable(where + QStringLiteral(": the buttons or the card moved when the message came (slot ") + (with.slotReserved ? QStringLiteral("reserved") : QStringLiteral("not reserved")) +
                            QStringLiteral(", hint lines ") + QString::number(none.hintLines) + QStringLiteral(" -> ") + QString::number(with.hintLines) + QLatin1Char(')')));
        QCOMPARE(with.slotReserved, none.slotReserved);
        if (with.slotReserved) QVERIFY2(with.field == none.field && with.hintLines == none.hintLines, qPrintable(where + QStringLiteral(": the field or the hint moved with the slot reserved")));
        QCOMPARE(f.ov().top(), static_cast<shell::Overlay*>(d));
    }

private:
    HeavyTiming timing_;
};

QTEST_MAIN(TestSettingsFit)
#include "test_settings_fit.moc"
