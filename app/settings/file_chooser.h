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

/// Ruling 171: only removable and fixed LOCAL drives are listed; a network drive (a dead share can stall a call for half a minute) and a
/// disc drive are skipped, and a drive is asked whether it has a medium only after its type says it is local (never a network drive). `win32DriveType` is GetDriveTypeW's result
/// (DRIVE_REMOVABLE 2 and DRIVE_FIXED 3 are local; 0 unknown, 1 no root, 4 remote, 5 cd-rom, 6 ram disk are not).
bool isLocalDriveType(unsigned win32DriveType);
/// The same for a file system type name where the volume list has one (Linux, for the development builds): nfs, cifs, smb, sshfs ... are network.
bool isNetworkFileSystem(const QString& fsType);

/// The default roots: every local removable or fixed drive (drive letters on Windows), then `extra` (the data folder). No thread is needed:
/// nothing here waits for a drive that does not answer.
QStringList defaultFileRoots(const QStringList& extra = QStringList());

/// Opens the chooser. `onPicked` gets the absolute path of the chosen file, or of the folder (PickFolder: "save in this folder").
/// Esc / cancel call nothing. Returns the dialog (owned by the overlay manager).
ListDialog* openFileChooser(shell::OverlayManager* overlays, theme::ThemeController* theme, const FileRequest& request,
                            std::function<void(const QString& path)> onPicked);

}  // namespace mithnah::settings
