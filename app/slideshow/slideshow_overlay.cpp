#include "slideshow/slideshow_overlay.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QTimer>

#include <algorithm>
#include <cmath>

#include "shell/paint_util.h"
#include "slideshow/reading_layout.h"
#include "slideshow/resumed_deck.h"
#include "slideshow/strings_ar.h"
#include "text/fit.h"
#include "text/text_layout.h"

namespace mithnah::slideshow {

namespace {
// the screen's text sizes (design pixels of a 1920x1080 wall); the dua text's own size is reading_layout.cpp's, the clock's is corner_clock.cpp's
constexpr double kDeckTitlePx = theme::type::kBody;
constexpr double kSectionPx = theme::type::kTitle;
constexpr double kSubtitlePx = theme::type::kHeading;
constexpr double kLatinPx = theme::type::kBody;
constexpr double kBadgePx = 34;
constexpr double kSourcePx = 32;
constexpr double kHintPx = 26;
constexpr double kResumedPx = theme::type::kSmall;
constexpr double kControlPx = theme::type::kBody;   // a label that has no room for it shrinks to fit

// chrome button indices
enum Button { kClose = 0, kSmaller, kLarger, kPrev, kNext };

// Draws `lines` as paragraphs, centred in `area`; shrinks to fit when the lines do not fit the height (title, note, tasbih pages).
void paintLines(QPainter* p, const QStringList& lines, text::TextStyle style, const QRectF& area, int minPx) {
    if (lines.isEmpty() || area.height() < 10) return;
    text::LaidText t = text::layoutText(lines, style, area.width());
    if (t.height() > area.height()) {
        const text::FitResult fr = text::fitToBox(lines.join(QLatin1Char('\n')), style, area.size(), minPx, style.pixelSize, 0);
        style.pixelSize = fr.pixelSize;
        t = text::layoutText(lines, style, area.width());
    }
    t.paint(p, QPointF(area.left(), area.top() + std::max(0.0, (area.height() - t.height()) / 2)));
}

void drawChevron(QPainter* p, const QRectF& r, bool pointLeft, const QColor& c, double width) {
    const double cx = r.center().x(), cy = r.center().y(), s = r.width() * 0.16;
    const double dir = pointLeft ? -1 : 1;
    QPainterPath path;
    path.moveTo(cx - dir * s * 0.6, cy - s * 1.2);
    path.lineTo(cx + dir * s * 0.6, cy);
    path.lineTo(cx - dir * s * 0.6, cy + s * 1.2);
    p->setPen(QPen(c, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->setBrush(Qt::NoBrush);
    p->drawPath(path);
}
}  // namespace

SlideshowOverlay::SlideshowOverlay(appstate::AppState* state, theme::ThemeController* theme, ReadingSettings* settings, QWidget* parent)
    : shell::Overlay(QString::fromLatin1(shell::ids::kSlideshow), shell::level::kSlideshow, parent), state_(state), theme_(theme), settings_(settings) {
    setMouseTracking(true);
    chromeTimer_.setSingleShot(true);
    chromeTimer_.setInterval(kChromeHideMs);
    connect(&chromeTimer_, &QTimer::timeout, this, [this] { chromeTimedOut(); });
    footerHold_.setSingleShot(true);
    connect(&footerHold_, &QTimer::timeout, this, [this] {
        footerJustFreed_ = false;
        update();
    });
    connect(state_, &appstate::AppState::changed, this, [this](int, qint64) { update(); });
    connect(theme_, &theme::ThemeController::changed, this, [this] { update(); });

    keys_ = helpKeys();
}

const shell::KeyMap& SlideshowOverlay::helpKeys() {
    static const shell::KeyMap map = [] {
        shell::KeyMap k;
        // RTL: reading goes leftwards, so Left is "next" (the old handler and the old on-screen hint agree; the old HELP rows said the opposite)
        k.add({Qt::Key_Left, Qt::Key_PageDown, Qt::Key_Space}, QStringLiteral("next"), strings::keyNext());
        k.add({Qt::Key_Right, Qt::Key_PageUp}, QStringLiteral("prev"), strings::keyPrev());
        k.add({Qt::Key_Home}, QStringLiteral("first"), strings::keyFirst());
        k.add({Qt::Key_End}, QStringLiteral("last"), strings::keyLast());
        k.add({Qt::Key_B, Qt::Key_Period}, QStringLiteral("blank"), strings::keyBlank());
        k.add({Qt::Key_Equal, Qt::Key_Plus}, QStringLiteral("font-up"), strings::keyFontUp(), Qt::ControlModifier);
        k.add({Qt::Key_Plus}, QStringLiteral("font-up"), strings::keyFontUp(), Qt::ControlModifier | Qt::ShiftModifier);
        k.add({Qt::Key_Minus}, QStringLiteral("font-down"), strings::keyFontDown(), Qt::ControlModifier);
        k.add({Qt::Key_Underscore, Qt::Key_Minus}, QStringLiteral("font-down"), strings::keyFontDown(), Qt::ControlModifier | Qt::ShiftModifier);
        k.add({Qt::Key_0}, QStringLiteral("font-reset"), strings::keyFontReset(), Qt::ControlModifier);
        k.add({Qt::Key_Escape}, QStringLiteral("close"), strings::keyClose());
        return k;
    }();
    return map;
}

bool SlideshowOverlay::requestClose() {
    if (state_->slideshow().active()) state_->slideshowClose();
    return true;
}

bool SlideshowOverlay::onAction(const QString& a) {
    if (a == QLatin1String("next")) state_->slideshowNext();
    else if (a == QLatin1String("prev")) state_->slideshowPrev();
    else if (a == QLatin1String("first")) state_->slideshowFirst();
    else if (a == QLatin1String("last")) state_->slideshowLast();
    else if (a == QLatin1String("blank")) state_->slideshowBlank();
    else if (a == QLatin1String("font-up")) changeFont(+1);
    else if (a == QLatin1String("font-down")) changeFont(-1);
    else if (a == QLatin1String("font-reset")) {
        if (settings_->setFontScale(1.0)) state_->repaginateSlideshow();
        update();
    } else if (a == QLatin1String("close")) requestClose();
    else return false;
    return true;
}

void SlideshowOverlay::changeFont(int direction) {
    if (settings_->setFontScale(steppedFontScale(settings_->fontScale(), direction))) state_->repaginateSlideshow();
    update();
}

QString SlideshowOverlay::badgeText() const {
    const slideshow::SlideshowSnapshot& s = state_->slideshow().snapshot();
    return strings::pageBadge(s.page, s.pageCount);
}

ReadingGeometry SlideshowOverlay::geometry() const {
    return readingGeometry(size(), theme_->textScale(), settings_->fontScale());
}

void SlideshowOverlay::setResumedDeck(ResumedDeck* resumed) {
    resumed_ = resumed;
    if (resumed)
        connect(resumed, &ResumedDeck::changed, this, [this] {
            // the click that ends the line reaches this screen after the line is gone, and a double click sends a second one: neither may press a button that nobody saw
            footerJustFreed_ = true;
            footerHold_.start(kFooterHoldMs);
            update();
        });
    update();
}

bool SlideshowOverlay::resumedLineShown() const { return resumed_ && resumed_->pending() && state_->slideshow().active() && !state_->slideshow().snapshot().blanked; }

QRect SlideshowOverlay::resumedLineRect() const {
    if (!resumedLineShown()) return QRect();
    // the whole footer band under the page's stage (the badge, the source and the key line give way for as long as the deck has not
    // been touched, so that the line can be as large as two lines allow)
    const theme::Metrics m = theme_->metrics(size());
    const ReadingGeometry g = geometry();
    const int top = height() - static_cast<int>(m.px(166));
    return QRect(g.stage.left(), top, g.stage.width(), static_cast<int>(m.px(142)));
}

void SlideshowOverlay::chromeTimedOut() {
    chromeVisible_ = false;
    update();
}

void SlideshowOverlay::showChrome() {
    chromeVisible_ = true;
    chromeTimer_.start();
    update();
}

void SlideshowOverlay::mouseMoveEvent(QMouseEvent*) { showChrome(); }

QRect SlideshowOverlay::buttonRect(int index) const {
    // the line of a deck that came back takes the whole footer
    if (!chromeVisible_ || ((index == kPrev || index == kNext) && (footerJustFreed_ || resumedLineShown()))) return QRect();
    return buttonPlace(index);
}

QRect SlideshowOverlay::buttonPlace(int index) const {
    const theme::Metrics m = theme_->metrics(size());
    const int h = static_cast<int>(m.px(84));
    const int margin = static_cast<int>(m.px(36));
    switch (index) {
        case kClose: {  // top left, as in the settings and the library
            const int w = static_cast<int>(m.px(250));
            return QRect(margin, margin, w, h);
        }
        case kLarger: {  // top right: "-" then "+" reading leftwards
            const int w = static_cast<int>(m.px(190));
            return QRect(width() - margin - 2 * w - static_cast<int>(m.px(150)), margin, w, h);
        }
        case kSmaller: {
            const int w = static_cast<int>(m.px(190));
            return QRect(width() - margin - w, margin, w, h);
        }
        case kPrev:
        case kNext: {  // in the footer, under the page's stage: over the page they would cover the ends of its lines
            const int w = static_cast<int>(m.px(300)), bh = static_cast<int>(m.px(96));
            const int y = height() - static_cast<int>(m.px(34)) - bh;
            return QRect(index == kPrev ? width() - margin - w : margin, y, w, bh);
        }
    }
    return QRect();
}
QRect SlideshowOverlay::closeButtonRect() const { return buttonRect(kClose); }
QRect SlideshowOverlay::smallerButtonRect() const { return buttonRect(kSmaller); }
QRect SlideshowOverlay::largerButtonRect() const { return buttonRect(kLarger); }
QRect SlideshowOverlay::prevButtonRect() const { return buttonRect(kPrev); }
QRect SlideshowOverlay::nextButtonRect() const { return buttonRect(kNext); }

QRect SlideshowOverlay::deckTitleRect() const {
    const theme::Metrics m = theme_->metrics(size());
    // clear of both corners' buttons, shown or not, so that the name neither moves nor changes size when they hide; as much on each side, so it stays centred
    const int side = std::max(buttonPlace(kClose).right() + 1, width() - buttonPlace(kLarger).left()) + static_cast<int>(m.px(24));
    return QRect(side, static_cast<int>(m.px(10)), width() - 2 * side, static_cast<int>(m.px(120)));   // it ends where the stage begins
}

text::FitResult SlideshowOverlay::deckTitleFit(const QString& title) const {
    const theme::Metrics m = theme_->metrics(size());
    const text::TextStyle st = text::uiStyle(static_cast<int>(m.textPx(kDeckTitlePx)), theme_->palette().textSecondary);
    // a long name: two lines, and smaller if it must be, down to 28 design px (never under the 14 px a screen can be read at)
    const int floorPx = std::min(st.pixelSize, std::max(14, static_cast<int>(m.px(28))));
    return text::fitToBox(title, st, QSizeF(deckTitleRect().size()), floorPx, st.pixelSize, 2);
}

QString SlideshowOverlay::deckTitleShown(const QString& title) const {
    const text::TextStyle st = text::uiStyle(deckTitleFit(title).pixelSize, theme_->palette().textSecondary);
    const double width = deckTitleRect().width();
    if (!text::layoutText(title, st, width, 2).truncated()) return title;
    // longer than two lines at the floor: whole words give way to «…», and letters only where one word is left
    QString kept = title.simplified();
    while (!kept.isEmpty()) {
        const auto space = kept.lastIndexOf(QLatin1Char(' '));
        kept.truncate(space > 0 ? space : kept.size() - 1);
        const QString shown = kept + QChar(0x2026);
        if (!text::layoutText(shown, st, width, 2).truncated()) return shown;
    }
    return QString(QChar(0x2026));
}

void SlideshowOverlay::mousePressEvent(QMouseEvent* e) {
    const bool wasVisible = chromeVisible_;
    showChrome();
    const slideshow::SlideshowSnapshot& snap = state_->slideshow().snapshot();
    if (snap.blanked) {  // a click on a blank wall brings the page back
        state_->slideshowBlank(false);
        return;
    }
    if (!wasVisible) return;  // the first touch only reveals the controls
    if (closeButtonRect().contains(e->pos())) requestClose();
    else if (largerButtonRect().contains(e->pos())) changeFont(+1);
    else if (smallerButtonRect().contains(e->pos())) changeFont(-1);
    else if (prevButtonRect().contains(e->pos())) state_->slideshowPrev();
    else if (nextButtonRect().contains(e->pos())) state_->slideshowNext();
}

void SlideshowOverlay::resizeEvent(QResizeEvent*) {
    if (repaginatePending_ || !state_->slideshow().active()) return;
    repaginatePending_ = true;
    QMetaObject::invokeMethod(
        this,
        [this] {
            repaginatePending_ = false;
            state_->repaginateSlideshow();
            update();
        },
        Qt::QueuedConnection);
}

void SlideshowOverlay::paintEvent(QPaintEvent*) {
    const theme::Palette& pal = theme_->palette();
    const theme::Metrics m = theme_->metrics(size());
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const slideshow::Slideshow& show = state_->slideshow();
    const slideshow::SlideshowSnapshot& snap = show.snapshot();
    if (snap.blanked || !show.active()) {
        p.fillRect(rect(), Qt::black);
        return;
    }
    p.fillRect(rect(), pal.bgBase);
    const Page* page = show.currentPage();
    const ReadingGeometry g = geometry();
    const bool isTitle = page && page->kind == QLatin1String("title");

    // the clock, in the top corner; «إغلاق» takes that corner while the controls are shown
    if (!chromeVisible_) clock_.paint(&p, m, pal.textPrimary);

    // the deck's name, once: not over a title page or a heading that already says exactly it. It keeps clear of the corners and their buttons.
    const QString said = !page ? QString() : isTitle ? page->lines.join(QLatin1Char(' ')).simplified() : page->heading.simplified();
    if (said != snap.deck.title.simplified()) {
        const QRectF band(deckTitleRect());
        text::TextStyle st = text::uiStyle(deckTitleFit(snap.deck.title).pixelSize, pal.textSecondary);
        const text::LaidText t = text::layoutText(deckTitleShown(snap.deck.title), st, band.width(), 2);
        t.paint(&p, QPointF(band.left(), band.top() + (band.height() - t.height()) / 2));
    }

    // the page
    if (page) {
        QRectF area(g.stage);
        if (isTitle) {
            const double h = area.height();
            paintLines(&p, page->lines, text::readingStyle(g.pixelSize, pal.accentText), QRectF(area.left(), area.top(), area.width(), h * 0.55), 14);
            QRectF sub(area.left(), area.top() + h * 0.58, area.width(), h * 0.2);
            if (!page->subtitle.isEmpty())
                paintLines(&p, QStringList{page->subtitle}, text::uiStyle(static_cast<int>(m.textPx(kSubtitlePx)), pal.textSecondary), sub, 20);
            if (!page->latin.isEmpty()) {
                text::TextStyle ls = text::readingStyle(static_cast<int>(m.textPx(kLatinPx)), pal.textMuted);
                ls.direction = Qt::LeftToRight;
                paintLines(&p, QStringList{page->latin}, ls, QRectF(area.left(), area.top() + h * 0.8, area.width(), h * 0.2), 16);
            }
        } else {
            if (!page->heading.isEmpty()) {
                text::TextStyle hs = text::uiStyle(static_cast<int>(m.textPx(kSectionPx)), pal.accentBright);
                hs.weight = text::kStrong;
                const double hh = text::lineGeometry(text::makeFont(hs)).pitch;
                paintLines(&p, QStringList{page->heading}, hs, QRectF(area.left(), area.top(), area.width(), hh), 20);
                area.setTop(area.top() + hh + m.px(theme::space::k4));
            }
            const text::TextStyle st = text::readingStyle(g.pixelSize, pal.textPrimary);
            const text::LaidText t = text::layoutText(page->lines, st, area.width());
            if (page->kind == QLatin1String("text") && page->heading.isEmpty() && t.lineCount() <= g.linesPerPage) {
                for (int i = 0; i < t.lineCount(); ++i) t.paintLine(&p, lineOrigin(g, t, i), i);
            } else {   // one page whatever its length: it shrinks to fit
                paintLines(&p, page->lines, st, area, 14);
            }
        }
    }

    // footer: the badge (what the phone shows too), the source, the key hint; with the controls, the badge between «التالي» and «السابق»; until the first key on a deck that came back by itself, the line that says so
    if (resumedLineShown()) {
        const QRectF box = resumedLineRect();
        const QRectF inner = box.adjusted(m.px(24), m.px(2), -m.px(24), -m.px(2));
        text::TextStyle st = text::uiStyle(static_cast<int>(m.textPx(kResumedPx)), pal.accentText);
        st.align = Qt::AlignHCenter;
        const text::FitResult fr = text::fitToBox(strings::resumedLine(), st, inner.size(), 14, st.pixelSize, 2);   // two lines at most, the text size as large as the box allows
        st.pixelSize = fr.pixelSize;
        const text::LaidText t = text::layoutText(strings::resumedLine(), st, inner.width());
        t.paint(&p, QPointF(inner.left(), inner.top() + std::max(0.0, (inner.height() - t.height()) / 2)));
    } else if (chromeVisible_) {
        const QRect nx = buttonPlace(kNext), pv = buttonPlace(kPrev);   // where they stand, also in the second in which they are not there yet
        shell::drawCentered(&p, badgeText(), text::uiStyle(static_cast<int>(m.textPx(kBadgePx)), pal.textSecondary), QRectF(nx.right(), nx.top(), pv.left() - nx.right(), nx.height()));
    } else {
        const double y0 = height() - m.px(170) + m.px(20);
        const QRectF badge(g.stage.left() + g.stage.width() / 2, y0, g.stage.width() / 2, m.px(70));
        const QRectF source(g.stage.left(), y0, g.stage.width() / 2, m.px(70));
        text::TextStyle bs = text::uiStyle(static_cast<int>(m.textPx(kBadgePx)), pal.textSecondary);
        bs.align = Qt::AlignRight;
        {
            const text::LaidText t = text::layoutText(badgeText(), bs, badge.width(), 1);
            t.paint(&p, badge.topLeft());
        }
        if (!snap.deck.source.isEmpty()) {
            text::TextStyle ss = text::uiStyle(static_cast<int>(m.textPx(kSourcePx)), pal.textMuted);
            ss.align = Qt::AlignLeft;
            const QString s = strings::sourceLine(snap.deck.source);
            const text::FitResult fr = text::fitToBox(s, ss, source.size(), 14, ss.pixelSize, 1);
            ss.pixelSize = fr.pixelSize;
            const text::LaidText t = text::layoutText(s, ss, source.width(), 1);
            t.paint(&p, source.topLeft());
        }
        // the keys: on the first page, for who opens the deck with a keyboard; not under every page
        if (snap.page == 0)
            shell::drawCentered(&p, strings::hint(), text::uiStyle(static_cast<int>(m.textPx(kHintPx)), pal.textMuted), QRectF(g.stage.left(), y0 + m.px(66), g.stage.width(), m.px(60)));
    }

    // chrome: the one shape of everything that is pressed, all of it off the page's stage
    if (chromeVisible_) {
        auto button = [&](const QRect& r, const QString& label, int leftPad = 0, int rightPad = 0) {
            shell::paintPressable(&p, r, pal.bgSurface, pal.hairlineBright, pal.accentBright, m.px(theme::radius::kMd), false, 0);
            const QRectF box(r.adjusted(leftPad, 0, -rightPad, 0));
            text::TextStyle st = text::uiStyle(static_cast<int>(m.textPx(kControlPx)), pal.textPrimary);
            st.pixelSize = text::fitToBox(label, st, box.size(), 14, st.pixelSize, 1).pixelSize;
            shell::drawCentered(&p, label, st, box);
        };
        button(closeButtonRect(), strings::close());
        const QRect lg = largerButtonRect(), sm = smallerButtonRect();
        button(lg, strings::fontLarger());
        button(sm, strings::fontSmaller());
        const QRectF scaleBox(lg.right(), lg.top(), sm.left() - lg.right(), lg.height());
        const QString scaleText = strings::fontScaleLabel(settings_->fontScale());
        text::TextStyle scaleStyle = text::uiStyle(static_cast<int>(m.textPx(kControlPx)), pal.textSecondary);
        scaleStyle.pixelSize = text::fitToBox(scaleText, scaleStyle, scaleBox.size(), 14, scaleStyle.pixelSize, 1).pixelSize;
        shell::drawCentered(&p, scaleText, scaleStyle, scaleBox);
        const QRect pv = prevButtonRect(), nx = nextButtonRect();
        if (!nx.isNull()) {
            const int arrow = nx.height();   // a square at the outer edge
            button(nx, strings::next(), arrow, 0);
            button(pv, strings::prev(), 0, arrow);
            drawChevron(&p, QRectF(pv.right() + 1 - arrow, pv.top(), arrow, arrow), false, pal.textPrimary, std::max(3.0, m.px(8)));  // previous points right (RTL)
            drawChevron(&p, QRectF(nx.left(), nx.top(), arrow, arrow), true, pal.textPrimary, std::max(3.0, m.px(8)));
        }
    }
}

}  // namespace mithnah::slideshow
