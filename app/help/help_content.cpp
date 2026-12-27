#include "help/help_content.h"

#include "help/strings_ar.h"
#include "shell/overlay.h"

namespace mithnah::help {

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
    if (id == QLatin1String(ids::kPairing)) return str(Str::TitlePairing);
    if (id == QLatin1String(ids::kSlideshow)) return str(Str::TitleSlideshow);
    if (id == QLatin1String(ids::kOnboarding)) return str(Str::TitleOnboarding);
    if (id == QLatin1String(ids::kMenu)) return str(Str::TitleMenu);
    if (id == QLatin1String(ids::kQuit)) return str(Str::TitleQuit);
    if (id == QLatin1String("location-picker")) return str(Str::TitlePicker);
    if (id == QLatin1String("time-confirm")) return str(Str::TitleConfirm);
    return id;
}

HelpContent buildHelp(shell::OverlayManager& overlays, const config::Config& c) {
    HelpContent out;
    const QStringList ids = overlays.openIds();
    for (int i = ids.size() - 1; i >= 0; --i) {   // top first
        if (ids[i] == QLatin1String(shell::ids::kHelp)) continue;
        shell::Overlay* o = overlays.find(ids[i]);
        const shell::KeyMap* map = o ? o->keyMap() : nullptr;
        if (!map || map->isEmpty()) continue;
        out.sections.push_back({overlayTitle(ids[i]), ids[i], rowsOf(map->bindings())});
    }
    out.supportContact = c.supportContact;
    return out;
}

}  // namespace mithnah::help
