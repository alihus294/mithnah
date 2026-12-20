#include "update/usb_scan.h"

#include <QDir>
#include <QFileInfo>

#include <algorithm>

#include "update/usb_verdict.h"

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace mithnah::update {

QStringList removableDriveRoots() {
    QStringList out;
#ifdef Q_OS_WIN
    // Unverified until Windows CI. SEM_FAILCRITICALERRORS: an empty card reader must not pop a "no disk" box on the wall.
    const UINT oldMode = SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
    const DWORD mask = GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
        if (!(mask & (1u << i))) continue;
        const wchar_t root[4] = {static_cast<wchar_t>(L'A' + i), L':', L'\\', 0};
        if (GetDriveTypeW(root) == DRIVE_REMOVABLE) out << QString(QLatin1Char(static_cast<char>('A' + i))) + QStringLiteral(":/");
    }
    SetErrorMode(oldMode);
#endif
    return out;
}

namespace {

struct FoundFile {
    QString root;
    QString path;
    const char* refused;   ///< the code of a file refused by its size, never opened; null: worth opening
};

std::vector<FoundFile> findFiles(const QStringList& roots) {
    std::vector<FoundFile> out;
    for (const QString& root : roots) {
        QStringList dirs{root};
        const QFileInfoList subdirs = QDir(root).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QFileInfo& d : subdirs) {
            if (!d.isSymLink() && d.fileName().compare(QLatin1String("Mithnah"), Qt::CaseInsensitive) == 0) dirs << d.absoluteFilePath();
        }
        int found = 0, refused = 0;
        for (const QString& dir : dirs) {
            const QFileInfoList files = QDir(dir).entryInfoList(QDir::Files, QDir::Name);
            for (const QFileInfo& f : files) {
                if (f.isSymLink() || !f.fileName().endsWith(QLatin1String(".mup"), Qt::CaseInsensitive)) continue;
                const QString path = f.absoluteFilePath();
                if (f.size() <= 0 || f.size() > kMaxPackageBytes) {
                    if (!isOursByName(path) || refused >= kMaxCandidatesPerRoot) continue;
                    ++refused;
                    out.push_back({root, path, f.size() <= 0 ? errors::kNotAPackage : errors::kTooLarge});
                } else if (found < kMaxCandidatesPerRoot) {
                    ++found;
                    out.push_back({root, path, nullptr});
                }
            }
        }
    }
    std::sort(out.begin(), out.end(), [](const FoundFile& a, const FoundFile& b) { return a.path < b.path; });
    return out;
}

}  // namespace

QStringList findPackageFiles(const QStringList& roots) {
    QStringList out;
    for (const FoundFile& f : findFiles(roots))
        if (!f.refused) out << f.path;
    return out;
}

UsbScanResult scanForPackages(const QStringList& roots, const VerifyContext& ctx) {
    UsbScanResult r;
    for (const FoundFile& f : findFiles(roots)) {
        UsbCandidate c;
        c.root = f.root;
        c.path = f.path;
        if (f.refused) c.result = common::Error{f.refused, "refused by its size"};
        else c.result = verifyPackage(f.path, ctx);
        r.candidates.push_back(c);
        const int idx = static_cast<int>(r.candidates.size()) - 1;
        if (!r.candidates.back().result) continue;
        if (r.best < 0 || compareVersions(r.candidates.back().result.value().manifest.version,
                                          r.candidates[static_cast<size_t>(r.best)].result.value().manifest.version) > 0) {
            r.best = idx;
        }
    }
    return r;
}

}  // namespace mithnah::update
