// An on-screen numeric keypad with a row of dots: the wall PC may have no keyboard (mouse or touch only). Typed digits work too:
// ASCII digits and the Arabic-Indic / Persian digits an Arabic keyboard layout produces are all accepted and stored as ASCII (core's PIN
// check accepts ASCII only; security/pin.h). Not a text field: the PIN never exists as visible text. Buttons are painted, never focusable.
#pragma once

#include <QString>
#include <QWidget>

#include "theme/theme_controller.h"

namespace mithnah::shell {

class PinPad : public QWidget {
    Q_OBJECT
public:
    static constexpr int kMaxDigits = 8;  // security::kPinMaxDigits

    PinPad(theme::ThemeController* theme, QWidget* parent);

    const QString& pin() const { return pin_; }
    void clear();
    /// Accepts one typed character (any script of digit). True when it was a digit and fit.
    bool typeCharacter(const QString& text);
    void pressDigit(int digit);
    void backspace();
    /// While the PIN is being checked (PBKDF2 takes about a second on a weak PC): the pad ignores digits, backspace, clicks and clear() and
    /// is painted dimmed. The owner shows the plain "checking" line and ends the state with setChecking(false).
    void setChecking(bool checking);
    bool checking() const { return checking_; }

    /// ASCII, Arabic-Indic (U+0660..) and extended Arabic-Indic (U+06F0..) digits to ASCII; other characters are dropped.
    static QString normalizeDigits(const QString& text);

    static constexpr double kDigitDesign = 44;       ///< the digits are never drawn smaller (design px, at the text size in use)
    static constexpr double kBackspaceDesign = 32;   ///< nor «مسح»
    /// The height at which the digits reach kDigitDesign: a dialog gives the pad at least this.
    static int minHeight(const theme::Metrics& metrics);
    /// The pad is wider than it is high, so that its four rows stay low.
    static int widthFor(int height, int maxWidth);
    /// The pixel sizes of the digits and of «مسح» as the pad is drawn now (tests).
    int digitPx() const;
    int backspacePx() const;

    QSize sizeHint() const override;
    /// Centre of progress dot `slot` (0 = the first digit). The dots fill from the right, the way Arabic reads.
    QPoint dotCenter(int slot) const;

signals:
    void changed(int length);

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;

private:
    QRect cellRect(int row, int col) const;
    QRect dotsRect() const;

    theme::ThemeController* theme_;
    QString pin_;
    bool checking_ = false;
};

}  // namespace mithnah::shell
