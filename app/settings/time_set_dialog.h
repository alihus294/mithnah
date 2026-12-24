// «ضبط التاريخ والوقت» on the wall (1.0.6, E-1b): the painter and the keys and presses of TimeSetFlow, by a keyboard alone or a mouse alone. Opened only by the
// unlocked settings screen (SettingsOverlay::openTimeSet) and gone with it. Closing it any way but by «نعم، صحيحان» on the review saves nothing.
#pragma once

#include <QPointer>
#include <QString>
#include <QTimer>

#include <functional>
#include <optional>
#include <string>

#include "settings/kit.h"
#include "settings/time_set_flow.h"
#include "shell/overlay.h"
#include "theme/theme_controller.h"

namespace mithnah::settings {

namespace dialog_ids {
inline constexpr char kTimeSet[] = "settings.timeset";
}

class TimeSetDialog : public shell::Overlay {
    Q_OBJECT
public:
    TimeSetDialog(TimeSetForm form, TimeSetFlow::Port port, bool h24, theme::ThemeController* theme, std::function<QString(const common::CivilDateTime&)> dateText,
                  QWidget* parent);

    const TimeSetFlow& flow() const { return flow_; }
    /// After the dialog is closed by a saved time.
    std::function<void()> onSaved;
    /// A save that failed: nothing was changed and the review is still up.
    std::function<void(const common::Error&)> onError;

    /// What is said, as painted; empty where a line is not shown.
    struct Texts {
        QString title, date, time, question, older, thisRun, note;
    };
    Texts texts() const;
    /// The places in the dialog's own coordinates, as painted (empty: not in this step). A box is its value; the صباحاً/مساءً box is its two buttons.
    QRect cardRect() const { return computeLayout().card; }
    QRect itemRect(TimeSetFlow::Item item) const { return computeLayout().item[static_cast<int>(item)]; }
    QRect plusRect(TimeSetForm::Box box) const { return computeLayout().plus[static_cast<int>(box)]; }    ///< صباحاً for the last box
    QRect minusRect(TimeSetForm::Box box) const { return computeLayout().minus[static_cast<int>(box)]; }  ///< مساءً for the last box
    QRect noteRect() const { return computeLayout().note; }
    double noteDesignPx() const;   ///< the design size the notes are drawn in now
    /// Each second: the time of the review runs on, or its entry is void (tests call it instead of waiting).
    void tick();

    bool isModal() const override { return true; }
    bool handleKey(QKeyEvent* event) override;
    bool requestClose() override;
    void aboutToOpen() override;
    void aboutToClose() override;
    bool eventFilter(QObject* watched, QEvent* event) override;

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void hideEvent(QHideEvent*) override;
    void focusOutEvent(QFocusEvent*) override;

private:
    static constexpr int kItems = 9;
    struct Layout {
        bool large = true;   ///< the notes at 32 and the heads bold; false where that does not fit
        QRect card, title, date, time, question, older, thisRun, note;
        QRect caption[TimeSetForm::kBoxes], plus[TimeSetForm::kBoxes], minus[TimeSetForm::kBoxes];
        QRect item[kItems];
    };
    Layout computeLayout() const;
    void hold();
    void sync();         ///< after every key and press: repaints, says an error, closes when the flow is over
    void stopRepeat();
    void unwatch();

    TimeSetFlow flow_;
    bool h24_;
    theme::ThemeController* theme_;
    std::function<QString(const common::CivilDateTime&)> dateText_;
    QPointer<QWidget> watched_;
    QTimer tick_;
    QTimer repeat_;      ///< + or − of the day or the minute held down
    TimeSetForm::Box repeatBox_ = TimeSetForm::Box::Minute;
    bool repeatUp_ = true;
    bool over_ = false;
};

}  // namespace mithnah::settings
