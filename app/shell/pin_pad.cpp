#include "shell/pin_pad.h"

#include <QMouseEvent>
#include <QPainter>

#include "shell/paint_util.h"
#include "shell/strings_ar.h"
#include "text/arabic_digits.h"

namespace mithnah::shell {

PinPad::PinPad(theme::ThemeController* theme, QWidget* parent) : QWidget(parent), theme_(theme) {
    setFocusPolicy(Qt::NoFocus);
    connect(theme_, &theme::ThemeController::changed, this, [this] { update(); });
}

QString PinPad::normalizeDigits(const QString& text) {
    QString out;
    for (const QChar c : text) {
        const ushort u = c.unicode();
        if (u >= '0' && u <= '9') out += c;
        else if (u >= 0x0660 && u <= 0x0669) out += QChar('0' + (u - 0x0660));
        else if (u >= 0x06F0 && u <= 0x06F9) out += QChar('0' + (u - 0x06F0));
    }
    return out;
}

void PinPad::setChecking(bool checking) {
    if (checking_ == checking) return;
    checking_ = checking;
    update();
}

void PinPad::clear() {
    if (checking_ || pin_.isEmpty()) return;
    pin_.clear();
    emit changed(0);
    update();
}

bool PinPad::typeCharacter(const QString& text) {
    const QString d = normalizeDigits(text);
    if (checking_ || d.size() != 1 || text.size() != 1 || pin_.size() >= kMaxDigits) return false;
    pin_ += d;
    emit changed(pin_.size());
    update();
    return true;
}

void PinPad::pressDigit(int digit) {
    if (digit >= 0 && digit <= 9) typeCharacter(QString(QChar('0' + digit)));
}

void PinPad::backspace() {
    if (checking_ || pin_.isEmpty()) return;
    pin_.chop(1);
    emit changed(pin_.size());
    update();
}

QSize PinPad::sizeHint() const { return QSize(600, 900); }

QRect PinPad::dotsRect() const { return QRect(0, 0, width(), height() / 5); }

QPoint PinPad::dotCenter(int slot) const {
    const QRect d = dotsRect();
    const int slotW = d.width() / kMaxDigits;
    return QPoint(d.left() + slotW * (kMaxDigits - 1 - slot) + slotW / 2, d.center().y());
}

QRect PinPad::cellRect(int row, int col) const {
    const int gridTop = height() / 5;
    const int cw = width() / 3, ch = (height() - gridTop) / 4;
    return QRect(col * cw, gridTop + row * ch, cw, ch).adjusted(6, 6, -6, -6);
}

void PinPad::paintEvent(QPaintEvent*) {
    const theme::Palette& pal = theme_->palette();
    const theme::Metrics m = theme_->metrics(window()->size());
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    if (checking_) p.setOpacity(0.45);
    // dots: kMaxDigits slots, filled for the typed digits
    const QRect d = dotsRect();
    const int r = std::max(6, d.height() / 6);
    for (int i = 0; i < kMaxDigits; ++i) {
        const QPoint c = dotCenter(i);
        p.setPen(QPen(pal.hairlineBright, 2));
        p.setBrush(i < pin_.size() ? QBrush(pal.accent) : QBrush(Qt::NoBrush));
        p.drawEllipse(c, r, r);
    }
    // the policy line box of this font is about 2.2 em tall (room for tashkeel above and below): the digit must fit its key with that box
    const int cellH = cellRect(0, 0).height();
    const int digitPx = std::max(12, std::min(static_cast<int>(m.textPx(theme::type::kHeading)), static_cast<int>(cellH / 2.1)));
    const text::TextStyle digitStyle = text::uiStyle(digitPx, pal.textPrimary);
    const text::TextStyle smallStyle = text::uiStyle(std::max(10, digitPx * 2 / 3), pal.textSecondary);
    for (int row = 0; row < 4; ++row) {
        for (int col = 0; col < 3; ++col) {
            QString label;
            if (row < 3) label = text::arabicIndicNumber(row * 3 + col + 1);
            else if (col == 1) label = text::arabicIndicNumber(0);
            else if (col == 0) label = strings::backspaceLabel();
            if (label.isEmpty()) continue;
            const QRect cell = cellRect(row, col);
            p.setPen(QPen(pal.hairline, 2));
            p.setBrush(pal.bgSurface);
            p.drawRoundedRect(cell, m.px(theme::radius::kMd), m.px(theme::radius::kMd));
            drawCentered(&p, label, row == 3 && col == 0 ? smallStyle : digitStyle, cell);
        }
    }
}

void PinPad::mousePressEvent(QMouseEvent* e) {
    if (checking_) return;
    for (int row = 0; row < 4; ++row) {
        for (int col = 0; col < 3; ++col) {
            if (!cellRect(row, col).contains(e->pos())) continue;
            if (row < 3) pressDigit(row * 3 + col + 1);
            else if (col == 1) pressDigit(0);
            else if (col == 0) backspace();
            return;
        }
    }
}

}  // namespace mithnah::shell
