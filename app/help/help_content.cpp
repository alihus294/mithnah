#include "help/help_content.h"

#include <algorithm>
#include <vector>

#include "help/strings_ar.h"
#include "settings/settings_model.h"
#include "shell/overlay.h"
#include "shell/place_text.h"
#include "text/arabic_digits.h"

namespace mithnah::help {

HelpHub::HelpHub(QObject* parent) : QObject(parent) { setObjectName(QStringLiteral("helpHub")); }

QString keyLabel(const shell::KeyBinding& b) {
    return shell::KeyMap::keyNameAr(b);   // Arabic names, the Latin cap in brackets only where it is printed (ruling 154)
}

QVector<KeyRow> rowsOf(const QVector<shell::KeyBinding>& bindings) {
    QVector<KeyRow> rows;
    for (const shell::KeyBinding& b : bindings) {
        bool merged = false;
        for (KeyRow& r : rows) {
            if (r.action == b.action && r.description == b.descriptionAr) {
                const QString k = keyLabel(b);
                if (!r.keys.split(QStringLiteral(" / ")).contains(k)) r.keys += QStringLiteral(" / ") + k;
                merged = true;
                break;
            }
        }
        if (!merged) rows.push_back({keyLabel(b), b.descriptionAr, b.action});
    }
    return rows;
}

QString overlayTitle(const QString& id) {
    namespace ids = shell::ids;
    if (id == QLatin1String(ids::kSettings) || id.startsWith(QLatin1String("settings."))) return str(Str::TitleSettings);
    if (id == QLatin1String(ids::kLibrary)) return str(Str::TitleLibrary);
    if (id == QLatin1String(ids::kFavourites)) return str(Str::TitleFavourites);
    if (id == QLatin1String(ids::kTracker)) return str(Str::TitleTracker);
    if (id == QLatin1String(ids::kHelp)) return str(Str::SectionHelp);
    if (id == QLatin1String(ids::kPairing)) return str(Str::TitlePairing);
    if (id == QLatin1String(ids::kSlideshow)) return str(Str::TitleSlideshow);
    if (id == QLatin1String(ids::kOnboarding)) return str(Str::TitleOnboarding);
    if (id == QLatin1String(ids::kMenu)) return str(Str::TitleMenu);
    if (id == QLatin1String(ids::kQuit)) return str(Str::TitleQuit);
    if (id == QLatin1String("location-picker")) return str(Str::TitlePicker);
    if (id == QLatin1String("time-confirm")) return str(Str::TitleConfirm);
    return id;
}

namespace {

QString sourceLabel(const config::Config& c) {
    if (!c.locationSource) return str(Str::SrcUnknown);
    const QString s = *c.locationSource;
    if (s == QLatin1String("gps")) return str(Str::SrcGps);
    if (s == QLatin1String("phone-gps")) return str(Str::SrcPhoneGps);
    if (s == QLatin1String("manual")) return str(Str::SrcManual);
    if (s == QLatin1String("timezone")) return str(Str::SrcTimezone);
    if (s == QLatin1String("city")) return str(Str::SrcCity);
    if (s == QLatin1String("phone")) return str(Str::SrcPhone);
    if (s == QLatin1String("import")) return str(Str::SrcImport);
    return str(Str::SrcUnknown);
}

QString accuracyLabel(int meters) {
    const QString m = text::ltrIsolate(text::toArabicIndic(QString::number(meters)));
    const Str grade = meters <= 50 ? Str::AccExcellent : meters <= 200 ? Str::AccGood : meters <= 1000 ? Str::AccFair : Str::AccWeak;
    return str(grade) + QStringLiteral(" (") + m + QStringLiteral(" م)");
}

QString calendarLabel(const QString& id) {
    if (id == QLatin1String("jafari")) return str(Str::CalJafari);
    if (id == QLatin1String("umm-al-qura")) return str(Str::CalUmmAlQura);
    if (id == QLatin1String("islamic-civil")) return str(Str::CalCivil);
    return id;
}

}  // namespace

HelpContent buildHelp(const shell::KeyRouter& router, shell::OverlayManager& overlays, const HelpHub& hub, const config::Config& c,
                      const std::vector<shell::FeatureHost::HelpKeySource>& hostSources, common::UtcMs now) {
    HelpContent out;
    // 1. the F-keys: the most used keys come first, whatever else is registered (ruling 107)
    out.sections.push_back({str(Str::SectionGlobal), QString(), rowsOf(router.globalBindings()), false});
    // 2. open overlays, top first
    QStringList ids = overlays.openIds();
    QStringList order;
    for (int i = ids.size() - 1; i >= 0; --i)
        if (ids[i] != QLatin1String(shell::ids::kHelp)) order << ids[i];
    for (const QString& id : order) {
        shell::Overlay* o = overlays.find(id);
        const shell::KeyMap* map = o ? o->keyMap() : nullptr;
        if (!map || map->isEmpty()) continue;
        out.sections.push_back({overlayTitle(id), id, rowsOf(map->bindings()), false});
    }
    // 3. the closed screens, collapsed, in the order people use them
    struct Closed {
        int rank;
        Section section;
    };
    std::vector<Closed> closed;
    auto rankOf = [](const QString& overlayId) {
        namespace ids = shell::ids;
        const QString order[] = {QString::fromLatin1(ids::kSettings), QString::fromLatin1(ids::kLibrary), QString::fromLatin1(ids::kFavourites),
                                 QString::fromLatin1(ids::kSlideshow), QString::fromLatin1(ids::kTracker), QString::fromLatin1(ids::kPairing),
                                 QString::fromLatin1(ids::kOnboarding), QStringLiteral("location-picker")};
        for (int i = 0; i < 8; ++i)
            if (overlayId == order[i]) return i;
        return 100;   // not a known screen (tests register none): after the known ones
    };
    for (const KeySource& s : hub.sources()) {
        const shell::KeyMap* map = s.map ? s.map() : nullptr;
        if (!map || map->isEmpty()) continue;
        closed.push_back({101, {s.title, QString(), rowsOf(map->bindings()), true}});
    }
    for (const shell::FeatureHost::HelpKeySource& s : hostSources) {
        if (!s.overlayId.isEmpty() && overlays.isOpen(s.overlayId)) continue;   // the open screen already shows its live table above
        const shell::KeyMap* map = s.map ? s.map() : nullptr;
        if (!map || map->isEmpty()) continue;
        closed.push_back({rankOf(s.overlayId), {s.title, QString(), rowsOf(map->bindings()), true}});
    }
    std::stable_sort(closed.begin(), closed.end(), [](const Closed& a, const Closed& b) { return a.rank < b.rank; });
    for (const Closed& c : closed) out.sections.push_back(c.section);
    // 4. help's own scroll keys last: the page explains itself after what people came for
    if (shell::Overlay* h = overlays.find(QString::fromLatin1(shell::ids::kHelp))) {
        if (const shell::KeyMap* map = h->keyMap())
            out.sections.push_back({str(Str::SectionHelp), QString::fromLatin1(shell::ids::kHelp), rowsOf(map->bindings()), false});
    }

    Q_UNUSED(now);   // (the zone line that used it is gone: ruling 204)
    // the mosque's settings, read now
    auto add = [&](Str label, const QString& value) { out.config.push_back({str(label), value.isEmpty() ? str(Str::CfgNone) : value}); };
    // typed names: a telephone number in one keeps its typed order (ruling 629); the value is otherwise unchanged
    add(Str::CfgMosque, text::keepPhoneNumbers(c.mosqueName));
    add(Str::CfgImam, text::keepPhoneNumbers(c.imamName));
    add(Str::CfgMethod, settings::methodNameAr(c.method));
    add(Str::CfgPlace, text::keepPhoneNumbers(c.location.name));   // the place's name only: no coordinates, no zone line (ruling 204)
    add(Str::CfgSource, sourceLabel(c));
    if (c.locationAccuracyMeters) add(Str::CfgAccuracy, accuracyLabel(*c.locationAccuracyMeters));
    add(Str::CfgCalendar, calendarLabel(c.calendar));
    add(Str::CfgHijri, !c.hijriCorrection ? str(Str::HijriNone) : (c.hijriCorrection->deltaDays > 0 ? str(Str::HijriLater) : str(Str::HijriEarlier)));
    add(Str::CfgClock, c.clockFormat == QLatin1String("24") ? str(Str::Clock24) : str(Str::Clock12));
    out.supportContact = c.supportContact;
    return out;
}

}  // namespace mithnah::help
