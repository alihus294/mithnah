#include "settings/pin_entry_panel.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QTimer>

#include <algorithm>

#include "security/pin.h"
#include "settings/kit.h"
#include "settings/strings_ar.h"
#include "shell/error_presenter.h"
#include "shell/paint_util.h"
#include "shell/strings_ar.h"

namespace mithnah::settings {

PinEntryPanel::PinEntryPanel(theme::ThemeController* theme, QWidget* parent)
    : QWidget(parent), theme_(theme), pad_(new shell::PinPad(theme, this)), primary_(str(Str::GateOpen)) {
    setFocusPolicy(Qt::NoFocus);
    connect(pad_, &shell::PinPad::changed, this, [this](int length) {
        if (length > 0) helpSelected_ = false;   // Enter belongs to the digits (ruling 664)
        update();
    });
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
    helpSelected_ = false;
    if (!checking && helpWaits_) {
        helpWaits_ = false;
        // after the owner has taken the answer: a prompt that let the person in, moved on or closed opens no card
        QTimer::singleShot(0, this, [this] {
            if (isVisible()) askForHelp();
        });
    }
    update();
    if (checking && isVisible()) repaint();   // the "checking" state must reach the screen before whatever follows holds the thread
}

void PinEntryPanel::setHelpOffer(std::function<bool()> offered) {
    helpOffer_ = std::move(offered);
    update();
}

void PinEntryPanel::askForHelp() {
    if (!helpOffered()) return;
    if (checking_) {
        helpWaits_ = true;
        return;
    }
    emit helpRequested();
}

void PinEntryPanel::setMode(Mode mode) {
    mode_ = mode;
    helpSelected_ = false;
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
    if (!checking_ && pad_->pin().isEmpty() && helpOffered()) {
        switch (e->key()) {
            case Qt::Key_Down: helpSelected_ = true; update(); return true;
            case Qt::Key_Up: case Qt::Key_Backtab: helpSelected_ = false; update(); return true;
            case Qt::Key_Tab: helpSelected_ = !helpSelected_; update(); return true;
            case Qt::Key_Return: case Qt::Key_Enter:
                if (!helpSelected_) break;
                askForHelp();
                return true;
            default: break;
        }
    }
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
    // UX-D1: the message under the prompt holds the title (with the attempts left) AND the hint of an error, and for a store that cannot answer the support code
    // and whom to call, so it can be several lines. The card must stay whole in the window and the keys of the keypad never get smaller than they are in the idle
    // panel (ruling 814: at x-large on 1280x720 they are already the smallest in the app). What gives way, in this order: (1) the line «٤ إلى ٨ أرقام»; (2) the
    // prompt (under an error the prompt goes first and that line second); (3) the hint of the error and the support code (the paragraphs after the first, from the second on; row 30 of 1.0.4: the line of whom to call is the
    // last of them to go). The title with the attempts left stays. Where there is no keypad (a store that cannot answer) the message is whole wherever the card then
    // fits; a longer one gives way by (3) too, so that the buttons never leave the window.
    const bool entry = mode_ == Mode::Entry;
    Shown idle;
    idle.idle = true;
    // the idle panel gives way by the same order where its own lines and keys of kDigitDesign do not fit
    const int idlePad = entry ? givingWay(idle, 0).pad.height() : 0;
    return givingWay(Shown(), idlePad);
}

PinEntryPanel::Layout PinEntryPanel::givingWay(Shown s, int minPad) const {
    const bool entry = mode_ == Mode::Entry;
    auto fits = [&](const Layout& l) { return l.card.height() <= height() && (!entry || l.pad.height() >= minPad); };
    Layout l;
    // at every step the small lines at 32 first, then at 30 (1.0.5): they shrink before one more line gives way
    auto fitted = [&] {
        for (const bool large : {true, false}) {
            s.large = large;
            l = layoutWith(s);
            if (fits(l)) return true;
        }
        return false;
    };
    if (fitted()) return l;
    // consultation 5 of 1.0.6: while an error is shown the line that says how long the number is stays longer than the prompt
    const bool error = !s.idle && !checking_ && !message_.isEmpty();   // «checking» is no error
    (error ? s.body : s.digitsLine) = false;
    if (fitted()) return l;
    (error ? s.digitsLine : s.body) = false;
    if (fitted()) return l;
    // row 30 of 1.0.4: the paragraphs after the title go one at a time from the second on, so the line of whom to call is the last to go before the title alone
    const int after = shell::ErrorPresenter::panelParagraphsAfterTitle(message_);
    for (s.messageDropped = 1; s.messageDropped < after; ++s.messageDropped) {
        if (fitted()) return l;
    }
    s.messageDropped = std::max(1, after);
    return layoutWith(s);
}

PinEntryPanel::Layout PinEntryPanel::layoutWith(const Shown& shown) const {
    const kit::Look look(theme_, window()->size());
    Layout l;
    l.large = shown.large;
    const double note = shown.large ? kit::kNoteText : theme::type::kSmall;
    const int pad = look.px(theme::space::k6);
    const bool entry = mode_ == Mode::Entry;
    const bool help = helpOffered();   // three buttons need the wider card; the pad has no height to give at 720p
    const int cardW = std::min(width() - 2 * pad, look.px(entry && !help ? 1000 : 1200));
    const int inner = cardW - 2 * pad;
    int y = pad;
    auto place = [&](QRect* r, const QString& s, double design) {
        const int h = kit::blockHeight(s, kit::style(look, design, look.pal.textPrimary, Qt::AlignHCenter), inner);
        *r = QRect(pad, y, inner, h);
        y += h;
    };
    l.title = QRect(pad, y, inner, kit::blockHeight(title_, kit::titleStyle(look, theme::type::kTitle, look.pal.textPrimary), inner));
    y += l.title.height();
    place(&l.body, shown.body ? text_ : QString(), theme::type::kBody);
    place(&l.hint, entry && shown.digitsLine ? hint_ : QString(), note);
    l.messageText = shown.idle ? QString() : shell::ErrorPresenter::panelTextGivingWay(message_, shown.messageDropped);
    place(&l.message, l.messageText, note);
    y += pad / 2;
    const int bh = look.px(110);
    if (entry) {
        const int fixedBelow = pad / 2 + bh + pad;
        const int room = height() - 2 * (pad / 2) - y - fixedBelow - pad / 2;
        // never under the height at which the digits are shell::PinPad::kDigitDesign: the lines above give way first
        const int ph = std::max({look.px(kPadFloor), shell::PinPad::minHeight(look.m), std::min(look.px(640), room)});
        const int pw = shell::PinPad::widthFor(ph, inner);
        l.pad = QRect(pad + (inner - pw) / 2, y, pw, ph);
        y += ph + pad / 2;
    }
    const shell::PromptButtons b = shell::promptButtons(pad, y, inner, bh, pad, help);   // RTL: the first button (cancel) sits at the right
    l.secondary = b.cancel;
    l.help = b.help;
    l.primary = b.primary;
    y += bh + pad;
    l.card = QRect((width() - cardW) / 2, std::max(0, (height() - y) / 2), cardW, y);
    return l;
}

double PinEntryPanel::noteDesignPx() const { return computeLayout().large ? kit::kNoteText : theme::type::kSmall; }

QRect PinEntryPanel::helpButton() const {
    const Layout l = computeLayout();
    return helpOffered() ? l.help.translated(l.card.topLeft()) : QRect();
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
    kit::drawBlock(&p, l.title.translated(o), title_, kit::titleStyle(look, theme::type::kTitle, look.pal.textPrimary));
    if (!l.body.isEmpty()) kit::drawBlock(&p, l.body.translated(o), text_, st(theme::type::kBody, look.pal.textSecondary));
    if (!l.hint.isEmpty()) kit::drawBlock(&p, l.hint.translated(o), hint_, st(l.large ? kit::kNoteText : theme::type::kSmall, look.pal.textMuted));
    kit::drawBlock(&p, l.message.translated(o), l.messageText, st(l.large ? kit::kNoteText : theme::type::kSmall, checking_ ? look.pal.textSecondary : look.pal.dangerText));
    const bool ready = !checking_ && ((mode_ == Mode::Unavailable && !helpSelected()) || pad_->pin().size() >= security::kPinMinDigits);
    kit::drawButton(&p, look, l.secondary.translated(o), str(Str::Cancel), kit::ButtonKind::Normal, false);
    if (helpOffered()) {
        const QString label = shell::strings::pinHelp();
        const double design = shell::oneLineDesign(label, theme::type::kBody, 24, l.help.width() - 2 * look.px(8), [&look](double d) { return look.textPx(d); });
        kit::drawButton(&p, look, l.help.translated(o), label, kit::ButtonKind::Normal, helpSelected_, true, design);
    }
    kit::drawButton(&p, look, l.primary.translated(o), mode_ == Mode::Unavailable ? shell::strings::tryAgain() : primary_, kit::ButtonKind::Primary, ready);
}

void PinEntryPanel::mousePressEvent(QMouseEvent* e) {
    const Layout l = computeLayout();
    const QPoint pt = e->pos() - l.card.topLeft();
    if (l.secondary.contains(pt)) emit cancelled();
    else if (l.primary.contains(pt)) activatePrimary();
    else if (helpOffered() && l.help.contains(pt)) askForHelp();
}

// The second press of a double click on the card's «رجوع» falls here, where the help button is: it does not open the card again.
void PinEntryPanel::mouseDoubleClickEvent(QMouseEvent* e) {
    if (!helpButton().contains(e->pos())) mousePressEvent(e);
}

}  // namespace mithnah::settings
