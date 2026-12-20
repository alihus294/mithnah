#include "update/resumable_download.h"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>

#include "update/crypto.h"
#include "update/feed.h"
#include "update/package.h"
#include "update/update_errors.h"

namespace mithnah::update {
namespace {

/// "bytes <first>-<last>/<total>" -> first, total. Strict decimal.
bool parseContentRange(const QByteArray& value, qint64* first, qint64* last, qint64* total) {
    const QByteArray v = value.trimmed();
    if (!v.startsWith("bytes ")) return false;
    const QByteArray rest = v.mid(6);
    const int dash = rest.indexOf('-');
    const int slash = rest.indexOf('/');
    if (dash <= 0 || slash <= dash + 1 || slash + 1 >= rest.size()) return false;
    bool ok1 = false, ok2 = false, ok3 = false;
    *first = rest.left(dash).toLongLong(&ok1);
    *last = rest.mid(dash + 1, slash - dash - 1).toLongLong(&ok2);
    *total = rest.mid(slash + 1).toLongLong(&ok3);
    return ok1 && ok2 && ok3 && *first >= 0 && *last >= *first && *total > *last;
}

enum class Outcome { None, Restart, BadStatus, Cancelled, WriteFailed };

class PartSink final : public HttpSink {
public:
    PartSink(QFile& file, qint64 offset, const DownloadTarget& target, const DownloadOptions& options)
        : file_(file), offset_(offset), target_(target), options_(options) {}

    bool onHead(const HttpResponseHead& head) override {
        status_ = head.status;
        if (head.status == 206) {
            qint64 first = 0, last = 0, total = 0;
            if (!parseContentRange(head.contentRange, &first, &last, &total) || first != offset_ || total != target_.size) {
                outcome_ = Outcome::Restart;
                return false;
            }
            return true;
        }
        if (head.status == 200) {
            // The server ignored Range (or we sent none): the body is the whole file.
            if (offset_ != 0) {
                if (!file_.resize(0) || !file_.seek(0)) {
                    outcome_ = Outcome::WriteFailed;
                    return false;
                }
                offset_ = 0;
                restartedByServer_ = true;
            }
            return true;
        }
        if (head.status == 416) {
            outcome_ = Outcome::Restart;
            return false;
        }
        outcome_ = Outcome::BadStatus;
        return false;
    }

    bool onData(const char* data, size_t size) override {
        if (options_.cancel && options_.cancel->load()) {
            outcome_ = Outcome::Cancelled;
            return false;
        }
        if (offset_ + static_cast<qint64>(size) > target_.size) {
            outcome_ = Outcome::Restart;
            return false;
        }
        if (file_.write(data, static_cast<qint64>(size)) != static_cast<qint64>(size)) {
            outcome_ = Outcome::WriteFailed;
            return false;
        }
        offset_ += static_cast<qint64>(size);
        if (options_.progress) options_.progress(offset_, target_.size);
        return true;
    }

    qint64 offset() const { return offset_; }
    Outcome outcome() const { return outcome_; }
    int status() const { return status_; }
    bool restartedByServer() const { return restartedByServer_; }

private:
    QFile& file_;
    qint64 offset_;
    const DownloadTarget& target_;
    const DownloadOptions& options_;
    Outcome outcome_ = Outcome::None;
    int status_ = 0;
    bool restartedByServer_ = false;
};

common::Error ioError(const std::string& why) { return common::Error{errors::kIo, why}; }

}  // namespace

common::Result<DownloadStats> downloadResumable(HttpClient& client, const DownloadTarget& target, const DownloadOptions& options) {
    auto urlOk = checkUrl(target.url, options.allowLoopbackHttp);
    if (!urlOk) return urlOk.error();
    if (target.size <= 0 || target.size > kMaxPackageBytes || target.sha512.size() != 64) {
        return common::Error{errors::kBadFeed, "bad download target"};
    }
    DownloadStats stats;
    // The feed offers a waiting update again at every start (ruling 669). The size first: it costs nothing.
    if (const QFileInfo done(target.finalPath); done.isFile() && done.size() == target.size) {
        const auto d = digestFile(target.finalPath, options.cancel);
        if (!d && d.error().code == errors::kCancelled) return d.error();
        if (d && equalDigests(d.value().sha512, target.sha512)) {
            QFile::remove(target.partPath);
            return stats;
        }
    }
    QFile part(target.partPath);
    if (!part.open(QIODevice::ReadWrite)) return ioError("cannot open " + target.partPath.toStdString());
    bool hashRetried = false;
    common::Error last{errors::kTransport, "no attempt made"};

    auto restart = [&]() -> bool {
        ++stats.restartsFromZero;
        return part.resize(0) && part.seek(0);
    };

    int attempt = 0;
    for (;;) {
        if (options.cancel && options.cancel->load()) return common::Error{errors::kCancelled, "cancelled"};
        qint64 offset = part.size();
        if (offset > target.size) {
            if (!restart()) return ioError("cannot truncate part file");
            offset = 0;
        }
        if (offset == target.size) {
            part.flush();
            auto d = digestFile(target.partPath, options.cancel);
            if (!d) return d.error();
            if (equalDigests(d.value().sha512, target.sha512)) {
                part.close();
                if (QFileInfo::exists(target.finalPath) && !QFile::remove(target.finalPath)) return ioError("cannot replace final file");
                if (!QFile::rename(target.partPath, target.finalPath)) return ioError("cannot rename part file");
                return stats;
            }
            if (hashRetried) {
                part.close();
                QFile::remove(target.partPath);
                return common::Error{errors::kDownloadMismatch, "downloaded file does not match the signed feed"};
            }
            hashRetried = true;
            if (!restart()) return ioError("cannot truncate part file");
            offset = 0;
        }
        if (attempt >= options.maxAttempts) break;
        if (!part.seek(offset)) return ioError("cannot seek part file");

        HttpGet req;
        req.url = target.url;
        if (offset > 0) {
            req.rangeStart = offset;
            ++stats.resumedRequests;
        }
        ++stats.requests;
        ++attempt;
        PartSink sink(part, offset, target, options);
        auto r = client.get(req, sink);
        part.flush();
        if (sink.restartedByServer()) ++stats.restartsFromZero;
        switch (sink.outcome()) {
            case Outcome::Cancelled: return common::Error{errors::kCancelled, "cancelled"};
            case Outcome::WriteFailed: return ioError("cannot write part file");
            case Outcome::BadStatus: return common::Error{errors::kHttpStatus, "HTTP status " + std::to_string(sink.status())};
            case Outcome::Restart:
                if (!restart()) return ioError("cannot truncate part file");
                last = common::Error{errors::kTransport, "server answer did not fit the resume offset; restarting"};
                continue;
            case Outcome::None: break;
        }
        if (!r) {
            if (r.error().code == errors::kCancelled) return r.error();
            last = r.error();  // cut connection: keep the part, resume on the next attempt
            continue;
        }
        if (sink.offset() < target.size) last = common::Error{errors::kTransport, "body ended early"};
    }
    return last;
}

common::Result<QByteArray> fetchSmall(HttpClient& client, const QString& url, qint64 maxBytes, bool allowLoopbackHttp) {
    auto urlOk = checkUrl(url, allowLoopbackHttp);
    if (!urlOk) return urlOk.error();
    class MemSink final : public HttpSink {
    public:
        explicit MemSink(qint64 max) : max_(max) {}
        bool onHead(const HttpResponseHead& head) override {
            status = head.status;
            return head.status == 200;
        }
        bool onData(const char* d, size_t n) override {
            if (body.size() + static_cast<qint64>(n) > max_) {
                tooLarge = true;
                return false;
            }
            body.append(d, static_cast<int>(n));
            return true;
        }
        QByteArray body;
        int status = 0;
        bool tooLarge = false;

    private:
        qint64 max_;
    } sink(maxBytes);
    auto r = client.get(HttpGet{url, std::nullopt}, sink);
    if (sink.status != 0 && sink.status != 200) return common::Error{errors::kHttpStatus, "HTTP status " + std::to_string(sink.status)};
    if (sink.tooLarge) return common::Error{errors::kTooLarge, "response too large"};
    if (!r) return r.error();
    return sink.body;
}

}  // namespace mithnah::update
