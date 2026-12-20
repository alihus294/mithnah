#include "update/usb_verdict.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QFileInfo>

#include "update/update_errors.h"

namespace mithnah::update {

namespace {

constexpr const char* kMarksName = "mithnah-usb-refused ";
constexpr const char* kMarksHeader = "mithnah-usb-refused 1";

struct Row {
    const char* code;
    UsbRefusalGroup group;
    bool provesOurs;   ///< package.cpp gives it only after it has found our manifest entry in the zip
};
using G = UsbRefusalGroup;
constexpr Row kRows[] = {
    {errors::kOpenFailed, G::Damaged, false},
    {errors::kNotAPackage, G::Damaged, false},
    {errors::kTooLarge, G::Damaged, false},
    {errors::kBadPath, G::Damaged, false},
    {errors::kPackageMismatch, G::Damaged, false},
    {errors::kBadManifest, G::Damaged, true},
    {errors::kHashMismatch, G::Damaged, true},
    {errors::kNotConfirmed, G::Damaged, false},   // never from a scan, which has no confirmed version; every code needs a row
    {errors::kWrongBase, G::WrongBase, true},
    {errors::kUnsigned, G::Untrusted, true},
    {errors::kNoTrustedKey, G::Untrusted, true},
    {errors::kBadSignature, G::Untrusted, true},
    {errors::kWrongProduct, G::Untrusted, true},
    {errors::kBadVersion, G::FailedHere, true},
    {errors::kNotNewer, G::NotNewer, true},
    {errors::kIo, G::NotARefusal, false},
    {errors::kCancelled, G::NotARefusal, false},
    {errors::kBadFeed, G::NotARefusal, false},
    {errors::kNoPackage, G::NotARefusal, false},
    {errors::kUrlRefused, G::NotARefusal, false},
    {errors::kHttpStatus, G::NotARefusal, false},
    {errors::kTransport, G::NotARefusal, false},
    {errors::kDownloadMismatch, G::NotARefusal, false},
};

const Row* rowOf(const std::string& code) {
    for (const Row& r : kRows)
        if (code == r.code) return &r;
    return nullptr;
}

bool isMark(const QByteArray& line) {
    if (line.size() != 64) return false;
    for (const char c : line)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    return true;
}

}  // namespace

std::optional<UsbRefusalGroup> usbRefusalGroup(const std::string& code) {
    const Row* r = rowOf(code);
    if (!r) return std::nullopt;
    return r->group;
}

bool isOursByName(const QString& path) {
    const QFileInfo f(path);
    if (f.fileName().startsWith(QLatin1Char('.'))) return false;
    return f.fileName().startsWith(QLatin1String("mithnah"), Qt::CaseInsensitive) ||
           QFileInfo(f.path()).fileName().compare(QLatin1String("mithnah"), Qt::CaseInsensitive) == 0;
}

bool isOurPackage(const QString& path, const std::string& code) {
    if (QFileInfo(path).fileName().startsWith(QLatin1Char('.'))) return false;
    const Row* r = rowOf(code);
    return isOursByName(path) || (r && r->provesOurs);
}

QByteArray usbFileMark(const QString& path) {
    const QFileInfo f(path);
    const QByteArray what = f.fileName().toUtf8() + '\n' + QByteArray::number(f.size()) + '\n' + QByteArray::number(f.lastModified().toMSecsSinceEpoch());
    return QCryptographicHash::hash(what, QCryptographicHash::Sha256).toHex();
}

UsbRefusal usbRefusalOf(const QString& root, const QString& path, const std::string& code, bool atStart) {
    UsbRefusal r;
    r.code = code;
    r.root = root;
    r.atStart = atStart;
    r.ours = isOurPackage(path, code) && QFileInfo::exists(path);
    if (r.ours) r.mark = usbFileMark(path);
    return r;
}

int refusalToAnnounce(const std::vector<UsbRefusal>& refusals, bool offered, bool capped) {
    if (offered) return -1;
    int best = -1;
    UsbRefusalGroup bestGroup = G::NotARefusal;
    for (size_t i = 0; i < refusals.size(); ++i) {
        const UsbRefusal& r = refusals[i];
        const auto group = usbRefusalGroup(r.code);
        if (!r.ours || !group || *group == G::NotARefusal) continue;
        if (capped && *group == G::NotNewer) continue;
        if (r.atStart && (r.announced || *group == G::NotNewer || *group == G::FailedHere)) continue;
        if (best < 0 || *group < bestGroup) {
            best = static_cast<int>(i);
            bestGroup = *group;
        }
    }
    return best;
}

QByteArray renderUsbMarks(const QByteArrayList& marks) {
    QByteArray out(kMarksHeader);
    out += '\n';
    for (const QByteArray& m : marks) out += m + '\n';
    return out;
}

std::optional<QByteArrayList> parseUsbMarks(const QByteArray& bytes) {
    QByteArrayList lines = bytes.split('\n');
    if (lines.size() < 2 || lines.takeFirst() != kMarksHeader || !lines.takeLast().isEmpty()) return std::nullopt;
    for (const QByteArray& l : lines)
        if (!isMark(l)) return std::nullopt;
    return lines;
}

bool isLaterUsbMarks(const QByteArray& bytes) {
    if (!bytes.startsWith(kMarksName)) return false;
    const QByteArray line = bytes.left(bytes.indexOf('\n'));
    return line.mid(static_cast<int>(qstrlen(kMarksName))).toInt() > 1;
}

QByteArrayList withUsbMarks(QByteArrayList known, const QByteArrayList& more) {
    for (const QByteArray& m : more) {
        known.removeAll(m);
        known.append(m);
    }
    while (known.size() > kMaxUsbMarks) known.removeFirst();
    return known;
}

}  // namespace mithnah::update
