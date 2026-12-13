// The large Arabic question on the wall when a USB stick brings something (decision 1, DIRECTOR-VERDICT "Updates"): an update package, or the
// forgotten-PIN marker. Only the wall's own keyboard answers it: Enter = yes, Esc = no. A phone cannot open, see or answer it.
#pragma once

#include "shell/overlay.h"
#include "theme/theme_controller.h"

namespace mithnah::integration {

class UsbPrompt final : public shell::Overlay {
    Q_OBJECT
public:
    static constexpr char kId[] = "usb-prompt";
    UsbPrompt(theme::ThemeController* theme, QString title, QString body, QWidget* parent = nullptr);
    bool isModal() const override { return true; }
    bool handleKey(QKeyEvent* event) override;
    bool requestClose() override;
    const QString& title() const { return title_; }

signals:
    void answered(bool yes);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    theme::ThemeController* theme_;
    QString title_;
    QString body_;
    bool answered_ = false;
};

}  // namespace mithnah::integration
