// Error classification shared by both platforms. Kept free of <windows.h> (Win32 codes are written as their documented values, see
// winerror.h) so the Windows mapping is compiled and tested on Linux too.
#include "file_ops.h"

#include <QDir>

#include <cerrno>

namespace mithnah::storage::detail {

const char* classifyWin32Error(unsigned long code) {
    switch (code) {
        case 2:     // ERROR_FILE_NOT_FOUND
        case 3:     // ERROR_PATH_NOT_FOUND
            return kErrNotFound;
        case 5:     // ERROR_ACCESS_DENIED: on a file we own this is almost always an antivirus/indexer handle or a pending delete
        case 32:    // ERROR_SHARING_VIOLATION
        case 33:    // ERROR_LOCK_VIOLATION
        case 303:   // ERROR_DELETE_PENDING
        case 1224:  // ERROR_USER_MAPPED_FILE
            return kErrTransient;
        case 39:    // ERROR_HANDLE_DISK_FULL
        case 112:   // ERROR_DISK_FULL
            return kErrNoSpace;
        default:
            // Includes resource errors a weak PC can hit (8 NOT_ENOUGH_MEMORY, 1450 NO_SYSTEM_RESOURCES, 4 TOO_MANY_OPEN_FILES,
            // 170 BUSY, 21 NOT_READY). Ruling 4: on a read of a main file these never mean "use last-good and save over main";
            // atomic_file.cpp refuses writes until main reads again.
            return kErrIo;
    }
}

const char* classifyErrno(int err) {
    switch (err) {
        case ENOENT:
        case ENOTDIR:
            return kErrNotFound;
        case EINTR:
        case EAGAIN:
        case EBUSY:
#ifdef ETXTBSY
        case ETXTBSY:
#endif
            return kErrTransient;
        case ENOSPC:
#ifdef EDQUOT
        case EDQUOT:
#endif
            return kErrNoSpace;
        default:
            return kErrIo;
    }
}

common::Result<QStringList> listFilesWithQt(const QString& dir) {
    const QDir d(dir);
    if (!d.exists()) return common::Error{kErrNotFound, "no such directory: " + dir.toStdString()};
    QStringList names;
    // QDir::System is needed for files with Windows' system attribute; on Unix it also lists pipes and devices.
    for (const QFileInfo& f : d.entryInfoList(QDir::Files | QDir::Hidden | QDir::System, QDir::Name)) {
        if (f.isFile() && !f.isSymLink()) names << f.fileName();
    }
    return names;
}

}  // namespace mithnah::storage::detail
