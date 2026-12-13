#include "settings/pin_entry_panel.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>

#include <algorithm>

#include "security/pin.h"
#include "settings/kit.h"
#include "settings/strings_ar.h"
#include "shell/strings_ar.h"

namespace mithnah::settings {

PinEntryPanel::PinEntryPanel(theme::ThemeController* theme, QWidget* parent)
    : QWidget(parent), theme_(theme), pad_(new shell::PinPad(theme, this)), primary_(str(Str::GateOpen)) {
    setFocusPolicy(Qt::NoFocus);
    connect(pad_, &shell::PinPad::changed, this, [this](int) { update(); });
}

void PinEntryPanel::setTexts(const QString& title, const QString& text, const QString& hint) {
    title_ = title;
    text_ = text;
    hint_ = hint;
    update();
}

void PinEntryPanel::setMessage(const QString& message) {
    message_ = message;
    update();
}

void PinEntryPanel::setPrimaryLabel(const QString& label) {
    primary_ = label;
    update();
}

void PinEntryPanel::setChecking(bool checking) {
    if (checking_ == checking) return;
    checking_ = checking;
    pad_->setChecking(checking);
    message_ = checking ? shell::strings::pinChecking() : QString();
    update();
    if (checking && isVisible()) repaint();   // the "checking" state must reach the screen before whatever follows holds the thread
}

void PinEntryPanel::setMode(Mode mode) {
    mode_ = mode;
    pad_->setVisible(mode == Mode::Entry);
    pad_->clear();
    update();
}

void PinEntryPanel::activatePrimary() {
    if (checking_) return;   // one check at a time; the answer is on its way
    if (mode_ == Mode::Unavailable) {
        emit retryRequested();
        return;
    }
    if (pad_->pin().size() < security::kPinMinDigits) return;
    const QString pin = pad_->pin();
    emit submitted(pin);
}

bool PinEntryPanel::handleKey(QKeyEvent* e) {
    if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) {
        activatePrimary();
        return true;
    }
    if (mode_ != Mode::Entry || checking_) return mode_ == Mode::Entry;   // checking: the keys are used up, nothing is typed
    if (e->key() == Qt::Key_Backspace) {
        pad_->backspace();
        return true;
    }
    if (!e->text().isEmpty()) return pad_->typeCharacter(e->text());
    return false;
}

PinEntryPanel::Layout PinEntryPanel::computeLayout() const {
    const kit::Look look(theme_, window()->size());
    Layout l;
    const int pad = look.px(theme::space::k6);
    const bool entry = mode_ == Mode::Entry;
    const int cardW = std::min(width() - 2 * pad, look.px(entry ? 1000 : 1200));
    const int inner = cardW - 2 * pad;
    int y = pad;
    auto place = [&](QRect* r, const QString& s, double design) {
        const int h = kit::blockHeight(s, kit::style(look, design, look.pal.textPrimary, Qt::AlignHCenter), inner);
        *r = QRect(pad, y, inner, h);
        y += h;
    };
    place(&l.title, title_, theme::type::kTitle);
    place(&l.body, text_, theme::type::kBody);
    place(&l.hint, entry ? hint_ : QString(), theme::type::kSmall);
    place(&l.message, message_, theme::type::kSmall);
    y += pad / 2;
    const int bh = look.px(110);
    if (entry) {
        const int fixedBelow = pad / 2 + bh + pad;
        const int room = height() - 2 * (pad / 2) - y - fixedBelow - pad / 2;
        const int ph = std::max(look.px(240), std::min(look.px(640), room));
        const int pw = ph * 520 / 640;
        l.pad = QRect(pad + (inner - pw) / 2, y, pw, ph);
        y += ph + pad / 2;
    }
    const int bw = (inner - pad) / 2;
    l.secondary = QRect(pad + inner - bw, y, bw, bh);  // RTL: the first button (cancel) sits at the right
    l.primary = QRect(pad, y, bw, bh);
    y += bh + pad;
    l.card = QRect((width() - cardW) / 2, std::max(0, (height() - y) / 2), cardW, y);
    return l;
}

void PinEntryPanel::resizeEvent(QResizeEvent*) {
    const Layout l = computeLayout();
    pad_->setGeometry(l.pad.translated(l.card.topLeft()));
}

void PinEntryPanel::paintEvent(QPaintEvent*) {
    const kit::Look look(theme_, window()->size());
    const Layout l = computeLayout();
    pad_->setGeometry(l.pad.translated(l.card.topLeft()));
    QPainter p(this);
    p.fillRect(rect(), look.pal.scrim);
    kit::drawCard(&p, look, l.card);
    const QPoint o = l.card.topLeft();
    auto st = [&](double design, const QColor& c) { return kit::style(look, design, c, Qt::AlignHCenter); };
    kit::drawBlock(&p, l.title.translated(o), title_, st(theme::type::kTitle, look.pal.textPrimary));
    kit::drawBlock(&p, l.body.translated(o), text_, st(theme::type::kBody, look.pal.textSecondary));
    if (mode_ == Mode::Entry) kit::drawBlock(&p, l.hint.translated(o), hint_, st(theme::type::kSmall, look.pal.textMuted));
    kit::drawBlock(&p, l.message.translated(o), message_, st(theme::type::kSmall, checking_ ? look.pal.textSecondary : look.pal.dangerText));
    const bool ready = !checking_ && (mode_ == Mode::Unavailable || pad_->pin().size() >= security::kPinMinDigits);
    kit::drawButton(&p, look, l.secondary.translated(o), str(Str::Cancel), kit::ButtonKind::Normal, false);
    kit::drawButton(&p, look, l.primary.translated(o), mode_ == Mode::Unavailable ? str(Str::Retry) : primary_, kit::ButtonKind::Primary, ready);
}

void PinEntryPanel::mousePressEvent(QMouseEvent* e) {
    const Layout l = computeLayout();
    const QPoint pt = e->pos() - l.card.topLeft();
    if (l.secondary.contains(pt)) emit cancelled();
    else if (l.primary.contains(pt)) activatePrimary();
}

}  // namespace mithnah::settings
