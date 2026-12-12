// Friendly errors on the wall (CONVENTIONS 3: "users never see developer messages: friendly Arabic text plus a short support code").
// Every error code a core module returns has a catalogue entry (core/errors): title = what happened, hint = what to do, support number =
// something the operator can read out over the phone. This turns one into a toast. The detail goes to the log, never to the screen.
#pragma once

#include <QString>

#include <string>

#include "common/result.h"
#include "shell/toast_host.h"

namespace mithnah::shell {

class ErrorPresenter {
public:
    explicit ErrorPresenter(ToastHost* toasts) : toasts_(toasts) {}

    /// The toast for an error (the same code refreshes the visible toast instead of stacking another).
    static ToastSpec specFor(const std::string& code, int durationMs = 8000);
    void show(const common::Error& error) { toasts_->post(specFor(error.code)); }
    void show(const std::string& code) { toasts_->post(specFor(code)); }
    /// The problem is gone (a retry worked): removes its toast if it is the visible one.
    void recovered(const std::string& code) { toasts_->dismiss(QString::fromStdString(code)); }

private:
    ToastHost* toasts_;
};

}  // namespace mithnah::shell
