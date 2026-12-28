#include "shell/quit_dialog.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>

#include <algorithm>
#include <cmath>

#include "shell/error_presenter.h"
#include "shell/paint_util.h"
#include "shell/secrets_status.h"
#include "shell/strings_ar.h"

namespace mithnah::shell {

QuitDialog::QuitDialog(security::SecretsStore* secrets, theme::ThemeController* theme, std::function<void()> quitNow, QWidget* parent)
    : Overlay(QString::fromLatin1(ids::kQuit), level::kCritical, parent),
      secrets_(secrets),
      theme_(theme),
      quitNow_(std::move(quitNow)),
      pad_(new PinPad(theme, this)),
      check_(new PinCheck(secrets, this)) {
    checker_ = [this](const QString& pin, std::function<void(const security::PinResult&)> done) { check_->start(pin, std::move(done)); };
    connect(pad_, &PinPad::changed, this, [this](int length) {
        if (length > 0) helpSelected_ = false;   // Enter belongs to the digits (ruling 664)
        update();
    });
    refreshMode();
}

void QuitDialog::refreshMode() {
    check_->cancel();   // a check of an earlier showing is over: its result must not land on this one
    message_.clear();
    checking_ = false;
    pad_->setChecking(false);
    pad_->clear();
    switch (secrets_->pinState()) {
        case security::PinState::NotSet: mode_ = Mode::Confirm; break;
        case security::PinState::Set: mode_ = Mode::Pin; break;
        case security::PinState::Unavailable: {
            mode_ = Mode::Unavailable;
            // the reason comes from queries that cannot reach a PIN check: authorize(QString()) here could count an empty PIN as a wrong
            // attempt when the store became readable in between (FIX-QUEUE 4)
            message_ = secretsUnavailableMessage(secrets_, supportContact_);
            break;
        }
    }
    pad_->setVisible(mode_ == Mode::Pin);
    stopSelected_ = false;
    helpSelected_ = false;
    helpWaits_ = false;
    update();
}

void QuitDialog::setSupportContact(const QString& supportContact) {
    supportContact_ = supportContact;
    if (mode_ == Mode::Unavailable) message_ = secretsUnavailableMessage(secrets_, supportContact_);
    update();
}

void QuitDialog::setHelpOffered(bool offered) {
    helpOffered_ = offered;
    update();
}

void QuitDialog::askForHelp() {
    if (!helpOffered() || quitting_ || closed_) return;
    if (checking_) {   // the answer may quit the app: the card waits for it
        helpWaits_ = true;
        return;
    }
    emit helpRequested();
}

void QuitDialog::showEvent(QShowEvent*) {
    if (!movingWindow()) refreshMode();   // else the digits typed so far would go
}

void QuitDialog::confirmStop() {
    if (mode_ != Mode::Confirm || quitting_) return;
    // the PIN may have been set since the dialog opened: re-check, never trust the mode shown
    if (secrets_->pinState() != security::PinState::NotSet) {
        refreshMode();
        return;
    }
    quitting_ = true;
    quitNow_();
}

void QuitDialog::aboutToClose() {
    closed_ = true;
    checking_ = false;
    check_->cancel();   // frees the store's place at once; the worker's late answer goes nowhere
}

void QuitDialog::finishCheck(const security::PinResult& r) {
    if (closed_ || !checking_) return;   // the dialog was closed (or reset) while the check ran: nothing may quit the app now
    checking_ = false;
    pad_->setChecking(false);
    applyResult(r);
    if (helpWaits_) {
        helpWaits_ = false;
        askForHelp();
    }
}

void QuitDialog::applyResult(const security::PinResult& r) {
    if (r.granted()) {
        quitting_ = true;
        quitNow_();
        return;
    }
    pad_->clear();
    switch (r.outcome) {
        case security::PinOutcome::Wrong:
            // the title with the attempts left, then the hint (UX-D1); the support lines give way under a keypad, as at the gate (see messageForPinResult)
            if (r.attemptsLeft > 0) message_ = ErrorPresenter::panelText(r.code, ErrorPresenter::Help::OnTheSpot, supportContact_, strings::wrongPinAttemptsLeft(r.attemptsLeft));
            else message_ = strings::lockedForMinutes(std::max<int>(1, static_cast<int>(std::ceil(r.retryAfterMs / 60000.0))));
            break;
        case security::PinOutcome::Locked:
            message_ = strings::lockedForMinutes(std::max<int>(1, static_cast<int>(std::ceil(r.retryAfterMs / 60000.0))));
            break;
        case security::PinOutcome::TryAgain: message_ = strings::pinCheckAgain(); break;
        case security::PinOutcome::Busy: message_ = strings::pinCheckBusy(); break;
        case security::PinOutcome::Unavailable:
        case security::PinOutcome::StorageError:
        case security::PinOutcome::BadFormat:
        case security::PinOutcome::NotSet:
        default: {
            // a PIN of the wrong shape or none to remove is mended at the keypad: title and hint; a store that cannot answer sends to the support: title, hint,
            // support code and whom to call (UX-D1; ruling 651)
            const bool mend = r.outcome == security::PinOutcome::BadFormat || r.outcome == security::PinOutcome::NotSet;
            message_ = r.outcome == security::PinOutcome::Unavailable
                           ? secretsUnavailableMessage(secrets_, supportContact_)
                           : ErrorPresenter::panelText(r.code, mend ? ErrorPresenter::Help::OnTheSpot : ErrorPresenter::Help::CallSupport, supportContact_);
            break;
        }
    }
    update();
}

bool QuitDialog::submitPin(const QString& rawPin) {
    if (mode_ != Mode::Pin || quitting_ || checking_ || closed_) return false;
    const QString pin = PinPad::normalizeDigits(rawPin);
    if (pin.size() < security::kPinMinDigits) return false;
    checking_ = true;
    helpSelected_ = false;
    pad_->setChecking(true);
    message_ = strings::pinChecking();
    if (isVisible()) repaint();   // the first paint of "checking" must reach the screen before a synchronous check holds the thread
    QPointer<QuitDialog> self(this);
    checker_(pin, [self](const security::PinResult& r) {
        if (self) self->finishCheck(r);
    });
    return quitting_;
}

void QuitDialog::retry() {
    if (mode_ != Mode::Unavailable) return;
    secrets_->retryIfDue();
    refreshMode();
}

void QuitDialog::activatePrimary() {
    switch (mode_) {
        case Mode::Confirm: confirmStop(); break;
        case Mode::Pin: submitPin(pad_->pin()); break;
        case Mode::Unavailable: retry(); break;
    }
}

bool QuitDialog::handleKey(QKeyEvent* e) {
    if (helpOffered() && !checking_ && pad_->pin().isEmpty()) {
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
    switch (mode_) {
        case Mode::Confirm:
            if (e->key() == Qt::Key_Left) stopSelected_ = true;
            else if (e->key() == Qt::Key_Right) stopSelected_ = false;
            else if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter || e->key() == Qt::Key_Space) {
                if (stopSelected_) confirmStop();
                else emit closeRequested();
            } else return true;  // modal: swallow everything else
            update();
            return true;
        case Mode::Pin:
            if (checking_) return true;   // modal, and busy: Esc is the router's and still closes the dialog
            if (e->key() == Qt::Key_Backspace) pad_->backspace();
            else if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) submitPin(pad_->pin());
            else if (!e->text().isEmpty()) pad_->typeCharacter(e->text());
            return true;
        case Mode::Unavailable:
            if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) retry();
            return true;
    }
    return true;
}

QuitDialog::Layout QuitDialog::computeLayout() const {
    // UX-D1, ruling 814: the message holds the title (with the attempts left) AND the hint of an error, so it can be several lines. The card stays whole in the window
    // and the keys never get smaller than in the idle dialog. What gives way, in order: the line «٤ إلى ٨ أرقام», the prompt, then the hint of the error and the support
    // code (the line of whom to call last, row 30 of 1.0.4); the title with the attempts left stays. Where no keypad is shown the message is whole and only the first two give way. Same order as settings::PinEntryPanel.
    const bool pin = mode_ == Mode::Pin;
    Shown idle;
    idle.idle = true;
    // the idle panel gives way by the same order where its own lines and keys of kDigitDesign do not fit
    const int idlePad = pin ? givingWay(idle, 0).pad.height() : 0;
    return givingWay(Shown(), idlePad);
}

QuitDialog::Layout QuitDialog::givingWay(Shown s, int minPad) const {
    const bool pin = mode_ == Mode::Pin;
    auto fits = [&](const Layout& l) { return l.card.height() <= height() && (!pin || l.pad.height() >= minPad); };
    Layout l = layoutWith(s);
    if (fits(l)) return l;
    // as in the settings' panel (ruling 888): while an error is shown the prompt gives way before the line that says how long the number is
    const bool error = !s.idle && !checking_ && !message_.isEmpty();   // «checking» is no error
    (error ? s.body : s.digitsLine) = false;
    l = layoutWith(s);
    if (fits(l)) return l;
    (error ? s.digitsLine : s.body) = false;
    l = layoutWith(s);
    if (fits(l) || !pin) return l;
    // row 30 of 1.0.4: the paragraphs after the title go one at a time from the second on, so the line of whom to call is the last to go before the title alone
    const int after = shell::ErrorPresenter::panelParagraphsAfterTitle(message_);
    for (s.messageDropped = 1; s.messageDropped < after; ++s.messageDropped) {
        l = layoutWith(s);
        if (fits(l)) return l;
    }
    s.messageDropped = std::max(1, after);
    return layoutWith(s);
}

QuitDialog::Layout QuitDialog::layoutWith(const Shown& shown) const {
    const theme::Metrics m = theme_->metrics(size());
    Layout l;
    const int pad = static_cast<int>(m.px(theme::space::k6));
    const int cardW = std::min(width() - 2 * pad, static_cast<int>(m.px(mode_ == Mode::Pin && !helpOffered() ? 1000 : 1200)));
    const int inner = cardW - 2 * pad;
    const theme::Palette& pal = theme_->palette();
    auto st = [&](double design, QColor c) { return text::uiStyle(static_cast<int>(m.textPx(design)), c); };
    int y = pad;
    const bool pin = mode_ == Mode::Pin;
    const QString title = mode_ == Mode::Pin ? strings::quitPinTitle() : strings::quitConfirmTitle();
    const QString body = !shown.body ? QString() : mode_ == Mode::Pin ? strings::quitPinText() : mode_ == Mode::Confirm ? strings::quitConfirmText() : QString();
    auto place = [&](QRect* r, const QString& s, double design, QColor c) {
        const int h = static_cast<int>(measureTextBlock(s, st(design, c), inner));
        *r = QRect(pad, y, inner, h);
        y += h;
    };
    text::TextStyle head = st(theme::type::kTitle, pal.textPrimary);
    head.weight = text::kStrong;
    l.title = QRect(pad, y, inner, static_cast<int>(measureTextBlock(title, head, inner)));
    y += l.title.height();
    place(&l.body, body, theme::type::kBody, pal.textSecondary);
    place(&l.hint, pin && shown.digitsLine ? strings::quitPinHint() : QString(), theme::type::kSmall, pal.textMuted);
    l.messageText = shown.idle ? QString() : shell::ErrorPresenter::panelTextGivingWay(message_, shown.messageDropped);
    place(&l.message, l.messageText, theme::type::kSmall, pal.dangerText);
    y += pad / 2;
    const int bh = static_cast<int>(m.px(110));
    if (pin) {
        // the keypad takes what is left of the window, never more than its design size (a 720 p window still shows the buttons)
        const int fixedBelow = pad / 2 + bh + pad;
        const int room = height() - 2 * (pad / 2) - y - fixedBelow - pad / 2;
        // never under the height at which the digits are PinPad::kDigitDesign: the lines above give way first
        const int ph = std::max({static_cast<int>(m.px(kPadFloor)), PinPad::minHeight(m), std::min(static_cast<int>(m.px(640)), room)});
        const int pw = PinPad::widthFor(ph, inner);
        l.pad = QRect(pad + (inner - pw) / 2, y, pw, ph);
        y += ph + pad / 2;
    }
    // RTL reading order: the first button (cancel) sits at the right
    const PromptButtons b = promptButtons(pad, y, inner, bh, pad, helpOffered());
    l.secondary = b.cancel;
    l.help = b.help;
    l.primary = b.primary;
    y += bh + pad;
    l.card = QRect((width() - cardW) / 2, std::max(0, (height() - y) / 2), cardW, y);
    return l;
}

QRect QuitDialog::helpButton() const {
    const Layout l = computeLayout();
    return helpOffered() ? l.help.translated(l.card.topLeft()) : QRect();
}

void QuitDialog::resizeEvent(QResizeEvent*) {
    const Layout l = computeLayout();
    pad_->setGeometry(l.pad.translated(l.card.topLeft()));
}

void QuitDialog::paintEvent(QPaintEvent*) {
    const theme::Palette& pal = theme_->palette();
    const theme::Metrics m = theme_->metrics(size());
    const Layout l = computeLayout();
    pad_->setGeometry(l.pad.translated(l.card.topLeft()));
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), pal.scrim);
    p.setBrush(pal.bgRaised);
    p.setPen(QPen(pal.hairlineBright, 2));
    p.drawRoundedRect(l.card, m.px(theme::radius::kXl), m.px(theme::radius::kXl));
    auto st = [&](double design, QColor c) {
        text::TextStyle s = text::uiStyle(static_cast<int>(m.textPx(design)), c);
        s.align = Qt::AlignHCenter;
        return s;
    };
    const QPoint o = l.card.topLeft();
    const QString title = mode_ == Mode::Pin ? strings::quitPinTitle() : strings::quitConfirmTitle();
    const QString body = mode_ == Mode::Pin ? strings::quitPinText() : mode_ == Mode::Confirm ? strings::quitConfirmText() : QString();
    text::TextStyle head = st(theme::type::kTitle, pal.textPrimary);
    head.weight = text::kStrong;
    drawTextBlock(&p, title, head, QRectF(l.title).translated(o));
    if (!l.body.isEmpty()) drawTextBlock(&p, body, st(theme::type::kBody, pal.textSecondary), QRectF(l.body).translated(o));
    if (!l.hint.isEmpty()) drawTextBlock(&p, strings::quitPinHint(), st(theme::type::kSmall, pal.textMuted), QRectF(l.hint).translated(o));
    drawTextBlock(&p, l.messageText, st(theme::type::kSmall, pal.dangerText), QRectF(l.message).translated(o));

    auto button = [&](const QRect& r, const QString& label, bool primary, bool selected, double design = theme::type::kBody) {
        const QRect rr = r.translated(o);
        p.setPen(QPen(selected ? pal.accentBright : pal.hairline, selected ? 4 : 2));
        p.setBrush(primary ? pal.danger : pal.bgSurface);
        p.drawRoundedRect(rr, m.px(theme::radius::kMd), m.px(theme::radius::kMd));
        drawCentered(&p, label, text::uiStyle(static_cast<int>(m.textPx(design)), pal.textPrimary), QRectF(rr));
    };
    if (helpOffered())
        button(l.help, strings::pinHelp(), false, helpSelected_,
               oneLineDesign(strings::pinHelp(), theme::type::kBody, 24, l.help.width(), [&m](double d) { return m.textPx(d); }));
    switch (mode_) {
        case Mode::Confirm:
            button(l.secondary, strings::cancel(), false, !stopSelected_);
            button(l.primary, strings::quitConfirmYes(), true, stopSelected_);
            break;
        case Mode::Pin:
            button(l.secondary, strings::cancel(), false, false);
            button(l.primary, strings::quitPinStop(), true, pad_->pin().size() >= security::kPinMinDigits);
            break;
        case Mode::Unavailable:
            button(l.secondary, strings::cancel(), false, false);
            button(l.primary, strings::tryAgain(), false, !helpSelected());
            break;
    }
}

void QuitDialog::mousePressEvent(QMouseEvent* e) {
    const Layout l = computeLayout();
    const QPoint pt = e->pos() - l.card.topLeft();
    if (l.secondary.contains(pt)) {
        emit closeRequested();
    } else if (l.primary.contains(pt)) {
        activatePrimary();
    } else if (helpOffered() && l.help.contains(pt)) {
        askForHelp();
    }
}

// The second press of a double click on the card's «رجوع» falls here, where the help button is: it does not open the card again.
void QuitDialog::mouseDoubleClickEvent(QMouseEvent* e) {
    if (!helpButton().contains(e->pos())) mousePressEvent(e);
}

}  // namespace mithnah::shell
