#include "integration/environment.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcessEnvironment>

#ifdef Q_OS_WIN
#include <windows.h>

#include <vector>
#endif

namespace mithnah::integration {

namespace {

bool isPluginFolder(const QString& name) {
    return name == QLatin1String("QT_PLUGIN_PATH") || name == QLatin1String("QT_QPA_PLATFORM_PLUGIN_PATH");
}

bool isUnwanted(const QString& name) {
    if (!name.startsWith(QLatin1String("QT_"))) return false;
    return isPluginFolder(name) || name.contains(QLatin1String("SCALE")) || name.contains(QLatin1String("SCALING")) ||
           name == QLatin1String("QT_QPA_PLATFORM") || name == QLatin1String("QT_QPA_FONTDIR") || name == QLatin1String("QT_STYLE_OVERRIDE") ||
           name == QLatin1String("QT_FONT_DPI") || name == QLatin1String("QT_DEVICE_PIXEL_RATIO");   // Qt 4/5.0 name of the scale, still read
}

}  // namespace

QString executableDir() {
#ifdef Q_OS_WIN
    std::vector<wchar_t> buf(MAX_PATH);
    for (;;) {
        const DWORD n = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
        if (n == 0) return QString();
        if (n < buf.size()) return QFileInfo(QString::fromWCharArray(buf.data(), static_cast<int>(n))).absolutePath();
        if (buf.size() >= 32768) return QString();   // the longest path Windows has
        buf.resize(buf.size() * 2);
    }
#else
    return QFileInfo(QFileInfo(QStringLiteral("/proc/self/exe")).symLinkTarget()).absolutePath();
#endif
}

Environment prepareEnvironment(const QString& appDir) {
    Environment e;
    e.appDir = appDir;
    e.installed = !appDir.isEmpty() && QFileInfo(appDir + QStringLiteral("/platforms")).isDir();
    const QStringList names = QProcessEnvironment::systemEnvironment().keys();
    for (const QString& raw : names) {
        const QString name = raw.toUpper();   // Windows variable names have no case
        if (!isUnwanted(name)) continue;
        const QByteArray key = raw.toLocal8Bit();
        if (!e.installed) {
            const QByteArray value = qgetenv(key.constData());
            if (isPluginFolder(name)) continue;
            if (name == QLatin1String("QT_QPA_PLATFORM") && (value == "offscreen" || value == "minimal")) continue;
        }
        qunsetenv(key.constData());
        e.removed << name;
    }
    e.removed.sort();
    restrictLibraryPaths(e);
    return e;
}

void restrictLibraryPaths(const Environment& environment) {
    if (environment.installed) QCoreApplication::setLibraryPaths({QDir(environment.appDir).canonicalPath()});
}

}  // namespace mithnah::integration
