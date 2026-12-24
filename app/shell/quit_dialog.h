// The quit guard (work order 4-1: "close interception with PIN"; spec-renderer-1 "Kiosk unlock modal"; old defect C4: the PIN check was
// async and not awaited, so ANY PIN quit the app; C7: kioskLock was dead).
//
// Closing the window (Alt+F4, the menu's last item, the launcher's quit request is separate and PIN-free) opens this dialog at the top
// level. The mode follows the secrets store:
//   NotSet        "هل تريد إيقاف التطبيق؟" with "نعم، إيقاف" / "إلغاء"; cancel is the default (Enter cancels, Left selects stop)
//   Set           PIN prompt with an on-screen keypad; the check is a PinCheck (PBKDF2 off the UI thread, counted once in the store's
//                 finishPinCheck), so a wrong PIN, a lockout, a stale or busy check and an unusable store each show their own message
//                 and nothing quits; closing the dialog during the check drops it
//   Unavailable   secrets.json cannot be trusted or read: FAIL CLOSED, nothing quits; a "try again" button re-reads the store (phase 4-6
//                 ruling 7: friendly message, retry scheduled by the store)
// Set and Unavailable also offer «نسيت الرقم السري؟» (UX-D10; rulings 634, 635 e, 664) when the app has the card for it: Down or Tab selects the
// button while no digit is typed, a digit takes the selection away, so Enter with digits always submits the PIN. The mouse opens it at any time.
// quitNow() is called exactly once, only after a granted PIN or an explicit confirmation when no PIN is set.
#pragma once

#include <QString>

#include <QPointer>

#include <functional>

#include "security/secrets_store.h"
#include "shell/overlay.h"
#include "shell/pin_check.h"
#include "shell/pin_pad.h"
#include "theme/theme_controller.h"

namespace mithnah::shell {

class QuitDialog : public Overlay {
    Q_OBJECT
public:
    enum class Mode { Confirm, Pin, Unavailable };

    QuitDialog(security::SecretsStore* secrets, theme::ThemeController* theme, std::function<void()> quitNow, QWidget* parent);

    Mode mode() const { return mode_; }
    /// The line under the prompt (wrong PIN, lockout, store problem); empty when there is none.
    const QString& message() const { return message_; }
    PinPad* pad() { return pad_; }

    /// Confirm mode: the "stop" button.
    void confirmStop();
    /// Pin mode: checks `pin` (the "stop" button, Enter). While a check runs the pad ignores input and the dialog says "checking"; a second
    /// submit is ignored. Returns true when the app is quitting (always false while an asynchronous check is still running).
    bool submitPin(const QString& pin);
    bool checking() const { return checking_; }

    /// How a PIN is checked: calls `done` exactly once, now or later (from the main thread), with the outcome. The default is
    /// a PinCheck on the store (a worker thread; the result comes back on the main thread). A result that arrives after the dialog was closed is dropped (it never quits the app).
    using PinChecker = std::function<void(const QString& pin, std::function<void(const security::PinResult&)> done)>;
    void setPinChecker(PinChecker checker) { checker_ = std::move(checker); }
    /// Unavailable mode: reads the store again; the dialog changes mode when it became usable.
    void retry();

    /// The support contact the messages of a store that cannot be used say to call (UX-D1; empty: none registered). The owner reads it from the config as it
    /// opens the dialog; the message in view is rebuilt with it.
    void setSupportContact(const QString& supportContact);

    /// Offers the button of the forgotten PIN (never in Confirm mode). The owner opens the card at helpRequested().
    void setHelpOffered(bool offered);
    bool helpOffered() const { return helpOffered_ && mode_ != Mode::Confirm; }
    bool helpSelected() const { return helpSelected_ && helpOffered(); }
    /// The button in this widget's coordinates (null when it is not offered).
    QRect helpButton() const;
    /// The card and its parts in this widget's coordinates (tests: each stays whole inside the window).
    QRect cardRect() const { return computeLayout().card; }
    QRect messageRect() const { const Layout l = computeLayout(); return l.message.translated(l.card.topLeft()); }
    /// The message as it is drawn now: all of it, or what is left when its paragraphs have given way under the keypad (tests; row 30 of 1.0.4).
    QString messageShown() const { return computeLayout().messageText; }
    QRect padRect() const { const Layout l = computeLayout(); return l.pad.translated(l.card.topLeft()); }
    QRect primaryButton() const { const Layout l = computeLayout(); return l.primary.translated(l.card.topLeft()); }
    QRect cancelButton() const { const Layout l = computeLayout(); return l.secondary.translated(l.card.topLeft()); }
    /// False while the line «٤ إلى ٨ أرقام» has given way to a long message (see computeLayout).
    bool hintShown() const { return !computeLayout().hint.isEmpty(); }
    /// The keypad is never drawn smaller than this (design px).
    static constexpr double kPadFloor = 240;

    bool isModal() const override { return true; }
    bool handleKey(QKeyEvent* event) override;
    void aboutToClose() override;

signals:
    void helpRequested();

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void showEvent(QShowEvent*) override;

private:
    struct Layout {
        QRect card, title, body, hint, message, pad, primary, help, secondary;
        QString messageText;   ///< what is drawn in `message`: all of it, or what is left when its paragraphs give way (ErrorPresenter::panelTextGivingWay)
    };
    /// What stays and what gives way (ruling 814), the same as the gate's panel (settings::PinEntryPanel): the digits line, the prompt, then the paragraphs of the
    /// message after the first, from the second on (`messageDropped`; the line of whom to call goes last: row 30 of 1.0.4); `idle` lays the dialog out with no
    /// message (the keypad's height the pictures were approved with).
    struct Shown {
        bool digitsLine = true, body = true, idle = false;
        int messageDropped = 0;
    };
    Layout computeLayout() const;
    /// `shown` with lines given way, one at a time, until the card is whole and the keypad is at least `minPad` high.
    Layout givingWay(Shown shown, int minPad) const;
    Layout layoutWith(const Shown& shown) const;
    void refreshMode();
    void applyResult(const security::PinResult& result);
    void finishCheck(const security::PinResult& result);
    void activatePrimary();
    void askForHelp();

    security::SecretsStore* secrets_;
    theme::ThemeController* theme_;
    std::function<void()> quitNow_;
    PinPad* pad_;
    Mode mode_ = Mode::Confirm;
    QString message_;
    QString supportContact_;
    bool stopSelected_ = false;  ///< Confirm mode: which button Enter activates (cancel by default)
    bool helpOffered_ = false;
    bool helpSelected_ = false;  ///< Enter opens the card; only while no digit is typed
    bool helpWaits_ = false;     ///< clicked while a PIN was being checked: opened when the answer is there and the dialog still asks
    bool quitting_ = false;
    bool checking_ = false;   ///< a PIN check is running: input is ignored
    bool closed_ = false;     ///< aboutToClose() ran: a late result is dropped
    PinChecker checker_;
    PinCheck* check_;   ///< the default checker's worker; cancelled whenever the dialog closes or resets
};

}  // namespace mithnah::shell
