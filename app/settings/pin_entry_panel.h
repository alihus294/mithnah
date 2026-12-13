// A PIN prompt drawn full size over a scrim: title, text, hint, a message line, the on-screen keypad (shell::PinPad) and two buttons.
// Used by the settings gate, the pairing gate and the PIN dialogs. It only collects digits and reports them; whether a PIN is right is
// decided by core/security through PinGate / PinFlow, never here. Typed digits (ASCII or Arabic-Indic) work as well as the keypad.
#pragma once

#include <QString>
#include <QWidget>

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

    /// Digits, Backspace and Enter. True when the key was used (the owning overlay offers its keys here).
    bool handleKey(QKeyEvent* event);
    /// The primary button (Enter): Entry -> submitted(pin) when at least 4 digits; Unavailable -> retryRequested().
    void activatePrimary();

signals:
    void submitted(const QString& pin);
    void cancelled();
    void retryRequested();

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void resizeEvent(QResizeEvent*) override;

private:
    struct Layout {
        QRect card, title, body, hint, message, pad, primary, secondary;
    };
    Layout computeLayout() const;

    theme::ThemeController* theme_;
    shell::PinPad* pad_;
    Mode mode_ = Mode::Entry;
    QString title_, text_, hint_, message_, primary_;
    bool checking_ = false;
};

}  // namespace mithnah::settings
