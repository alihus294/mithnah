#include "memory_file_ops.h"

#include <QSet>

#include <algorithm>
#include <string>

namespace mithnah::storage {

class MemoryWritableFile final : public WritableFile {
public:
    MemoryWritableFile(MemoryFileOps* fs, int inode, QString path) : fs_(fs), inode_(inode), path_(std::move(path)) {}

    common::Status write(const QByteArray& bytes) override {
        const bool willCut = fs_->failAfter_ >= 0 && fs_->steps_ >= fs_->failAfter_ && !fs_->cut_;
        if (willCut && fs_->partialWrite_ > 0) {
            fs_->inodes_[inode_].volatileBytes.append(bytes.left(fs_->partialWrite_));
        }
        common::Status s = fs_->enter(MemoryFileOps::Op::Write, path_);
        if (!s) return s;
        fs_->inodes_[inode_].volatileBytes.append(bytes);
        return {};
    }

    common::Status flush() override {
        common::Status s = fs_->enter(MemoryFileOps::Op::Flush, path_);
        if (!s) return s;
        MemoryFileOps::Inode& n = fs_->inodes_[inode_];
        n.durableBytes = n.volatileBytes;
        return {};
    }

    common::Status close() override { return fs_->enter(MemoryFileOps::Op::Close, path_); }

private:
    MemoryFileOps* fs_;
    int inode_;
    QString path_;
};

MemoryFileOps::MemoryFileOps() = default;
MemoryFileOps::~MemoryFileOps() = default;

QString MemoryFileOps::parentOf(const QString& path) {
    const int slash = path.lastIndexOf(QLatin1Char('/'));
    return slash < 0 ? QString() : path.left(slash);
}

common::Status MemoryFileOps::enter(Op op, const QString& path) {
    if (cut_) return common::Status::failure(kErrIo, "power cut (simulated): path=" + path.toStdString());
    if (failAfter_ >= 0 && steps_ >= failAfter_) {
        cut_ = true;
        return common::Status::failure(kErrIo, "power cut (simulated): path=" + path.toStdString());
    }
    ++steps_;
    log_.append(op);
    for (FailRule& r : rules_) {
        if (r.remaining > 0 && r.op == op && (r.path.isEmpty() || r.path == path)) {
            --r.remaining;
            return common::Status::failure(r.code.toStdString(), "injected failure: path=" + path.toStdString());
        }
    }
    return {};
}

common::Result<QByteArray> MemoryFileOps::readAll(const QString& path) {
    common::Status s = enter(Op::ReadAll, path);
    if (!s) return s.error();
    const auto dir = volatileDirs_.constFind(parentOf(path));
    if (dir == volatileDirs_.constEnd() || !dir->contains(path))
        return common::Error{kErrNotFound, "no such file: " + path.toStdString()};
    return inodes_.value(dir->value(path)).volatileBytes;
}

common::Result<std::unique_ptr<WritableFile>> MemoryFileOps::createTruncate(const QString& path) {
    common::Status s = enter(Op::Create, path);
    if (!s) return s.error();
    QMap<QString, int>& dir = volatileDirs_[parentOf(path)];
    int id;
    if (dir.contains(path)) {
        id = dir.value(path);
        inodes_[id].volatileBytes.clear();  // truncation of an existing file is not durable until flushed, like the data
    } else {
        id = nextInode_++;
        inodes_.insert(id, Inode{});
        dir.insert(path, id);
    }
    return std::unique_ptr<WritableFile>(new MemoryWritableFile(this, id, path));
}

common::Status MemoryFileOps::replace(const QString& from, const QString& to) {
    common::Status s = enter(Op::Replace, to);
    if (!s) return s;
    QMap<QString, int>& src = volatileDirs_[parentOf(from)];
    if (!src.contains(from)) return common::Status::failure(kErrNotFound, "rename source missing: " + from.toStdString());
    const int id = src.take(from);
    volatileDirs_[parentOf(to)].insert(to, id);
    return {};
}

common::Status MemoryFileOps::syncDir(const QString& dir) {
    common::Status s = enter(Op::SyncDir, dir);
    if (!s) return s;
    durableDirs_[dir] = volatileDirs_.value(dir);
    return {};
}

common::Status MemoryFileOps::remove(const QString& path) {
    common::Status s = enter(Op::Remove, path);
    if (!s) return s;
    QMap<QString, int>& dir = volatileDirs_[parentOf(path)];
    if (dir.remove(path) == 0) return common::Status::failure(kErrNotFound, "no such file: " + path.toStdString());
    return {};
}

bool MemoryFileOps::exists(const QString& path) {
    if (!enter(Op::Exists, path)) return false;
    return volatileDirs_.value(parentOf(path)).contains(path);
}

common::Result<QStringList> MemoryFileOps::listFiles(const QString& dir) {
    common::Status s = enter(Op::List, dir);
    if (!s) return s.error();
    if (!volatileDirs_.contains(dir)) return common::Error{kErrNotFound, "no such directory: " + dir.toStdString()};
    QStringList out;
    for (const QString& path : volatileDirs_.value(dir).keys()) out.append(path.mid(path.lastIndexOf(QLatin1Char('/')) + 1));
    return out;
}

void MemoryFileOps::pause(int ms) { pauses_.append(ms); }

void MemoryFileOps::putDurable(const QString& path, const QByteArray& bytes) {
    const int id = nextInode_++;
    inodes_.insert(id, Inode{bytes, bytes});
    volatileDirs_[parentOf(path)].insert(path, id);
    durableDirs_[parentOf(path)].insert(path, id);
}

QVector<QString> MemoryFileOps::paths() const {
    QVector<QString> out;
    for (auto d = volatileDirs_.constBegin(); d != volatileDirs_.constEnd(); ++d)
        for (auto f = d->constBegin(); f != d->constEnd(); ++f) out.append(f.key());
    std::sort(out.begin(), out.end());
    return out;
}

void MemoryFileOps::injectFailure(Op op, const QString& path, const char* code, int count) {
    rules_.append(FailRule{op, path, QByteArray(code), count});
}

std::vector<std::unique_ptr<MemoryFileOps>> MemoryFileOps::powerCutStates(int limit) const {
    // 1. Directory tables: each directory independently durable or volatile.
    QSet<QString> dirSet;
    for (auto it = volatileDirs_.constBegin(); it != volatileDirs_.constEnd(); ++it) dirSet.insert(it.key());
    for (auto it = durableDirs_.constBegin(); it != durableDirs_.constEnd(); ++it) dirSet.insert(it.key());
    QVector<QString> dirs;
    for (const QString& d : dirSet) dirs.append(d);
    std::sort(dirs.begin(), dirs.end());

    std::vector<std::unique_ptr<MemoryFileOps>> out;
    const int dirCombos = dirs.size() >= 16 ? (1 << 16) : (1 << dirs.size());
    for (int mask = 0; mask < dirCombos; ++mask) {
        QMap<QString, QMap<QString, int>> table;
        for (int i = 0; i < dirs.size(); ++i) {
            const bool useVolatile = i < 16 && (mask & (1 << i));
            table.insert(dirs[i], useVolatile ? volatileDirs_.value(dirs[i]) : durableDirs_.value(dirs[i]));
        }
        // 2. File contents: for every referenced file with unflushed bytes, the durable bytes or any prefix of the volatile bytes.
        QVector<int> ids;
        for (auto d = table.constBegin(); d != table.constEnd(); ++d)
            for (auto f = d->constBegin(); f != d->constEnd(); ++f)
                if (!ids.contains(f.value())) ids.append(f.value());
        std::sort(ids.begin(), ids.end());
        QVector<QVector<QByteArray>> choices;
        for (int id : ids) {
            const Inode& n = inodes_.value(id);
            QVector<QByteArray> c{n.durableBytes};
            if (n.volatileBytes != n.durableBytes) {
                for (int len = 0; len <= n.volatileBytes.size(); ++len) {
                    const QByteArray v = n.volatileBytes.left(len);
                    if (!c.contains(v)) c.append(v);
                }
            }
            choices.append(c);
        }
        QVector<int> pick(ids.size(), 0);
        for (;;) {
            if (static_cast<int>(out.size()) >= limit) return out;
            std::unique_ptr<MemoryFileOps> m(new MemoryFileOps);
            for (int i = 0; i < ids.size(); ++i) {
                const QByteArray& b = choices[i][pick[i]];
                m->inodes_.insert(ids[i], Inode{b, b});
            }
            m->volatileDirs_ = table;
            m->durableDirs_ = table;
            m->nextInode_ = nextInode_;
            out.push_back(std::move(m));
            int i = 0;
            while (i < ids.size() && ++pick[i] == choices[i].size()) pick[i++] = 0;
            if (i == ids.size()) break;
        }
    }
    return out;
}

}  // namespace mithnah::storage
