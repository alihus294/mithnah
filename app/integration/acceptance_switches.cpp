#include "integration/acceptance_switches.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QUrl>

#include "update/crypto.h"
#include "update/update_errors.h"
#include "update/usb_scan.h"

namespace mithnah::integration::acceptance {

namespace {

constexpr char kHost[] = "127.0.0.1";

bool takeValue(QStringList& args, const QString& name, QString* value, bool* present, QString* error) {
    const QString flag = QStringLiteral("--") + name;
    for (int i = 0; i < args.size(); ++i) {
        const QString& a = args.at(i);
        if (a == flag) {
            if (i + 1 >= args.size()) {
                *error = flag + QStringLiteral(" needs a value");
                return false;
            }
            *value = args.at(i + 1);
            args.removeAt(i + 1);
            args.removeAt(i);
            *present = true;
            return true;
        }
        if (a.startsWith(flag + QLatin1Char('='))) {
            *value = a.mid(flag.size() + 1);
            args.removeAt(i);
            *present = true;
            return true;
        }
    }
    return true;
}

}  // namespace

bool takeSwitches(QStringList& args, Switches* out, QString* error) {
    QString v;
    bool present = false;
    if (!takeValue(args, QStringLiteral("test-clock-speed"), &v, &present, error)) return false;
    if (present) {
        bool ok = false;
        const double speed = v.toDouble(&ok);
        if (!ok || !(speed >= 1.0) || speed > 1e6) {
            *error = QStringLiteral("--test-clock-speed: a number from 1 to 1000000");
            return false;
        }
        out->clockSpeed = speed;
    }
    for (const auto& [name, field] : {std::pair<const char*, QString*>{"test-usb-dir", &out->usbDir}, {"test-update-feed", &out->feed},
                                      {"test-update-pub", &out->publicKeyFile}}) {
        present = false;
        if (!takeValue(args, QString::fromLatin1(name), field, &present, error)) return false;
        if (present && field->isEmpty()) {
            *error = QStringLiteral("--%1 needs a value").arg(QLatin1String(name));
            return false;
        }
    }
    return true;
}

bool applySwitches(const Switches& s, IntegrationOptions& integration, shell::RuntimeOptions& runtime, QString* error) {
    if (s.clockSpeed) {
        static std::unique_ptr<ScaledClock> clock;   // lives as long as the process
        clock = std::make_unique<ScaledClock>(runtime.osClock ? *runtime.osClock : common::systemClock(), *s.clockSpeed);
        runtime.osClock = clock.get();
    }
    if (!s.usbDir.isEmpty()) {
        const QString dir = QDir::cleanPath(QFileInfo(s.usbDir).absoluteFilePath());
        if (!QFileInfo(dir).isDir()) {
            *error = QStringLiteral("--test-usb-dir: not a folder: ") + s.usbDir;
            return false;
        }
        integration.usbRoots = [dir] { return update::removableDriveRoots() << dir; };
        integration.answerUsbQuestionsYes = true;
    }
    if (!s.feed.isEmpty()) {
        const QUrl u(s.feed);
        const QString folder = u.isLocalFile() ? u.toLocalFile() : s.feed;
        if (!QFileInfo(folder).isDir()) {
            *error = QStringLiteral("--test-update-feed: not a folder: ") + s.feed;
            return false;
        }
        integration.update.feedUrl = loopbackFeedUrl();
        integration.update.allowLoopbackHttp = true;
        integration.update.http = [folder] { return std::make_unique<FolderFeedClient>(folder); };
    }
    if (!s.publicKeyFile.isEmpty()) {
        QFile f(s.publicKeyFile);
        if (!f.open(QIODevice::ReadOnly)) {
            *error = QStringLiteral("--test-update-pub: cannot read ") + s.publicKeyFile;
            return false;
        }
        const auto key = update::publicKeyFromHex(f.read(4096).trimmed());
        if (!key.ok()) {
            *error = QStringLiteral("--test-update-pub: not a public key: ") + s.publicKeyFile;
            return false;
        }
        update::TrustedKeys trusted;
        trusted.keys.push_back(key.value());
        integration.update.trusted = trusted;
    }
    return true;
}

ScaledClock::ScaledClock(const common::Clock& base, double speed) : base_(base), speed_(speed), startUtc_(base.read().utc.ms) {}

common::ClockReading ScaledClock::read() const {
    common::ClockReading r = base_.read();
    const std::int64_t utc = startUtc_ + static_cast<std::int64_t>(static_cast<double>(r.utc.ms - startUtc_) * speed_);
    r.utc = common::UtcMs{utc};
    r.wall = common::utcFieldsFromUtcMs(common::UtcMs{utc + std::int64_t(r.osOffsetSeconds) * 1000});
    return r;
}

QString loopbackFeedUrl() { return QStringLiteral("http://%1/latest.json").arg(QLatin1String(kHost)); }

common::Result<void> FolderFeedClient::get(const update::HttpGet& request, update::HttpSink& sink) {
    const QUrl u(request.url);
    const QString name = u.path().mid(1);
    if (u.scheme() != QLatin1String("http") || u.host() != QLatin1String(kHost) || u.port() != -1 || name.isEmpty() || name.contains(QLatin1Char('/')) ||
        name.contains(QLatin1Char('\\')) || name.startsWith(QLatin1Char('.')))
        return common::Error{update::errors::kTransport, "not a file of the loopback feed"};
    QFile f(QDir(folder_).filePath(name));
    update::HttpResponseHead head;
    if (!f.open(QIODevice::ReadOnly)) {
        head.status = 404;
        head.contentLength = 0;
        return sink.onHead(head) ? common::Result<void>{} : common::Result<void>(common::Error{update::errors::kCancelled, "cancelled"});
    }
    const qint64 size = f.size();
    qint64 start = 0;
    if (request.rangeStart && *request.rangeStart > 0 && *request.rangeStart < size) {
        start = *request.rangeStart;
        head.status = 206;
        head.contentRange = QStringLiteral("bytes %1-%2/%3").arg(start).arg(size - 1).arg(size).toLatin1();
    } else {
        head.status = 200;
    }
    head.contentLength = size - start;
    if (!sink.onHead(head)) return common::Error{update::errors::kCancelled, "cancelled"};
    if (!f.seek(start)) return common::Error{update::errors::kTransport, "seek failed"};
    QByteArray buf;
    while (!(buf = f.read(64 * 1024)).isEmpty())
        if (!sink.onData(buf.constData(), static_cast<size_t>(buf.size()))) return common::Error{update::errors::kCancelled, "cancelled"};
    return {};
}

}  // namespace mithnah::integration::acceptance
