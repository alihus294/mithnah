// UI strings of the settings module, in ONE table (CONVENTIONS section 7). Arabic only. Numbers are formatted by the caller with
// text::toArabicIndic. A string with %1/%2 is filled with QString::arg. No symbol outside the Arabic block, Latin letters and plain
// punctuation (the UI font is the only font; tests/unit/settings_ui checks `all()` has a glyph for every character).
#pragma once

#include <QString>
#include <QStringList>

namespace mithnah::settings {

enum class Str {
    // window
    Title, Subtitle, TabBasics, TabPrayer, TabLocation, TabAdvanced, Close, Cancel, Save, Back, Next, Yes, Retry, ChooseHere,
    // gate
    GateTitle, GateText, GateHint, GateOpen, GateUnavailable,
    // basics
    MosqueName, Logo, LogoChoose, LogoRemove, LogoSet, LogoNotSet, Imam, ImamList, ImamAdd, ImamNone, ImamRemoveTitle, ImamRemoveText,
    ImamRemoveYes, ImamListEmpty, Clock, Clock12, Clock24, TextSize, TextNormal, TextLarge, TextXLarge, Occasion, OccAuto, OccNormal,
    OccShahadah, OccWiladah, OccEid, Banner, BannerText, BannerHide, BannerHideNever, BannerHide30s, BannerHide1m, BannerHide2m,
    BannerHide5m, BannerHide10m, BannerHide30m, BannerHide1h, TextNone,
    // prayer
    Method, Calendar, CalJafari, CalUmmAlQura, CalCivil, HijriCorrection, HijriNone, HijriEarlier, HijriLater, HijriHint, Adjust,
    AdjustHint, Fajr, Sunrise, Dhuhr, Asr, Maghrib, Isha, MaghribPivot, Minutes,
    // location
    LocName, LocCoords, LocZone, LocPick, LocDefaultWarning, LocHint, LocDone,
    // advanced
    Features, AutoLaunch, KioskLock, AutoContent, Qibla, Ramadan, ConfigBackup, PinHeader, PinStatus, PinOn, PinOff, PinUnavailable,
    PinSetAction, PinChangeAction, PinClearAction, PinHint, SupportContact, DevicesHeader, DevicesNone, DeviceConnected, DeviceLastSeen,
    RevokeTitle, RevokeText, RevokeYes, RevokeDone, UndoHeader, UndoNone, UndoLast, UndoToast, UndoToastAction, UndoDone,
    BackupHeader, Export, Import, ImportTitle, ImportText, ImportYes, ExportDone, ImportDone, ImportInvalid, ImportNewer, ImportOld,
    ImportTooBig, DiagHeader, DiagExport, DiagText, DiagDone, UpdHeader, UpdVersion, UpdDisabled, UpdIdle, UpdChecking, UpdUpToDate,
    UpdDownloading, UpdReady, UpdFailed, UpdCheckNow, UpdInstallNow, On, Off, SettingsKeysHint,
    // PIN flow
    FlowCurrentTitle, FlowCurrentText, FlowNewTitle, FlowNewText, FlowConfirmTitle, FlowConfirmText, FlowMismatch, FlowSetDone,
    FlowChangedDone, FlowClearedDone, FlowClearTitle, FlowClearText, FlowSetTitle,
    // files
    FcTitleImport, FcTitleLogo, FcTitleFolderExport, FcTitleFolderDiag, FcUseFolder, FcParent, FcRoots, FcEmpty, FcFolder, FcNoRoots,
    LogoNotPng, LogoTooBig, LogoSaved, LogoRemoved,
    // time confirmation
    TimeTitle, TimeText, TimeNow, TimeProposed, TimeApply, TimeDecline, TimeApplied,
    // errors
    ErrLocked, ErrSave, ErrTooLong, ErrFile,
    // key descriptions (the help screen reads them from the key map)
    KeyUp, KeyDown, KeyMore, KeyLess, KeyActivate, KeyNextTab, KeyPrevTab, KeyFirst, KeyLast,
    kCount
};

/// The text of one string.
QString str(Str id);
/// Every string, with sample numbers filled in (the glyph test).
QStringList allStrings();
/// Entries in table order; the test proves that table index == enumerator.
int stringCount();
Str stringIdAt(int index);

}  // namespace mithnah::settings
