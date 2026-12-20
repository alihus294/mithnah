// What the wall says about a refused package on a USB drive (UX-D7; rulings 567-569). Pure decisions over results that usb_scan.h already
// has: nothing is verified here, and nothing here can make a package acceptable. It only decides whether to speak, and about which file.
//
// A drive with unrelated files never raises a message: a refused file counts only when it is clearly ours (isOurPackage). Nothing read
// from inside a refused file is shown, logged or remembered: the message comes from the result code, and the memory of what was already
// announced (usbFileMark) is a hash of the file's name, size and date.
#pragma once

#include <QByteArray>
#include <QByteArrayList>
#include <QString>

#include <optional>
#include <string>
#include <vector>

namespace mithnah::update {

/// In the order they speak when a drive holds several refused files.
enum class UsbRefusalGroup {
    Damaged,          ///< incomplete, not a package, or its bytes do not match
    WrongBase,        ///< a delta for another installed version
    Untrusted,        ///< unsigned, or signed by somebody else
    FailedHere,       ///< this version was rolled back on this PC
    NotNewer,
    NotARefusal,      ///< codes of the download, the disk and the feed: a scan of a drive never ends in them
};
/// The group of an update.* code; empty for a code this table does not know (a test keeps it complete).
std::optional<UsbRefusalGroup> usbRefusalGroup(const std::string& code);

/// The file says it is ours by its place: its name begins with "mithnah" or its folder is "Mithnah" (any case). Never a name that begins
/// with "." (the shadow files macOS leaves beside every file).
bool isOursByName(const QString& path);
/// isOursByName, or the code shows that the file carries our manifest entry. Other programs use ".mup" too, and a foreign zip can end in
/// any of the other codes.
bool isOurPackage(const QString& path, const std::string& code);

/// Which file this is, for "already announced": SHA-256 (hex) of its name, size and modification time. Nothing is read from the file.
QByteArray usbFileMark(const QString& path);

struct UsbRefusal {
    std::string code;
    QByteArray mark;         ///< usbFileMark
    bool ours = false;
    bool atStart = false;    ///< on a drive that was already in when the app started
    bool announced = false;  ///< its mark is remembered from an earlier message
    QString root;            ///< the drive it is on
};
/// The refusal of a scanned file. One that is gone by now was on a drive taken out during the look: not ours, so nothing is said about it.
UsbRefusal usbRefusalOf(const QString& root, const QString& path, const std::string& code, bool atStart);

/// Index of the one refusal to speak about, -1 for silence. Silence when a package of the same scan is offered (`offered`). At the start a
/// file that is not newer, that failed here before, or that was announced already stays silent: a drive left in would repeat it after every
/// power cut. A drive put in while the app runs always gets its answer.
/// `capped` (UsbScanResult::capped): "not newer" stays silent, since a newer package may be among the files that were not looked at.
int refusalToAnnounce(const std::vector<UsbRefusal>& refusals, bool offered, bool capped = false);

/// The remembered marks as a file (<data>/usb-refused.txt): a header line, then one mark a line, the newest last.
constexpr int kMaxUsbMarks = 64;
QByteArray renderUsbMarks(const QByteArrayList& marks);
/// Empty when the bytes are not such a file.
std::optional<QByteArrayList> parseUsbMarks(const QByteArray& bytes);
/// A memory written by a later version of the app: not understood, and never overwritten.
bool isLaterUsbMarks(const QByteArray& bytes);
/// `known` with `more` added, without doubles, at most kMaxUsbMarks (the oldest go first).
QByteArrayList withUsbMarks(QByteArrayList known, const QByteArrayList& more);

}  // namespace mithnah::update
