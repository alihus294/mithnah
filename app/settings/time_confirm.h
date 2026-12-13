// The time-confirmation panel (protocol README 4.3, core/time TimeSource): a paired phone proposed a correction of the wall's time. It
// changes nothing by itself. This panel shows the current and the proposed time and waits for a deliberate answer AT THE WALL (ruling 166).
// It opens with the focus on «لا» (the safe answer): Enter / Space answer the focused button, so on a fresh panel they decline and never
// apply. Applying takes a move first (an arrow, Tab) onto «نعم» and then Enter / Space; Esc or a click on «لا» declines (and starts the
// 10 minute quiet window in core). If the proposal expires or is answered elsewhere the backend says so and the panel closes itself.
#pragma once

#include <QPointer>

#include "settings/backends.h"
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
    /// Applies the correction (Enter). The error of the backend is returned and shown by the owner through the catalogue.
    common::Status apply();
    void decline();
    /// The answer the keyboard will give now: false on a fresh panel (ruling 166).
    bool applyFocused() const { return applyFocused_; }
    /// Called with the result of apply() (the feature shows the error or the success toast).
    std::function<void(const common::Status&)> onApplied;

    bool isModal() const override { return true; }
    const shell::KeyMap* keyMap() const override { return &keys_; }
    bool onAction(const QString& action) override;
    bool requestClose() override;

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;

private:
    struct Layout {
        QRect card, title, body, now, proposed, apply, decline;
    };
    Layout computeLayout() const;

    QPointer<TimeProposalBackend> backend_;
    theme::ThemeController* theme_;
    std::function<QString(const common::CivilDateTime&)> format_;
    TimeProposalInfo info_;
    shell::KeyMap keys_;
    bool answered_ = false;
    bool applyFocused_ = false;   // opens on «لا»
};

}  // namespace mithnah::settings
