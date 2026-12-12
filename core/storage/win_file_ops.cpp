// FileOps on Windows 7 SP1 .. 11 (32-bit MinGW 8.1). Explicit W calls only; nothing newer than Windows 7.
//
// Why MoveFileExW(MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) and not ReplaceFileW:
//  - MoveFileExW is one NTFS rename, a single journaled metadata operation: after a power cut the target is the old or the new file.
//    MOVEFILE_WRITE_THROUGH is passed, but Microsoft documents its guarantee for the copy-and-delete move only; for a same-volume
//    rename we do NOT rely on it (phase 4-6 ruling 5). syncDir then tries FlushFileBuffers on a directory handle and ignores
//    failure: atomicity is required and holds; surviving a power cut right after a save is best effort. Accepted loss = the last
//    change, never the file.
//  - ReplaceFileW has no write-through flag, fails when the destination does not exist yet (the first save), and documents
//    partial-failure results (ERROR_UNABLE_TO_MOVE_REPLACEMENT / _2) in which the original has already been renamed to the backup
//    name and the main path can be left missing. It also merges the old file's attributes, ACL and streams, which we do not want.
//  - The last-good copy that ReplaceFileW's backup parameter would give is made by atomic_file.cpp itself, from bytes it has read
//    back and judged intact.
// FlushFileBuffers before the rename makes the temp file's data durable, so the renamed file is never empty or torn.
// Readers open with FILE_SHARE_DELETE so our own reads never block the rename; other processes (antivirus) that hold the file
// without it make MoveFileExW fail with ERROR_ACCESS_DENIED / ERROR_SHARING_VIOLATION, classified transient and retried.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "file_ops.h"

#include <QDir>

#include <string>

namespace mithnah::storage {

namespace {

std::wstring nativePath(const QString& path) { return QDir::toNativeSeparators(path).toStdWString(); }

common::Error osError(const char* what, const QString& path, DWORD err) {
    return common::Error{detail::classifyWin32Error(err), std::string(what) + " failed: GetLastError=" +
                                                              std::to_string(static_cast<unsigned long>(err)) +
                                                              " path=" + path.toStdString()};
}

class WinWritableFile final : public WritableFile {
public:
    WinWritableFile(HANDLE h, QString path) : h_(h), path_(std::move(path)) {}
    ~WinWritableFile() override {
        if (h_ != INVALID_HANDLE_VALUE) CloseHandle(h_);
    }

    common::Status write(const QByteArray& bytes) override {
        const char* p = bytes.constData();
        DWORD left = static_cast<DWORD>(bytes.size());
        while (left > 0) {
            DWORD written = 0;
            if (!WriteFile(h_, p, left, &written, nullptr)) return osError("WriteFile", path_, GetLastError());
            if (written == 0) return common::Status::failure(kErrIo, "WriteFile wrote 0 bytes: path=" + path_.toStdString());
            p += written;
            left -= written;
        }
        return {};
    }

    common::Status flush() override {
        if (!FlushFileBuffers(h_)) return osError("FlushFileBuffers", path_, GetLastError());
        return {};
    }

    common::Status close() override {
        HANDLE h = h_;
        h_ = INVALID_HANDLE_VALUE;
        if (!CloseHandle(h)) return osError("CloseHandle", path_, GetLastError());
        return {};
    }

private:
    HANDLE h_;
    QString path_;
};

class WinFileOps final : public FileOps {
public:
    common::Result<QByteArray> readAll(const QString& path) override {
        HANDLE h = CreateFileW(nativePath(path).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return osError("CreateFileW(read)", path, GetLastError());
        QByteArray out;
        char buf[16384];
        for (;;) {
            DWORD got = 0;
            if (!ReadFile(h, buf, static_cast<DWORD>(sizeof buf), &got, nullptr)) {
                const DWORD err = GetLastError();
                CloseHandle(h);
                return osError("ReadFile", path, err);
            }
            if (got == 0) break;
            out.append(buf, static_cast<int>(got));
        }
        CloseHandle(h);
        return out;
    }

    common::Result<std::unique_ptr<WritableFile>> createTruncate(const QString& path) override {
        HANDLE h = CreateFileW(nativePath(path).c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return osError("CreateFileW(write)", path, GetLastError());
        return std::unique_ptr<WritableFile>(new WinWritableFile(h, path));
    }

    common::Status replace(const QString& from, const QString& to) override {
        if (!MoveFileExW(nativePath(from).c_str(), nativePath(to).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            return osError("MoveFileExW", to, GetLastError());
        return {};
    }

    // Best effort (ruling 5): open the directory itself (FILE_FLAG_BACKUP_SEMANTICS is required to get a directory handle) and
    // flush it. Windows 7 and some file systems refuse either step (ERROR_ACCESS_DENIED, ERROR_INVALID_FUNCTION); that is ignored,
    // so a save never fails here. Unverified on real Windows until CI.
    common::Status syncDir(const QString& dir) override {
        HANDLE h = CreateFileW(nativePath(dir).c_str(), GENERIC_READ | GENERIC_WRITE,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                               FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        if (h == INVALID_HANDLE_VALUE) return {};
        (void)FlushFileBuffers(h);
        CloseHandle(h);
        return {};
    }

    common::Status remove(const QString& path) override {
        if (!DeleteFileW(nativePath(path).c_str())) return osError("DeleteFileW", path, GetLastError());
        return {};
    }

    bool exists(const QString& path) override {
        return GetFileAttributesW(nativePath(path).c_str()) != INVALID_FILE_ATTRIBUTES;
    }

    common::Result<QStringList> listFiles(const QString& dir) override { return detail::listFilesWithQt(dir); }

    void pause(int ms) override { Sleep(static_cast<DWORD>(ms)); }
};

}  // namespace

FileOps& platformFileOps() {
    static WinFileOps ops;
    return ops;
}

}  // namespace mithnah::storage
