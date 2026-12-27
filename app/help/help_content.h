// The content of the help screen: the live keys of whatever screen is open under it, and the support contact. The task lines of the page are fixed
// sentences (strings_ar.h). No key row is written by hand: the rows come from the open overlays' keyMap(), the top one first (old defect: the help
// said the opposite of the slideshow handler).
#pragma once

#include <QString>
#include <QVector>

#include "config/config_store.h"
#include "shell/key_map.h"
#include "shell/overlay_manager.h"

namespace mithnah::help {

struct KeyRow {
    QString keys;         ///< «السهم الأيسر / السهم الأيمن» (the names KeyMap::keyNameAr gives; Return and Enter are one name)
    QString description;  ///< the binding's descriptionAr
    QString action;       ///< the binding's action id (tests and the "single source" check)
};

struct Section {
    QString title;
    QString overlayId;
    QVector<KeyRow> rows;
};

struct HelpContent {
    QVector<Section> sections;  ///< the open screens only
    QString supportContact;     ///< empty: none registered
};

/// Rows of one key map: bindings with the same action and description share a row ("Left / Right").
QVector<KeyRow> rowsOf(const QVector<shell::KeyBinding>& bindings);
/// The Arabic title of an overlay id.
QString overlayTitle(const QString& overlayId);
/// The name help shows for a key ("Return" is called Enter on the keyboards people have).
QString keyLabel(const shell::KeyBinding& binding);

HelpContent buildHelp(shell::OverlayManager& overlays, const config::Config& config);

}  // namespace mithnah::help
