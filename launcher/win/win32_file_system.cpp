#include "launcher/win/win32_file_system.h"

#include <vector>

#include "launcher/core/formats.h"
#include "launcher/core/sha512.h"
#include "launcher/win/util.h"

namespace mithnah::launcher::win {

namespace {

constexpr DWORD kChunk = 256 * 1024;
constexpr unsigned long long kMaxReadFile = 16ull * 1024 * 1024;

common::Status osError(const char* what, const std::string& path, DWORD code) {
    return common::Status::failure(kErrIo, std::string(what) + " " + path + " win32=" + std::to_string(code));
}

bool transient(DWORD e) {
    return e == ERROR_SHARING_VIOLATION || e == ERROR_ACCESS_DENIED || e == ERROR_LOCK_VIOLATION || e == ERROR_DIR_NOT_EMPTY;
}

class Handle {
public:
    explicit Handle(HANDLE h) : h_(h) {}
    ~Handle() {
        if (h_ != INVALID_HANDLE_VALUE) CloseHandle(h_);
    }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    HANDLE get() const { return h_; }
    bool ok() const { return h_ != INVALID_HANDLE_VALUE; }

private:
    HANDLE h_;
};

HANDLE openRead(const std::wstring& p) {
    return CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN,
                       nullptr);
}

// Copies src to dst (created or truncated) and flushes dst. Returns the Win32 error, 0 on success.
DWORD copyAndFlush(const std::wstring& src, const std::wstring& dst) {
    Handle in(openRead(src));
    if (!in.ok()) return GetLastError();
    SetFileAttributesW(dst.c_str(), FILE_ATTRIBUTE_NORMAL);
    Handle out(CreateFileW(dst.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!out.ok()) return GetLastError();
    std::vector<char> buf(kChunk);
    for (;;) {
        DWORD got = 0;
        if (!ReadFile(in.get(), buf.data(), kChunk, &got, nullptr)) return GetLastError();
        if (got == 0) break;
        DWORD put = 0;
        if (!WriteFile(out.get(), buf.data(), got, &put, nullptr) || put != got) return GetLastError() ? GetLastError() : ERROR_WRITE_FAULT;
    }
    if (!FlushFileBuffers(out.get())) return GetLastError();
    return 0;
}

DWORD writeAndFlush(const std::wstring& dst, const std::string& data) {
    SetFileAttributesW(dst.c_str(), FILE_ATTRIBUTE_NORMAL);
    Handle out(CreateFileW(dst.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!out.ok()) return GetLastError();
    DWORD put = 0;
    if (!data.empty() && (!WriteFile(out.get(), data.data(), static_cast<DWORD>(data.size()), &put, nullptr) || put != data.size()))
        return GetLastError() ? GetLastError() : ERROR_WRITE_FAULT;
    if (!FlushFileBuffers(out.get())) return GetLastError();
    return 0;
}

DWORD removeRecursive(const std::wstring& path) {
    const DWORD attrs = GetFileAttributesW(path.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        const DWORD e = GetLastError();
        return (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) ? 0 : e;
    }
    if (attrs & FILE_ATTRIBUTE_READONLY) SetFileAttributesW(path.c_str(), attrs & ~FILE_ATTRIBUTE_READONLY);
    if (!(attrs & FILE_ATTRIBUTE_DIRECTORY)) return DeleteFileW(path.c_str()) ? 0 : GetLastError();
    if (!(attrs & FILE_ATTRIBUTE_REPARSE_POINT)) {  // never descend into a junction: remove the link itself only
        WIN32_FIND_DATAW fd;
        HANDLE f = FindFirstFileW((path + L"\\*").c_str(), &fd);
        if (f != INVALID_HANDLE_VALUE) {
            DWORD first = 0;
            do {
                const std::wstring name = fd.cFileName;
                if (name == L"." || name == L"..") continue;
                const DWORD e = removeRecursive(path + L"\\" + name);
                if (e && !first) first = e;
            } while (FindNextFileW(f, &fd));
            FindClose(f);
            if (first) return first;
        }
    }
    return RemoveDirectoryW(path.c_str()) ? 0 : GetLastError();
}

void listRecursive(const std::wstring& dir, const std::wstring& rel, bool recursive, std::vector<std::string>* out, DWORD* error) {
    WIN32_FIND_DATAW fd;
    HANDLE f = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (f == INVALID_HANDLE_VALUE) {
        *error = GetLastError();
        return;
    }
    do {
        const std::wstring name = fd.cFileName;
        if (name == L"." || name == L"..") continue;
        const std::wstring childRel = rel.empty() ? name : rel + L"\\" + name;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (recursive && !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
                listRecursive(dir + L"\\" + name, childRel, true, out, error);
        } else {
            out->push_back(fromWin(childRel));
        }
    } while (FindNextFileW(f, &fd));
    FindClose(f);
}

}  // namespace

bool Win32FileSystem::exists(const std::string& path) { return GetFileAttributesW(toWin(path).c_str()) != INVALID_FILE_ATTRIBUTES; }

bool Win32FileSystem::isDirectory(const std::string& path) {
    const DWORD a = GetFileAttributesW(toWin(path).c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

common::Result<std::vector<std::string>> Win32FileSystem::listFiles(const std::string& dir, bool recursive) {
    std::vector<std::string> out;
    DWORD error = 0;
    listRecursive(toWin(dir), std::wstring(), recursive, &out, &error);
    if (error && error != ERROR_FILE_NOT_FOUND) return osError("list", dir, error).error();
    return out;
}

common::Result<std::string> Win32FileSystem::readFile(const std::string& path) {
    Handle in(openRead(toWin(path)));
    if (!in.ok()) return osError("open", path, GetLastError()).error();
    LARGE_INTEGER size;
    if (!GetFileSizeEx(in.get(), &size) || static_cast<unsigned long long>(size.QuadPart) > kMaxReadFile)
        return common::Error{kErrIo, "too large or unsized: " + path};
    std::string data(static_cast<std::size_t>(size.QuadPart), '\0');
    DWORD got = 0;
    if (!data.empty() && (!ReadFile(in.get(), &data[0], static_cast<DWORD>(data.size()), &got, nullptr) || got != data.size()))
        return osError("read", path, GetLastError()).error();
    return data;
}

common::Result<std::string> Win32FileSystem::sha512File(const std::string& path, unsigned long long* size) {
    Handle in(openRead(toWin(path)));
    if (!in.ok()) return osError("open", path, GetLastError()).error();
    Sha512 h;
    std::vector<char> buf(kChunk);
    unsigned long long total = 0;
    for (;;) {
        DWORD got = 0;
        if (!ReadFile(in.get(), buf.data(), kChunk, &got, nullptr)) return osError("read", path, GetLastError()).error();
        if (got == 0) break;
        h.update(buf.data(), got);
        total += got;
    }
    *size = total;
    return h.finishHex();
}

common::Result<std::uint64_t> Win32FileSystem::freeBytes(const std::string& path) {
    ULARGE_INTEGER available;  // for this user: a disk quota counts
    if (!GetDiskFreeSpaceExW(toWin(path).c_str(), &available, nullptr, nullptr)) return osError("free space", path, GetLastError()).error();
    return static_cast<std::uint64_t>(available.QuadPart);
}

common::Status Win32FileSystem::makeDirectories(const std::string& path) {
    const std::wstring w = toWin(path);
    for (std::size_t i = 1; i <= w.size(); ++i) {
        if (i != w.size() && w[i] != L'\\') continue;
        const std::wstring part = w.substr(0, i);
        if (part.size() == 2 && part[1] == L':') continue;  // "C:"
        if (CreateDirectoryW(part.c_str(), nullptr)) continue;
        const DWORD e = GetLastError();
        if (e == ERROR_ALREADY_EXISTS || e == ERROR_ACCESS_DENIED) {
            if (GetFileAttributesW(part.c_str()) & FILE_ATTRIBUTE_DIRECTORY) continue;
        }
        if (GetFileAttributesW(part.c_str()) == INVALID_FILE_ATTRIBUTES) return osError("mkdir", path, e);
    }
    return isDirectory(path) ? common::Status::success() : osError("mkdir", path, ERROR_PATH_NOT_FOUND);
}

common::Status Win32FileSystem::removeTree(const std::string& path) {
    DWORD e = 0;
    for (int attempt = 0; attempt <= retries; ++attempt) {
        e = removeRecursive(toWin(path));
        if (e == 0 || !transient(e)) break;
        Sleep(retryDelayMs);
    }
    return e ? osError("remove", path, e) : common::Status::success();
}

common::Status Win32FileSystem::rename(const std::string& from, const std::string& to) {
    DWORD e = 0;
    for (int attempt = 0; attempt <= retries; ++attempt) {
        if (MoveFileExW(toWin(from).c_str(), toWin(to).c_str(), MOVEFILE_WRITE_THROUGH)) return common::Status::success();
        e = GetLastError();
        if (!transient(e)) break;
        Sleep(retryDelayMs);
    }
    return osError("rename", from + " -> " + to, e);
}

common::Status Win32FileSystem::copyFile(const std::string& from, const std::string& to) {
    DWORD e = 0;
    for (int attempt = 0; attempt <= retries; ++attempt) {
        e = copyAndFlush(toWin(from), toWin(to));
        if (e == 0 || !transient(e)) break;
        Sleep(retryDelayMs);
    }
    return e ? osError("copy", from + " -> " + to, e) : common::Status::success();
}

common::Status Win32FileSystem::copyFileReplace(const std::string& from, const std::string& to) {
    const std::string tmp = to + ".launcher-tmp";
    if (common::Status s = copyFile(from, tmp); !s) return s;
    DWORD e = 0;
    for (int attempt = 0; attempt <= retries; ++attempt) {
        if (MoveFileExW(toWin(tmp).c_str(), toWin(to).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            return common::Status::success();
        e = GetLastError();
        if (!transient(e)) break;
        Sleep(retryDelayMs);
    }
    DeleteFileW(toWin(tmp).c_str());
    return osError("replace", to, e);
}

common::Status Win32FileSystem::writeFileAtomic(const std::string& path, const std::string& data) {
    const std::wstring tmp = toWin(path + ".launcher-tmp");
    DWORD e = writeAndFlush(tmp, data);
    if (e) return osError("write", path, e);
    for (int attempt = 0; attempt <= retries; ++attempt) {
        if (MoveFileExW(tmp.c_str(), toWin(path).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            return common::Status::success();
        e = GetLastError();
        if (!transient(e)) break;
        Sleep(retryDelayMs);
    }
    DeleteFileW(tmp.c_str());
    return osError("replace", path, e);
}

}  // namespace mithnah::launcher::win
