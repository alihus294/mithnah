// What is said about refused packages on a USB drive (core/update/usb_verdict.h): the table of codes, what counts as ours, which refusal
// speaks, and the memory of what was already announced. The module is new: on 3842c20 its red is behaviour, in test_int_usb.cpp (no message).
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QtTest>

#include "update/update_errors.h"
#include "update/usb_verdict.h"

using namespace mithnah;
using namespace mithnah::update;

namespace {

UsbRefusal refusal(const char* code, bool atStart = false, bool announced = false, bool ours = true) {
    UsbRefusal r;
    r.code = code;
    r.ours = ours;
    r.atStart = atStart;
    r.announced = announced;
    return r;
}

QByteArray markOf(char c) { return QByteArray(64, c); }

}  // namespace

class TestUpdateUsbVerdict : public QObject {
    Q_OBJECT
private slots:
    /// Every update.* code of update_errors.h has a group, so a new code cannot fall silent by being forgotten.
    void everyCodeHasAGroup() {
        QFile f(QStringLiteral(MITHNAH_SOURCE_DIR "/core/update/update_errors.h"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const std::string text = f.readAll().toStdString();
        int codes = 0;
        for (size_t at = text.find("\"update."); at != std::string::npos; at = text.find("\"update.", at + 1)) {
            const std::string code = text.substr(at + 1, text.find('"', at + 1) - at - 1);
            QVERIFY2(usbRefusalGroup(code).has_value(), code.c_str());
            ++codes;
        }
        QVERIFY(codes >= 23);
        QVERIFY(!usbRefusalGroup("update.something_new").has_value());
    }

    void oursByNameFolderOrManifest() {
        QVERIFY(isOursByName(QStringLiteral("/usb/Mithnah-1.0.3-full.mup")));
        QVERIFY(isOursByName(QStringLiteral("/usb/mithnah.mup")));
        QVERIFY(isOursByName(QStringLiteral("/usb/MITHNAH/update.mup")));
        QVERIFY(!isOursByName(QStringLiteral("/usb/update.mup")));
        QVERIFY(!isOursByName(QStringLiteral("/usb/my-mithnah.mup")));
        // the shadow file macOS leaves beside every file
        QVERIFY(!isOursByName(QStringLiteral("/usb/._Mithnah-1.0.3-full.mup")));
        QVERIFY(!isOurPackage(QStringLiteral("/usb/Mithnah/._x.mup"), errors::kNotAPackage));
        QVERIFY(!isOurPackage(QStringLiteral("/usb/.x.mup"), errors::kUnsigned));
        // a renamed file: only a code that comes after our manifest entry was found proves it
        for (const char* c : {errors::kUnsigned, errors::kNoTrustedKey, errors::kBadSignature, errors::kBadManifest, errors::kWrongProduct,
                              errors::kBadVersion, errors::kNotNewer, errors::kWrongBase, errors::kHashMismatch})
            QVERIFY2(isOurPackage(QStringLiteral("/usb/renamed.mup"), c), c);
        for (const char* c : {errors::kOpenFailed, errors::kTooLarge, errors::kNotAPackage, errors::kBadPath, errors::kPackageMismatch, errors::kIo}) {
            QVERIFY2(!isOurPackage(QStringLiteral("/usb/renamed.mup"), c), c);
            QVERIFY2(isOurPackage(QStringLiteral("/usb/mithnah.mup"), c), c);
        }
    }

    void theFirstGroupSpeaks() {
        const std::vector<UsbRefusal> all = {refusal(errors::kNotNewer), refusal(errors::kBadVersion), refusal(errors::kBadSignature),
                                             refusal(errors::kWrongBase), refusal(errors::kHashMismatch)};
        for (int n = static_cast<int>(all.size()); n > 0; --n)   // without the first in rank the next one speaks
            QCOMPARE(refusalToAnnounce(std::vector<UsbRefusal>(all.begin(), all.begin() + n), false), n - 1);
        QCOMPARE(refusalToAnnounce({}, false), -1);
        QCOMPARE(refusalToAnnounce(all, true), -1);   // a good package is offered: the question is the answer
        QCOMPARE(refusalToAnnounce({refusal(errors::kHashMismatch, false, false, false)}, false), -1);   // not ours
        QCOMPARE(refusalToAnnounce({refusal(errors::kTransport), refusal(errors::kCancelled)}, false), -1);
        QCOMPARE(refusalToAnnounce({refusal("update.something_new")}, false), -1);
    }

    /// Ruling 569, the pure part: what speaks at the start, and what speaks always.
    void theStartSpeaksOncePerFile() {
        for (const char* c : {errors::kHashMismatch, errors::kWrongBase, errors::kUnsigned}) {
            QCOMPARE(refusalToAnnounce({refusal(c, true, false)}, false), 0);
            QCOMPARE(refusalToAnnounce({refusal(c, true, true)}, false), -1);
            QCOMPARE(refusalToAnnounce({refusal(c, false, true)}, false), 0);   // put in while the app runs: always
        }
        for (const char* c : {errors::kNotNewer, errors::kBadVersion}) {
            QCOMPARE(refusalToAnnounce({refusal(c, true, false)}, false), -1);
            QCOMPARE(refusalToAnnounce({refusal(c, false, true)}, false), 0);
        }
        // an unfinished look does not claim that the app is up to date; what it did find wrong it still says
        QCOMPARE(refusalToAnnounce({refusal(errors::kNotNewer)}, false, true), -1);
        QCOMPARE(refusalToAnnounce({refusal(errors::kNotNewer), refusal(errors::kHashMismatch)}, false, true), 1);
        // an announced file does not hide a new one of a lower rank
        QCOMPARE(refusalToAnnounce({refusal(errors::kHashMismatch, true, true), refusal(errors::kUnsigned, true, false)}, false), 1);
    }

    /// A stick pulled out during the look: the verifier fails on a file that is no longer there, and nothing is said about it. The same code
    /// on a file that is there (locked, or a bad sector) speaks: 9101.
    void aFileThatWentDuringTheLookIsSilent() {
        const QString root = QDir::tempPath() + QStringLiteral("/mithnah-usb-pulled");
        QVERIFY(QDir().mkpath(root));
        const QString path = root + QStringLiteral("/mithnah-a.mup");
        {
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly));
            QVERIFY(f.write("x") == 1);
        }
        const UsbRefusal there = usbRefusalOf(root, path, errors::kOpenFailed, true);
        QVERIFY(there.ours && there.atStart && there.root == root && there.mark.size() == 64);
        QCOMPARE(refusalToAnnounce({there}, false), 0);
        QVERIFY(QFile::remove(path));
        for (const char* c : {errors::kOpenFailed, errors::kNotAPackage, errors::kHashMismatch}) {
            const UsbRefusal gone = usbRefusalOf(root, path, c, false);
            QVERIFY(!gone.ours && gone.mark.isEmpty());
            QCOMPARE(refusalToAnnounce({gone}, false), -1);
        }
    }

    void theMarkIsTheFileNotItsContent() {
        const QString dir = QDir::tempPath() + QStringLiteral("/mithnah-usb-mark");
        QVERIFY(QDir().mkpath(dir));
        const QString a = dir + QStringLiteral("/mithnah-a.mup"), b = dir + QStringLiteral("/mithnah-b.mup");
        const auto put = [](const QString& path, const QByteArray& bytes) {
            QFile f(path);
            return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
        };
        QVERIFY(put(a, "one"));
        QVERIFY(put(b, "one"));
        const QByteArray mark = usbFileMark(a);
        QCOMPARE(mark.size(), 64);
        QCOMPARE(usbFileMark(a), mark);
        QVERIFY(usbFileMark(b) != mark);   // another name
        QVERIFY(put(a, "three"));
        QVERIFY(usbFileMark(a) != mark);   // another size
        const QByteArray before = usbFileMark(b);
        {   // the same name and size, another date
            QFile f(b);
            QVERIFY(f.open(QIODevice::ReadWrite));
            QVERIFY(f.setFileTime(QDateTime::fromMSecsSinceEpoch(1700000000000LL), QFileDevice::FileModificationTime));
        }
        QVERIFY(usbFileMark(b) != before);
        QFile::remove(a);
        QFile::remove(b);
    }

    void theMemoryIsReadBackAndBounded() {
        const QByteArrayList two = {markOf('a'), markOf('b')};
        const auto back = parseUsbMarks(renderUsbMarks(two));
        QVERIFY(back.has_value());
        QVERIFY(*back == two);
        QVERIFY(parseUsbMarks(renderUsbMarks({})).has_value());
        for (const QByteArray& bad : {QByteArray(), QByteArray("x\n"), QByteArray("mithnah-usb-refused 1"), QByteArray("mithnah-usb-refused 2\n"),
                                      QByteArray("mithnah-usb-refused 1\nshort\n"), renderUsbMarks({markOf('g')}), renderUsbMarks(two) + "a"})
            QVERIFY(!parseUsbMarks(bad).has_value());
        // a later version's memory is told apart from a broken one
        QVERIFY(isLaterUsbMarks(QByteArray("mithnah-usb-refused 2\nanything")));
        QVERIFY(isLaterUsbMarks(QByteArray("mithnah-usb-refused 10\n")));
        for (const QByteArray& b : {QByteArray(), QByteArray("garbage 2\n"), QByteArray("mithnah-usb-refused \n"), renderUsbMarks(two)}) QVERIFY(!isLaterUsbMarks(b));
        QVERIFY(withUsbMarks(two, {markOf('a')}) == (QByteArrayList{markOf('b'), markOf('a')}));   // no doubles, the newest last
        QByteArrayList many;
        for (int i = 0; i < kMaxUsbMarks + 5; ++i) many << QByteArray(62, '0') + (i < 16 ? QByteArray("0") : QByteArray()) + QByteArray::number(i, 16);
        const QByteArrayList kept = withUsbMarks({}, many);
        QCOMPARE(kept.size(), kMaxUsbMarks);
        QVERIFY(kept.first() == many.at(5));   // the oldest went
        QVERIFY(kept.last() == many.last());
    }
};

QTEST_APPLESS_MAIN(TestUpdateUsbVerdict)
#include "test_update_usb_verdict.moc"
