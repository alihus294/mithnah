#include "shell/desk_window.h"

#include <QAbstractItemView>
#include <QCloseEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>

#include <algorithm>

#include "shell/floating_menu.h"
#include "shell/overlay.h"
#include "shell/paint_util.h"
#include "shell/strings_ar.h"
#include "text/text_layout.h"

namespace mithnah::shell {

namespace {
// design pixels of a 1920x1080 screen
constexpr double kSide = theme::space::k8, kTop = theme::space::k5, kGap = theme::space::k4, kPad = theme::space::k6;
constexpr double kCaptionPx = theme::type::kBody, kCaptionHeight = 76;
constexpr double kButtonPx = theme::type::kBody, kButtonHeight = 104;
constexpr double kTitleHeight = 130, kNoteHeight = 70;
constexpr double kTextPx = theme::type::kTitle;                 ///< of the page, at most: the operator reads it beside the person before the wall
constexpr double kLargePx = theme::type::kHeading * 1.6;        ///< the rakah, the next prayer
constexpr int kFloorPx = 14;
constexpr int kTextFloorPx = 8;                                 ///< a long page is small here rather than cut

/// One block in the middle of `area`, as large as it fits, `most` pixels at most.
void paintFitted(QPainter* p, const QString& s, text::TextStyle style, const QRectF& area, int least, int most, int maxLines) {
    if (s.isEmpty() || area.height() < 4) return;
    style.pixelSize = text::fitToBox(s, style, area.size(), std::min(least, most), most, maxLines).pixelSize;
    const text::LaidText t = text::layoutText(s, style, area.width());
    t.paint(p, QPointF(area.left(), area.top() + std::max(0.0, (area.height() - t.height()) / 2)));
}
}  // namespace

DeskWindow::DeskWindow(theme::ThemeController* theme, std::function<bool()> mayClose, QWidget* mainWindow)
    : QWidget(mainWindow, Qt::Window | Qt::FramelessWindowHint), theme_(theme), mayClose_(std::move(mayClose)), list_(new QComboBox(this)) {
    setWindowTitle(QStringLiteral("Mithnah"));
    setLayoutDirection(Qt::RightToLeft);
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setAttribute(Qt::WA_ShowWithoutActivating);   // a projector that is plugged in takes the keyboard from nobody
    setAutoFillBackground(false);
    list_->setFocusPolicy(Qt::NoFocus);
    list_->setLayoutDirection(Qt::RightToLeft);
    list_->setMaxVisibleItems(8);
    list_->hide();
    connect(list_, QOverload<int>::of(&QComboBox::activated), this, [this](int index) {
        if (!filling_ && source_ && source_->choose) source_->choose(index);
        refresh();   // where the choice could not be saved the list goes back to what holds
    });
    connect(theme_, &theme::ThemeController::changed, this, [this] {
        placeList();
        update();
    });
}

void DeskWindow::setSource(const DeskSource* source) {
    source_ = source;
    refresh();
}

void DeskWindow::refresh() {
    DeskNow next = source_ && source_->now ? source_->now() : DeskNow();
    const bool listMoved = !next.list.isEmpty() && next.listIndex != list_->currentIndex();   // the person chose, and it was not taken
    if (next == now_ && !listMoved) return;
    now_ = std::move(next);
    placeList();
    update();
}

bool DeskWindow::held() const { return held_.isValid() && held_.elapsed() < Overlay::kOpenedByPressHoldMs; }

// ---- places -----------------------------------------------------------------------------------------------------------------------------

QRect DeskWindow::rowRect(int row) const {
    const theme::Metrics m = theme_->metrics(size());
    const int side = static_cast<int>(m.px(kSide)), h = static_cast<int>(m.px(kButtonHeight)), gap = static_cast<int>(m.px(kGap));
    const int bottom = menuPillRect(size()).top() - gap;   // «القائمة» has its corner under the rows
    const int rows = now_.rows.size();
    return QRect(side, bottom - (rows - row) * h - (rows - 1 - row) * gap, width() - 2 * side, h);
}

QRect DeskWindow::slotRect(int row, int index) const {
    const QRect r = rowRect(row);
    const int n = now_.rows[row].size(), gap = static_cast<int>(theme_->metrics(size()).px(kGap));
    const int w = (r.width() - (n - 1) * gap) / n;
    return QRect(r.right() + 1 - (index + 1) * w - index * gap, r.top(), w, r.height());
}

QRect DeskWindow::buttonRect(const QString& id) const {
    for (int row = 0; row < now_.rows.size(); ++row)
        for (int i = 0; i < now_.rows[row].size(); ++i)
            if (!now_.rows[row][i].list && now_.rows[row][i].id == id) return slotRect(row, i);
    return QRect();
}

QRect DeskWindow::cardRect() const {
    const theme::Metrics m = theme_->metrics(size());
    const int side = static_cast<int>(m.px(kSide)), top = static_cast<int>(m.px(kTop + kCaptionHeight));
    const int bottom = (now_.rows.isEmpty() ? menuPillRect(size()).top() : rowRect(0).top()) - static_cast<int>(m.px(kPad));
    return QRect(side, top, width() - 2 * side, std::max(0, bottom - top));
}

QRect DeskWindow::textRect() const {
    const theme::Metrics m = theme_->metrics(size());
    const int pad = static_cast<int>(m.px(kPad));
    QRect r = cardRect().adjusted(pad, static_cast<int>(m.px(kTitleHeight)), -pad, -pad / 2);
    if (!now_.note.isEmpty()) r.setBottom(r.bottom() - static_cast<int>(m.px(kNoteHeight)));
    if (!now_.heading.isEmpty()) r.setTop(r.top() + static_cast<int>(m.px(kNoteHeight * theme_->textScale())));
    if (!now_.under.isEmpty()) r.setBottom(r.bottom() - static_cast<int>(now_.under.size() * m.px(kNoteHeight)));
    return r;
}

text::FitResult DeskWindow::textFit() const {
    const int most = static_cast<int>(theme_->metrics(size()).textPx(kTextPx));
    return text::fitToBox(now_.text.join(QLatin1Char('\n')), text::readingStyle(most), QSizeF(textRect().size()), std::min(kTextFloorPx, most), most, 0);
}

void DeskWindow::placeList() {
    QRect place;
    for (int row = 0; row < now_.rows.size(); ++row)
        for (int i = 0; i < now_.rows[row].size(); ++i)
            if (now_.rows[row][i].list) place = slotRect(row, i);
    if (place.isNull() || now_.list.isEmpty()) {
        list_->hidePopup();
        list_->hide();
        return;
    }
    const theme::Palette& pal = theme_->palette();
    const theme::Metrics m = theme_->metrics(size());
    const int px = static_cast<int>(m.textPx(kButtonPx));
    filling_ = true;
    QStringList has;
    for (int i = 0; i < list_->count(); ++i) has << list_->itemText(i);
    if (has != now_.list) {
        list_->clear();
        list_->addItems(now_.list);
    }
    list_->setCurrentIndex(now_.listIndex);
    filling_ = false;
    const auto css = [](const QColor& c) { return c.name(QColor::HexRgb); };
    // as the counter's list of imams (tracker/tracker_overlay.cpp restyle)
    const QString sheet = QStringLiteral("QComboBox { background: %6; color: %2; border: 2px solid %3; border-radius: %7px; padding: 0px 12px; }"
                                         "QComboBox::drop-down { border: none; width: 0px; }"
                                         "QComboBox QAbstractItemView { background: %4; color: %2; selection-background-color: %5; selection-color: %1; "
                                         "border: 2px solid %3; outline: 0; }")
                              .arg(css(pal.bgBase), css(pal.textPrimary), css(pal.hairlineBright), css(pal.bgRaised), css(pal.accent), css(pal.bgSurface))
                              .arg(static_cast<int>(m.px(theme::radius::kMd)));
    if (list_->styleSheet() != sheet) list_->setStyleSheet(sheet);
    list_->view()->setFont(text::makeFont(text::uiStyle(px)));
    const text::FitResult fit = text::fitToBox(list_->currentText(), text::uiStyle(px), QSizeF(std::max(10, place.width() - 28), 10.0 * px), kFloorPx, std::max(kFloorPx, px), 1);
    list_->setFont(text::makeFont(text::uiStyle(fit.pixelSize)));
    double widest = 0;
    for (const QString& name : now_.list) {
        const text::LaidText t = text::layoutText(name, text::uiStyle(px), 100000, 1);
        if (t.lineCount() > 0) widest = std::max(widest, t.lineWidth(0));
    }
    list_->view()->setMinimumWidth(std::min(static_cast<int>(widest) + 48, std::max(200, width() - 40)));
    list_->setGeometry(place);
    list_->show();
}

// ---- events -----------------------------------------------------------------------------------------------------------------------------

bool DeskWindow::event(QEvent* event) {
    const bool handled = QWidget::event(event);
    if (event->type() == QEvent::WindowActivate || event->type() == QEvent::WindowDeactivate) emit activeChanged(event->type() == QEvent::WindowActivate);
    return handled;
}

void DeskWindow::closeEvent(QCloseEvent* event) {
    if (mayClose_ && mayClose_()) {
        event->accept();
        return;
    }
    event->ignore();
    emit closeAsked();
}

void DeskWindow::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    placeList();
    emit resized();
}

void DeskWindow::keyPressEvent(QKeyEvent* event) { event->ignore(); }   // as MainWindow: what the router left is nobody's

void DeskWindow::mousePressEvent(QMouseEvent* event) {
    if (held() || !source_ || !source_->press) return;
    for (const QVector<DeskButton>& row : now_.rows)
        for (const DeskButton& b : row)
            if (!b.list && buttonRect(b.id).contains(event->pos())) {
                const QString id = b.id;   // the press may change what is shown
                source_->press(id);
                return;
            }
}

// ---- paint ------------------------------------------------------------------------------------------------------------------------------

void DeskWindow::paintEvent(QPaintEvent*) {
    const theme::Palette& pal = theme_->palette();
    const theme::Metrics m = theme_->metrics(size());
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), pal.bgBase);
    if (!source_) return;

    const int bodyPx = static_cast<int>(m.textPx(theme::type::kBody)), side = static_cast<int>(m.px(kSide)), pad = static_cast<int>(m.px(kPad));
    text::TextStyle caption = text::uiStyle(static_cast<int>(m.textPx(kCaptionPx)), pal.accentText);
    caption.align = Qt::AlignRight;
    caption.weight = text::kStrong;
    paintFitted(&p, strings::worshippersScreen(), caption, QRectF(side, m.px(kTop), width() - 2 * side, m.px(kCaptionHeight)), kFloorPx, caption.pixelSize, 1);

    const QRect card = cardRect();
    p.setBrush(pal.bgAlt);
    p.setPen(QPen(pal.hairline, 2));
    p.drawRoundedRect(card, m.px(theme::radius::kLg), m.px(theme::radius::kLg));

    const QRectF inner = QRectF(card).adjusted(pad, pad / 2, -pad, -pad / 2);
    QRectF titleBox(inner.left(), inner.top(), inner.width(), m.px(kTitleHeight) - pad / 2);
    text::TextStyle title = text::uiStyle(bodyPx, pal.textPrimary);
    title.weight = text::kStrong;
    const int titlePx = static_cast<int>(m.textPx(theme::type::kTitle));
    if (now_.text.isEmpty()) {
        paintFitted(&p, now_.title, title, titleBox, kFloorPx, titlePx, 2);
        const QRectF middle(inner.left(), titleBox.bottom(), inner.width(), inner.bottom() - titleBox.bottom() - (now_.note.isEmpty() ? 0 : m.px(kNoteHeight)));
        text::TextStyle large = text::uiStyle(bodyPx, pal.accentText);
        large.weight = text::kStrong;
        paintFitted(&p, now_.headline, large, middle, kFloorPx, static_cast<int>(m.textPx(kLargePx)), 0);
    } else {
        // the name at the right, the page's number at the left of the same line
        const double number = inner.width() * 0.28;
        title.align = Qt::AlignRight;
        paintFitted(&p, now_.title, title, titleBox.adjusted(number + pad, 0, 0, 0), kFloorPx, titlePx, 2);
        text::TextStyle count = text::uiStyle(bodyPx, pal.textSecondary);
        count.align = Qt::AlignLeft;
        paintFitted(&p, now_.headline, count, QRectF(titleBox.left(), titleBox.top(), number, titleBox.height()), kFloorPx, bodyPx, 1);
        const QRectF box(textRect());
        if (!now_.heading.isEmpty()) {
            text::TextStyle heading = text::uiStyle(bodyPx, pal.accentBright);
            heading.weight = text::kStrong;
            const double h = m.px(kNoteHeight * theme_->textScale());
            paintFitted(&p, now_.heading, heading, QRectF(box.left(), box.top() - h, box.width(), h), kFloorPx, bodyPx, 1);
        }
        const text::LaidText page = text::layoutText(now_.text, text::readingStyle(textFit().pixelSize, pal.textPrimary), box.width());
        page.paint(&p, QPointF(box.left(), box.top() + std::max(0.0, (box.height() - page.height()) / 2)));
        double y = box.bottom();
        for (const QString& line : now_.under) {
            text::TextStyle st = text::uiStyle(bodyPx, pal.textSecondary);
            st.direction = line.isRightToLeft() ? Qt::RightToLeft : Qt::LeftToRight;
            paintFitted(&p, line, st, QRectF(box.left(), y, box.width(), m.px(kNoteHeight)), kFloorPx, static_cast<int>(m.textPx(theme::type::kSmall)), 1);
            y += m.px(kNoteHeight);
        }
    }
    if (!now_.note.isEmpty())
        paintFitted(&p, now_.note, text::uiStyle(bodyPx, pal.accentText), QRectF(inner.left(), inner.bottom() - m.px(kNoteHeight), inner.width(), m.px(kNoteHeight)), kFloorPx,
                    static_cast<int>(m.textPx(theme::type::kSmall)), 2);

    const int buttonPx = static_cast<int>(m.textPx(kButtonPx));
    for (int row = 0; row < now_.rows.size(); ++row) {
        const QVector<DeskButton>& buttons = now_.rows[row];
        int px = buttonPx;   // one size for the row
        const auto styleOf = [&](const DeskButton& b) {
            text::TextStyle st = text::uiStyle(px, b.chosen ? pal.accentText : pal.textPrimary);
            if (b.chosen) st.weight = text::kStrong;
            return st;
        };
        for (int i = 0; i < buttons.size(); ++i)
            if (!buttons[i].list) px = std::min(px, text::fitToBox(buttons[i].label, styleOf(buttons[i]), QSizeF(slotRect(row, i).adjusted(pad / 3, 0, -pad / 3, 0).size()), std::min(kFloorPx, buttonPx), buttonPx, 1).pixelSize);
        for (int i = 0; i < buttons.size(); ++i) {
            if (buttons[i].list) continue;
            const QRect r = slotRect(row, i);
            paintPressable(&p, r, pal.bgSurface, pal.hairlineBright, pal.accentBright, m.px(theme::radius::kMd), buttons[i].chosen, 0);
            drawCentered(&p, buttons[i].label, styleOf(buttons[i]), QRectF(r));
        }
    }
}

}  // namespace mithnah::shell
