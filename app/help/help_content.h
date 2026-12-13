// The content of the help screen: ONE function turns the live key tables into rows. There is no hand-written key row anywhere (old defect:
// the help said the opposite of the slideshow handler). Sections, in order (ruling 107: the most used keys must be on the first screen, the real
// app registers ~40 rows of other screens' keys):
//   1. the global bindings of the KeyRouter (the F-keys);
//   2. the open overlays' keyMap(), the top one first (what the person can press NOW);
//   3. the sources the features registered while their screen is closed (FeatureHost::addHelpSource; HelpHub::addSource is the same for tests),
//      as COLLAPSED sections: the rows are kept in the data but the page draws one line per screen ("open it and press F1"), in the fixed
//      order of the screens people use (settings, library, slideshow, tracker, pairing, first-run), unknown ones after, in registration order;
//   4. help's own scroll keys;
// then the current settings of the mosque (read from the config, never copied) and the support contact.
#pragma once

#include <QObject>
#include <QString>
#include <QVector>

#include <functional>

#include "config/config_store.h"
#include "shell/feature_host.h"
#include "shell/key_map.h"
#include "shell/key_router.h"
#include "shell/overlay_manager.h"

namespace mithnah::help {

struct KeyRow {
    QString keys;         ///< «السهم الأيسر / السهم الأيمن» (the names KeyMap::keyNameAr gives; Return and Enter are one name)
    QString description;  ///< the binding's descriptionAr
    QString action;       ///< the binding's action id (tests and the "single source" check)
};

struct Section {
    QString title;
    QString overlayId;    ///< empty for the global section
    QVector<KeyRow> rows;
    bool collapsed = false;   ///< a screen that is closed: the page draws its title only (the rows stay for tests and for the screen's own F1)
};

struct InfoRow {
    QString label;
    QString value;
};

struct HelpContent {
    QVector<Section> sections;
    QVector<InfoRow> config;
    QString supportContact;  ///< empty: none registered
};

/// A key map a feature offers to help while its overlay is closed. `map` is called each time help opens (null: nothing to show).
struct KeySource {
    QString title;
    std::function<const shell::KeyMap*()> map;
};

class HelpHub : public QObject {
    Q_OBJECT
public:
    explicit HelpHub(QObject* parent = nullptr);
    void addSource(const KeySource& source) { sources_.push_back(source); }
    const QVector<KeySource>& sources() const { return sources_; }

private:
    QVector<KeySource> sources_;
};

/// Rows of one key map: bindings with the same action and description share a row ("Left / Right").
QVector<KeyRow> rowsOf(const QVector<shell::KeyBinding>& bindings);
/// The Arabic title of an overlay id.
QString overlayTitle(const QString& overlayId);
/// The name help shows for a key ("Return" is called Enter on the keyboards people have).
QString keyLabel(const shell::KeyBinding& binding);

/// `hostSources`: the tables the features registered with FeatureHost::addHelpSource (each feature registers its own keys; nothing else lists them
/// while their screen is closed).
HelpContent buildHelp(const shell::KeyRouter& router, shell::OverlayManager& overlays, const HelpHub& hub, const config::Config& config,
                      const std::vector<shell::FeatureHost::HelpKeySource>& hostSources = {}, common::UtcMs now = common::UtcMs{});

}  // namespace mithnah::help
