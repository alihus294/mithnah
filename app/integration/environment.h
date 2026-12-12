// Ruling 2 (PHASE7-RULINGS-1): the installed app loads Qt plugins from its own folder only and ignores what other programs put into the
// environment. Another Qt program's QT_PLUGIN_PATH would otherwise make the wall load a foreign, possibly incompatible, qwindows.dll, and a
// QT_SCALE_FACTOR or QT_FONT_DPI would change its layout.
//
// Two situations, told apart by "is there a `platforms` folder next to the exe?" (tools/ci/stage.ps1 puts the plugins directly into app\:
// app\platforms, app\styles):
//   installed    every variable of the list is unset; the library paths are the exe's folder and nothing else. `-platform offscreen` on the
//                command line still works.
//   build tree   the app has no plugins of its own (ctest runs build/app/mithnah): the two plugin folder variables and Qt's default paths
//                stay, and QT_QPA_PLATFORM stays when it is "offscreen" or "minimal" (the test hook). Everything else is unset.
#pragma once

#include <QString>
#include <QStringList>

namespace mithnah::integration {

struct Environment {
    QString appDir;          ///< the folder of the running exe (also when it runs from app.old\)
    bool installed = false;  ///< Qt plugins are shipped next to the exe
    QStringList removed;     ///< the variables that were set and are gone now (names only), for the log
};

/// The folder of the running exe, usable before QCoreApplication exists.
QString executableDir();
/// Call once, BEFORE QApplication and before anything reads the variables: cleans the environment and, when installed, sets the library
/// paths, so that the platform plugin itself (loaded inside the QApplication constructor) already comes from the app's folder.
Environment prepareEnvironment(const QString& appDir = executableDir());
/// Call right after the QApplication constructor, which adds paths of its own.
void restrictLibraryPaths(const Environment& environment);

}  // namespace mithnah::integration
