#include "integration/wall_host.h"

#include <QPainter>

#include <algorithm>
#include <cmath>

#include "text/text_layout.h"
#include "text/text_style.h"

namespace mithnah::integration {

namespace {
// At least 22 real pixels on the smallest wall (720 lines), like the wall's own warnings.
constexpr double kTextDesignPx = 34;
constexpr int kMinTextPx = 22;

int textPx(const theme::Metrics& m) { return std::max(kMinTextPx, static_cast<int>(std::lround(m.px(kTextDesignPx)))); }
}  // namespace

NoticeLine::NoticeLine(theme::ThemeController* theme, QWidget* parent) : QWidget(parent), theme_(theme) {
    setAttribute(Qt::WA_OpaquePaintEvent);
    setFocusPolicy(Qt::NoFocus);
    connect(theme_, &theme::ThemeController::changed, this, [this] { update(); });
}

void NoticeLine::setText(const QString& text) {
    text_ = text;
    update();
}

int NoticeLine::preferredHeight(const QSize& window) const { return static_cast<int>(std::ceil(textPx(theme_->metrics(window)) * 2.4)); }

void NoticeLine::paintEvent(QPaintEvent*) {
    const theme::Palette& pal = theme_->palette();
    QPainter p(this);
    p.fillRect(rect(), pal.bgInset);
    QColor tint = pal.danger;
    tint.setAlphaF(0.45);
    p.fillRect(rect(), tint);
    const theme::Metrics m = theme_->metrics(window()->size());
    const int side = static_cast<int>(m.px(theme::space::k7));
    const double room = std::max(10, width() - 2 * side);
    // one line always: a narrow window gets smaller letters, not a cut sentence
    int px = textPx(m);
    text::LaidText laid = text::layoutText(text_, text::uiStyle(px, pal.textPrimary), room);
    while (laid.lineCount() > 1 && px > 10) laid = text::layoutText(text_, text::uiStyle(--px, pal.textPrimary), room);
    laid.paint(&p, QPointF((width() - room) / 2, (height() - laid.height()) / 2));
}

WallHost::WallHost(theme::ThemeController* theme, QWidget* parent) : QWidget(parent), notice_(new NoticeLine(theme, this)) {
    setFocusPolicy(Qt::NoFocus);
    notice_->hide();
}

void WallHost::setWall(QWidget* wall) {
    wall_ = wall;
    wall_->setParent(this);
    wall_->show();
    relayout();
}

void WallHost::setNotice(const QString& text) {
    if (text == notice_->text()) return;
    notice_->setText(text);
    notice_->setVisible(!text.isEmpty());
    relayout();
}

void WallHost::resizeEvent(QResizeEvent*) { relayout(); }

void WallHost::relayout() {
    const int top = notice_->text().isEmpty() ? 0 : std::min(height(), notice_->preferredHeight(size()));
    if (top > 0) notice_->setGeometry(0, 0, width(), top);
    if (wall_) wall_->setGeometry(0, top, width(), height() - top);
}

}  // namespace mithnah::integration
