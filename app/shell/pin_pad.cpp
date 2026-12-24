#include "shell/pin_pad.h"

#include <QMouseEvent>
#include <QPainter>

#include <algorithm>
#include <cmath>

#include "shell/strings_ar.h"
#include "text/arabic_digits.h"
#include "text/ink.h"
#include "text/text_layout.h"

namespace mithnah::shell {

namespace {
constexpr int kKeyGap = 4;           // around each key
constexpr double kDigitFill = 0.9;   // digits carry no marks above or below: their ink is about 0.7 of the pixel size
constexpr double kWordFill = 0.75;   // «مسح» reaches under its baseline

/// `label` centred in `cell` by the ink of `sample` (one baseline for all the digits), not by the line box, which is over two em high.
void drawKeyLabel(QPainter* p, const QString& label, const QString& sample, int px, const QColor& color, const QRect& cell) {
    text::TextStyle st = text::uiStyle(px, color);
    st.align = Qt::AlignHCenter;
    const QRect ink = text::rasterInk(text::layoutText(sample, st, cell.width(), 1), 0, px);
    const text::LaidText t = text::layoutText(label, st, cell.width(), 1);
    t.paint(p, QPointF(cell.left(), cell.top() + (cell.height() - ink.height()) / 2 - ink.top()));
}
}  // namespace

int PinPad::minHeight(const theme::Metrics& metrics) {
    const int cell = static_cast<int>(std::ceil(metrics.textPx(kDigitDesign) / kDigitFill)) + 2 * kKeyGap;
    return cell * 32 / 7 + 5;   // four rows of keys under the dots, which take an eighth of the height
}

int PinPad::widthFor(int height, int maxWidth) { return std::min(maxWidth, height * 5 / 4); }

int PinPad::digitPx() const {
    const theme::Metrics m = theme_->metrics(window()->size());
    return std::max(12, std::min(static_cast<int>(m.textPx(theme::type::kHeading)), static_cast<int>(cellRect(0, 0).height() * kDigitFill)));
}

int PinPad::backspacePx() const {
    const theme::Metrics m = theme_->metrics(window()->size());
    return std::max(10, std::min(static_cast<int>(m.textPx(48)), static_cast<int>(cellRect(0, 0).height() * kWordFill)));
}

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

QRect PinPad::dotsRect() const { return QRect(0, 0, width(), height() / 8); }

QPoint PinPad::dotCenter(int slot) const {
    const QRect d = dotsRect();
    const int slotW = d.width() / kMaxDigits;
    return QPoint(d.left() + slotW * (kMaxDigits - 1 - slot) + slotW / 2, d.center().y());
}

QRect PinPad::cellRect(int row, int col) const {
    const int gridTop = dotsRect().height();
    const int cw = width() / 3, ch = (height() - gridTop) / 4;
    return QRect(col * cw, gridTop + row * ch, cw, ch).adjusted(kKeyGap, kKeyGap, -kKeyGap, -kKeyGap);
}

void PinPad::paintEvent(QPaintEvent*) {
    const theme::Palette& pal = theme_->palette();
    const theme::Metrics m = theme_->metrics(window()->size());
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    if (checking_) p.setOpacity(0.45);
    // dots: kMaxDigits slots, filled for the typed digits
    const QRect d = dotsRect();
    const int r = std::max(6, d.height() / 4);
    for (int i = 0; i < kMaxDigits; ++i) {
        const QPoint c = dotCenter(i);
        p.setPen(QPen(pal.hairlineBright, 2));
        p.setBrush(i < pin_.size() ? QBrush(pal.accent) : QBrush(Qt::NoBrush));
        p.drawEllipse(c, r, r);
    }
    const int digits = digitPx();
    const int word = backspacePx();
    QString allDigits;
    for (int i = 0; i <= 9; ++i) allDigits += text::arabicIndicNumber(i);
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
            if (row == 3 && col == 0)
                drawKeyLabel(&p, label, label, word, pal.textSecondary, cell);
            else
                drawKeyLabel(&p, label, allDigits, digits, pal.textPrimary, cell);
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
