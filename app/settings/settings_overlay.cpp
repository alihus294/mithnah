#include "settings/settings_overlay.h"

#include <QDir>
#include <QFontMetricsF>
#include <QHash>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <limits>

#include "errors/catalogue.h"
#include "settings/file_chooser.h"
#include "shell/main_window.h"
#include "shell/error_presenter.h"
#include "text/arabic_digits.h"
#include "text/text_style.h"

namespace mithnah::settings {

namespace {

constexpr int kStepFlushMs = 400;
// The time tab's clock: the box of the date (34) and of the time (58 or 88) is not a number: it is the INK of everything that line can show at the size it is drawn
// in (the digits, the colon, «ص» and «م»; the weekdays, the months and the digits of a date), measured from the font round the baseline (kit::inkSpan), so what hangs
// below the baseline is never under the next line and nothing above it is a spare box (ruling 749).
// The sizes of this screen (design px at 1920x1080; the text sizes are multiplied by the operator's text size). kClose is the second, smaller set, used by the
// time and update sections alone and only where the large one would push a step below the view (ruling 706).
struct Sizes {
    double section, label, note, clockDate;
    int inset;    ///< the horizontal inset of what a row paints: a sentence's height is measured with the same one
    int value;    ///< the width of a stepper's value (a text size: it grows with it)
};
constexpr Sizes kLarge{kit::kNoteText, kit::kRowText, kit::kNoteText, kit::kRowText, 28, 67};
constexpr Sizes kClose{30, 32, 28, 34, 14, 56};
const Sizes& sizesFor(bool large) { return large ? kLarge : kClose; }

constexpr int kSideWidth = 530;    ///< the list of sections at the right
constexpr double kSideTitle = 52, kSideItem = 38, kSideNote = 28;   ///< its texts: one size in every section
constexpr int kRowHeight = 75;     ///< a row, as a text size: 94 at "large" on 1920x1080
constexpr int kBandHeight = 78;    ///< the line of «إغلاق», which the first group's heading shares
constexpr int kHeadHeight = 53;    ///< a later heading
constexpr int kMinNameText = 24;   ///< a section's long name, or a date beside another, shrinks down to this, it never wraps

/// The size of `design` in the set `z`: rows, headings and the stepper's buttons shrink with the labels.
double scaled(const Sizes& z, double design) { return design * z.label / kit::kRowText; }

/// The words of this screen: kit::drawFit, raised to the middle of their row.
void drawWords(QPainter* p, const kit::Look& look, const QRect& rect, const QString& s, double designPx, double minDesignPx, const QColor& color, Qt::Alignment align,
               bool strong = false) {
    kit::drawFit(p, look, rect, s, designPx, minDesignPx, color, align, strong, true);
}

/// The painted part of a row that is a button (and the part a click counts on).
QRect buttonRect(const Row& row, const QRect& r, const kit::Look& look, bool large) {
    const int side = row.half || row.third ? 0 : look.px(sizesFor(large).inset);
    return r.adjusted(side, look.px(5), -side, -look.px(5));
}

/// A sentence of an information row, and the pitch of its lines. The app's own words stand close; the line of the support contact holds typed words and keeps
/// the full room.
bool snugSentence(const Row& row) { return row.id != QLatin1String("time.contact"); }
double sentenceSize(const Row& row, const Sizes& z) { return row.lead ? z.label : z.note; }
text::TextStyle sentenceStyle(const kit::Look& look, const Row& row, const Sizes& z, const QColor& color) {
    return snugSentence(row) ? kit::noteStyle(look, sentenceSize(row, z), color) : kit::style(look, sentenceSize(row, z), color);
}
int sentencePitch(const kit::Look& look, const Row& row, const Sizes& z) { return std::max(1, kit::linePitch(look, sentenceSize(row, z), snugSentence(row))); }

int labelCaptionHeight(const kit::Look& look, const Sizes& z) { return kit::linePitch(look, z.note); }

/// The room one line of `text` takes at a design size, with a little to spare so that a box of this width never wraps it.
int textWidth(const kit::Look& look, double designPx, const QString& s, bool strong = false) {
    text::TextStyle st = text::uiStyle(look.textPx(designPx));
    if (strong) st.weight = text::kStrong;
    return static_cast<int>(std::ceil(QFontMetricsF(text::makeFont(st)).horizontalAdvance(s))) + st.pixelSize / 2;
}

/// The design size the time of a Clock row is drawn in (compact: a warning is on the screen).
double clockTimeSize(bool compact) { return compact ? 58 : 88; }
QString arabicIndicDigits() {
    QString digits;
    for (int i = 0; i < 10; ++i) digits += QChar(0x0660 + i);
    return digits;
}
/// Everything the time line can show: the clock's digits (always Arabic-Indic: clockTimeText runs every time through toArabicIndic, so Latin digits never reach this
/// line), the colon and the two letters after the time. A FIXED union: the row's height never follows the minute that is shown.
kit::InkSpan clockTimeSpan(const kit::Look& look, bool compact) {
    static QHash<int, kit::InkSpan> cache;   // by pixel size: the samples are fixed (the strings are constants of the build)
    const int px = look.textPx(clockTimeSize(compact));
    if (const auto it = cache.constFind(px); it != cache.constEnd()) return it.value();
    // The smallest set with the union of every time the line can show: no glyph of a clock changes its height with its neighbours (a test measures many whole times
    // and compares: theBoxOfTheTimeAndDateLinesIs...). Four strings: it is measured once per size, on an old PC, when the tab first lays out.
    const QStringList samples{arabicIndicDigits(), QStringLiteral(":"), str(Str::TimeAm), str(Str::TimePm)};
    return cache.insert(px, kit::inkSpan(look, clockTimeSize(compact), samples)).value();
}
/// Everything the date line can show: the seven weekdays, the twelve months, the digits of the day and the year.
kit::InkSpan clockDateSpan(const kit::Look& look, const Sizes& z) {
    static QHash<int, kit::InkSpan> cache;
    const int px = look.textPx(z.clockDate);
    if (const auto it = cache.constFind(px); it != cache.constEnd()) return it.value();
    // The smallest set with the union of every date: the ten digits, the seven weekdays, the twelve months (the test measures every weekday with every month and compares)
    QStringList samples{arabicIndicDigits()};
    for (int d = 0; d < 7; ++d) samples << weekdayName(d);
    for (int m = 1; m <= 12; ++m) samples << monthName(m);
    return cache.insert(px, kit::inkSpan(look, z.clockDate, samples)).value();
}
int clockGapOf(const kit::Look& look) { return look.px(8); }
int clockCaptionHeight(const Row& row, const kit::Look& look, const Sizes& z) { return row.hint.isEmpty() ? 0 : labelCaptionHeight(look, z); }
int clockDateHeight(const Row& row, const kit::Look& look, const Sizes& z) { return row.label.isEmpty() ? 0 : clockDateSpan(look, z).height(); }   // two times side by side: no date line
int clockTimeHeight(const Row& row, const kit::Look& look) { return clockTimeSpan(look, row.compact).height(); }
/// The date at the right and the time at the left of ONE line: where there is one clock, with no caption, and the row is wide enough for both.
bool clockOnOneLine(const Row& row, int width, const kit::Look& look, const Sizes& z) {
    if (row.label.isEmpty() || !row.hint.isEmpty() || row.half) return false;
    return textWidth(look, z.clockDate, row.label) + textWidth(look, clockTimeSize(row.compact), row.value) + 3 * look.px(z.inset) <= width;
}
/// The height of a Clock row: its lines, with the gap above the caption, above the time and under it (on one line: the taller of the two, between two gaps).
int clockHeight(const Row& row, int width, const kit::Look& look, const Sizes& z) {
    if (clockOnOneLine(row, width, look, z)) return std::max(clockDateHeight(row, look, z), clockTimeHeight(row, look)) + 2 * clockGapOf(look);
    return clockCaptionHeight(row, look, z) + clockDateHeight(row, look, z) + clockTimeHeight(row, look) + 3 * clockGapOf(look);
}
struct ClockGeom {
    QRect caption, date, time;
    bool oneLine = false;
};
/// The boxes of the lines inside the Clock row's rectangle `r` (in whatever coordinates `r` is). The one place both the painter and the accessors take them from.
ClockGeom clockGeom(const Row& row, const QRect& r, const kit::Look& look, const Sizes& z) {
    const int gap = clockGapOf(look);
    ClockGeom g;
    int y = r.top() + gap;
    if (clockOnOneLine(row, r.width(), look, z)) {
        g.oneLine = true;
        const int pad = look.px(z.inset);
        const int dateH = clockDateHeight(row, look, z), timeH = clockTimeHeight(row, look), h = std::max(dateH, timeH);
        const int timeW = textWidth(look, clockTimeSize(row.compact), row.value);
        g.time = QRect(r.left() + pad, y + (h - timeH) / 2, timeW, timeH);
        g.date = QRect(g.time.right() + 1 + pad, y + (h - dateH) / 2, r.width() - timeW - 3 * pad, dateH);
        return g;
    }
    if (const int h = clockCaptionHeight(row, look, z)) {
        g.caption = QRect(r.left(), y, r.width(), h);
        y += h;
    }
    if (const int h = clockDateHeight(row, look, z)) {
        g.date = QRect(r.left(), y, r.width(), h);
        y += h;
    }
    y += gap;
    g.time = QRect(r.left(), y, r.width(), clockTimeHeight(row, look));
    return g;
}
/// One line of a Clock row, drawn: the painter calls this for each of the three, and the accessors of the tests call it on an empty image (one path for both).
void paintClockPart(QPainter* p, const Row& row, ClockPart part, const QRect& r, const kit::Look& look, const Sizes& z) {
    const ClockGeom g = clockGeom(row, r, look, z);
    switch (part) {
        case ClockPart::Caption:   // which time it is («وقت الشاشة» / «وقت ويندوز») when two show side by side
            if (!row.hint.isEmpty()) kit::drawLine(p, g.caption, row.hint, kit::style(look, z.note, look.pal.accent, Qt::AlignHCenter));
            break;
        case ClockPart::Date:
            if (!row.label.isEmpty()) {
                double size = z.clockDate;   // two times side by side leave each date half the width: it shrinks, it is never cut
                while (size > kMinNameText && textWidth(look, size, row.label) > g.date.width()) size -= 1;
                kit::drawInkLine(p, g.date, row.label, kit::style(look, size, look.pal.textSecondary, g.oneLine ? Qt::AlignRight : Qt::AlignHCenter), clockDateSpan(look, z));
            }
            break;
        case ClockPart::Time:
            kit::drawInkLine(p, g.time, row.value, kit::style(look, clockTimeSize(row.compact), look.pal.accentBright, g.oneLine ? Qt::AlignLeft : Qt::AlignHCenter),
                             clockTimeSpan(look, row.compact));
            break;
    }
}

/// A row whose value is what it holds now (its list or its text dialog changes it): the value is in the accent, and «لا شيء» stands for an empty one.
bool twoLine(const Row& r) { return r.kind == RowKind::Choice || r.kind == RowKind::Text; }
/// An answer about the time (and «لا»): drawn as a button on the group's ground, not as a row of it.
bool drawnAsButton(const Row& r) {
    return r.kind == RowKind::Action && (r.half || r.third || r.answersTime || r.id == QLatin1String("time.confirm") || r.id == QLatin1String("time.no"));
}
/// Opens something (a list, a dialog, a panel): it carries a small chevron at its left end.
bool opensSomething(const Row& r) { return (r.kind == RowKind::Action && !drawnAsButton(r)) || r.kind == RowKind::Choice || r.kind == RowKind::Text; }
/// A row of a group that a hairline parts from the row above it; a sentence, a clock and a button are not.
bool ruled(const Row& r) {
    if (r.kind == RowKind::Info) return !r.label.isEmpty();
    return r.kind != RowKind::Clock && r.kind != RowKind::Header && !drawnAsButton(r);
}

void fillRounded(QPainter* p, const QRect& r, double radius, const QColor& color) {
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    p->setPen(Qt::NoPen);
    p->setBrush(color);
    p->drawRoundedRect(r, radius, radius);
    p->restore();
}

}  // namespace

QString timeStillText(unsigned warnings) {
    if (time::trustOf(warnings) == time::TimeTrust::Unset) return str(Str::TimeStillOld);   // the level is trustOf's (ruling 807); the zone bit below only chooses the words
    if (warnings & time::kTimeWarningOsOffsetDisagrees) return str(Str::TimeStillZone);
    return str(Str::TimeStillWarn);
}

const shell::KeyMap& SettingsOverlay::helpKeys() {
    static const shell::KeyMap map = [] {
        shell::KeyMap k;
        k.add({Qt::Key_Up}, QStringLiteral("up"), str(Str::KeyUp));
        k.add({Qt::Key_Down}, QStringLiteral("down"), str(Str::KeyDown));
        k.add({Qt::Key_Left}, QStringLiteral("more"), str(Str::KeyMore));
        k.add({Qt::Key_Right}, QStringLiteral("less"), str(Str::KeyLess));
        k.add({Qt::Key_Return, Qt::Key_Enter, Qt::Key_Space}, QStringLiteral("activate"), str(Str::KeyActivate));
        k.add({Qt::Key_PageDown}, QStringLiteral("nextTab"), str(Str::KeyNextTab));
        k.add({Qt::Key_PageUp}, QStringLiteral("prevTab"), str(Str::KeyPrevTab));
        k.add({Qt::Key_Home}, QStringLiteral("first"), str(Str::KeyFirst));
        k.add({Qt::Key_End}, QStringLiteral("last"), str(Str::KeyLast));
        return k;
    }();
    return map;
}

SettingsOverlay::SettingsOverlay(shell::FeatureHost& host, SettingsHub* hub, QWidget* parent)
    : shell::Overlay(QString::fromLatin1(shell::ids::kSettings), shell::level::kSettings, parent),
      host_(host),
      hub_(hub),
      gate_(&host.secrets),
      model_(ModelEnv{&host.config, &host.secrets, &host.clock, &host.osClock, hub, host.dataDir, [&host] { return host.timeSource(); }, library::LibraryService::find(&host.window)}),
      panel_(new PinEntryPanel(&host.theme, this)) {
    keys_ = helpKeys();

    panel_->setTexts(str(Str::GateTitle), str(Str::GateText), str(Str::GateHint));
    connect(panel_, &PinEntryPanel::submitted, this, [this](const QString& pin) { submitGatePin(pin); });
    connect(panel_, &PinEntryPanel::cancelled, this, [this] { emit closeRequested(); });
    connect(panel_, &PinEntryPanel::retryRequested, this, [this] { applyGate(gate_.retry(host_.config.config().supportContact)); });
    panel_->setHelpOffer([] { return true; });   // the gate always asks for the PIN that exists (UX-D10)
    connect(panel_, &PinEntryPanel::helpRequested, this, [this] { host_.overlays().open(QString::fromLatin1(shell::ids::kPinHelp)); });

    stepTimer_.setSingleShot(true);
    stepTimer_.setInterval(kStepFlushMs);
    connect(&stepTimer_, &QTimer::timeout, this, [this] { flushPending(); });
    clockTimer_.setSingleShot(true);
    connect(&clockTimer_, &QTimer::timeout, this, [this] { refreshClock(); });
    connect(&host_.config, &config::ConfigStore::changed, this, [this] { update(); });
    connect(&host_.config, &config::ConfigStore::stateChanged, this, [this] { update(); });
    connect(&host_.theme, &theme::ThemeController::changed, this, [this] { update(); });
    connect(&host_.secrets, &security::SecretsStore::devicesChanged, this, [this] { update(); });
    connect(&host_.secrets, &security::SecretsStore::pinStateChanged, this, [this] { update(); });
    connect(&host_.window, &shell::MainWindow::screensChanged, this, [this] { update(); });
    connect(hub_, &SettingsHub::updateBackendChanged, this, [this] { update(); });
    connect(hub_->update(), &UpdateBackend::changed, this, [this] { update(); });

    // The time may have changed without a key at this screen: after a phone's proposal was applied or ended (the panel closing), and when the window
    // is active again after Windows' own dialog. The tab reads again each time (the guard under the buttons also looks, but the screen should be right).
    auto wireProposals = [this] { connect(hub_->timeProposals(), &TimeProposalBackend::changed, this, &SettingsOverlay::onProposalsChanged, Qt::UniqueConnection); };
    wireProposals();
    connect(hub_, &SettingsHub::timeProposalBackendChanged, this, wireProposals);
    // on the application's window itself, not on window(): an overlay is built with no parent and reparented when it opens, so window() is this widget here
    host_.window.installEventFilter(this);
    // Every card that closes (the phone's time panel, the USB card, a PIN prompt ...) may have closed under a press whose second half now falls on the tab: the
    // tab holds its buttons back whatever closed (review S1; one rule for every card, nobody has to know the tab is beneath).
    connect(&host_.overlays(), &shell::OverlayManager::closed, this, [this](const QString&) { timeGuard_.hold(); });
    // A toast lies above everything, closes on one press and is no overlay (review T1: the stick's «update is ready», the guard's own refusal): its second press
    // falls on the tab as well, so its dismissal holds the buttons back too.
    connect(&host_.toasts(), &shell::ToastHost::dismissed, this, [this](const QString&) { timeGuard_.hold(); });
    // the list and the key line make room for a message while it is up (currentView)
    connect(&host_.toasts(), &shell::ToastHost::changed, this, [this] { update(); });

    applyGate(gate_.probe(host_.config.config().supportContact));
}

// A proposal that came, was answered or ended: the panel that covered the tab may have closed under a press, and the next press of the same click (the second of a
// double click) falls on the button beneath. The tab holds its buttons back every time, whether or not the reading changed (review R1, ruling 735).
void SettingsOverlay::onProposalsChanged() {
    timeGuard_.hold();
    refreshClock();
}

int SettingsOverlay::timeScreenKey() const {
    const std::optional<SettingsModel::ClockView>& v = model_.clockView();
    const bool sameDay = v && v->windowsWall && v->windowsWall->date == v->wall.date;
    const Fit form = fit();   // the close sizes move the answers too
    return model_.clockShape() * 100 + (form.large ? 0 : 50) + form.level * 10 + (sameDay ? 1 : 0);
}

bool SettingsOverlay::eventFilter(QObject* watched, QEvent* event) {
    // Every activation of the window holds the buttons back: a click or key that only wakes the window never answers a time question, whatever the re-read finds
    // (ruling 735: the operator comes back from Windows' own dialog, behind which the minute reading may already have caught the new time)
    if (event->type() == QEvent::WindowActivate && watched == &host_.window) {
        timeGuard_.hold();
        refreshClock();
    }
    return shell::Overlay::eventFilter(watched, event);
}

void SettingsOverlay::applyGate(const GateStatus& s) {
    gate_status_ = s;
    open_ = s.open();
    if (open_) {
        model_.unlock();
        panel_->hide();
        ensureFocus(currentRows());
        // While the clock is not set the wall shows no prayer times, and «الوقت» is the one tab that mends it: settings opens there (1.0.6, E-1a). Only Unset:
        // a doubt is asked about on the wall and leaves the times up. The focus is never on a button that confirms a time (ensureFocus).
        if (model_.clockIsUnset()) {
            timeGuard_.hold();   // the second press of a double click on «الإعدادات» falls on this tab, where Windows' time may be offered
            setTab(Tab::Time);
        }
    } else {
        panel_->setMessage(s.message);
        panel_->setMode(s.kind == GateStatus::Kind::Unavailable ? PinEntryPanel::Mode::Unavailable : PinEntryPanel::Mode::Entry);
        panel_->clearPin();
        panel_->setGeometry(rect());
        panel_->show();
    }
    update();
}

void SettingsOverlay::submitGatePin(const QString& pin) {
    if (open_ || gate_.checking()) return;   // one check at a time; a second Enter while the first is out does nothing
    // The check takes about a second on a weak PC, so it runs off the UI thread (rulings 4, 67, 68): "checking" is painted first, the
    // answer comes back here, and closing the screen drops it (aboutToClose) so a late "granted" can never open a closed screen.
    panel_->setChecking(true);
    QPointer<SettingsOverlay> self(this);
    gate_.attemptAsync(pin, [self](const GateStatus& s) {
        if (!self) return;
        self->panel_->setChecking(false);
        self->applyGate(s);
    }, host_.config.config().supportContact);
}

// ---- rows and focus --------------------------------------------------------------------------------------------------------------

SettingsOverlay::Fit SettingsOverlay::fit() const {
    if (!open_ || (tab_ != Tab::Time && tab_ != Tab::Update)) return {0, true};
    const kit::Look look(&host_.theme, window()->size());
    if (tab_ == Tab::Update) {
        // The update's status line, the line under it and its button are read together: where the large sizes make them higher than the list, the close ones.
        // This hangs on the rows that are there, never on the focus, so the size does not change as the focus moves.
        const QVector<Row> rows = model_.rows(tab_);
        const Layout l = computeLayout(rows, look, {0, true});
        int top = -1, bottom = -1;
        for (int i = 0; i < rows.size() && i < static_cast<int>(l.rows.size()); ++i) {
            if (rows[i].id == QLatin1String("update.status")) top = l.rows[i].rect.top();
            if (top >= 0 && rows[i].id.startsWith(QLatin1String("update."))) bottom = l.rows[i].rect.bottom();
        }
        return {0, top < 0 || bottom - top + 1 <= l.viewport.height()};
    }
    const QVector<Row> first = model_.rows(Tab::Time, 0);
    const bool open = std::any_of(first.begin(), first.end(), [](const Row& r) { return r.lead; });
    if (open) {
        // Question, date, times and answers never shrink (consultation 5): the large sizes at every level before the close ones. «ضبط الوقت هنا» is wanted in
        // view too, but is no reason to shrink them.
        for (const bool large : {true, false}) {
            for (const bool coreOnly : {false, true}) {
                for (int level = 0; level <= 4; ++level) {
                    const QVector<Row> rows = model_.rows(Tab::Time, level);
                    if (essentialFits(rows, computeLayout(rows, look, {level, large}), coreOnly)) return {level, large};
                }
            }
        }
    } else {
        // At each level the large sizes first, then the close ones: the text shrinks before the screen gives up one more thing.
        for (int level = 0; level <= 4; ++level) {
            const QVector<Row> rows = model_.rows(Tab::Time, level);
            for (const bool large : {true, false})
                if (essentialFits(rows, computeLayout(rows, look, {level, large}))) return {level, large};
        }
    }
    return {4, false};   // nothing more may yield: the rest is for the director (ruling 706 e)
}

int SettingsOverlay::fitLevel() const { return fit().level; }

double SettingsOverlay::clockDateDesignPx() const { return sizesFor(fit().large).clockDate; }

int SettingsOverlay::fontPixels(double designPx) const {
    const kit::Look look(&host_.theme, window()->size());
    return look.textPx(designPx);
}

int SettingsOverlay::clockTimeBoxHeight(bool compact) const {
    const kit::Look look(&host_.theme, window()->size());
    return clockTimeSpan(look, compact).height();
}

int SettingsOverlay::clockDateBoxHeight() const {
    const kit::Look look(&host_.theme, window()->size());
    return clockDateSpan(look, sizesFor(fit().large)).height();
}

namespace {
/// An image of the row's size with `margin` rows of room all round (so that ink that leaves the row is still seen), and the part drawn on it by the painter's helper at
/// the row's place in it. (Only the row's own pixels are scanned or compared: the tests call this many times per cell.)
QImage clockPartOnImage(const Row& row, ClockPart part, const QRect& rowRect, const kit::Look& look, const Sizes& z, int margin) {
    QImage img(rowRect.size() + QSize(2 * margin, 2 * margin), QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    {
        QPainter p(&img);
        p.setRenderHint(QPainter::Antialiasing);   // as the tab's own painter sets it
        paintClockPart(&p, row, part, QRect(QPoint(margin, margin), rowRect.size()), look, z);
    }
    return img;
}

/// The bounding box of the pixels of `img` that are not transparent, in the coordinates of the row (the image has `margin` rows of room round it); null for none.
QRect inkBoundsOf(const QImage& img, int margin, const QPoint& rowTopLeft) {
    int top = img.height(), bottom = -1, left = img.width(), right = -1;
    for (int y = 0; y < img.height(); ++y) {
        const QRgb* line = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        for (int x = 0; x < img.width(); ++x) {
            if (qAlpha(line[x]) == 0) continue;
            top = std::min(top, y);
            bottom = std::max(bottom, y);
            left = std::min(left, x);
            right = std::max(right, x);
        }
    }
    if (bottom < 0) return QRect();
    return QRect(QPoint(left - margin, top - margin), QPoint(right - margin, bottom - margin)).translated(rowTopLeft);
}
}  // namespace

QVector<SettingsOverlay::RowReport> SettingsOverlay::rowReports() const {
    QVector<RowReport> out;
    const kit::Look look(&host_.theme, window()->size());
    const View view = currentView(look);
    const Sizes& z = sizesFor(view.l.large);
    for (const RowGeom& g : view.l.rows) {
        const Row& r = view.rows[g.index];
        RowReport rep;
        rep.id = r.id;
        rep.kind = r.kind;
        rep.rect = g.rect.translated(view.l.viewport.left(), view.l.viewport.top() - scroll_);
        if (r.kind == RowKind::Info && r.label.isEmpty()) {
            const int textW = g.rect.width() - 2 * look.px(z.inset);
            rep.linePitch = sentencePitch(look, r, z);
            rep.lines = std::max(1, kit::blockHeight(hintFor(r, textW, look, view.l.large), sentenceStyle(look, r, z, look.pal.textMuted), textW) / rep.linePitch);
        }
        out.push_back(rep);
    }
    return out;
}

SettingsOverlay::ClockReport SettingsOverlay::clockReport(const QString& rowId) const {
    ClockReport out;
    const kit::Look look(&host_.theme, window()->size());
    const View view = currentView(look);
    for (const RowGeom& g : view.l.rows) {
        const Row& row = view.rows[g.index];
        if (row.id != rowId || row.kind != RowKind::Clock) continue;
        out.row = g.rect.translated(view.l.viewport.left(), view.l.viewport.top() - scroll_);
        const Sizes& z = sizesFor(view.l.large);
        const ClockGeom geom = clockGeom(row, out.row, look, z);
        const int margin = kit::linePitch(look, clockTimeSize(row.compact));
        const ClockPart parts[] = {ClockPart::Caption, ClockPart::Date, ClockPart::Time};
        const QRect boxes[] = {geom.caption, geom.date, geom.time};
        for (int i = 0; i < 3; ++i) {
            out.box[i] = boxes[i];
            if (boxes[i].isNull()) continue;
            out.ink[i] = inkBoundsOf(clockPartOnImage(row, parts[i], out.row, look, z, margin), margin, out.row.topLeft());
        }
        out.timeAlone = clockPartOnImage(row, ClockPart::Time, out.row, look, z, 0);
        break;
    }
    return out;
}

int SettingsOverlay::clockDigitsHeight(bool compact) const {
    const kit::Look look(&host_.theme, window()->size());
    return kit::linePitch(look, clockTimeSize(compact));
}

void SettingsOverlay::endPhoneQuestion() {
    TimeProposalBackend* backend = hub_->timeProposals();
    const std::optional<TimeProposalInfo> cur = backend->current();
    if (cur) backend->decline(cur->id);   // its `changed` closes the panel, and a key pressed next answers nothing
}

bool SettingsOverlay::essentialFits(const QVector<Row>& rows, const Layout& l, bool coreOnly) const {
    const bool xl = host_.theme.textSize() == QLatin1String("x-large");
    for (const RowGeom& g : l.rows) {
        const int e = rows[g.index].essential;
        if (e == 0 || (e == 2 && (xl || coreOnly))) continue;
        if (g.rect.bottom() >= l.viewport.height()) return false;
    }
    return true;
}

QString SettingsOverlay::labelFor(const Row& row, int buttonWidth, const kit::Look& look, bool large) const {
    if (!row.third || row.shortLabel.isEmpty()) return row.label;
    const kit::Look& lk = look;
    const double size = sizesFor(large).label;
    text::TextStyle st = kit::style(lk, size, lk.pal.textPrimary, Qt::AlignHCenter);
    st.weight = text::kStrong;   // the focused button's, so the words do not change as the focus moves
    // one line is what fits: a longer label would be cut at the button's edge
    return kit::blockHeight(row.label, st, buttonWidth) <= kit::linePitch(lk, size) ? row.label : row.shortLabel;
}

QString SettingsOverlay::hintFor(const Row& row, int width, const kit::Look& look, bool large) const {
    if (row.shortLabel.isEmpty() || row.kind != RowKind::Info) return row.hint;
    const Sizes& z = sizesFor(large);
    return kit::blockHeight(row.hint, sentenceStyle(look, row, z, look.pal.textMuted), width) <= sentencePitch(look, row, z) ? row.hint : row.shortLabel;
}

bool SettingsOverlay::moreLiesBelow() const {
    if (!open_) return false;
    const kit::Look look(&host_.theme, window()->size());
    return moreLiesBelow(currentView(look).l);   // the very condition paintEvent draws the scroll mark by
}

QVector<Row> SettingsOverlay::currentRows() const { return open_ ? rowsAt(fitLevel()) : QVector<Row>(); }

SettingsOverlay::View SettingsOverlay::currentView(const kit::Look& look) const {
    View v;
    if (!open_) {
        v.l = computeLayout(v.rows, look, {0, true});
        return v;
    }
    const Fit form = fit();   // once: fit() lays the whole tab out up to ten times
    v.rows = rowsAt(form.level);
    v.l = computeLayout(v.rows, look, form);
    v.listHeight = v.l.viewport.height();
    // A message at the foot of the window (it stands left of the list of sections) would cover the last row: while it is up the rows end above it, so the
    // focused row is scrolled clear of it. Only here: the fit (sizes and spacing) does not change under a message.
    if (const shell::ToastHost& toast = host_.toasts(); toast.isShowing()) {
        const int top = mapFrom(window(), toast.pos()).y() - look.px(theme::space::k2);
        v.l.viewport.setHeight(std::clamp(top - v.l.viewport.top(), 0, v.l.viewport.height()));
    }
    return v;
}

QVector<Row> SettingsOverlay::rowsAt(int level) const {
    QVector<Row> rows = model_.rows(tab_, level);
    if (!pendingId_.isEmpty()) {
        for (Row& r : rows) {
            if (r.id == pendingId_ && r.kind == RowKind::Stepper) {
                r.step = pendingValue_;
                r.value = text::ltrIsolate(text::toArabicIndic(QString::number(pendingValue_)));
            }
        }
    }
    return rows;
}

int SettingsOverlay::focusPlace(const QVector<Row>& rows) const {
    int line = -1;
    for (int i = 0; i < rows.size(); ++i) {
        if (rows[i].id == focusId_) return i;
        if (rows[i].id == QLatin1String("update.status") || rows[i].id == QLatin1String("update.wait")) line = i;
    }
    return focusId_ == QLatin1String("update.action") || focusId_ == QLatin1String("update.install") ? line : -1;
}

void SettingsOverlay::ensureFocus(const QVector<Row>& rows) {
    const int place = focusPlace(rows);
    if (place >= 0 && (rows[place].focusable() || rows[place].id != focusId_)) return;
    focusId_.clear();
    // a button that confirms a time is never what Enter does on a tab that has just opened (ruling 151): the focus starts on the first control that
    // does not, and on none when there is only such a button (an arrow key then reaches it, a deliberate move)
    for (const Row& r : rows) {
        if (r.focusable() && !r.answersTime) {
            focusId_ = r.id;
            return;
        }
    }
}

void SettingsOverlay::moveFocus(int delta) {
    heldScroll_ = -1;   // a focus move: the list is brought back inside its end
    const QVector<Row> rows = currentRows();
    const int place = focusPlace(rows);
    QVector<int> idx;
    int cur = -1;
    int lineAt = -1;   // the focus is on a line of text: how many controls stand before it
    for (int i = 0; i < rows.size(); ++i) {
        if (i == place && !rows[i].focusable()) lineAt = idx.size();
        if (!rows[i].focusable()) continue;
        if (i == place) cur = idx.size();
        idx.push_back(i);
    }
    if (idx.isEmpty()) return;
    if (lineAt == idx.size() && delta > 0) {   // no control after it: the arrow only scrolls to the end
        scroll_ = std::numeric_limits<int>::max() / 2;
        update();
        return;
    }
    if (lineAt >= 0) cur = delta > 0 ? lineAt - 1 : lineAt;
    const int wanted = cur < 0 && lineAt < 0 ? 0 : cur + delta;
    const int next = std::clamp(wanted, 0, static_cast<int>(idx.size()) - 1);
    focusId_ = rows[idx[next]].id;
    // Past the last (first) control the arrow scrolls to the end (start) of the list: text that follows the last control, such as the steps
    // to fix the Windows clock on the time tab, is reached with the same arrow keys, and nothing is left that only the mouse can reach.
    if (wanted > next) scroll_ = std::numeric_limits<int>::max() / 2;
    else if (wanted < next) scroll_ = 0;
    update();
}

bool SettingsOverlay::scrolledToFocus() {
    if (!open_) return false;
    const kit::Look look(&host_.theme, window()->size());
    const View view = currentView(look);
    const QVector<Row>& rows = view.rows;
    const Row* row = nullptr;
    for (const Row& r : rows)
        if (r.id == focusId_ && r.focusable()) row = &r;
    if (!row || row->id == QLatin1String("update.action")) return false;   // «افحص الآن» checks at once: a check blanks nothing (ruling 855 Q7)
    // A focus that has just moved and is not painted yet is brought into view by that paint: the key is about the row he moved to. An answer about the time and
    // an install wait for the row to be in view even then.
    if (focusSeen_ != focusId_ && !row->answersTime && !row->seenBeforeEnter) return false;
    const Layout& l = view.l;
    clampScroll(l);
    const int before = scroll_;
    ensureFocusVisible(l, rows);
    if (scroll_ == before) return false;   // fully in view: the key answers
    focusSeen_ = focusId_;
    update();
    return true;
}

void SettingsOverlay::focusRow(const QString& rowId) {
    focusId_ = rowId;
    focusSeen_.clear();   // asked for by name: the list scrolls to it when painted
    update();
}

// After «لا»: the first step under the answers comes into view and its control has the focus. Under a zone warning that is the zone's step, mended with Windows'
// own dialog; «اضبط التاريخ والوقت هنا» stands above it there and is passed over (ruling 693).
void SettingsOverlay::goToFirstStep() {
    const kit::Look look(&host_.theme, window()->size());
    const View view = currentView(look);
    const std::optional<SettingsModel::ClockView>& v = model_.clockView();
    const bool zone = v && (v->warnings & time::kTimeWarningOsOffsetDisagrees) != 0;
    int step = -1;
    int control = -1;
    bool below = false;
    for (int i = 0; i < view.rows.size() && control < 0; ++i) {
        const Row& r = view.rows[i];
        const bool sentence = r.id == QLatin1String("time.fix");
        const bool button = r.id == QLatin1String("time.set") || r.id == QLatin1String("time.open");
        if (r.id == QLatin1String("time.no")) below = true;
        if (!below) continue;
        if (step < 0 && (sentence || (button && !zone))) step = i;
        // a step in words is done with Windows' dialog, the button after it
        if (step >= 0 && button && (step == i || r.id == QLatin1String("time.open"))) control = i;
    }
    update();
    if (control < 0) return;
    focusId_ = view.rows[control].id;
    focusSeen_ = focusId_;   // the list goes to the step here, not to the control alone when it is painted
    showSpan(view, step, control);
}

void SettingsOverlay::showSpan(const View& view, int first, int last) {
    int top = -1;
    int bottom = -1;
    for (const RowGeom& g : view.l.rows) {
        if (g.index == first) top = g.rect.top();
        if (g.index == last) bottom = g.rect.bottom() + 1;
    }
    if (top < 0 || bottom < 0) return;
    const int height = view.l.viewport.height();
    if (bottom > scroll_ + height) scroll_ = bottom - height;
    if (top - view.l.band < scroll_) scroll_ = top - view.l.band;   // last: when both do not fit, the first is what he reads first
    scroll_ = std::clamp(scroll_, 0, std::max(0, view.l.contentHeight - height));
}

void SettingsOverlay::refreshClock() {
    clockTimer_.stop();
    if (!open_ || tab_ != Tab::Time) return;
    const int shape = model_.clockShape();
    const int screenBefore = timeScreenKey();
    model_.refreshClock();
    model_.expectManualSet();   // Windows' clock may be set without the button too: that is asked about as after it
    // a screen that changes while the tab is open (the minute reading: a question comes up, one time becomes two): the focus goes back to the answer
    // that does no harm, never stays on a button that confirms for an Enter that was meant for something else (ruling 151)
    if (timeScreenKey() != screenBefore || model_.clockMovedAtLastRefresh()) {
        // A tab that already had a reading and found it changed (the window active again after Windows' dialog, a proposal that ended, the minute reading)
        // refuses the buttons that confirm a time for a moment: the click that woke the window must not land on a time nobody has read. The first reading
        // of a tab and an ordinary running minute start nothing.
        if (shape != -1) timeGuard_.hold();
        focusId_.clear();
        ensureFocus(currentRows());
        focusSeen_ = focusId_;   // the screen under the operator's eyes does not jump to the control that has the focus now
    }
    // the next reading is when the minute changes on the clock just read (never while painting; a hidden tab reads nothing)
    const int secs = model_.clockView() ? model_.clockView()->wall.second : 0;
    clockTimer_.start(std::max(1000, (60 - secs) * 1000 + 50));
    update();
}

void SettingsOverlay::setTab(Tab tab) {
    if (!open_ || tab == tab_) return;
    flushPending();
    clockTimer_.stop();
    tab_ = tab;
    scroll_ = 0;
    focusId_.clear();
    refreshClock();   // does nothing unless this is the time tab
    ensureFocus(currentRows());
    focusSeen_ = focusId_;   // a tab opens at its top, on its default control, even when that control is below the view (ruling 691)
    update();
}

// ---- keys ------------------------------------------------------------------------------------------------------------------------

bool SettingsOverlay::handleKey(QKeyEvent* e) {
    if (!open_) {
        panel_->handleKey(e);
        return true;  // the gate swallows every key (Esc and the global keys never get here: the router handles them first)
    }
    return shell::Overlay::handleKey(e);
}

bool SettingsOverlay::onAction(const QString& a) {
    if (a == QLatin1String("up")) moveFocus(-1);
    else if (a == QLatin1String("down")) moveFocus(1);
    else if (a == QLatin1String("more")) arrowOnFocus(+1);
    else if (a == QLatin1String("less")) arrowOnFocus(-1);
    else if (a == QLatin1String("activate")) {
        if (!scrolledToFocus()) activateRow(focusId_);
    }
    else if (a == QLatin1String("nextTab")) setTab(static_cast<Tab>(std::min(kTabCount - 1, static_cast<int>(tab_) + 1)));
    else if (a == QLatin1String("prevTab")) setTab(static_cast<Tab>(std::max(0, static_cast<int>(tab_) - 1)));
    else if (a == QLatin1String("first")) moveFocus(-1000);
    else if (a == QLatin1String("last")) moveFocus(1000);
    else return false;
    return true;
}

bool SettingsOverlay::requestClose() {
    flushPending();
    return true;
}

void SettingsOverlay::aboutToClose() {
    host_.toasts().setRightInset(0);
    clockTimer_.stop();
    gate_.cancel();
    panel_->setChecking(false);
    flushPending();
}

// ---- results ---------------------------------------------------------------------------------------------------------------------

void SettingsOverlay::postInfo(const QString& key, const QString& title) {
    shell::ToastSpec t;
    t.key = key;
    t.kind = shell::ToastSpec::Kind::Info;
    t.title = title;
    t.durationMs = 5000;
    host_.toasts().post(t);
}

shell::ToastSpec SettingsOverlay::errorToast(const common::Error& e, const QString& supportContact) {
    struct Local {
        const char* code;
        Str text;
        Str hint;    ///< Str::kCount: the title says how to mend it already
        bool call;   ///< the person cannot mend it: the line that says whom to call follows
    };
    static const Local local[] = {
        {codes::kLocked, Str::ErrLocked, Str::ErrLockedHint, true},
        {codes::kFile, Str::ErrFile, Str::ErrFileHint, true},
        {codes::kImportInvalid, Str::ImportInvalid, Str::ImportInvalidHint, false},
        {codes::kImportCutShort, Str::ImportCutShort, Str::ImportCutShortHint, false},
        {codes::kImportNewer, Str::ImportNewer, Str::ImportNewerHint, true},   // the installer of the newer version comes from the support
        {codes::kImportOld, Str::ImportOld, Str::ImportOldHint, false},
        {codes::kImportTooBig, Str::ImportTooBig, Str::ImportTooBigHint, false},
        {codes::kLogoNotPng, Str::LogoNotPng, Str::LogoNotPngHint, false},
        {codes::kLogoTooBig, Str::LogoTooBig, Str::kCount, false},   // «اختر صورة أصغر»: the title is the instruction (ruling 535)
        {codes::kImamListFull, Str::ImamListFull, Str::kCount, false},   // the title says what to do
        {codes::kUnknownRow, Str::ErrSave, Str::ErrSaveHint, true},
        {codes::kClockUnavailable, Str::ErrClock, Str::ErrClockHint, true},
        {codes::kImportMarker, Str::ImportWriteFirst, Str::ImportWriteFirstHint, true},
    };
    for (const Local& l : local) {
        if (e.code == l.code) {
            shell::ToastSpec t;
            t.key = QString::fromStdString(e.code);
            t.kind = shell::ToastSpec::Kind::Error;
            t.title = str(l.text);
            if (l.hint != Str::kCount) t.hint = str(l.hint);
            // these have no support number of their own: only the line that says whom to call, the same one the catalogue's toasts end with (ruling 535)
            if (l.call) t.footer = shell::ErrorPresenter::contactLine(supportContact, false);
            t.durationMs = shell::ErrorPresenter::readingTimeMs(t.title, t.hint, t.footer);   // D2: long enough to read
            return t;
        }
    }
    return shell::ErrorPresenter::specFor(e.code, -1, supportContact);
}

void SettingsOverlay::present(const common::Error& e) { host_.toasts().post(errorToast(e, host_.config.config().supportContact)); }

void SettingsOverlay::report(const common::Status& status, const QString& okMessage) {
    if (!status.ok()) {
        present(status.error());
    } else if (!okMessage.isEmpty()) {
        postInfo(QStringLiteral("settings.info"), okMessage);
    }
    update();
}

// ---- actions ---------------------------------------------------------------------------------------------------------------------

void SettingsOverlay::flushPending() {
    stepTimer_.stop();
    if (pendingId_.isEmpty()) return;
    const QString id = pendingId_;
    const int v = pendingValue_;
    pendingId_.clear();
    report(model_.setStep(id, v));
}

void SettingsOverlay::arrowOnFocus(int delta) {
    bool beside = false;   // buttons that share a line: the arrow only moves the focus between them, and the list follows the focus
    for (const Row& r : currentRows())
        if (r.id == focusId_ && (r.half || r.third)) beside = true;
    if (!beside && scrolledToFocus()) return;
    adjustRow(focusId_, delta);
}

void SettingsOverlay::adjustRow(const QString& rowId, int delta) {
    if (!open_) return;
    const QVector<Row> rows = currentRows();
    const Row* row = nullptr;
    int at = -1;
    for (int i = 0; i < rows.size(); ++i)
        if (rows[i].id == rowId) {
            row = &rows[i];
            at = i;
        }
    if (!row || !row->enabled) return;
    if (row->third) {
        // three buttons in one line, the first at the right: the arrow that points left (more) goes to the next one, the one that points right to the one before
        int start = at;
        while (start > 0 && rows[start - 1].third) --start;
        const int target = (at - start) + (delta > 0 ? 1 : -1);
        if (target >= 0 && target < 3 && start + target < rows.size() && rows[start + target].third) focusRow(rows[start + target].id);
        return;
    }
    if (row->half) {
        // two buttons side by side: the arrow towards the other one moves the focus there (the first is at the right, the second at the left)
        const bool isFirst = at + 1 < rows.size() && rows[at + 1].half;
        const int other = isFirst ? at + 1 : at - 1;
        const bool towardsOther = isFirst ? delta > 0 : delta < 0;   // "more" is the Left key: from the first button (at the right) it leads to the second
        if (towardsOther && other >= 0 && other < rows.size() && rows[other].half) focusRow(rows[other].id);
        return;
    }
    switch (row->kind) {
        case RowKind::Stepper: {
            if (!pendingId_.isEmpty() && pendingId_ != rowId) flushPending();
            const int base = pendingId_ == rowId ? pendingValue_ : row->step;
            const int next = std::clamp(base + delta, row->min, row->max);
            pendingId_ = rowId;
            pendingValue_ = next;
            stepTimer_.start();
            update();
            break;
        }
        case RowKind::Choice:   // the list opens on the value in force, as with Enter: an arrow alone never changes the times or the wall (1.0.6, S-1)
            flushPending();
            chooseFor(rowId);
            break;
        default: break;   // a switch too: Enter and Space turn it over, an arrow does not
    }
}

ListDialog* SettingsOverlay::openList(const QString& id, const QString& title, const QVector<ListItem>& items, int selected) {
    auto* d = new ListDialog(id, &host_.theme, title, nullptr);
    d->setItems(items, selected);
    return qobject_cast<ListDialog*>(host_.overlays().open(d));
}

void SettingsOverlay::confirm(const QString& title, const QString& text, const QString& yesLabel, bool danger, std::function<void()> onYes) {
    ListItem no;
    no.label = str(Str::Cancel);
    ListItem yes;
    yes.label = yesLabel;
    yes.danger = danger;
    ListDialog* d = openList(QString::fromLatin1(dialog_ids::kConfirm), title, {no, yes}, 0);  // the safe answer is the default
    if (!d) return;
    d->setFooter(text);
    d->onChoose = [onYes = std::move(onYes)](int i) {
        if (i == 1) onYes();
        return true;
    };
}

void SettingsOverlay::chooseFor(const QString& rowId) {
    const QVector<Choice> ch = model_.choices(rowId);
    const QString cur = model_.currentChoice(rowId);
    QVector<ListItem> items;
    int sel = 0;
    for (int i = 0; i < ch.size(); ++i) {
        ListItem it;
        it.label = rowId == QLatin1String("imamName") ? shownName(ch[i].label) : ch[i].label;   // the imam's name is typed text (ruling 629)
        items.push_back(it);
        if (ch[i].id == cur) sel = i;
    }
    const Row* row = nullptr;
    const QVector<Row> rows = currentRows();
    for (const Row& r : rows)
        if (r.id == rowId) row = &r;
    ListDialog* d = openList(QString::fromLatin1(dialog_ids::kChoice), row ? row->label : QString(), items, sel);
    if (!d) return;
    d->onChoose = [this, rowId, ch](int i) {
        report(model_.setChoice(rowId, ch[i].id));
        return true;
    };
}

void SettingsOverlay::editText(const QString& rowId) {
    const TextSpec spec = model_.textSpec(rowId);
    auto* d = new TextDialog(QString::fromLatin1(dialog_ids::kText), &host_.theme, spec.title, spec.hint, spec.initial, spec.maxChars, nullptr);
    d->setHintLatin(spec.hintLatin);
    d->setEmptyMessage(spec.emptyMessage);
    // The dialog can outlive this screen by a moment: the callbacks look before they touch it (a gone screen shows no change and takes the text as done).
    const QPointer<SettingsOverlay> self(this);
    const QString opened = spec.initial;
    d->liveText = [self, rowId, opened] { return self ? self->model_.currentText(rowId) : opened; };
    d->onSubmit = [self, rowId](const QString& v) {   // a refusal keeps the dialog and the text (ruling 645)
        if (!self) return true;
        const common::Status st = self->model_.setText(rowId, v);
        self->report(st);
        return st.ok();
    };
    host_.overlays().open(d);
}

QString SettingsOverlay::shownValue(const Row& row) {
    if (row.id == QLatin1String("supportContact")) return text::contactText(row.value);
    if (row.kind == RowKind::Text || row.id == QLatin1String("imamName")) return text::keepPhoneNumbers(row.value);
    return row.value;
}

QString SettingsOverlay::shownName(const QString& typed) { return text::keepPhoneNumbers(typed); }

void SettingsOverlay::openImamList() {
    auto build = [this](ListDialog* d) {
        QVector<ListItem> items;
        ListItem add;
        add.label = str(Str::ImamAdd);
        items.push_back(add);
        for (const QString& n : model_.imams()) {
            ListItem it;
            it.label = shownName(n);
            it.danger = false;
            items.push_back(it);
        }
        d->setFooter(items.size() > 1 ? str(Str::ImamListFooter) : QString());   // only where there is a name to press
        d->setItems(items, 0);
    };
    auto* d = new ListDialog(QString::fromLatin1(dialog_ids::kImams), &host_.theme, str(Str::ImamList), nullptr);
    d->setCancelLabel(str(Str::Close));   // every change here is saved already
    build(d);
    d->onChoose = [this, d, build](int i) {
        if (i == 0) {
            if (const common::Status room = model_.imamListRoom(); !room.ok()) {   // said before a name is typed; the list stays, to delete one from
                report(room);
                return false;
            }
            const TextSpec spec = model_.imamAddSpec();
            auto* t = new TextDialog(QString::fromLatin1(dialog_ids::kText), &host_.theme, spec.title, spec.hint, spec.initial, spec.maxChars, nullptr);
            t->setHintLatin(spec.hintLatin);
            const QPointer<SettingsOverlay> self(this);
            const QPointer<ListDialog> list(d);
            t->onSubmit = [self, list, build](const QString& v) {   // a refusal keeps the dialog and the name typed (ruling 645)
                if (!self) return true;
                const common::Status st = self->model_.addImam(v);
                self->report(st);
                if (st.ok() && list) build(list);
                return st.ok();
            };
            host_.overlays().open(t);
            return false;
        }
        const QString name = model_.imams().value(i - 1);
        if (name.isEmpty()) return false;
        confirm(str(Str::ImamRemoveTitle), str(Str::ImamRemoveText).arg(shownName(name)), str(Str::ImamRemoveYes), true, [this, d, build, name] {
            report(model_.removeImam(name));
            if (d) build(d);
        });
        return false;
    };
    host_.overlays().open(d);
}

void SettingsOverlay::openPinFlow(PinFlow::Kind kind) {
    auto* d = new PinFlowDialog(&host_.secrets, &host_.theme, kind, nullptr, host_.config.config().supportContact);
    d->onFinished = [this](PinFlow::Stage st, const QString& text) {
        if (st == PinFlow::Stage::Done) postInfo(QStringLiteral("settings.pin"), text);
        update();
    };
    // the forgotten-PIN button: while the current PIN is asked for, or the store cannot be used; never while a new PIN is typed
    d->panel()->setHelpOffer([this, d] {
        const PinFlow::Stage st = d->flow().stage();
        return st == PinFlow::Stage::Current || (st == PinFlow::Stage::Failed && !host_.secrets.unavailableCode().empty());
    });
    connect(d->panel(), &PinEntryPanel::helpRequested, this, [this] { host_.overlays().open(QString::fromLatin1(shell::ids::kPinHelp)); });
    host_.overlays().open(d);
}

QStringList SettingsOverlay::fileRoots() const {
    if (hub_->services.fileRoots) return hub_->services.fileRoots();
    return defaultFileRoots({host_.dataDir});
}

void SettingsOverlay::pickFolder(const QString& title, std::function<void(const QString&)> onPicked) {
    FileRequest r;
    r.mode = FileRequest::Mode::PickFolder;
    r.title = title;
    r.roots = fileRoots();
    openFileChooser(&host_.overlays(), &host_.theme, r, std::move(onPicked));
}

void SettingsOverlay::pickFile(const QString& title, const QStringList& extensions, std::function<void(const QString&)> onPicked) {
    FileRequest r;
    r.mode = FileRequest::Mode::OpenFile;
    r.title = title;
    r.extensions = extensions;
    r.roots = fileRoots();
    openFileChooser(&host_.overlays(), &host_.theme, r, std::move(onPicked));
}

void SettingsOverlay::activateRow(const QString& rowId) {
    if (!open_ || rowId.isEmpty()) return;
    flushPending();
    const QVector<Row> rows = currentRows();
    const Row* row = nullptr;
    for (const Row& r : rows)
        if (r.id == rowId) row = &r;
    if (!row || !row->enabled) return;
    // The press that answered «لا» does not press the step the view went to either. Nothing is said: no time has moved, and the step is under his eyes.
    if (stepsGuard_.held() && (rowId == QLatin1String("time.set") || rowId == QLatin1String("time.open") || rowId.startsWith(QLatin1String("screens.")))) return;
    // (the single «نعم» of a trusted time is not an answersTime row, because the default focus of ruling 639 hangs on that, but it confirms a time too)
    if ((row->answersTime || rowId == QLatin1String("time.confirm")) && timeGuard_.refused(true)) {
        // The second press of a double click that began inside the guard is no answer either, nor does it press a step the list brought under it (ruling 890).
        stepsGuard_.hold();
        postInfo(QStringLiteral("settings.info"), str(Str::TimeMoved));   // one sentence wherever the guard refuses a press (ruling 734): nothing is answered
        return;
    }
    switch (row->kind) {
        case RowKind::Toggle: report(model_.toggle(rowId)); return;
        case RowKind::Choice: chooseFor(rowId); return;
        case RowKind::Text: editText(rowId); return;
        case RowKind::Stepper:
        case RowKind::Header:
        case RowKind::Clock:
        case RowKind::Info: return;
        case RowKind::Action: break;
    }
    if (rowId == QLatin1String("logo.choose")) {
        pickFile(str(Str::FcTitleLogo), {QStringLiteral("png")}, [this](const QString& f) { report(model_.setLogo(f), str(Str::LogoSaved)); });
    } else if (rowId == QLatin1String("logo.remove")) {
        confirm(str(Str::LogoRemove), QString(), str(Str::Yes), true, [this] { report(model_.removeLogo(), str(Str::LogoRemoved)); });
    } else if (rowId == QLatin1String("imam.list")) {
        openImamList();
    } else if (rowId == QLatin1String("loc.pick")) {
        host_.overlays().open(QStringLiteral("location-picker"));
    } else if (rowId == QLatin1String("pin.set")) {
        openPinFlow(PinFlow::Kind::Set);
    } else if (rowId == QLatin1String("pin.change")) {
        openPinFlow(PinFlow::Kind::Change);
    } else if (rowId == QLatin1String("pin.clear")) {
        openPinFlow(PinFlow::Kind::Clear);
    } else if (rowId.startsWith(QLatin1String("device:"))) {
        const QString id = rowId.mid(7);
        // The name is taken before the revoke (the device is gone from the list afterwards); the toast says it the way the phone does (ruling 858 point 8).
        const QString name = text::keepPhoneNumbers(model_.deviceName(id));
        confirm(str(Str::RevokeTitle), str(Str::RevokeText).arg(name), str(Str::RevokeYes), true,
                [this, id, name] { report(model_.revokeDevice(id), str(Str::RevokeDone).arg(name)); });
    } else if (rowId == QLatin1String("undo.last")) {
        report(model_.undo(), str(Str::UndoDone));
    } else if (rowId == QLatin1String("backup.export")) {
        pickFolder(str(Str::FcTitleFolderExport), [this](const QString& dir) {
            const auto r = model_.exportConfig(dir);
            if (r.ok()) postInfo(QStringLiteral("settings.info"), str(Str::ExportDone).arg(text::ltrIsolate(QDir::toNativeSeparators(r.value()))));
            else present(r.error());
        });
    } else if (rowId == QLatin1String("backup.import")) {
        pickFile(str(Str::FcTitleImport), {QStringLiteral("json")}, [this](const QString& f) {
            confirm(str(Str::ImportTitle), str(Str::ImportText), str(Str::ImportYes), true, [this, f] {
                const common::Status s = model_.importConfig(f);
                report(s, str(Str::ImportDone));
            });
        });
    } else if (rowId == QLatin1String("diag.export")) {
        pickFolder(str(Str::FcTitleFolderDiag), [this](const QString& dir) {
            const auto r = model_.exportDiagnostics(dir);
            if (r.ok()) postInfo(QStringLiteral("settings.info"), str(Str::DiagDone).arg(text::ltrIsolate(QDir::toNativeSeparators(r.value()))));
            else present(r.error());
        });
    } else if (rowId == QLatin1String("time.no")) {
        model_.showClockFix();   // nothing is confirmed
        timeGuard_.hold();        // the list moves under the pointer and the focus with it: the second press of this one answers nothing
        stepsGuard_.hold();
        goToFirstStep();
    } else if (rowId == QLatin1String("time.confirm")) {
        answerTime(model_.acknowledgeClock());   // refreshes the clock (SettingsModel::acknowledgeClock)
    } else if (rowId == QLatin1String("time.windows")) {
        answerTime(model_.useWindowsTime());
    } else if (rowId == QLatin1String("time.set")) {
        openTimeSet();   // confirms nothing: only «نعم، صحيحان» on its review saves
    } else if (rowId == QLatin1String("screens.choose")) {
        if (!hub_->services.openWindowsDisplay || !hub_->services.openWindowsDisplay()) postInfo(QStringLiteral("settings.info"), str(Str::ScreensChooseFailed));
        stepsGuard_.hold();   // a double click opens one chooser
    } else if (rowId == QLatin1String("screens.swap")) {
        stepsGuard_.hold();   // a double click turns them round once
        const common::Status s = hub_->services.swapScreens ? hub_->services.swapScreens() : common::Status::success();
        if (!s.ok()) host_.errors().show(s.error(), host_.config.config().supportContact);
    } else if (rowId == QLatin1String("time.open")) {
        // Windows' own dialog (the seam: tests count the calls, the wall starts control.exe). From now on the typed steps stand under the button, for a PC where it does not open.
        model_.expectManualSet();   // before the dialog, whatever the launcher answers
        if (!hub_->services.openWindowsTime || !hub_->services.openWindowsTime()) postInfo(QStringLiteral("settings.info"), str(Str::TimeOpenFailed));
        model_.showWindowsNote();
        stepsGuard_.hold();   // the list may move under the pointer: the second press of this one presses no step
        const kit::Look look(&host_.theme, window()->size());
        const View view = currentView(look);
        int button = -1;
        for (int i = 0; i < view.rows.size(); ++i)
            if (view.rows[i].id == rowId) button = i;
        if (button >= 0) showSpan(view, button, button + 1);   // the note is the row after it
        update();
    } else if (rowId == QLatin1String("update.action")) {
        model_.noteCheckAsked();
        hub_->update()->checkNow();
        update();
    } else if (rowId == QLatin1String("update.install")) {
        hub_->update()->installNow();
        update();
    }
}

TimeSetDialog* SettingsOverlay::openTimeSet() {
    if (!open_) return nullptr;
    model_.refreshClock();
    const std::optional<SettingsModel::ClockView>& v = model_.clockView();
    if (!v) return nullptr;
    // The date boxes start from the date shown only when it is trusted: a doubted one, or one under a zone warning, may be the wrong day, and he would pass it
    // on unread. The time boxes are always empty. Core refuses what is before the build to the
    // second; the years only keep the list short.
    std::optional<common::CivilDate> date;
    if (v->trust == time::TimeTrust::Trusted) date.emplace(v->wall.date);
    const int firstYear = std::max(2026, common::utcFieldsFromUtcMs(host_.buildTime()).date.y);
    const bool h24 = host_.config.config().clockFormat == QLatin1String("24");
    const QPointer<SettingsOverlay> self(this);   // the dialog may outlive this screen by a moment: it asks a screen that is gone for nothing
    TimeSetFlow::Port port;
    port.begin = [self](const common::CivilDateTime& t) -> std::optional<time::WallEntryAnswer> {
        if (!self) return std::nullopt;
        return self->model_.beginWallEntry(t);
    };
    port.held = [self]() -> std::optional<time::WallEntry> {
        if (!self) return std::nullopt;
        return self->model_.wallEntry();
    };
    port.save = [self](std::uint64_t id) {
        if (!self) return common::Status::failure(codes::kLocked, "the settings are closed");
        return self->model_.setTimeAtWall(id);
    };
    port.cancel = [self] {
        if (self) self->model_.cancelWallEntry();
    };
    port.nowMs = [] { return guard::nowMs(); };
    auto* d = new TimeSetDialog(TimeSetForm(h24, firstYear, firstYear + 20, date), port, h24, &host_.theme,
                                [self](const common::CivilDateTime& t) { return self ? self->model_.clockDateText(t) : QString(); }, nullptr);
    d->onSaved = [self] {
        if (!self) return;
        self->ensureFocus(self->currentRows());
        self->answerTime(common::Status());   // the model has read the clock again
    };
    d->onError = [self](const common::Error& e) {
        if (self) self->present(e);
    };
    return qobject_cast<TimeSetDialog*>(host_.overlays().open(d));
}

// What the operator is told after one of the time answers. The question stays up unless the call returned ok (a refused or failed call changed
// nothing), and «تم تأكيد» is said only when the reading taken AFTER the call has no warning left (R-0).
void SettingsOverlay::answerTime(const common::Status& s) {
    update();
    if (s.ok()) {
        endPhoneQuestion();
        const std::optional<SettingsModel::ClockView>& v = model_.clockView();
        if (!v || v->trust == time::TimeTrust::Trusted) {
            report(s, str(Str::TimeConfirmedToast));
        } else {
            postInfo(QStringLiteral("settings.info"), timeStillText(v->warnings));   // a warning stays: never «تم تأكيد»
        }
        return;
    }
    const std::string& code = s.error().code;
    if (code == codes::kClockMoved) {
        // the model has read again: the focus leaves the button that was pressed, so that a second Enter, or a held key, cannot confirm a time
        // nobody has read (the reviewer's B2)
        focusId_.clear();
        ensureFocus(currentRows());
        // the model read again inside the call, so the screen now shows the new time: a second click at once would confirm a time nobody has read
        timeGuard_.hold();
        postInfo(QStringLiteral("settings.info"), str(Str::TimeMoved));
    }
    else if (code == codes::kClockBeforeBuild) postInfo(QStringLiteral("settings.info"), str(Str::TimeStillOld));   // refused: said in the words of this tab
    else present(s.error());   // the store's own error: the question is still up
}

// ---- layout and painting ---------------------------------------------------------------------------------------------------------

int SettingsOverlay::rowHeight(const Row& row, int width, const kit::Look& look, bool large) const {
    const Sizes& z = sizesFor(large);
    switch (row.kind) {
        case RowKind::Header: return look.textPx(scaled(z, kHeadHeight));
        case RowKind::Clock: return clockHeight(row, width, look, z);
        case RowKind::Info:
            if (row.label.isEmpty()) {
                // measured with the same inset the painter indents by (Sizes::inset), so a sentence that wraps is given the height it is painted with
                const int textW = width - 2 * look.px(z.inset);
                return std::max(sentencePitch(look, row, z), kit::blockHeight(hintFor(row, textW, look, large), sentenceStyle(look, row, z, look.pal.textMuted), textW)) + look.px(16);
            }
            break;
        default: break;
    }
    return look.textPx(scaled(z, kRowHeight));
}

SettingsOverlay::Layout SettingsOverlay::computeLayout(const QVector<Row>& rows, const kit::Look& look, Fit form) const {
    Layout l;
    l.large = form.large;
    const Sizes& z = sizesFor(form.large);
    const bool tight = form.level >= 1;   // ruling 706 (a): the spare spacing yields first

    // the list of sections, at the right
    const int sideW = look.px(kSideWidth);
    l.side = QRect(width() - sideW, 0, sideW, height());
    l.title = QRect(l.side.left() + look.px(48), look.px(30), sideW - look.px(96), look.textPx(84));
    const int first = l.title.bottom() + 1 + look.px(20);
    const int between = look.px(2);
    const int itemH = std::min(look.textPx(70), std::max(1, (height() - first - look.px(16)) / kTabCount - between));
    for (int i = 0; i < kTabCount; ++i) l.tabs[i] = QRect(l.side.left() + look.px(22), first + i * (itemH + between), sideW - look.px(44), itemH);
    // the two lines under it yield first where room is short: the save line, then the key line
    const int lineH = kit::linePitch(look, kSideNote);
    const QRect key(l.title.left(), height() - look.px(20) - lineH, l.title.width(), lineH);
    if (key.top() > l.tabs[kTabCount - 1].bottom()) l.footer = key;
    if (key.top() - lineH > l.tabs[kTabCount - 1].bottom()) l.subtitle = key.translated(0, -lineH);

    // the rows, at the left of it
    const int left = look.px(56), top = look.px(36);
    l.close = QRect(left, top, look.textPx(168), look.textPx(68));
    l.viewport = QRect(left, top, std::max(0, l.side.left() - look.px(50) - left), std::max(0, height() - top - look.px(20)));
    l.band = look.textPx(tight ? 70 : kBandHeight);

    const int w = l.viewport.width();
    const int pad = look.px(z.inset);
    const int groupGap = look.px(tight ? 4 : 12);
    const int slotM = look.px(z.inset);   // buttons side by side keep this from the group's edges
    int cy = 0;
    int group = -1;
    bool inGroup = false, lineAbove = false, buttonLast = false;
    auto closeGroup = [&] {
        if (!inGroup) return;
        if (buttonLast) {   // a button does not sit on the ground's edge
            const int under = look.px(tight ? 6 : 16);
            l.groups[group].adjust(0, 0, 0, under);
            cy += under;
        }
        cy += groupGap;
        inGroup = lineAbove = buttonLast = false;
    };
    auto place = [&](RowGeom& g, const Row& row) {
        if (!inGroup) {
            ++group;
            inGroup = true;
            l.groups.push_back(g.rect);
        }
        g.group = group;
        l.groups[group] = l.groups[group].united(g.rect);
        buttonLast = drawnAsButton(row);
    };
    bool inPair = false;
    int thirdPos = 0;
    for (int i = 0; i < rows.size(); ++i) {
        const Row& row = rows[i];
        RowGeom g;
        g.index = i;
        // the first group's heading (or the warning that heads the screen) stands on the line of «إغلاق», to its right
        const int beside = l.close.width() + look.px(20);
        if (i == 0) {
            const bool warning = row.id == QLatin1String("time.warn") && textWidth(look, z.note, row.hint) <= w - beside - 2 * pad;
            if (row.kind == RowKind::Header || warning) {
                g.band = true;
                g.rect = QRect(beside, 0, w - beside, l.band);
                l.rows.push_back(g);
                cy = l.band;
                continue;
            }
            cy = l.band;
        }
        if (row.kind == RowKind::Header || row.newGroup) closeGroup();
        if (row.kind == RowKind::Header) {
            g.rect = QRect(0, cy, w, rowHeight(row, w, look, form.large));
            l.rows.push_back(g);
            cy += g.rect.height();
            continue;
        }
        if (row.kind == RowKind::Stepper) {
            // the prayers' minutes: two columns filled by column (the first at the right), in the order of the rows, which is the order Up and Down keep
            int n = 0;
            while (i + n < rows.size() && rows[i + n].kind == RowKind::Stepper) ++n;
            const int perColumn = (n + 1) / 2;
            const int colW = w / 2;
            const int h = rowHeight(row, colW, look, form.large);
            const int bw = look.textPx(scaled(z, 84)), bh = look.textPx(scaled(z, 66)), vw = look.textPx(z.value);
            for (int k = 0; k < n; ++k) {
                RowGeom cell;
                cell.index = i + k;
                const int column = k / perColumn, line = k % perColumn;
                cell.rect = QRect(column == 0 ? w - colW : 0, cy + line * h, colW, h);
                cell.plus = QRect(cell.rect.left() + pad, cell.rect.top() + (h - bh) / 2, bw, bh);
                cell.minus = cell.plus.translated(bw + vw, 0);
                cell.ruleTop = line > 0;
                cell.ruleSide = column == 0 && n > 1;
                place(cell, rows[i + k]);
                l.rows.push_back(cell);
            }
            cy += perColumn * h;
            lineAbove = true;
            i += n - 1;
            continue;
        }
        const int room = drawnAsButton(row) ? look.px(10) : 0;
        if (row.third) {
            // three buttons on one line: the first at the right, the next to its left (right to left, as the words read)
            const int gap = look.px(12);
            const int bw = (w - 2 * slotM - 2 * gap) / 3;
            const int h = rowHeight(row, bw, look, form.large) + room;
            g.rect = QRect(w - slotM - (thirdPos + 1) * bw - thirdPos * gap, cy, bw, h);
            place(g, row);
            l.rows.push_back(g);
            lineAbove = false;
            if (++thirdPos == 3) {
                thirdPos = 0;
                cy += h;
            }
            continue;
        }
        if (row.half) {
            // two on one line (the model always gives them in pairs): the first at the right, as everywhere in this RTL layout
            const int gap = look.px(22);
            const int bw = (w - 2 * slotM - gap) / 2;
            const int h = rowHeight(row, bw, look, form.large) + room;
            g.rect = QRect(inPair ? slotM : w - slotM - bw, cy, bw, h);
            place(g, row);
            l.rows.push_back(g);
            lineAbove = false;
            if (inPair) cy += h;
            inPair = !inPair;
            continue;
        }
        const int h = rowHeight(row, w, look, form.large) + room;
        // the clock is measured by its ink, so at the head of a group it needs air of its own under the rounded edge
        const int air = !inGroup && row.kind == RowKind::Clock && !tight ? look.px(14) : 0;
        cy += air;
        g.rect = QRect(0, cy, w, h);
        if (row.kind == RowKind::Toggle) {
            const int sw = look.px(104), sh = look.px(56);
            g.sw = QRect(pad, cy + (h - sh) / 2, sw, sh);
        }
        g.ruleTop = lineAbove && ruled(row);
        place(g, row);
        if (air > 0) l.groups[group].adjust(0, -air, 0, 0);
        l.rows.push_back(g);
        lineAbove = ruled(row);
        cy += h;
    }
    closeGroup();
    l.contentHeight = cy;
    return l;
}

QRect SettingsOverlay::tabRect(Tab tab) const {
    const kit::Look look(&host_.theme, window()->size());
    const int i = static_cast<int>(tab);
    return i >= 0 && i < kTabCount ? currentView(look).l.tabs[i] : QRect();
}

QRect SettingsOverlay::rowRect(const QString& rowId) const {
    const kit::Look look(&host_.theme, window()->size());
    const View view = currentView(look);
    const QVector<Row>& rows = view.rows;
    const Layout& l = view.l;
    for (const RowGeom& g : l.rows)
        if (rows[g.index].id == rowId) return g.rect.translated(l.viewport.left(), l.viewport.top() - scroll_);
    return QRect();
}

QRect SettingsOverlay::footerRect() const {
    const kit::Look look(&host_.theme, window()->size());
    return currentView(look).l.footer;
}

QRect SettingsOverlay::listArea(const Layout& l) const {
    QRect area = l.viewport;
    // a scrolled list never passes under «إغلاق»: its line is left empty
    if (scroll_ > 0) area.setTop(std::min(area.bottom() + 1, area.top() + l.band));
    return area;
}

QRect SettingsOverlay::rowsViewport() const {
    const kit::Look look(&host_.theme, window()->size());
    return listArea(currentView(look).l);
}

QRect SettingsOverlay::listClip() const {
    const kit::Look look(&host_.theme, window()->size());
    return listClip(currentView(look), look);
}

QRect SettingsOverlay::listClip(const View& view, const kit::Look& look) const {
    const Layout& l = view.l;
    const QRect area = listArea(l);
    QRect clip = area;
    if (!moreLiesBelow(l)) return clip;
    // rows 16 and 18: the list starts and ends on a whole line, never through letters (the scroll mark says more lies above or below). A row cut by an edge
    // of the view is left for the scroll; a wrapped sentence (drawn from r.top() + 4) keeps its whole lines. Never the focused row, nor a row taller than the view.
    const Sizes& z = sizesFor(l.large);
    int top = area.top(), bottom = area.bottom();
    for (const RowGeom& g : l.rows) {
        const QRect r = g.rect.translated(l.viewport.left(), l.viewport.top() - scroll_);
        const Row& row = view.rows[g.index];
        const bool sentence = row.kind == RowKind::Info && row.label.isEmpty();
        const int pitch = sentence ? sentencePitch(look, row, z) : 1;
        if (row.id == focusId_ || (r.top() <= area.top() && r.bottom() >= area.bottom())) continue;
        if (r.top() < area.top() && r.bottom() >= area.top()) {   // cut by the top
            int start = r.bottom() + 1;
            if (sentence) {
                const int first = r.top() + 4, k = (area.top() - first + pitch - 1) / pitch;   // the first whole line at or under the edge
                if (first + (k + 1) * pitch <= r.bottom() + 1) start = first + k * pitch;
            }
            top = std::max(top, start);
        }
        if (r.top() <= area.bottom() && r.bottom() > area.bottom()) {   // cut by the bottom
            int end = r.top() - 1;
            if (sentence) {
                const int whole = (area.bottom() + 1 - (r.top() + 4)) / pitch;
                if (whole > 0) end = r.top() + 4 + whole * pitch - 1;
            }
            bottom = std::min(bottom, end);
        }
    }
    if (bottom <= top) return area;   // nothing whole would be left (at most a gap between two rows): the view as it is
    clip.setTop(top);
    clip.setBottom(bottom);
    return clip;
}

void SettingsOverlay::resizeEvent(QResizeEvent*) {
    panel_->setGeometry(rect());
    host_.toasts().setRightInset(kit::Look(&host_.theme, window()->size()).px(kSideWidth));   // a message never covers the names of the sections
}

QRect SettingsOverlay::followedArea(const Layout& l, const QVector<Row>& rows) const {
    const int i = focusPlace(rows);
    if (i < 0 || i >= static_cast<int>(l.rows.size())) return QRect();
    QRect r = l.rows[i].rect;
    if (rows[i].id != focusId_) r = r.united(l.rows.back().rect);   // the update's line: with the button that may stand under it
    return r;
}

QRect SettingsOverlay::followedShape(const Layout& l, const QVector<Row>& rows) const {
    QRect r = followedArea(l, rows);
    if (r.isNull()) return r;
    // The top is counted from the top of the update's status line: a row that comes in (or goes) above the update panel moves the whole panel down (up) the
    // list and changes neither the height nor this top, so it does not bring the list back; a line of the panel that wraps, or the wait line that takes the
    // button's place, changes one of them and does (1.0.4 row 38).
    for (int i = 0; i < rows.size() && i < static_cast<int>(l.rows.size()); ++i)
        if (rows[i].id == QLatin1String("update.status")) return r.translated(0, -l.rows[i].rect.top());
    return r;
}

void SettingsOverlay::ensureFocusVisible(const Layout& l, const QVector<Row>& rows) {
    clampScroll(l);
    if (const QRect r = followedArea(l, rows); !r.isNull()) {
        if (r.top() - l.band < scroll_) scroll_ = r.top() - l.band;   // under the line of «إغلاق», which a scrolled list leaves empty
        if (r.bottom() >= scroll_ + l.viewport.height()) scroll_ = r.bottom() + 1 - l.viewport.height();   // QRect::bottom() is the last pixel row, top + height - 1
    }
    clampScroll(l);
}

void SettingsOverlay::paintSide(QPainter* p, const Layout& l, const kit::Look& look) const {
    p->fillRect(l.side, look.pal.bgInset);
    text::TextStyle titleStyle = kit::style(look, kSideTitle, look.pal.textPrimary, Qt::AlignRight);
    titleStyle.weight = text::kStrong;
    kit::drawLine(p, l.title, str(Str::Title), titleStyle);
    const int inner = look.px(24);
    for (int i = 0; i < kTabCount; ++i) {
        const bool sel = static_cast<int>(tab_) == i;
        if (sel) fillRounded(p, l.tabs[i], look.m.px(theme::radius::kMd), look.pal.bgSurface);   // told by its ground and its weight, not by colour alone (D21)
        drawWords(p, look, l.tabs[i].adjusted(inner, 0, -inner, 0), str(tabStr(static_cast<Tab>(i))), kSideItem, kMinNameText, sel ? look.pal.accent : look.pal.textSecondary,
                     Qt::AlignRight, sel);
    }
    if (!l.subtitle.isEmpty()) drawWords(p, look, l.subtitle, str(Str::Subtitle), kSideNote, kMinNameText, look.pal.textMuted, Qt::AlignRight);
    if (l.footer.isEmpty()) return;
    for (const shell::KeyBinding& b : host_.keys().globalBindings()) {  // the footer names the REAL help key (never a hand-written one)
        if (b.action != QLatin1String("toggle:help")) continue;
        drawWords(p, look, l.footer, str(Str::SettingsKeysHint).arg(text::ltrIsolate(shell::KeyMap::keyName(b))), kSideNote, kMinNameText, look.pal.textMuted, Qt::AlignRight);
        break;
    }
}

void SettingsOverlay::paintRow(QPainter* p, const Row& row, const RowGeom& g, const Layout& l, const QRect& r, const kit::Look& look) const {
    const Sizes& z = sizesFor(l.large);
    const bool focused = row.id == focusId_;
    const int pad = look.px(z.inset);
    const double minLabel = kClose.label, minNote = kClose.note;   // a long label or value shrinks before it is cut
    const QPoint o(r.left() - g.rect.left(), r.top() - g.rect.top());
    p->setRenderHint(QPainter::Antialiasing);
    const QColor plain = row.enabled ? look.pal.textPrimary : look.pal.textFaint;
    const QColor labelColor = (row.kind == RowKind::Action && row.danger) ? look.pal.dangerText : plain;

    if (drawnAsButton(row)) {
        const QRect b = buttonRect(row, r, look, l.large);
        kit::drawPressable(p, look, b, focused ? look.pal.primaryDeep : look.pal.bgSurface, focused);
        const int in = look.px(12);
        drawWords(p, look, b.adjusted(in, 0, -in, 0), labelFor(row, b.width() - 2 * in, look, l.large), z.label, minNote, labelColor, Qt::AlignHCenter, focused);
        return;
    }
    if (g.band) {
        if (row.kind == RowKind::Header)
            drawWords(p, look, r.adjusted(pad, 0, -pad, 0), row.label, z.section, minNote, look.pal.accent, Qt::AlignRight);
        else
            kit::drawLine(p, r.adjusted(pad, 0, -pad, 0), row.hint, kit::style(look, z.note, look.pal.dangerText, Qt::AlignRight));
        return;
    }
    if (focused) {   // a lighter ground and the bar in the highlight at the start (the right); the group's own corners shape it
        p->fillRect(r, look.pal.primaryDeep);
        const int bar = std::max(6, look.px(kit::kFocusBar));
        p->fillRect(QRect(r.right() - bar + 1, r.top(), bar, r.height()), look.pal.accentBright);
    }
    if (g.ruleTop) p->fillRect(QRect(r.left(), r.top(), r.width(), std::max(1, look.px(2))), look.pal.divider);
    if (g.ruleSide) p->fillRect(QRect(r.left(), r.top(), std::max(1, look.px(2)), r.height()), look.pal.divider);

    switch (row.kind) {
        case RowKind::Header:
            drawWords(p, look, r.adjusted(pad, 0, -pad, 0), row.label, z.section, minNote, look.pal.accent, Qt::AlignRight);
            return;
        case RowKind::Clock:   // the date and the time of this PC, large enough to read from a few steps away
            for (const ClockPart part : {ClockPart::Caption, ClockPart::Date, ClockPart::Time}) paintClockPart(p, row, part, r, look, z);
            return;
        case RowKind::Info: {
            if (row.label.isEmpty()) {
                const QColor color = (row.danger || row.id == QLatin1String("loc.warning")) ? look.pal.dangerText : look.pal.textMuted;
                const QRect box = r.adjusted(pad, 4, -pad, 0);
                kit::drawBlock(p, box, hintFor(row, box.width(), look, l.large), sentenceStyle(look, row, z, color));
                return;
            }
            break;
        }
        default: break;
    }
    if (row.kind == RowKind::Stepper) {
        const int ctlRight = g.minus.right() + o.x() + pad;
        drawWords(p, look, QRect(ctlRight, r.top(), r.right() + 1 - ctlRight - pad, r.height()), row.label, z.label, minNote, labelColor, Qt::AlignRight, focused);
        for (const bool more : {true, false}) {
            const QRect b = (more ? g.plus : g.minus).translated(o);
            const bool can = more ? row.step < row.max : row.step > row.min;
            if (can) kit::drawPressable(p, look, b, look.pal.bgSurface, false);
            kit::drawSign(p, look, b, more, can ? look.pal.textPrimary : look.pal.textFaint);
        }
        const QRect vr(g.plus.right() + 1, g.plus.top(), g.minus.left() - g.plus.right() - 1, g.plus.height());
        drawWords(p, look, vr.translated(o), row.value, z.label, minNote, look.pal.accentBright, Qt::AlignHCenter);
        return;
    }
    const int gap = look.px(24);
    const int right = r.right() + 1 - pad;
    if (row.kind == RowKind::Toggle) {
        const QRect sw = g.sw.translated(o);
        kit::drawSwitch(p, look, sw, row.on, false, row.enabled);
        // the state in words too: a switch alone does not say which end is "on"
        const int stateX = sw.right() + 1 + look.px(22);
        const int stateW = std::max(textWidth(look, z.label, str(Str::On)), textWidth(look, z.label, str(Str::Off)));
        drawWords(p, look, QRect(stateX, r.top(), stateW, r.height()), row.on ? str(Str::On) : str(Str::Off), z.label, minNote,
                     row.on ? look.pal.accentBright : look.pal.textMuted, Qt::AlignLeft);
        const int labelX = stateX + stateW + gap;
        drawWords(p, look, QRect(labelX, r.top(), right - labelX, r.height()), row.label, z.label, minNote, labelColor, Qt::AlignRight, focused);
        return;
    }
    // the label at the right, the value at the left; a row that opens something has its chevron at the left end
    int leftX = r.left() + pad;
    if (opensSomething(row)) {
        const int w = look.px(11);
        const int x = leftX + look.px(6), y = r.center().y();
        p->save();
        p->setPen(QPen(look.pal.textMuted, std::max(2, look.px(4)), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        const QPoint chevron[] = {QPoint(x + w, y - w), QPoint(x, y), QPoint(x + w, y + w)};
        p->drawPolyline(chevron, 3);
        p->restore();
        leftX = x + w + look.px(28);
    }
    const QString shown = twoLine(row) && shownValue(row).isEmpty() ? str(Str::TextNone) : shownValue(row);
    const QColor valueColor = !row.enabled ? look.pal.textFaint : (twoLine(row) || row.id == QLatin1String("imam.list")) ? look.pal.accentBright : look.pal.textMuted;
    const int avail = right - leftX;
    if (shown.isEmpty()) {
        drawWords(p, look, QRect(leftX, r.top(), avail, r.height()), row.label, z.label, minNote, labelColor, Qt::AlignRight, focused);
        return;
    }
    // each takes what it needs; where both do not fit they share the line by their lengths, and shrink
    const int labelW = textWidth(look, z.label, row.label, true), valueW = textWidth(look, z.label, shown);
    int share = valueW;
    if (labelW + valueW + gap > avail)
        share = std::clamp(static_cast<int>(static_cast<qint64>(avail) * valueW / std::max(1, labelW + valueW)), avail * 3 / 10, avail * 55 / 100);
    drawWords(p, look, QRect(leftX, r.top(), share, r.height()), shown, z.label, minLabel, valueColor, Qt::AlignLeft);
    drawWords(p, look, QRect(leftX + share + gap, r.top(), avail - share - gap, r.height()), row.label, z.label, minNote, labelColor, Qt::AlignRight, focused);
}

void SettingsOverlay::paintEvent(QPaintEvent*) {
    const kit::Look look(&host_.theme, window()->size());
    QPainter p(this);
    p.fillRect(rect(), look.pal.bgBase);
    if (!open_) return;  // the PIN panel (a child widget) paints the rest
    const View view = currentView(look);   // the fit once: it lays the tab out up to ten times
    const QVector<Row>& rows = view.rows;
    ensureFocus(rows);
    Layout l = view.l;
    // The list scrolls to the focused control when the focus MOVES; a focus that was only given (a tab that has just opened on its default answer, a screen that
    // was read again) leaves the scroll where it is, so that the question is never scrolled out of view by a button that sits below it (ruling 691).
    // The one exception is the update panel (the update section): its status line and the line about what it waits for grow and shrink under a focus that stays on the
    // button (or on the line that stands in the button's place), and the list follows them again when they, or the viewport's height, changed, so that they stay in
    // view at every text size. The viewport here is the list's own: a message over its foot comes and goes without counting (`covered` below is its rule), so
    // the «saved, undo?» message that a row's first change raises never pulls a list the wheel had moved. A paint that finds them as they were leaves the scroll where the wheel put it. Nothing there is a question whose answer is under the
    // finger, and no time reading reaches that tab (ruling 691 is about the time tab).
    const bool onUpdate = focusId_ == QLatin1String("update.action") || focusId_ == QLatin1String("update.install");
    const QRect shape = onUpdate ? followedShape(l, rows) : QRect();
    // A message that left the foot of the window only made the list's window higher: the list stays where it is, so nothing moves under the mouse
    const bool messageUp = host_.toasts().isShowing();
    const bool messageLeft = seenMessage_ && !messageUp;
    seenMessage_ = messageUp;
    if (l.contentHeight != heldContentHeight_) heldScroll_ = -1;   // other rows than the ones that were held
    if (messageLeft && l.viewport.height() > seenViewportHeight_) {
        heldScroll_ = scroll_;
        heldContentHeight_ = l.contentHeight;
    }
    const bool updateMoved = onUpdate && (shape != followedShape_ || view.listHeight != followedViewportHeight_);
    followedShape_ = shape;
    followedViewportHeight_ = onUpdate ? view.listHeight : -1;
    // a message that came up over the foot of the list: a focused row that was seen whole is scrolled out from under it
    bool covered = false;
    if (l.viewport.height() < seenViewportHeight_) {
        const QRect r = followedArea(l, rows);
        covered = !r.isNull() && r.top() >= scroll_ && r.bottom() < scroll_ + seenViewportHeight_;
    }
    seenViewportHeight_ = l.viewport.height();
    if (focusId_ != focusSeen_ || updateMoved || covered) {
        heldScroll_ = -1;
        ensureFocusVisible(l, rows);
        focusSeen_ = focusId_;
    } else {
        clampScroll(l);
    }

    const Sizes& z = sizesFor(l.large);
    paintSide(&p, l, look);
    kit::drawPressable(&p, look, l.close, look.pal.bgSurface, false);
    drawWords(&p, look, l.close, str(Str::Close), z.label, kClose.note, look.pal.textPrimary, Qt::AlignHCenter);

    p.save();
    p.setClipRect(listClip(view, look));   // the viewport, ending on a whole line where the list goes on below (rows 16 and 18)
    const QPoint origin(l.viewport.left(), l.viewport.top() - scroll_);
    const double radius = look.m.px(theme::radius::kLg);
    for (const QRect& group : l.groups) fillRounded(&p, group.translated(origin), radius, look.pal.bgSurface);   // the rows of a group lie on one ground
    for (const RowGeom& g : l.rows) {
        const QRect r = g.rect.translated(origin);
        if (r.bottom() < l.viewport.top() || r.top() > l.viewport.bottom()) continue;
        p.save();
        if (g.group >= 0) {
            QPainterPath ground;
            ground.addRoundedRect(l.groups[g.group].translated(origin), radius, radius);
            p.setClipPath(ground, Qt::IntersectClip);
        }
        paintRow(&p, rows[g.index], g, l, r, look);
        p.restore();
    }
    p.restore();
    // a thin scroll indicator at the left edge of the list
    if (moreLiesBelow(l)) {
        const QRect area = listArea(l);
        const double frac = double(l.viewport.height()) / l.contentHeight;
        const int bh = std::max(look.px(40), int(area.height() * frac));
        const int by = area.top() + int((area.height() - bh) * (double(scroll_) / std::max(1, l.contentHeight - l.viewport.height())));
        p.setPen(Qt::NoPen);
        p.setBrush(look.pal.hairlineBright);
        p.drawRoundedRect(QRect(l.viewport.left() - look.px(34), by, look.px(8), bh), 4, 4);
    }
}

void SettingsOverlay::mousePressEvent(QMouseEvent* e) {
    if (!open_) return;
    const kit::Look look(&host_.theme, window()->size());
    const View view = currentView(look);
    const QVector<Row>& rows = view.rows;
    const Layout& l = view.l;
    if (l.close.contains(e->pos())) {
        emit closeRequested();
        return;
    }
    for (int i = 0; i < kTabCount; ++i) {
        if (l.tabs[i].contains(e->pos())) {
            setTab(static_cast<Tab>(i));
            return;
        }
    }
    if (!listClip(view, look).contains(e->pos())) return;   // a row left for the scroll (rows 16 and 18) is not painted, so it is not pressed either
    const QPoint pt(e->pos().x() - l.viewport.left(), e->pos().y() - l.viewport.top() + scroll_);
    for (const RowGeom& g : l.rows) {
        const Row& row = rows[g.index];
        if (!(drawnAsButton(row) ? buttonRect(row, g.rect, look, l.large) : g.rect).contains(pt)) continue;
        if (!row.focusable()) return;
        if (!stepsGuard_.held()) focusId_ = row.id;   // the second press of the one on «لا» may land on «نعم»: the focus stays on the first step
        if (row.kind == RowKind::Stepper) {
            if (g.plus.contains(pt)) adjustRow(row.id, +1);
            else if (g.minus.contains(pt)) adjustRow(row.id, -1);
            update();
            return;
        }
        activateRow(row.id);
        return;
    }
}

void SettingsOverlay::wheelEvent(QWheelEvent* e) {
    if (!open_) return;
    heldScroll_ = -1;
    scroll_ -= e->angleDelta().y() / 2;
    const kit::Look look(&host_.theme, window()->size());
    const Layout l = currentView(look).l;
    clampScroll(l);
    update();
    e->accept();
}

}  // namespace mithnah::settings
