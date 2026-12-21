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
    /// Who to call, the one line (rulings 559, 651, 753): the support line when a contact is written, else «اتصل بمن ثبّت الجهاز.», and NO line in the one case of
    /// ruling 753 (`needsNoAction` and no contact written; empty then). The toast's footer and the panels below use this one function.
    static QString contactLine(const QString& supportContact, bool needsNoAction);
    /// The footer of an error: «رمز الدعم: N», then `contactLine` on its own line (what specFor puts under the hint).
    static QString supportFooter(const std::string& code, const QString& supportContact);

    /// UX-D1: the words of an error inside a panel (a dialog, an overlay's message line), where a toast is not the place: the catalogue's title, then its
    /// hint on its own paragraph, so that no screen says what happened and leaves out what to do. `titleExtra` follows the title after « — » (the attempts
    /// left). `help` says what the person does about it:
    ///   OnTheSpot    the person mends it at the very place (a pasted link the app cannot read, a field over its limit, a PIN of the wrong shape or a wrong digit under a
    ///                keypad that has no room for four more lines): title and hint only, a step beyond ruling 535's title-only. Never for a hint that names the support;
    ///   CallSupport  every other catalogue error: the footer of the toast follows (the support code and whom to call: ruling 651, the line after every hint,
    ///                left out only under a hint that asks nothing, ruling 753), so the number the hint tells him to give is on the screen.
    ///                The caller decides, one place at a time: never read back from the hint's words (ruling 753). One code is the exception, by the code:
    ///                storage.transient («the file is busy», it mends itself) gets no support lines whatever the place asks, in a toast as in a panel: supportFooter() is empty
    ///                for it, and that is the one place of the rule.
    /// The text has '\n' between its paragraphs; every screen draws it through text::layoutText, which splits there.
    enum class Help { OnTheSpot, CallSupport };
    static QString panelText(const std::string& code, Help help, const QString& supportContact, const QString& titleExtra = QString());
    /// Row 30 of 1.0.4 (ruling 844, within 814's order): what is left of a panel text whose lines give way under a keypad, with `dropped` paragraphs gone. The
    /// title (the first paragraph) stays; the paragraphs after it go from the second on, so the last one goes last: under CallSupport it is the line of whom to call,
    /// the one instruction of an entry whose hint asks nothing (storage.corrupt, config.migration_failed). `dropped` <= 0: the whole text; from the count of
    /// paragraphs after the title on: the title alone. A text of one or two paragraphs therefore gives way exactly as before (whole, then the title).
    /// The shape it relies on (title first, the line of whom to call last, no line break inside a paragraph) is panelText's, pinned by a test.
    static QString panelTextGivingWay(const QString& text, int dropped);
    /// The paragraphs of a panel text after the title: the largest `dropped` that panelTextGivingWay takes.
    static int panelParagraphsAfterTitle(const QString& text) { return static_cast<int>(text.count(QLatin1Char('\n'))); }

    /// The problem is gone (a retry worked): removes its toast if it is the visible one.
    void recovered(const std::string& code) { toasts_->dismiss(QString::fromStdString(code)); }

private:
    ToastHost* toasts_;
};

}  // namespace mithnah::shell
