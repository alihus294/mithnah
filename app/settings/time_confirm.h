// The time-confirmation panel (protocol README 4.3, core/time TimeSource): a paired phone proposed a correction of the wall's time. It
// changes nothing by itself. This panel shows the current and the proposed time and waits for a deliberate answer AT THE WALL (ruling 166).
// It opens with the focus on «لا» (the safe answer): Enter / Space answer the focused button, so on a fresh panel they decline and never
// apply. Applying takes a move first (an arrow, Tab) onto «نعم» and then Enter / Space; Esc or a click on «لا» declines (and starts the
// 10 minute quiet window in core). If the proposal expires or is answered elsewhere the backend says so and the panel closes itself. A NEWER proposal
// (the backend keeps one) is taken over in place, back on «لا»; so that an answer meant for the old one is never given to the new one unseen, «نعم»
// is ignored for kClickGuardMs from the opening AND from each replacement (mouse and keys alike), and after a replacement «لا» is too. Esc always works.
#pragma once

#include <QPointer>
#include <QTimer>

#include <functional>

#include "settings/backends.h"
#include "settings/click_guard.h"
#include "settings/settings_model.h"
#include "shell/overlay.h"
#include "theme/theme_controller.h"

namespace mithnah::settings {

namespace dialog_ids {
inline constexpr char kTimeConfirm[] = "time-confirm";
}

class TimeConfirmPanel : public shell::Overlay {
    Q_OBJECT
public:
    TimeConfirmPanel(TimeProposalBackend* backend, theme::ThemeController* theme, std::function<QString(const common::CivilDateTime&)> format,
                     QWidget* parent);

    std::uint64_t proposalId() const { return info_.id; }
    /// A phone that only agrees with the time shown (R-b, ruling 545): the panel asks «is the time shown right?» and nothing is proposed to set.
    bool ackOnly() const { return info_.ackOnly; }
    /// Re-reads the proposal from the backend (the proposed and the current time run on, the seconds left count down): once a second while the panel is
    /// open, from this timer and never from a paint. A proposal that is gone closes the panel; a replaced one is taken over (see above).
    void refresh();
    /// How long after the content on screen is new (the opening, a replacement) an answer is ignored: the same rule and length as the cards of
    /// app/integration/usb_prompt.h and app/place_confirm/confirm_overlay.h (a shared constant is for 1.0.4).
    static constexpr int kClickGuardMs = settings::kClickGuardMs;
    /// The clock of that guard, in milliseconds on any steady scale; empty = the real monotonic clock. A test seam (the fixtures of the tests install one).
    static void setGuardClock(std::function<std::int64_t()> clock);
    /// The two buttons in the panel's own coordinates, as drawn (tests click them).
    QRect applyButtonRect() const;
    QRect declineButtonRect() const;
    /// What the panel says, in the order it is drawn; empty where a line is not shown (a test reads these, the painter draws them).
    struct Texts {
        QString title, body, now, proposed, difference, left;
    };
    Texts texts() const;
    /// True when the card did not fit the window with its title and was drawn without it (a very long device name at the largest text).
    bool drawnWithoutTitle() const { return noTitle_; }
    /// The card in the panel's own coordinates, as the painter draws it (tests check that it lies in the window).
    QRect cardRect() const { return computeLayout().card; }
    /// Applies the correction (Enter). The error of the backend is returned and shown by the owner through the catalogue.
    common::Status apply();
    void decline();
    /// The answer the keyboard will give now: false on a fresh panel (ruling 166).
    bool applyFocused() const { return applyFocused_; }
    /// Called with the result of apply() (the feature shows the error or the success toast).
    std::function<void(const common::Status&)> onApplied;
    /// Called when the backend says the proposal is gone before the operator answered (UX-D15: the panel used to close without a word). `expired` is true when
    /// the seconds were about to run out at the last read (the 60 s lapsed), false when it vanished otherwise (taken back, answered elsewhere). Not called after an answer.
    std::function<void(bool ackOnly, bool expired)> onLapsed;

    bool isModal() const override { return true; }
    const shell::KeyMap* keyMap() const override { return &keys_; }
    bool onAction(const QString& action) override;
    bool requestClose() override;
    void aboutToOpen() override;    ///< the panel is on the application's window now: it watches that window's activation
    void aboutToClose() override;
    ~TimeConfirmPanel() override;

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct Layout {
        bool large = true;   ///< the small lines at 32 and the title bold; false where that does not fit
        QRect card, title, body, now, proposed, difference, left, apply, decline;
    };
    Layout computeLayout() const;
    void gone();
    bool declining_ = false;   ///< «لا» or Esc was pressed: the panel is on its way out
    bool applyGuarded() const;     // «نعم» is ignored: the content is newer than kClickGuardMs
    bool declineGuarded() const;   // «لا» is ignored: a replacement is newer than kClickGuardMs

    QPointer<TimeProposalBackend> backend_;
    theme::ThemeController* theme_;
    std::function<QString(const common::CivilDateTime&)> format_;
    TimeProposalInfo info_;
    shell::KeyMap keys_;
    bool answered_ = false;
    bool applyFocused_ = false;   // opens on «لا»
    std::int64_t shownAtMs_ = 0;   // when the content on screen was set (opening or last replacement), on the guard clock
    std::int64_t refusedAtMs_ = -1;   // when a press on «نعم» was refused (ruling 890): «نعم» alone waits from then too; -1 = never
    bool replaced_ = false;        // the content on screen is a replacement: «لا» is guarded too
    bool woken_ = false;           // the window became active again: both answers wait kClickGuardMs from then (ruling 735); Esc stays free
    QPointer<QWidget> watched_;    // the window whose activation is watched, and whose toasts and cards are
    void hold();                   // both answers wait kClickGuardMs from now
    void unwatch();
    // The difference line: from the two times on screen, but held still against the jitter of two reads taken a few milliseconds apart (the proposed time and
    // the wall's are read one after the other, so near a half minute the line would flip between two lengths): a new value is taken only when it differs from
    // the shown one by more than kDifferenceJitterMs, or when the proposal is another one.
    static constexpr std::int64_t kDifferenceJitterMs = 2000;
    void updateDifference(bool force);
    std::int64_t differenceMs_ = 0;
    QTimer tick_;
    mutable bool noTitle_ = false;
};

}  // namespace mithnah::settings
