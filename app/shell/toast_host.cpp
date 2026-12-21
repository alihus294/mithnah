#include "shell/toast_host.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>

#include "shell/floating_menu.h"
#include "shell/strings_ar.h"
#include "text/text_layout.h"
#include "theme/tokens.h"

namespace mithnah::shell {

ToastHost::ToastHost(theme::ThemeController* theme, QWidget* parent) : QWidget(parent), theme_(theme) {
    setFocusPolicy(Qt::NoFocus);
    setAttribute(Qt::WA_NoSystemBackground);
    timer_.setSingleShot(true);
    timer_.setTimerType(Qt::CoarseTimer);
    connect(&timer_, &QTimer::timeout, this, [this] { dismissCurrent(); });
    connect(theme_, &theme::ThemeController::changed, this, [this] {
        layoutToast();
        update();
    });
    hide();
}

void ToastHost::post(const ToastSpec& spec) {
    const bool same = current_ && current_->key == spec.key;
    current_ = spec;
    layoutToast();
    remaining_ = spec.durationMs > 0 ? spec.durationMs : -1;
    if (!same || !isVisible()) QWidget::show();
    raise();
    startTimer();
    update();
}

void ToastHost::startTimer() {
    timer_.stop();
    if (remaining_ <= 0 || hovering_) return;
    shownClock_.start();
    timer_.start(remaining_);
}

int ToastHost::remainingMs() const {
    if (!current_ || remaining_ < 0) return -1;
    if (timer_.isActive()) return std::max(0, remaining_ - static_cast<int>(shownClock_.elapsed()));
    return remaining_;
}

void ToastHost::dismiss(const QString& key) {
    if (current_ && current_->key == key) dismissCurrent();
}

void ToastHost::dismissCurrent() {
    if (!current_) return;
    const QString key = current_->key;
    current_.reset();
    timer_.stop();
    remaining_ = -1;
    hovering_ = false;
    QWidget::hide();
    emit dismissed(key);
}

void ToastHost::relayout() { layoutToast(); }

void ToastHost::layoutToast() {
    if (!current_ || !parentWidget()) return;
    const QSize win = parentWidget()->size();
    const theme::Metrics m = theme_->metrics(win);
    const int pad = static_cast<int>(m.px(theme::space::k5));
    // row 20, B (ruling 859 B3): centred as before, but no wider than keeps its left edge 16 design px right of the «القائمة» pill, so the pill's word is never
    // covered (with an overlay open too: the cap only narrows the toast)
    const int clearOfPill = menuPillRect(win).right() + 1 + static_cast<int>(m.px(16));
    const int maxW = std::max(200, static_cast<int>(std::min({win.width() * 0.8, m.px(1500), static_cast<double>(win.width() - 2 * clearOfPill)})));
    const int actionW = current_->actionLabel.isEmpty() ? 0 : static_cast<int>(m.px(260));
    const int textW = maxW - 2 * pad - (actionW ? actionW + pad : 0);
    int h = pad;
    auto block = [&](const QString& s, double designPx) {
        if (s.isEmpty()) return;
        text::TextStyle st = text::uiStyle(static_cast<int>(m.textPx(designPx)));
        h += static_cast<int>(text::layoutText(s, st, textW).height());
    };
    block(current_->title, theme::type::kBody);
    block(current_->hint, theme::type::kSmall);
    block(current_->footer, theme::type::kSmall * 0.85);
    h += pad;
    setGeometry((win.width() - maxW) / 2, win.height() - h - static_cast<int>(m.px(theme::space::k7)), maxW, h);
    const int btnH = static_cast<int>(m.px(96));
    actionRect_ = actionW ? QRect(pad, (h - btnH) / 2, actionW, btnH) : QRect();
}

void ToastHost::paintEvent(QPaintEvent*) {
    if (!current_ || !parentWidget()) return;
    const theme::Palette& pal = theme_->palette();
    const theme::Metrics m = theme_->metrics(parentWidget()->size());
    const int pad = static_cast<int>(m.px(theme::space::k5));
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const bool error = current_->kind == ToastSpec::Kind::Error;
    p.setBrush(pal.bgRaised);
    p.setPen(QPen(error ? pal.danger : pal.hairlineBright, 2));
    p.drawRoundedRect(QRectF(1, 1, width() - 2, height() - 2), m.px(theme::radius::kLg), m.px(theme::radius::kLg));

    const int actionW = actionRect_.isNull() ? 0 : actionRect_.width();
    const int textW = width() - 2 * pad - (actionW ? actionW + pad : 0);
    const int textX = width() - pad - textW;  // RTL: the text block sits at the right, the action button at the left
    int y = pad;
    auto block = [&](const QString& s, double designPx, QColor color) {
        if (s.isEmpty()) return;
        text::TextStyle st = text::uiStyle(static_cast<int>(m.textPx(designPx)), color);
        st.align = Qt::AlignRight;
        const text::LaidText t = text::layoutText(s, st, textW);
        t.paint(&p, QPointF(textX, y));
        y += static_cast<int>(t.height());
    };
    block(current_->title, theme::type::kBody, error ? pal.dangerText : pal.textPrimary);
    block(current_->hint, theme::type::kSmall, pal.textSecondary);
    block(current_->footer, theme::type::kSmall * 0.85, pal.textMuted);
    if (!actionRect_.isNull()) {
        p.setBrush(pal.accent);
        p.setPen(Qt::NoPen);
        p.drawRoundedRect(actionRect_, m.px(theme::radius::kMd), m.px(theme::radius::kMd));
        text::TextStyle st = text::uiStyle(static_cast<int>(m.textPx(theme::type::kBody)), pal.bgInset);
        const text::LaidText t = text::layoutText(current_->actionLabel, st, actionRect_.width());
        t.paint(&p, QPointF(actionRect_.left(), actionRect_.top() + (actionRect_.height() - t.height()) / 2));
    }
}

void ToastHost::mousePressEvent(QMouseEvent* e) {
    if (!actionRect_.isNull() && actionRect_.contains(e->pos()) && current_ && current_->action) {
        auto action = current_->action;
        dismissCurrent();
        action();
        return;
    }
    dismissCurrent();
}

void ToastHost::enterEvent(QEvent*) {
    if (hovering_) return;
    hovering_ = true;
    if (timer_.isActive()) {
        remaining_ = remainingMs();
        timer_.stop();
    }
}

void ToastHost::leaveEvent(QEvent*) {
    if (!hovering_) return;
    hovering_ = false;
    startTimer();
}

}  // namespace mithnah::shell
