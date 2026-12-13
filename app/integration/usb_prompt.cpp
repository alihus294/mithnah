#include "integration/usb_prompt.h"

#include <QKeyEvent>
#include <QPainter>

#include <algorithm>

#include "integration/strings_ar.h"
#include "shell/paint_util.h"

namespace mithnah::integration {

UsbPrompt::UsbPrompt(theme::ThemeController* theme, QString title, QString body, QWidget* parent)
    : Overlay(QString::fromLatin1(kId), shell::level::kCritical, parent), theme_(theme), title_(std::move(title)), body_(std::move(body)) {}

bool UsbPrompt::handleKey(QKeyEvent* e) {
    if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) {
        if (!answered_) {
            answered_ = true;
            emit answered(true);
        }
        emit closeRequested();
        return true;
    }
    return true;   // every other key stays here (Esc goes through requestClose)
}

bool UsbPrompt::requestClose() {
    if (!answered_) {
        answered_ = true;
        emit answered(false);
    }
    return true;
}

void UsbPrompt::paintEvent(QPaintEvent*) {
    const theme::Palette& pal = theme_->palette();
    const theme::Metrics m = theme_->metrics(size());
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), pal.scrim);
    const int pad = static_cast<int>(m.px(theme::space::k6));
    const int cardW = std::min(width() - 2 * pad, static_cast<int>(m.px(1300)));
    const int inner = cardW - 2 * pad;
    auto st = [&](double design, QColor c) {
        text::TextStyle s = text::uiStyle(static_cast<int>(m.textPx(design)), c);
        s.align = Qt::AlignHCenter;
        return s;
    };
    const QString keys = strings::usbKeys();
    const double h1 = shell::measureTextBlock(title_, st(theme::type::kTitle, pal.textPrimary), inner);
    const double h2 = shell::measureTextBlock(body_, st(theme::type::kBody, pal.textSecondary), inner);
    const double h3 = shell::measureTextBlock(keys, st(theme::type::kBody, pal.textPrimary), inner);
    const int cardH = static_cast<int>(h1 + h2 + h3) + 4 * pad;
    const QRect card((width() - cardW) / 2, std::max(0, (height() - cardH) / 2), cardW, cardH);
    p.setBrush(pal.bgRaised);
    p.setPen(QPen(pal.hairlineBright, 2));
    p.drawRoundedRect(card, m.px(theme::radius::kXl), m.px(theme::radius::kXl));
    double y = card.top() + pad;
    y += shell::drawTextBlock(&p, title_, st(theme::type::kTitle, pal.textPrimary), QRectF(card.left() + pad, y, inner, h1)) + pad;
    y += shell::drawTextBlock(&p, body_, st(theme::type::kBody, pal.textSecondary), QRectF(card.left() + pad, y, inner, h2)) + pad;
    shell::drawTextBlock(&p, keys, st(theme::type::kBody, pal.textPrimary), QRectF(card.left() + pad, y, inner, h3));
}

}  // namespace mithnah::integration
