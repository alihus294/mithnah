// Friendly errors on the wall (CONVENTIONS 3: "users never see developer messages: friendly Arabic text plus a short support code").
// Every error code a core module returns has a catalogue entry (core/errors): title = what happened, hint = what to do, support number =
// something the operator can read out over the phone. This turns one into a toast. The detail goes to the log, never to the screen.
#pragma once

#include <QString>

#include <functional>
#include <string>

#include "common/result.h"
#include "shell/toast_host.h"

namespace mithnah::shell {

class ErrorPresenter {
public:
    explicit ErrorPresenter(ToastHost* toasts) : toasts_(toasts) {}

    /// D2: an error toast stays long enough to be read, or until it is tapped (a tap anywhere on it dismisses it; the countdown also pauses
    /// while the pointer is over it). The time is the reading time of the toast's own words: a base for noticing it, plus a slow, elderly
    /// pace per word, held between a floor (a short message is still not gone in a blink) and a ceiling (a stuck error must not stay for ever).
    static constexpr int kReadBaseMs = 6000;
    static constexpr int kReadPerWordMs = 800;
    static constexpr int kReadMinMs = 15000;
    static constexpr int kReadMaxMs = 60000;
    /// Words separated by white space (the support-number isolate counts as one).
    static int wordCount(const QString& text);
    /// How long the toast with this title, hint and footer stays, in ms.
    static int readingTimeMs(const QString& title, const QString& hint, const QString& footer);

    /// The toast for an error (the same code refreshes the visible toast instead of stacking another). `durationMs` < 0: the reading time.
    /// D3: the footer says who to call: the operator's support contact when one is registered (`supportContact`, passed in so this stays a
    /// pure function of its arguments), else where to register one, next to the support code.
    static ToastSpec specFor(const std::string& code, int durationMs = -1, const QString& supportContact = QString());
    /// The contact the toasts of this presenter name (read when a toast is made, so a change in the settings shows at once). None set: empty.
    void setSupportContact(std::function<QString()> provider) { contact_ = std::move(provider); }
    QString supportContact() const { return contact_ ? contact_() : QString(); }
    void show(const common::Error& error) { toasts_->post(specFor(error.code, -1, supportContact())); }
    void show(const std::string& code) { toasts_->post(specFor(code, -1, supportContact())); }
    /// The problem is gone (a retry worked): removes its toast if it is the visible one.
    void recovered(const std::string& code) { toasts_->dismiss(QString::fromStdString(code)); }

private:
    ToastHost* toasts_;
    std::function<QString()> contact_;
};

}  // namespace mithnah::shell
