// A PIN prompt drawn full size over a scrim: title, text, hint, a message line, the on-screen keypad (shell::PinPad) and two buttons.
// Used by the settings gate, the pairing gate and the PIN dialogs. It only collects digits and reports them; whether a PIN is right is
// decided by core/security through PinGate / PinFlow, never here. Typed digits (ASCII or Arabic-Indic) work as well as the keypad.
//
// «نسيت الرقم السري؟» (UX-D10): a third button, only where the owner offers it (a prompt that asks for the PIN that exists, never one that asks for
// a new one). The keyboard stays the pad's (rulings 635 e, 664): Down or Tab selects the button only while no digit is typed, a digit takes the
// selection away, and Enter opens the card only while it is selected, so Enter with digits always submits. The mouse opens it at any time.
#pragma once

#include <QRect>
#include <QString>
#include <QWidget>

#include <functional>

#include "shell/pin_pad.h"
#include "theme/theme_controller.h"

class QKeyEvent;

namespace mithnah::settings {

class PinEntryPanel : public QWidget {
    Q_OBJECT
public:
    enum class Mode { Entry, Unavailable };

    PinEntryPanel(theme::ThemeController* theme, QWidget* parent);

    void setTexts(const QString& title, const QString& text, const QString& hint);
    void setMessage(const QString& message);
    void setPrimaryLabel(const QString& label);
    void setMode(Mode mode);
    Mode mode() const { return mode_; }
    const QString& title() const { return title_; }
    const QString& message() const { return message_; }
    shell::PinPad* pad() { return pad_; }
    void clearPin() { pad_->clear(); }
    /// The PIN is being checked (off the UI thread, about a second on a weak PC): the keypad and the main button rest, the line says so and
    /// the panel paints at once, before the caller goes on (the cancel button still works: it is the way out). Off again before the result's
    /// message is set.
    void setChecking(bool checking);
    bool checking() const { return checking_; }
    /// Asked at every paint and key whether the forgotten-PIN button is there now; empty (the default): never. The owner opens the card at
    /// helpRequested().
    void setHelpOffer(std::function<bool()> offered);
    bool helpOffered() const { return helpOffer_ && helpOffer_(); }
    bool helpSelected() const { return helpSelected_ && helpOffered(); }
    /// The button in this widget's coordinates (null when it is not offered).
    QRect helpButton() const;
    QRect cardRect() const { return computeLayout().card; }
    /// The parts of the card in this widget's coordinates (tests: each stays whole inside the window and the pieces do not overlap).
    QRect messageRect() const { const Layout l = computeLayout(); return l.message.translated(l.card.topLeft()); }
    /// The message as it is drawn now: all of it, or what is left when its paragraphs have given way under the keypad (tests; row 30 of 1.0.4).
    QString messageShown() const { return computeLayout().messageText; }
    QRect padRect() const { const Layout l = computeLayout(); return l.pad.translated(l.card.topLeft()); }
    QRect primaryButton() const { const Layout l = computeLayout(); return l.primary.translated(l.card.topLeft()); }
    QRect cancelButton() const { const Layout l = computeLayout(); return l.secondary.translated(l.card.topLeft()); }
    /// The design size of the small lines (the digits line and the message) as they are drawn now (tests measure with it).
    double noteDesignPx() const;
    /// False while the line «٤ إلى ٨ أرقام» has given way to a long message (see computeLayout).
    bool hintShown() const { return !computeLayout().hint.isEmpty(); }
    /// The keypad is never drawn smaller than this (design px); a message that would leave less takes the room the line «٤ إلى ٨ أرقام» had, and no more.
    static constexpr double kPadFloor = 240;

    /// Digits, Backspace and Enter. True when the key was used (the owning overlay offers its keys here).
    bool handleKey(QKeyEvent* event);
    /// The primary button (Enter): Entry -> submitted(pin) when at least 4 digits; Unavailable -> retryRequested().
    void activatePrimary();

signals:
    void submitted(const QString& pin);
    void cancelled();
    void retryRequested();
    void helpRequested();

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void resizeEvent(QResizeEvent*) override;

private:
    struct Layout {
        QRect card, title, body, hint, message, pad, primary, help, secondary;
        bool large = true;     ///< the small lines at 32; false where that does not fit
        QString messageText;   ///< what is drawn in `message`: all of it, or what is left when its paragraphs give way (shell::ErrorPresenter::panelTextGivingWay)
    };
    /// What stays and what gives way, in the order of ruling 814: `digitsLine` is «٤ إلى ٨ أرقام», `body` the prompt, `messageDropped` how many paragraphs of the
    /// message after the first have gone (from the second on, so the line of whom to call goes last: row 30 of 1.0.4); `idle` lays the panel out with no message at
    /// all (the keypad's height the pictures were approved with).
    struct Shown {
        bool digitsLine = true, body = true, idle = false, large = true;
        int messageDropped = 0;
    };
    Layout computeLayout() const;
    /// `shown` with lines given way, one at a time, until the card is whole and the keypad is at least `minPad` high.
    Layout givingWay(Shown shown, int minPad) const;
    Layout layoutWith(const Shown& shown) const;
    void askForHelp();

    theme::ThemeController* theme_;
    shell::PinPad* pad_;
    Mode mode_ = Mode::Entry;
    QString title_, text_, hint_, message_, primary_;
    bool checking_ = false;
    std::function<bool()> helpOffer_;
    bool helpSelected_ = false;
    bool helpWaits_ = false;   ///< clicked while a PIN was being checked: opened when the answer is there and this prompt still asks
};

}  // namespace mithnah::settings
