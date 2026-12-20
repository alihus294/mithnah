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
    /// D3: the footer says who to call: the support code, then a second line (ruling 651), whatever the hint says: the operator's support contact
    /// when one is registered, else (ruling 559) «اتصل بمن ثبّت الجهاز.». The one exception (ruling 753): an entry that needs no action
    /// (errors::ErrorInfo::needsNoAction, a property of the catalogue entry) has NO second line when no contact is written, since «call» must not
    /// stand under «nothing to do»; the line with a written contact stays everywhere. `supportContact` is a parameter of every call (ruling 414: no
    /// stored provider, no global): the caller passes config.supportContact from the config it has at that point; empty or blank means none registered.
    static ToastSpec specFor(const std::string& code, int durationMs, const QString& supportContact);
    void show(const common::Error& error, const QString& supportContact) { toasts_->post(specFor(error.code, -1, supportContact)); }
    void show(const std::string& code, const QString& supportContact) { toasts_->post(specFor(code, -1, supportContact)); }
    /// The problem is gone (a retry worked): removes its toast if it is the visible one.
    void recovered(const std::string& code) { toasts_->dismiss(QString::fromStdString(code)); }

private:
    ToastHost* toasts_;
};

}  // namespace mithnah::shell
