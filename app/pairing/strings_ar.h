// UI strings of the pairing screen (CONVENTIONS section 7); same rules as settings/strings_ar.h.
#pragma once

#include <QString>
#include <QStringList>

namespace mithnah::pairing {

enum class Str {
    Title, GateTitle, GateText, GateHint, StepScan, StepType, ScanCaption, AddressLabel, CodeLabel, CodeNote, AttemptsLeft, CodeLocked, Paired,
    OfflineTitle, OfflineText, OfflineHotspot, OfflineFirewall, HotspotButton, HotspotNote, StoppedTitle, StoppedText, OpenFailed, Close, KeyHotspot, QrTooLong, FirewallBlocked,
    FirewallMissingTitle, FirewallMissingText, FirewallMissingNote, FirewallButton, FirewallAskingTitle, FirewallAskingText,
    kCount
};

QString str(Str id);
int stringCount();
Str stringIdAt(int index);
QStringList allStrings();

}  // namespace mithnah::pairing
