#include "tracker/tracker_overlay.h"

#include <QAbstractItemView>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

#include "common/civil_date.h"
#include "shell/paint_util.h"
#include "text/arabic_digits.h"
#include "text/fit.h"
#include "text/text_style.h"
#include "tracker/strings_ar.h"

namespace mithnah::tracker {

namespace {
// the screen's text sizes (design pixels of a 1920x1080 wall); the clock's is corner_clock.cpp's
constexpr double kCountPx = theme::type::kHeading * 3.6;          ///< the rakah's ordinal: the largest thing on the screen
constexpr double kDisplayTitlePx = theme::type::kHeading * 2.4;   ///< display only: the prayer
constexpr double kDisplayImamPx = theme::type::kHeading * 1.1;    ///< display only: the imam
constexpr double kTasbihCountPx = theme::type::kHeading * 1.6;
constexpr double kPhrasePx = theme::type::kDuaText * 0.55;
constexpr double kHadithPx = theme::type::kDuaText * 0.5;
constexpr double kTitlePx = theme::type::kTitle;
constexpr double kImamPx = theme::type::kBody;                    ///< and the height of the controls
constexpr double kControlPx = theme::type::kBody;                 ///< buttons and the imam list; a label that has no room for it shrinks to fit
constexpr double kSourcePx = theme::type::kSmall;                 ///< the hadith's source

constexpr Prayer kPresetOrder[] = {Prayer::Fajr, Prayer::Dhuhr, Prayer::Jumuah, Prayer::Asr, Prayer::Maghrib, Prayer::Isha};

void chevron(QPainter* p, const QRectF& box, bool pointsLeft, const QColor& c) {
    const double h = box.height() * 0.5, w = h * 0.55;
    const double cx = box.center().x(), cy = box.center().y();
    p->setPen(QPen(c, std::max(2.0, box.height() / 9), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->setBrush(Qt::NoBrush);
    const double s = pointsLeft ? -1.0 : 1.0;
    QPainterPath path;
    path.moveTo(cx - s * w / 2, cy - h / 2);
    path.lineTo(cx + s * w / 2, cy);
    path.lineTo(cx - s * w / 2, cy + h / 2);
    p->drawPath(path);
}
}  // namespace

const shell::KeyMap& TrackerOverlay::helpKeys() {
    static const shell::KeyMap map = [] {
        shell::KeyMap k;
        // RTL reading: the next rakah is leftwards, as the slideshow and the presenter remote.
        k.add({Qt::Key_Left, Qt::Key_PageDown, Qt::Key_Space}, QStringLiteral("next"), strings::keyNext());
        k.add({Qt::Key_Right, Qt::Key_PageUp}, QStringLiteral("prev"), strings::keyPrev());
        k.add({Qt::Key_Home}, QStringLiteral("reset"), strings::keyReset());
        k.add({Qt::Key_End}, QStringLiteral("last"), strings::keyLast());
        return k;
    }();
    return map;
}

TrackerOverlay::TrackerOverlay(TrackerDeps deps, QWidget* parent)
    : shell::Overlay(QString::fromLatin1(shell::ids::kTracker), shell::level::kTracker, parent), d_(std::move(deps)), imam_(new QComboBox(this)) {
    setLayoutDirection(Qt::RightToLeft);
    setAttribute(Qt::WA_OpaquePaintEvent);

    keys_ = helpKeys();

    chromeTimer_.setSingleShot(true);
    chromeTimer_.setInterval(kChromeHideMs);
    connect(&chromeTimer_, &QTimer::timeout, this, [this] { chromeTimedOut(); });

    imam_->setFocusPolicy(Qt::NoFocus);
    imam_->installEventFilter(this);
    imam_->setLayoutDirection(Qt::RightToLeft);
    imam_->setMaxVisibleItems(8);
    connect(imam_, QOverload<int>::of(&QComboBox::activated), this, [this](int index) {
        if (refreshing_) return;
        chooseImam(index <= 0 ? QString() : imam_->itemData(index).toString());
    });
    connect(d_.state, &appstate::AppState::changed, this, [this](int topic, qint64) {
        if (topic == static_cast<int>(appstate::Topic::Tracker)) {
            disarmReset();
            applyChromeVisibility();
            update();
        }
    });
    connect(d_.config, &config::ConfigStore::changed, this, [this] { refreshImam(); });
    connect(d_.theme, &theme::ThemeController::changed, this, [this] {
        restyle();
        applyChromeVisibility();
        update();
    });
    restyle();
    refreshImam();
    clock_.feed(d_.clock, [this] { return d_.config->config().clockFormat == QLatin1String("12"); }, d_.timeTrust);
}

// ---- model --------------------------------------------------------------------------------------------------------------------------------

TrackerOverlay::Screen TrackerOverlay::screen() const {
    const TrackerSnapshot& s = d_.state->tracker().snapshot();
    if (s.displayOnly) return Screen::DisplayOnly;
    return s.phase == Phase::Tasbih ? Screen::Tasbih : Screen::Rakah;
}

const content::TasbihData* TrackerOverlay::tasbihData() const {
    if (!tasbihCache_ && d_.tasbih) tasbihCache_ = d_.tasbih();
    return tasbihCache_ ? &*tasbihCache_ : nullptr;
}

QVector<TrackerOverlay::TasbihTile> TrackerOverlay::tasbihTiles() const {
    QVector<TasbihTile> tiles;
    if (const content::TasbihData* t = tasbihData(); t && !t->phrases.isEmpty()) {
        for (const content::TasbihPhrase& ph : t->phrases) tiles.append({ph.count, ph.phrase});
    } else {
        tiles = {{34, strings::tasbihPhraseFallback(1)}, {33, strings::tasbihPhraseFallback(2)}, {33, strings::tasbihPhraseFallback(3)}};
    }
    return tiles;
}

QString TrackerOverlay::hadithText() const {
    const content::TasbihData* t = tasbihData();
    return t ? t->virtueText : QString();
}

QString TrackerOverlay::hadithSource() const {
    const content::TasbihData* t = tasbihData();
    if (!t) return QString();
    QString src = t->virtueAttribution;
    if (!t->virtueSource.isEmpty()) src += (src.isEmpty() ? QString() : QStringLiteral("، ")) + t->virtueSource;
    return src;
}

QString TrackerOverlay::headline() const {
    const TrackerSnapshot& s = d_.state->tracker().snapshot();
    switch (screen()) {
        case Screen::Rakah: return strings::ordinal(s.rakah);
        case Screen::Tasbih: {
            const content::TasbihData* t = tasbihData();
            return t ? t->title : strings::tasbihTitleFallback();
        }
        case Screen::DisplayOnly: return strings::prayerTitle(s);
    }
    return QString();
}

QString TrackerOverlay::progressText() const {
    const TrackerSnapshot& s = d_.state->tracker().snapshot();
    return screen() == Screen::Rakah ? strings::progress(s.rakah, s.rakahs) : QString();
}

int TrackerOverlay::dotsFilled() const {
    const TrackerSnapshot& s = d_.state->tracker().snapshot();
    return s.phase == Phase::Tasbih ? s.rakahs : s.rakah;
}

QString TrackerOverlay::currentImam() const { return d_.config->config().imamName; }

/// Friday on the wall, or the wall has no date (ruling 682): then noon and Friday are both offered and the person chooses.
bool TrackerOverlay::mayBeFriday() const {
    if (d_.timeTrust && d_.timeTrust() == time::TimeTrust::Unset) return true;
    return d_.clock && common::weekday(d_.clock->osWallFields().date) == 5;
}

QVector<Prayer> TrackerOverlay::shownPresets() const {
    QVector<Prayer> out;
    const auto cur = d_.state->tracker().snapshot().prayer;
    for (Prayer p : kPresetOrder) {
        if (p == Prayer::Jumuah && !mayBeFriday() && cur != Prayer::Jumuah) continue;
        out.append(p);
    }
    return out;
}

// ---- commands -----------------------------------------------------------------------------------------------------------------------------

bool TrackerOverlay::handleKey(QKeyEvent* event) {
    if (event->isAutoRepeat() && helpKeys().actionFor(event) == QLatin1String("reset")) return true;   // a held Home is one press, not two
    return shell::Overlay::handleKey(event);
}

/// The first press arms the button, the second goes back to the first rakah, as on the phone.
void TrackerOverlay::pressReset() {
    if (d_.state->tracker().snapshot().displayOnly) return;
    if (!resetArmed_) {
        resetArmed_ = true;
        resetArmedAt_.start();
        chromeTimer_.start();   // Home shows no buttons, and what it arms still does not outlive the chrome time
        update();
        emit resetArmedChanged();
    } else if (resetArmedAt_.elapsed() >= kResetGuardMs) {
        disarmReset();
        d_.state->trackerReset();
    }
}

void TrackerOverlay::disarmReset() {
    if (!resetArmed_) return;
    resetArmed_ = false;
    update();
    emit resetArmedChanged();
}

bool TrackerOverlay::onAction(const QString& a) {
    if (a == QLatin1String("reset")) {
        pressReset();
        return true;
    }
    disarmReset();
    if (a == QLatin1String("next")) d_.state->trackerNext();
    else if (a == QLatin1String("prev")) d_.state->trackerPrev();
    else if (a == QLatin1String("last")) d_.state->trackerLast();
    else return false;
    return true;
}

void TrackerOverlay::aboutToOpen() {
    if (d_.ensureLoaded) d_.ensureLoaded();
    tasbihCache_.reset();
    if (!d_.state->tracker().isOpen()) d_.state->trackerOpen();   // F5 and the menu open the screen first; the state follows
    refreshImam();
}

bool TrackerOverlay::requestClose() {
    d_.state->trackerClose();
    return true;
}

void TrackerOverlay::chooseImam(const QString& name) {
    const bool same = name == currentImam();
    saveImam(name);
    setFocus();
    if (!same) showChrome();
}

void TrackerOverlay::saveImam(const QString& name) {
    disarmReset();
    if (name == currentImam()) return;
    const auto r = d_.config->update([&](config::Config& c) { c.imamName = name; });
    if (!r.ok() && d_.errors) d_.errors->show(r.error(), d_.config->config().supportContact);
    refreshImam();   // on failure this puts the saved choice back
}

void TrackerOverlay::refreshImam() {
    refreshing_ = true;
    imam_->clear();
    imam_->addItem(strings::imamPlaceholder(), QString());
    const QString cur = currentImam();
    const QStringList roster = d_.config->config().imamList;
    for (const QString& n : roster) imam_->addItem(n, n);
    int idx = 0;
    if (!cur.isEmpty()) {
        idx = static_cast<int>(roster.indexOf(cur)) + 1;
        if (idx == 0) {   // the saved name is no longer in the roster: still shown, so the choice is never silently lost
            imam_->addItem(cur, cur);
            idx = imam_->count() - 1;
        }
    }
    imam_->setCurrentIndex(idx);
    imamEmpty_ = roster.isEmpty() && cur.isEmpty();
    refreshing_ = false;
    widenImamList();
    applyChromeVisibility();
    update();
}

void TrackerOverlay::widenImamList() {
    const theme::Metrics m = d_.theme->metrics(size().isEmpty() ? QSize(1280, 720) : size());
    const text::TextStyle st = text::uiStyle(static_cast<int>(m.textPx(kControlPx)));
    double widest = 0;
    for (int i = 0; i < imam_->count(); ++i) {
        const text::LaidText t = text::layoutText(imam_->itemText(i), st, 100000, 1);
        if (t.lineCount() > 0) widest = std::max(widest, t.lineWidth(0));
    }
    imam_->view()->setMinimumWidth(std::min(static_cast<int>(widest) + 48, std::max(200, width() - 40)));
}

void TrackerOverlay::restyle() {
    const theme::Palette& pal = d_.theme->palette();
    const theme::Metrics m = d_.theme->metrics(size().isEmpty() ? QSize(1280, 720) : size());
    const QFont f = text::makeFont(text::uiStyle(static_cast<int>(m.textPx(kControlPx))));
    imam_->view()->setFont(f);
    auto css = [](const QColor& c) { return c.name(QColor::HexRgb); };
    // the ground and the edge of the buttons beside it (shell::paintPressable)
    imam_->setStyleSheet(QStringLiteral("QComboBox { background: %6; color: %2; border: 2px solid %3; border-radius: %7px; padding: 0px 12px; }"
                                        "QComboBox::drop-down { border: none; width: 0px; }"
                                        "QComboBox QAbstractItemView { background: %4; color: %2; selection-background-color: %5; selection-color: %1; "
                                        "border: 2px solid %3; outline: 0; }")
                             .arg(css(pal.bgBase), css(pal.textPrimary), css(pal.hairlineBright), css(pal.bgRaised), css(pal.accent), css(pal.bgSurface))
                             .arg(static_cast<int>(m.px(theme::radius::kMd))));
    widenImamList();
}

// ---- chrome ------------------------------------------------------------------------------------------------------------------------------

void TrackerOverlay::showChrome() {
    chromeVisible_ = true;
    listRounds_ = 0;
    chromeTimer_.start();
    applyChromeVisibility();
    update();
}

void TrackerOverlay::chromeTimedOut() {
    if (imam_->view() && imam_->view()->isVisible()) {   // the list is open: keep the chrome, but not for ever before the worshippers
        if (++listRounds_ < kImamListRounds) {
            chromeTimer_.start();
            disarmReset();
            return;
        }
        imam_->hidePopup();
    }
    chromeVisible_ = false;
    disarmReset();
    applyChromeVisibility();
    update();
}

void TrackerOverlay::applyChromeVisibility() {
    const bool show = chromeVisible_ && !imamEmpty_;
    if (show) {
        const QRect r = layout().imam;
        imam_->setGeometry(r);
        // a long name shrinks to its place, as every label here: the list would cut it
        const theme::Metrics m = d_.theme->metrics(size());
        const int px = static_cast<int>(m.textPx(kControlPx));
        const text::FitResult fit = text::fitToBox(imam_->currentText(), text::uiStyle(px), QSizeF(r.width() - 28, 10.0 * px), 14, px, 1);
        imam_->setFont(text::makeFont(text::uiStyle(fit.pixelSize)));
    }
    imam_->setVisible(show);
}

void TrackerOverlay::resizeEvent(QResizeEvent*) {
    restyle();
    applyChromeVisibility();
}

QRect TrackerOverlay::presetRect(Prayer p) const {
    const Layout l = layout();
    const QVector<Prayer> shown = shownPresets();
    const int i = static_cast<int>(shown.indexOf(p));
    return i < 0 ? QRect() : l.presets[i];
}
QRect TrackerOverlay::modeRect() const { return chromeVisible_ ? layout().mode : QRect(); }
QRect TrackerOverlay::prevRect() const { return chromeVisible_ ? layout().prev : QRect(); }
QRect TrackerOverlay::nextRect() const { return chromeVisible_ ? layout().next : QRect(); }
QRect TrackerOverlay::resetRect() const { return chromeVisible_ ? layout().reset : QRect(); }
QRect TrackerOverlay::closeRect() const { return chromeVisible_ ? layout().close : QRect(); }

/// The second press of a double click is no press of a button that the first one has only just shown; nor does the double click that opened this screen show any.
void TrackerOverlay::mouseDoubleClickEvent(QMouseEvent* e) {
    if (!chromeVisible_ || revealedByPress_) return;
    mousePressEvent(e);
}

/// The list appears under the pointer at the first press of a double click, so the second one is sent to the list itself, where Qt takes it for a press and opens it.
bool TrackerOverlay::eventFilter(QObject* watched, QEvent* event) {
    if (watched == imam_ && event->type() == QEvent::MouseButtonDblClick) return true;
    if (watched == imam_ && event->type() == QEvent::MouseButtonPress) listRounds_ = 0;   // opened again: its time starts again
    return shell::Overlay::eventFilter(watched, event);
}

void TrackerOverlay::mousePressEvent(QMouseEvent* e) {
    if (pressBelongsToOpening()) return;
    const bool wasVisible = chromeVisible_;
    showChrome();
    revealedByPress_ = !wasVisible;
    if (!wasVisible) {   // the first touch only brings the controls
        disarmReset();   // a Home pressed while they were hidden does not leave «إعادة» one click from the first rakah
        return;
    }
    const QPoint pt = e->pos();
    const Layout l = layout();
    const bool tracking = !d_.state->tracker().snapshot().displayOnly;
    if (tracking && l.reset.contains(pt)) {
        pressReset();
        return;
    }
    disarmReset();
    if (l.close.contains(pt)) {
        d_.state->trackerClose();
    } else if (l.mode.contains(pt)) {
        d_.state->trackerSetDisplayOnly(tracking);
    } else if (tracking && l.next.contains(pt)) {
        d_.state->trackerNext();
    } else if (tracking && l.prev.contains(pt)) {
        d_.state->trackerPrev();
    } else {
        const QVector<Prayer> shown = shownPresets();
        for (int i = 0; i < shown.size(); ++i)
            if (l.presets[i].contains(pt)) {
                // The one that is lit already: choosing it again would send the count back to the first rakah. «إعادة» is the button for that.
                if (d_.state->tracker().snapshot().prayer != shown[i]) d_.state->trackerSelectPrayer(shown[i]);
                break;
            }
    }
}

// ---- layout ------------------------------------------------------------------------------------------------------------------------------

TrackerOverlay::Layout TrackerOverlay::layout() const {
    const theme::Metrics m = d_.theme->metrics(size());
    Layout l;
    const int margin = static_cast<int>(m.px(64));
    const int gap = static_cast<int>(m.px(14));
    const int bodyPx = static_cast<int>(m.textPx(kImamPx));
    const int smallPx = static_cast<int>(m.textPx(kControlPx));
    const int ctl = static_cast<int>(std::lround(bodyPx * 1.9));
    const int ctlS = static_cast<int>(std::lround(smallPx * 1.9));
    const int inner = width() - 2 * margin;
    int y = static_cast<int>(m.px(28));
    const int titleH = static_cast<int>(std::lround(m.textPx(kTitlePx) * 1.9));
    l.title = QRect(margin, y, inner, titleH);
    y += titleH;
    l.imamLine = QRect(margin, y, inner, ctl);
    y += ctl;

    // chrome bar at the bottom: presets row over controls row
    const int barH = ctlS + gap + ctl;
    const int barTop = height() - static_cast<int>(m.px(24)) - barH;
    l.chromeBar = QRect(margin, barTop, inner, barH);
    const int n = shownPresets().size();
    l.presetCount = n;
    const int pw = n > 0 ? (inner - (n - 1) * gap) / n : inner;
    for (int i = 0; i < n; ++i) l.presets[i] = QRect(width() - margin - (i + 1) * pw - i * gap, barTop, pw, ctlS);   // first preset at the right
    const int rowY = barTop + ctlS + gap;
    // the word «إغلاق» (ruling 111), top left in the clock's corner while the controls show, as on the dua screens, the settings and the library
    l.close = QRect(static_cast<int>(m.px(36)), static_cast<int>(m.px(36)), static_cast<int>(m.px(250)), static_cast<int>(m.px(84)));
    const int modeW = static_cast<int>(m.px(330));
    l.mode = QRect(width() - margin - modeW, rowY, modeW, ctl);
    // «إعادة» stands away from «التالي» and «السابق» (finding 22): the imam list is between them
    const int btnW = static_cast<int>(m.px(260)), btnGap = static_cast<int>(m.px(24));
    l.next = QRect(margin, rowY, btnW, ctl);
    l.prev = QRect(l.next.right() + btnGap, rowY, btnW, ctl);
    // as wide as its armed label, so that nothing moves when it is armed
    const text::LaidText armed = text::layoutText(strings::resetArmed(), text::uiStyle(smallPx), 100.0 * smallPx, 1);
    const int resetW = static_cast<int>(std::ceil(armed.lineWidth(0) + 2 * armed.lineInset(0) + m.px(32)));
    l.reset = QRect(l.mode.left() - btnGap - resetW, rowY, resetW, ctl);
    const int imamLeft = l.prev.right() + btnGap;
    l.imam = QRect(imamLeft, rowY, std::max(50, l.reset.left() - btnGap - imamLeft), ctl);

    l.hero = QRect(margin, y + gap, inner, std::max(0, barTop - gap - (y + gap)));
    return l;
}

// ---- paint --------------------------------------------------------------------------------------------------------------------------------

void TrackerOverlay::paintEvent(QPaintEvent*) {
    const theme::Palette& pal = d_.theme->palette();
    const theme::Metrics m = d_.theme->metrics(size());
    const Layout l = layout();
    const TrackerSnapshot& s = d_.state->tracker().snapshot();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), pal.bgBase);

    const int bodyPx = static_cast<int>(m.textPx(kImamPx));
    const int controlPx = static_cast<int>(m.textPx(kControlPx)), sourcePx = static_cast<int>(m.textPx(kSourcePx));
    auto centred = [&](const QString& s2, const QRectF& r, text::TextStyle st) {
        st.align = Qt::AlignHCenter;
        const text::LaidText t = text::layoutText(s2, st, r.width(), 1);
        t.paint(&p, QPointF(r.left(), r.top() + (r.height() - t.height()) / 2));
    };
    auto fitted = [&](const QString& s2, const QRectF& r, int minPx, int maxPx, const QColor& c, bool reading, int maxLines, bool bold = false) {
        text::TextStyle st = reading ? text::readingStyle(maxPx, c) : text::uiStyle(maxPx, c);
        if (bold) st.weight = text::kStrong;
        const text::FitResult fr = text::fitToBox(s2, st, r.size(), minPx, maxPx, maxLines);
        st.pixelSize = fr.pixelSize;
        const text::LaidText t = text::layoutText(s2, st, r.width(), maxLines);
        t.paint(&p, QPointF(r.left(), r.top() + std::max(0.0, (r.height() - t.height()) / 2)));
    };

    // the clock, in the top corner; «إغلاق» takes that corner while the controls are shown
    if (!chromeVisible_) clock_.paint(&p, m, pal.textPrimary);

    const Screen sc = screen();
    const QString imam = currentImam();
    if (sc == Screen::DisplayOnly) {
        // the hall sees the prayer and the imam, large
        QRectF area = QRectF(l.hero);
        const double imamH = imam.isEmpty() ? 0 : area.height() * 0.3;
        fitted(strings::prayerTitle(s), QRectF(area.left(), area.top(), area.width(), area.height() - imamH), 40, static_cast<int>(m.textPx(kDisplayTitlePx)),
               pal.textPrimary, false, 1, true);
        if (!imam.isEmpty())
            fitted(strings::imamLine(imam), QRectF(area.left(), area.bottom() - imamH, area.width(), imamH), 24, static_cast<int>(m.textPx(kDisplayImamPx)),
                   pal.textSecondary, false, 1);
    } else {
        text::TextStyle head = text::uiStyle(static_cast<int>(m.textPx(kTitlePx)), pal.textPrimary);
        head.weight = text::kStrong;
        centred(sc == Screen::Tasbih ? headline() : strings::prayerTitle(s), QRectF(l.title), head);
        if (!imam.isEmpty() && !imam_->isVisible())   // the list in the bar says the same name while the controls are shown
            centred(strings::imamLine(imam), QRectF(l.imamLine), text::uiStyle(bodyPx, pal.textSecondary));

        if (sc == Screen::Rakah) {
            const double dotD = std::min(m.px(46), static_cast<double>(l.hero.height()) / 6.0);
            const double dotsH = dotD * 1.6;
            const QRectF heroText(l.hero.left(), l.hero.top(), l.hero.width(), l.hero.height() - dotsH);
            // the count is the largest thing on the screen, and is written once: the ordinal; the dots show how many there are
            fitted(headline(), heroText, 40, static_cast<int>(m.textPx(kCountPx)), pal.accentText, false, 1, true);
            const int n = s.rakahs;
            const double gapD = dotD * 0.6;
            const double total = n * dotD + (n - 1) * gapD;
            double x = l.hero.center().x() + total / 2 - dotD;   // first dot at the right
            const double yy = l.hero.bottom() - dotsH + (dotsH - dotD) / 2;
            for (int i = 1; i <= n; ++i) {
                const bool done = i < s.rakah, cur = i == s.rakah;
                p.setPen(QPen(cur ? pal.accentBright : pal.hairlineBright, cur ? 4 : 2));
                p.setBrush(done ? QBrush(pal.primary) : cur ? QBrush(pal.accent) : QBrush(Qt::NoBrush));
                p.drawEllipse(QRectF(x, yy, dotD, dotD));
                x -= dotD + gapD;
            }
        } else {
            const QVector<TasbihTile> tiles = tasbihTiles();
            const bool hasHadith = !hadithText().isEmpty();
            const double tilesH = l.hero.height() * (hasHadith ? 0.5 : 0.8);
            const int nt = tiles.size();
            const double tgap = m.px(18);
            const double tw = (l.hero.width() - (nt - 1) * tgap) / nt;
            for (int i = 0; i < nt; ++i) {
                const QRectF r(l.hero.right() - (i + 1) * tw - i * tgap, l.hero.top(), tw, tilesH);   // first phrase at the right
                const QRectF countR(r.left() + 8, r.top() + 8, r.width() - 16, r.height() * 0.5 - 8);
                fitted(strings::times(tiles[i].count), countR, 24, static_cast<int>(m.textPx(kTasbihCountPx)), pal.accentText, false, 1, true);
                const QRectF phraseR(r.left() + 12, r.top() + r.height() * 0.5, r.width() - 24, r.height() * 0.5 - 8);
                fitted(tiles[i].phrase, phraseR, 20, static_cast<int>(m.textPx(kPhrasePx)), pal.textPrimary, true, 2);
            }
            if (hasHadith) {
                const double top = l.hero.top() + tilesH + m.px(16);
                const QRectF hr(l.hero.left(), top, l.hero.width(), l.hero.bottom() - top);
                const double srcH = sourcePx * 1.9;
                const QRectF textR(hr.left(), hr.top(), hr.width(), hr.height() - srcH);
                fitted(hadithText(), textR, 18, static_cast<int>(m.textPx(kHadithPx)), pal.textSecondary, true, 4);
                const QString src = hadithSource();
                centred(src, QRectF(hr.left(), hr.bottom() - srcH, hr.width(), srcH), text::uiStyle(sourcePx, pal.textMuted));
            }
        }
    }

    if (!chromeVisible_) return;
    // one shape for everything that is pressed; the chosen one is highlighted and bold
    auto labelPx = [&](const QString& label, const QSizeF& box, bool active) {
        text::TextStyle st = text::uiStyle(controlPx);
        if (active) st.weight = text::kStrong;
        return text::fitToBox(label, st, box, 14, controlPx, 1).pixelSize;
    };
    auto button = [&](const QRect& r, const QString& label, bool active, int leftPad = 0, int rightPad = 0, int px = 0) {
        shell::paintPressable(&p, r, pal.bgSurface, pal.hairlineBright, pal.accentBright, m.px(theme::radius::kMd), false, 0);
        const QRectF box(r.adjusted(leftPad, 0, -rightPad, 0));
        text::TextStyle st = text::uiStyle(px > 0 ? px : labelPx(label, box.size(), active), active ? pal.accentText : pal.textPrimary);
        if (active) st.weight = text::kStrong;
        centred(label, box, st);
    };
    const QVector<Prayer> shown = shownPresets();
    int presetPx = controlPx;   // one size for the row
    for (int i = 0; i < shown.size(); ++i) presetPx = std::min(presetPx, labelPx(strings::presetLabel(shown[i]), QSizeF(l.presets[i].size()), true));
    for (int i = 0; i < shown.size(); ++i) button(l.presets[i], strings::presetLabel(shown[i]), s.prayer == shown[i], 0, 0, presetPx);
    const bool tracking = !s.displayOnly;
    button(l.mode, tracking ? strings::modeTrack() : strings::modeDisplay(), !tracking);
    if (tracking) {   // display only counts nothing: these three would do nothing, so they are not there
        const int chevW = static_cast<int>(l.next.height() * 0.7) + 8;
        button(l.next, strings::next(), false, chevW, 0);   // the chevron sits at the left edge
        button(l.prev, strings::prev(), false, 0, chevW);   // and at the right edge
        button(l.reset, resetArmed_ ? strings::resetArmed() : strings::reset(), false);
        chevron(&p, QRectF(l.next.left() + 8, l.next.top(), l.next.height() * 0.7, l.next.height()), true, pal.textPrimary);
        chevron(&p, QRectF(l.prev.right() - 8 - l.prev.height() * 0.7, l.prev.top(), l.prev.height() * 0.7, l.prev.height()), false, pal.textPrimary);
    }
    button(l.close, strings::close(), false);
    if (imamEmpty_) {
        fitted(strings::imamEmptyHint(), QRectF(l.imam), 14, controlPx, pal.textMuted, false, 2);
    }
}

}  // namespace mithnah::tracker
