// Registers the settings screen (F3 / the menu), the time-confirmation panel and the "saved - undo" toast. The hub with the backends is
// a child of the window (see hub.h) so the Phase 7 wiring can find and fill it.
#include <QDir>
#include <QFileInfo>
#include <QPointer>
#include <QProcess>

#include "mithnah/version.h"
#include "settings/feature.h"
#include "shell/error_presenter.h"
#include "settings/hub.h"
#include "settings/pin_help_overlay.h"
#include "settings/settings_model.h"
#include "settings/settings_overlay.h"
#include "settings/strings_ar.h"
#include "settings/time_confirm.h"
#include "text/arabic_digits.h"
#include "time/time_source.h"

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace mithnah::app {

namespace {
#ifdef Q_OS_WIN
// control.exe by its full path in the system folder (as systemDir() in integration/firewall_step.cpp does), never by a name that a PATH or the working
// folder could answer: the button runs with the wall's rights.
QString controlExePath() {
    wchar_t buf[MAX_PATH + 1] = {};
    const UINT n = GetSystemDirectoryW(buf, MAX_PATH);
    if (n == 0 || n > MAX_PATH) return QString();
    return QDir::toNativeSeparators(QString::fromWCharArray(buf, static_cast<int>(n)) + QStringLiteral("/control.exe"));
}

// A 32-bit program sees SysWOW64 in the place of System32 on a 64-bit Windows, and DisplaySwitch.exe is not in it: Sysnative is the way to the real folder.
QString displaySwitchPath() {
    wchar_t buf[MAX_PATH + 1] = {};
    const UINT n = GetSystemWindowsDirectoryW(buf, MAX_PATH);
    if (n == 0 || n > MAX_PATH) return QString();
    const QString windows = QString::fromWCharArray(buf, static_cast<int>(n));
    for (const char* folder : {"/Sysnative/", "/System32/"}) {
        const QString path = windows + QLatin1String(folder) + QStringLiteral("DisplaySwitch.exe");
        if (QFileInfo::exists(path)) return QDir::toNativeSeparators(path);
    }
    return QString();
}
#endif

/// How long after a lapsed question the phone's next question is not shown (core decides: 10 minutes after a decline at a trusted time, 1 minute
/// when the time was not trusted, README 4.3, TimeSource::kDeclineQuietMs / kDeclineQuietUntrustedMs). Said in words, from the constants.
QString quietWaitText(std::int64_t ms) {
    const std::int64_t minutes = ms / common::kMsPerMinute;
    if (minutes == 10) return mithnah::settings::str(mithnah::settings::Str::TimeTenMinutes);   // the one count that has a word here (in the strings file)
    return mithnah::settings::countedUnit(mithnah::settings::Unit::Minute, minutes);
}

/// The toast that says why a question of the phone ended without an answer of the wall's own: the sentence says the wait core really applies (it declined the
/// question at the reading it has now: trusted 10 minutes, else 1). Shared by the two ways a lapse reaches the screen, so that they cannot drift. Long enough to read.
shell::ToastSpec lapsedQuestionToast(shell::FeatureHost* h, bool ackOnly) {
    using namespace mithnah::settings;
    const bool trusted = h->timeSource() && time::trustOf(h->timeSource()->read().warnings) == time::TimeTrust::Trusted;
    shell::ToastSpec t;
    t.key = QStringLiteral("time.proposal_expired");
    t.title = str(ackOnly ? Str::TimeAckExpired : Str::TimeProposalLapsed).arg(quietWaitText(trusted ? time::TimeSource::kDeclineQuietMs : time::TimeSource::kDeclineQuietUntrustedMs));
    t.durationMs = shell::ErrorPresenter::readingTimeMs(t.title, t.hint, t.footer);
    return t;
}
}  // namespace

void registerFeature_settings(shell::FeatureHost& host) {
    using namespace mithnah::settings;
    auto* hub = new SettingsHub(&host.window);
    hub->services.appVersion = QString::fromLatin1(mithnah::versionString());
    hub->services.appRevision = QString::fromLatin1(mithnah::gitRevision());
    // The way to Windows' own date and time dialog (M-G5 Phase 3). control.exe is found through the system folder, and the dialog asks for the
    // administrator itself when the time is set; elsewhere (the Linux test builds) there is no such dialog.
    hub->services.openWindowsTime = [] {
#ifdef Q_OS_WIN
        const QString control = controlExePath();
        return !control.isEmpty() && QProcess::startDetached(control, QStringList{QStringLiteral("timedate.cpl")});
#else
        return false;
#endif
    };
    hub->services.openWindowsDisplay = [] {
#ifdef Q_OS_WIN
        const QString chooser = displaySwitchPath();
        return !chooser.isEmpty() && QProcess::startDetached(chooser, QStringList{});
#else
        return false;
#endif
    };
    shell::MainWindow* window = &host.window;
    hub->services.twoScreens = [window] { return window->twoScreens(); };
    hub->services.swapScreens = [window] { return window->swapScreens(); };

    shell::FeatureHost* h = &host;
    host.overlays().registerFactory(QString::fromLatin1(shell::ids::kSettings), [h, hub](QWidget* parent) -> shell::Overlay* {
        return new SettingsOverlay(*h, hub, parent);
    });

    // The card of the forgotten PIN (UX-D10): every PIN prompt opens it by its id, and it belongs to the prompt that is on top then. Nothing else opens it.
    host.overlays().registerFactory(QString::fromLatin1(shell::ids::kPinHelp), [h, hub](QWidget* parent) -> shell::Overlay* {
        shell::Overlay* prompt = h->overlays().top();
        if (!prompt || !PinHelpOverlay::asksForPin(prompt->overlayId())) return nullptr;
        h->logger.warning(QStringLiteral("security"), QStringLiteral("pin help: opened from %1").arg(prompt->overlayId()));
        return new PinHelpOverlay(*h, hub, prompt, parent);
    });

    // Time proposals: open the panel when a phone proposes (and close it when the proposal is gone, the panel does that itself).
    host.overlays().registerFactory(QString::fromLatin1(dialog_ids::kTimeConfirm), [h, hub](QWidget* parent) -> shell::Overlay* {
        auto* panel = new TimeConfirmPanel(hub->timeProposals(), &h->theme, [h](const common::CivilDateTime& t, bool withDate) {
            return clockStamp(t, h->config.config().clockFormat, withDate);
        }, parent);
        panel->onApplied = [h, panel](const common::Status& s) {
            const bool ackOnly = panel->ackOnly();
            if (!s.ok()) {
                // An ackOnly question that lapsed proposed no correction: the catalogue's «انتهت صلاحية اقتراح تصحيح الوقت» (2003) would name one that
                // never existed, so it says what happened to the question instead. Every other error is the catalogue's.
                if (ackOnly && s.error().code == "time.proposal_expired") {
                    h->toasts().post(lapsedQuestionToast(h, true));
                    return;
                }
                h->errors().show(s.error(), h->config.config().supportContact);
                return;
            }
            // R-0: «done» only when the reading after the answer has no warning; otherwise what is still wrong (nothing is said done that is not)
            shell::ToastSpec t;
            t.key = QStringLiteral("time.applied");
            t.durationMs = 5000;
            const time::TimeReading after = h->timeSource() ? h->timeSource()->read() : time::TimeReading{};
            t.title = (!h->timeSource() || after.warnings == 0) ? str(ackOnly ? Str::TimeAckApplied : Str::TimeApplied) : timeStillText(after.warnings);
            h->toasts().post(t);
        };
        // UX-D15: a proposal that ended before the answer closes the panel, and a toast says why (the panel went without a word before)
        panel->onLapsed = [h](bool ackOnly, bool expired) {
            if (expired) {
                h->toasts().post(lapsedQuestionToast(h, ackOnly));
                return;
            }
            shell::ToastSpec t;
            t.key = QStringLiteral("time.proposal_expired");
            t.title = str(Str::TimeProposalGone);
            t.durationMs = shell::ErrorPresenter::readingTimeMs(t.title, t.hint, t.footer);
            h->toasts().post(t);
        };
        return panel;
    });
    auto watchProposals = [h, hub] {
        TimeProposalBackend* b = hub->timeProposals();
        QObject::connect(b, &TimeProposalBackend::changed, hub, [h, b] {
            if (b->current() && !h->overlays().isOpen(QString::fromLatin1(dialog_ids::kTimeConfirm))) h->overlays().open(QString::fromLatin1(dialog_ids::kTimeConfirm));
        }, Qt::UniqueConnection);
        if (b->current()) h->overlays().open(QString::fromLatin1(dialog_ids::kTimeConfirm));
    };
    QObject::connect(hub, &SettingsHub::timeProposalBackendChanged, hub, watchProposals);

    // "Saved - undo": only for a change the operator made on the settings screen (origin Wall while the screen is open). Phone edits, an
    // import, an undo and the first-run onboarding save never raise it. It goes away with the screen: the undo needs the PIN gate that
    // is only open while the screen is.
    QObject::connect(&host.config, &config::ConfigStore::changed, hub, [h](const config::ConfigChange& change) {
        if (change.origin != config::Origin::Wall || !h->overlays().isOpen(QString::fromLatin1(shell::ids::kSettings))) return;
        shell::ToastSpec t;
        t.key = QStringLiteral("settings.undo");
        t.title = str(Str::UndoToast);
        t.hint = undoRowHint();   // UX-D22: the way by the keys, which the toast's button cannot give: the row that does the same, by its label and its tab
        t.durationMs = 15000;
        t.actionLabel = str(Str::UndoToastAction);
        t.action = [h] {
            if (h->overlays().isOpen(QString::fromLatin1(shell::ids::kSettings))) h->config.undo();
        };
        h->toasts().post(t);
    });
    QObject::connect(&host.overlays(), &shell::OverlayManager::closed, hub, [h](const QString& id) {
        if (id == QLatin1String(shell::ids::kSettings)) h->toasts().dismiss(QStringLiteral("settings.undo"));
    });
}

}  // namespace mithnah::app
