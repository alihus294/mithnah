// FileOps on POSIX (Linux CI and developer machines): open/write/fsync/close, rename(2), fsync of the directory.
// Every file this module creates is 0600 (phase 4-6 ruling 10): main files are written through a temp file that is renamed, so the
// temp's mode is the file's mode; last-good copies and corrupt-aside copies are created here too. fchmod after open also narrows a
// leftover temp or aside file that already existed with a wider mode (O_CREAT's mode applies only when the file is created).
#include "file_ops.h"

#include <QFile>

#include <cerrno>
#include <cstring>
#include <ctime>
#include <string>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace mithnah::storage {

namespace {

common::Error osError(const char* what, const QString& path, int err) {
    return common::Error{detail::classifyErrno(err),
                         std::string(what) + " failed: errno=" + std::to_string(err) + " (" + std::strerror(err) +
                             ") path=" + path.toStdString()};
}

QByteArray nativePath(const QString& path) { return QFile::encodeName(path); }

class PosixWritableFile final : public WritableFile {
public:
    PosixWritableFile(int fd, QString path) : fd_(fd), path_(std::move(path)) {}
    ~PosixWritableFile() override {
        if (fd_ >= 0) ::close(fd_);
    }

    common::Status write(const QByteArray& bytes) override {
        const char* p = bytes.constData();
        size_t left = static_cast<size_t>(bytes.size());
        while (left > 0) {
            const ssize_t n = ::write(fd_, p, left);
            if (n < 0) {
                if (errno == EINTR) continue;
                return osError("write", path_, errno);
            }
            p += n;
            left -= static_cast<size_t>(n);
        }
        return {};
    }

    common::Status flush() override {
        while (::fsync(fd_) != 0) {
            if (errno != EINTR) return osError("fsync", path_, errno);
        }
        return {};
    }

    common::Status close() override {
        const int fd = fd_;
        fd_ = -1;
        // close(2) must not be retried on EINTR (the descriptor is already released on Linux).
        if (::close(fd) != 0 && errno != EINTR) return osError("close", path_, errno);
        return {};
    }

private:
    int fd_;
    QString path_;
};

class PosixFileOps final : public FileOps {
public:
    common::Result<QByteArray> readAll(const QString& path) override {
        int fd;
        do {
            fd = ::open(nativePath(path).constData(), O_RDONLY | O_CLOEXEC);
        } while (fd < 0 && errno == EINTR);
        if (fd < 0) return osError("open", path, errno);
        QByteArray out;
        char buf[16384];
        for (;;) {
            const ssize_t n = ::read(fd, buf, sizeof buf);
            if (n < 0) {
                if (errno == EINTR) continue;
                const int err = errno;
                ::close(fd);
                return osError("read", path, err);
            }
            if (n == 0) break;
            out.append(buf, static_cast<int>(n));
        }
        ::close(fd);
        return out;
    }

    common::Result<std::unique_ptr<WritableFile>> createTruncate(const QString& path) override {
        int fd;
        do {
            fd = ::open(nativePath(path).constData(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
        } while (fd < 0 && errno == EINTR);
        if (fd < 0) return osError("open-for-write", path, errno);
        if (::fchmod(fd, S_IRUSR | S_IWUSR) != 0) {
            const int err = errno;
            ::close(fd);
            return osError("fchmod", path, err);
        }
        return std::unique_ptr<WritableFile>(new PosixWritableFile(fd, path));
    }

    common::Status replace(const QString& from, const QString& to) override {
        if (::rename(nativePath(from).constData(), nativePath(to).constData()) != 0) return osError("rename", to, errno);
        return {};
    }

    common::Status syncDir(const QString& dir) override {
        int fd;
        do {
            fd = ::open(nativePath(dir).constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        } while (fd < 0 && errno == EINTR);
        if (fd < 0) return osError("open-dir", dir, errno);
        int rc;
        do {
            rc = ::fsync(fd);
        } while (rc != 0 && errno == EINTR);
        const int err = errno;
        ::close(fd);
        if (rc != 0) return osError("fsync-dir", dir, err);
        return {};
    }

    common::Status remove(const QString& path) override {
        if (::unlink(nativePath(path).constData()) != 0) return osError("unlink", path, errno);
        return {};
    }

    bool exists(const QString& path) override {
        struct stat st;
        return ::stat(nativePath(path).constData(), &st) == 0;
    }

    common::Result<QStringList> listFiles(const QString& dir) override { return detail::listFilesWithQt(dir); }

    void pause(int ms) override {
        struct timespec ts;
        ts.tv_sec = ms / 1000;
        ts.tv_nsec = static_cast<long>(ms % 1000) * 1000000L;
        while (::nanosleep(&ts, &ts) != 0 && errno == EINTR) {
        }
    }
};

}  // namespace

FileOps& platformFileOps() {
    static PosixFileOps ops;
    return ops;
}

}  // namespace mithnah::storage
