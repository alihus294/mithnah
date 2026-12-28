#include "tracker/tracker_desk.h"

#include "tracker/strings_ar.h"
#include "tracker/tracker_overlay.h"

namespace mithnah::tracker {

namespace {
const QString kPrev = QStringLiteral("prev"), kNext = QStringLiteral("next"), kReset = QStringLiteral("reset"), kMode = QStringLiteral("mode"),
              kClose = QStringLiteral("close"), kPrayer = QStringLiteral("prayer:");
QString prayerId(Prayer p) { return kPrayer + QString::number(static_cast<int>(p)); }
}  // namespace

void wireTrackerDesk(shell::FeatureHost& host) {
    // the screen before the worshippers knows which prayers are offered today, the big words, the imams and whether «إعادة» was pressed once
    const auto screen = [&host] { return qobject_cast<TrackerOverlay*>(host.overlays().find(QString::fromLatin1(shell::ids::kTracker))); };
    shell::DeskSource source;
    source.now = [&host, screen] {
        shell::DeskNow now;
        const TrackerOverlay* o = screen();
        if (!o) return now;
        const TrackerSnapshot& s = host.state.tracker().snapshot();
        const bool tracking = !s.displayOnly;
        const QString imam = host.config.config().imamName;
        now.title = strings::prayerTitle(s);
        now.headline = tracking ? o->headline() : imam.isEmpty() ? QString() : strings::imamLine(imam);
        QVector<shell::DeskButton> prayers;
        for (const Prayer p : o->shownPresets()) prayers.append({prayerId(p), strings::presetLabel(p), s.prayer == p});
        QVector<shell::DeskButton> steps;
        if (tracking) steps << shell::DeskButton{kPrev, strings::prev()} << shell::DeskButton{kNext, strings::next()};
        QVector<shell::DeskButton> rest{{kMode, tracking ? strings::modeTrack() : strings::modeDisplay(), !tracking}};
        if (tracking) rest << shell::DeskButton{kReset, o->resetArmed() ? strings::resetArmed() : strings::reset()};
        if (o->imamRosterEmpty()) {
            now.note = strings::imamEmptyHint();
        } else {
            rest << shell::DeskButton{QString(), QString(), false, true};
            const QComboBox* names = o->imamCombo();
            for (int i = 0; i < names->count(); ++i) now.list << names->itemText(i);
            now.listIndex = names->currentIndex();
        }
        rest << shell::DeskButton{kClose, strings::close()};
        now.rows << prayers;
        if (!steps.isEmpty()) now.rows << steps;
        now.rows << rest;
        return now;
    };
    source.press = [&host, screen](const QString& id) {
        appstate::AppState& state = host.state;
        const TrackerSnapshot& s = state.tracker().snapshot();
        TrackerOverlay* o = screen();
        if (!o) return;
        if (id == kReset) {
            o->pressReset();
            return;
        }
        o->disarmReset();
        if (id == kPrev) state.trackerPrev();
        else if (id == kNext) state.trackerNext();
        else if (id == kMode) state.trackerSetDisplayOnly(!s.displayOnly);
        else if (id == kClose) state.trackerClose();
        else
            for (const Prayer p : o->shownPresets())
                if (id == prayerId(p) && s.prayer != p) {   // the one that is lit already would send the count back to the first rakah
                    state.trackerSelectPrayer(p);
                    break;
                }
    };
    source.choose = [screen](int index) {
        TrackerOverlay* o = screen();
        if (o && index >= 0 && index < o->imamCombo()->count()) o->saveImam(index == 0 ? QString() : o->imamCombo()->itemData(index).toString());
    };
    host.window.setDeskSource(QString::fromLatin1(shell::ids::kTracker), std::move(source));
    QObject::connect(&host.state, &appstate::AppState::changed, &host.window, [&host](int topic, qint64) {
        if (topic == static_cast<int>(appstate::Topic::Tracker)) host.window.refreshDesk();
    });
    QObject::connect(&host.config, &config::ConfigStore::changed, &host.window, [&host] { host.window.refreshDesk(); });
}

}  // namespace mithnah::tracker
