// The one in-app chooser of files and folders (logo, import, export, diagnostics). No native file dialog: it is a second top-level
// window that the key router and an offscreen grab of the main window never see, and a kiosk has no taskbar to find it by. It is a
// ListDialog over QDir: the storage devices first (a USB stick shows up as a drive), then folders and the files with the wanted extension.
#pragma once

#include <QString>
#include <QStringList>

#include <functional>

#include "settings/dialogs.h"
#include "shell/overlay_manager.h"
#include "theme/theme_controller.h"

namespace mithnah::settings {

struct FileRequest {
    enum class Mode { OpenFile, PickFolder };
    Mode mode = Mode::OpenFile;
    QString title;
    QStringList extensions;  ///< lower case, no dot ("json", "png"); OpenFile only
    QStringList roots;       ///< where to start: drives and folders; empty -> the chooser says nothing was found
};

/// The default roots: every mounted volume (drive letters on Windows), then `extra` (the data folder).
QStringList defaultFileRoots(const QStringList& extra = QStringList());

/// Opens the chooser. `onPicked` gets the absolute path of the chosen file, or of the folder (PickFolder: "save in this folder").
/// Esc / cancel call nothing. Returns the dialog (owned by the overlay manager).
ListDialog* openFileChooser(shell::OverlayManager* overlays, theme::ThemeController* theme, const FileRequest& request,
                            std::function<void(const QString& path)> onPicked);

}  // namespace mithnah::settings
