// The overlay that asks «هل هذا موقع المسجد؟» about one place (rulings 166, 200, 201): the place card, «نعم، احفظ» and «لا، رجوع».
//
//   DefaultFocus::Yes   the person chose the place at the wall: Enter keeps it.
//   DefaultFocus::No    a phone proposed the place (ruling 166): the focus starts on «لا», so an Enter pressed by someone who did not read the question
//                       declines; «نعم» takes a deliberate Left/Right (or a click) and then Enter. Enter never applies in this case.
//
// The overlay decides nothing about the config: it emits accepted() or declined() once and closes itself (closeRequested()). Esc declines. The owner
// (the remote handler) connects the two signals, opens it with OverlayManager::open(overlay), replaces the card with setCard() when a newer proposal
// arrives, and calls resolve() before it closes the overlay for another reason (expired, replaced), so that no declined() is emitted for that.
// A click on «نعم» in the first second after a card was shown or replaced is ignored (CR-2), and starts the second again (ruling 890): a tap aimed at the card that was there before must not keep
// the one that replaced it, which the person has not seen. The keyboard needs no such guard (a deliberate Left/Right comes first for a phone's proposal).
// It is never idle-closed (idleCloseAfterMs() = 0): the owner's 60 s timer ends it.
#pragma once

#include <cstdint>

#include "place_confirm/place_card.h"
#include "settings/click_guard.h"
#include "shell/feature_host.h"
#include "shell/overlay.h"

namespace mithnah::place_confirm {

enum class DefaultFocus { Yes, No };

namespace ids {
inline constexpr char kPlaceConfirm[] = "place-confirm";
}

class ConfirmOverlay : public shell::Overlay {
    Q_OBJECT
public:
    ConfirmOverlay(shell::FeatureHost& host, const Card& card, DefaultFocus focus, QWidget* parent = nullptr);

    const Card& card() const { return card_; }
    /// 0 = «نعم» (right), 1 = «لا» (left): the button an Enter would press.
    int button() const { return button_; }
    bool decided() const { return decided_; }
    /// How long after a card appears a click on «نعم» is ignored.
    static constexpr int kClickGuardMs = settings::kClickGuardMs;

    /// A newer proposal replaces the one on screen: new card, focus back to the default.
    void setCard(const Card& card, DefaultFocus focus);
    /// Marks the question as answered elsewhere (expired, replaced): requestClose() then lets go without emitting declined().
    void resolve() { decided_ = true; }

    void accept();   ///< «نعم»: accepted(), then closeRequested()
    void decline();  ///< «لا» or Esc: declined(), then closeRequested()
    void activate(); ///< the focused button

    bool isModal() const override { return true; }
    const shell::KeyMap* keyMap() const override { return &keys_; }
    bool onAction(const QString& action) override;
    bool requestClose() override;
    qint64 idleCloseAfterMs() const override { return 0; }

    /// Where the card and the two buttons are, as painted (tests: the card's content is inside it, above the buttons).
    CardLayout cardLayout() const;
    QRect buttonRect(int i) const;

signals:
    void accepted();
    void declined();

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void showEvent(QShowEvent*) override;

private:
    struct Layout {
        QRect title, card, buttons[2];
    };
    Layout computeLayout() const;

    shell::FeatureHost& host_;
    Card card_;
    int button_ = 0;
    bool decided_ = false;
    /// For the mouse only, and «لا» never waits.
    settings::ClickGuard guard_{{settings::ClickGuard::Counts::FromOpening, settings::ClickGuard::SafeAnswer::Free, settings::ClickGuard::Refusal::StartsAgain}};
    shell::KeyMap keys_;
};

}  // namespace mithnah::place_confirm
