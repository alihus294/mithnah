#include "shell/toast_host.h"

#include "shell/floating_menu.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <vector>

#include "shell/strings_ar.h"
#include "text/text_layout.h"
#include "theme/tokens.h"

namespace mithnah::shell {

namespace {
struct Block {
    QString words;
    text::TextStyle style;
};
/// The message from the top: title, hint, whom to call, the support code. Whom to call is what the person acts on, so it is the large line.
std::vector<Block> blocksOf(const ToastSpec& spec, const theme::Palette& pal, const theme::Metrics& m, double contactDesign) {
    QString code, contact = spec.footer;
    if (contact.startsWith(strings::supportCodeLabel())) {
        code = contact.section(QLatin1Char('\n'), 0, 0);
        contact = contact.section(QLatin1Char('\n'), 1);
    }
    std::vector<Block> out;
    auto add = [&](const QString& s, double designPx, const QColor& color, QFont::Weight weight) {
        if (s.isEmpty()) return;
        text::TextStyle st = text::uiStyle(static_cast<int>(m.textPx(designPx)), color);
        st.align = Qt::AlignRight;
        st.weight = weight;
        out.push_back({s, st});
    };
    add(spec.title, theme::type::kBody, spec.kind == ToastSpec::Kind::Error ? pal.dangerText : pal.textPrimary, QFont::Normal);
    add(spec.hint, theme::type::kSmall, pal.textSecondary, QFont::Normal);
    add(contact, contactDesign, pal.accentBrightText, text::kStrong);
    add(code, theme::type::kSmall, pal.textMuted, QFont::Normal);
    return out;
}
}  // namespace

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
    emit changed();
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
    emit changed();
}

void ToastHost::relayout() { layoutToast(); }

void ToastHost::moveTo(QWidget* window, bool onDesk) {
    if (window == parentWidget()) return;
    onDesk_ = onDesk;
    setParent(window);   // hides it
    if (hovering_) {     // the pointer stayed on the other screen
        hovering_ = false;
        startTimer();
    }
    if (!current_) return;
    layoutToast();
    QWidget::show();
    raise();
}

void ToastHost::setRightInset(int px) {
    if (px == rightInset_) return;
    rightInset_ = px;
    layoutToast();
}

void ToastHost::layoutToast() {
    if (!current_ || !parentWidget()) return;
    const QSize win = parentWidget()->size();
    const theme::Metrics m = theme_->metrics(win);
    const int pad = static_cast<int>(m.px(theme::space::k5));
    const int room = win.width() - rightInset_;
    // beside «القائمة», never over it: a message may say to press it
    const int gap = static_cast<int>(m.px(theme::space::k5));
    const int from = rightInset_ > 0 ? 0 : (onDesk_ ? deskMenuRect(win) : menuPillRect(win)).right() + 1 + gap;
    const int maxW = std::max(200, static_cast<int>(std::min({room * (rightInset_ > 0 ? 0.94 : 0.8), m.px(1500), double(rightInset_ > 0 ? room : room - from - gap)})));
    const int actionW = current_->actionLabel.isEmpty() ? 0 : static_cast<int>(m.px(260));
    const int textW = maxW - 2 * pad - (actionW ? actionW + pad : 0);
    int h = 0;
    // a long support contact (up to 200 characters) steps down rather than let the message cover more than two thirds of the window
    for (const double design : {48.0, theme::type::kBody, theme::type::kSmall}) {
        contactDesign_ = design;
        h = 2 * pad;
        for (const Block& b : blocksOf(*current_, theme_->palette(), m, design))
            h += static_cast<int>(text::layoutText(b.words, b.style, textW).height());
        if (h <= win.height() * 2 / 3) break;
    }
    setGeometry(std::max((room - maxW) / 2, from), win.height() - h - static_cast<int>(m.px(theme::space::k7)), maxW, h);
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
    p.setPen(QPen(error ? pal.dangerText : pal.hairlineBright, 2));
    p.drawRoundedRect(QRectF(1, 1, width() - 2, height() - 2), m.px(theme::radius::kLg), m.px(theme::radius::kLg));

    const int actionW = actionRect_.isNull() ? 0 : actionRect_.width();
    const int textW = width() - 2 * pad - (actionW ? actionW + pad : 0);
    const int textX = width() - pad - textW;  // RTL: the text block sits at the right, the action button at the left
    int y = pad;
    for (const Block& b : blocksOf(*current_, pal, m, contactDesign_)) {
        const text::LaidText t = text::layoutText(b.words, b.style, textW);
        t.paint(&p, QPointF(textX, y));
        y += static_cast<int>(t.height());
    }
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
