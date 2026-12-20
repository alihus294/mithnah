// Registers the settings screen (F3 / the menu), the time-confirmation panel and the "saved - undo" toast. The hub with the backends is
// a child of the window (see hub.h) so the Phase 7 wiring can find and fill it.
#include <QDir>
#include <QPointer>
#include <QProcess>

#include "mithnah/version.h"
#include "settings/feature.h"
#include "settings/hub.h"
#include "settings/settings_overlay.h"
#include "settings/strings_ar.h"
#include "settings/time_confirm.h"
#include "text/arabic_digits.h"

namespace mithnah::app {

void registerFeature_settings(shell::FeatureHost& host) {
    using namespace mithnah::settings;
    auto* hub = new SettingsHub(&host.window);
    hub->services.appVersion = QString::fromLatin1(mithnah::versionString());
    hub->services.appRevision = QString::fromLatin1(mithnah::gitRevision());
    // The way to Windows' own date and time dialog (M-G5 Phase 3). control.exe is found through the system folder, and the dialog asks for the
    // administrator itself when the time is set; elsewhere (the Linux test builds) there is no such dialog.
    hub->services.openWindowsTime = [] {
#ifdef Q_OS_WIN
        return QProcess::startDetached(QStringLiteral("control.exe"), QStringList{QStringLiteral("timedate.cpl")});
#else
        return false;
#endif
    };

    shell::FeatureHost* h = &host;
    host.overlays().registerFactory(QString::fromLatin1(shell::ids::kSettings), [h, hub](QWidget* parent) -> shell::Overlay* {
        return new SettingsOverlay(*h, hub, parent);
    });

    host.addHelpSource({str(Str::Title), [] { return &SettingsOverlay::helpKeys(); }, QString::fromLatin1(shell::ids::kSettings)});

    // Time proposals: open the panel when a phone proposes (and close it when the proposal is gone, the panel does that itself).
    host.overlays().registerFactory(QString::fromLatin1(dialog_ids::kTimeConfirm), [h, hub](QWidget* parent) -> shell::Overlay* {
        auto* panel = new TimeConfirmPanel(hub->timeProposals(), &h->theme, [](const common::CivilDateTime& t) {
            auto two = [](int n) { return QStringLiteral("%1").arg(n, 2, 10, QLatin1Char('0')); };
            return text::ltrIsolate(text::toArabicIndic(QStringLiteral("%1/%2/%3 %4:%5").arg(t.date.y).arg(two(t.date.m)).arg(two(t.date.d)).arg(two(t.hour)).arg(two(t.minute))));
        }, parent);
        panel->onApplied = [h](const common::Status& s) {
            if (!s.ok()) {
                h->errors().show(s.error(), h->config.config().supportContact);
                return;
            }
            shell::ToastSpec t;
            t.key = QStringLiteral("time.applied");
            t.title = str(Str::TimeApplied);
            t.durationMs = 5000;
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
