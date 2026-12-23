// UI strings of the settings module, in ONE table (CONVENTIONS section 7). Arabic only. Numbers are formatted by the caller with
// text::toArabicIndic. A string with %1/%2 is filled with QString::arg. No symbol outside the Arabic block, Latin letters and plain
// punctuation (the UI font is the only font; tests/unit/settings_ui checks `all()` has a glyph for every character).
#pragma once

#include <QString>
#include <QStringList>

#include <cstdint>

#include "common/count_text.h"

namespace mithnah::settings {

enum class Str {
    // window
    Title, Subtitle, TabBasics, TabPrayer, TabLocation, TabTime, TabAdvanced, Close, Cancel, Save, Back, Next, Yes, ChooseHere,
    // gate
    GateTitle, GateText, GateHint, GateOpen, GateUnavailable,
    // the card of the forgotten PIN (UX-D10)
    PinHelpStep1, PinHelpStep2, PinHelpKept, PinHelpNoWait, PinHelpUnreadable, PinHelpNewer,
    PinHelpNoStick, PinHelpNoName, PinHelpFound,
    // basics
    MosqueName, Logo, LogoChoose, LogoRemove, LogoSet, LogoNotSet, Imam, ImamList, ImamAdd, ImamNone, ImamRemoveTitle, ImamRemoveText,
    ImamRemoveYes, ImamListEmpty, ImamListFooter, ImamListFull, Clock, Clock12, Clock24, TextSize, TextNormal, TextLarge, TextXLarge, Occasion, OccAuto, OccNormal,
    OccShahadah, OccWiladah, OccEid, Banner, BannerText, BannerNotShown, BannerHide, BannerHideNever, BannerHide30s, BannerHide1m, BannerHide2m,
    BannerHide5m, BannerHide10m, BannerHide30m, BannerHide1h, TextNone,
    // prayer
    Method, Calendar, CalJafari, CalUmmAlQura, CalCivil, HijriCorrection, HijriNone, HijriEarlier, HijriLater, HijriHint, Adjust,
    AdjustHint, Fajr, Sunrise, Dhuhr, Asr, Maghrib, Isha, MaghribPivot, Minutes,
    // location
    LocName, LocCoords, LocZone, LocPick, LocDefaultWarning, LocHint, LocDone,
    // advanced
    Features, AutoContent, ConfigBackup, PinHeader, PinStatus, PinOn, PinOff, PinUnavailable,
    PinSetAction, PinChangeAction, PinClearAction, PinHint, SupportContact, DevicesHeader, DevicesNone, DeviceConnected, DeviceLastSeen,
    RevokeTitle, RevokeText, RevokeYes, RevokeDone, UndoHeader, UndoNone, UndoLast, UndoToast, UndoToastAction, UndoToastHint, UndoDone,
    BackupHeader, BackupOffNote, Export, Import, ImportTitle, ImportText, ImportYes, ExportDone, ImportDone, ImportInvalid, ImportCutShort, ImportNewer, ImportOld,
    ImportTooBig, ImportNoTables, ImportDoneNotes, ImportWriteFirst, RestoreIncomplete, DiagHeader, DiagExport, DiagText, DiagDone, UpdHeader, UpdAuto, UpdVersion, UpdDisabled, UpdIdle, UpdChecking, UpdUpToDate, UpdFailedHere,
    UpdDownloading, UpdReady, UpdReadyAsked, UpdReadyHeld, UpdHeldUnset, UpdHeldLost, UpdHeldAutoOff, UpdFailed, UpdOffline, UpdCheckNow, UpdInstallNow, UpdWaitSettings, UpdWaitPrayer, On, Off, SettingsKeysHint,
    // PIN flow
    FlowCurrentTitle, FlowCurrentText, FlowNewTitle, FlowNewText, FlowConfirmTitle, FlowConfirmText, FlowMismatch, FlowSetDone,
    FlowChangedDone, FlowClearedDone, FlowClearTitle, FlowClearText, FlowSetTitle,
    // files
    FcTitleImport, FcTitleLogo, FcTitleFolderExport, FcTitleFolderDiag, FcUseFolder, FcParent, FcRoots, FcEmpty, FcFolder, FcNoRoots,
    LogoNotPng, LogoTooBig, LogoSaved, LogoRemoved,
    // time confirmation
    TimeTitle, TimeText, TimeNow, TimeProposed, TimeApply, TimeDecline, TimeApplied,
    // the panel of a phone's proposal (D15): the difference, the seconds left, and the question of a phone that only agrees with the time shown (R-b)
    TimeDiffBehind, TimeDiffAhead, TimeLeft, TimeLeftNow, TimeAckTitle, TimeAckText, TimeAckApply, TimeAckApplied, TimeAckExpired, TimeProposalLapsed, TimeProposalGone,
    // time tab (ruling 85: its name is the one the wall's clock warning names, strings::timeTabName() in app/wall)
    TimeTabHeader, TimeQuestion, TimeYes, TimeConfirmedToast, TimeFixHeader, TimeWarnOld, TimeWarnZone, TimeNoSource, TimeAm, TimePm,
    TimeNo, TimeQuestionSuspect,
    // «نعم» while a warning stays after it (M-G5 Phase 0): never «تم تأكيد», say what is still wrong
    TimeStillOld, TimeStillZone, TimeStillWarn,
    // the question of the time tab (core/time/README.md): which time is right, the zone that changed, the answers
    TimeWarnDoubt, TimeZoneChanged, TimeBeforeChange, TimeWhich, TimeCapWall, TimeCapWindows, TimeKeepWall, TimeTakeWindows, TimeNeither, TimeKeepWallShort, TimeTakeWindowsShort, TimeWarnZoneShort, TimeWarnZoneShorter, TimeTenMinutes, TimeMoved,
    // the way to put the time right: a paired phone, or Windows' own dialog behind a button (ruling 379: the typed steps stay beneath it)
    TimeStepPhone, TimeStepZone, TimeOpen, TimeOpenNote, TimeOpenFailed, TimeThenYes, TimeThenChoose, TimeBattery, TimePair,
    // ruling 204: the details the other tabs do not show (the zone, the Fajr angle)
    CalcHeader, FajrAngle,
    // diagnostics: the second copy of a file is not being refreshed
    DiagLastGoodConfig, DiagLastGoodCustom,
    // errors
    ErrLocked, ErrSave, ErrTooLong, ErrFile, ErrClock,
    // UX-D1: what to do about each of the settings' own errors that has no entry in the catalogue (the toast says the title, then this)
    ErrLockedHint, ErrSaveHint, ErrFileHint, ErrClockHint, ImportInvalidHint, ImportCutShortHint, ImportNewerHint, ImportOldHint, ImportTooBigHint, LogoNotPngHint,
    ImportNoTablesHint, ImportWriteFirstHint,
    // key descriptions (the help screen reads them from the key map)
    KeyUp, KeyDown, KeyMore, KeyLess, KeyActivate, KeyNextTab, KeyPrevTab, KeyFirst, KeyLast,
    // typing a text (UX-D9, rulings 645 and 662): the layout hint, the announcement's phone line by the phone's real state, and what is said when a text is refused
    TypeHint, TypeHintLatin, PhoneHintConnected, PhoneHintNone, PhoneHintOffline, LimitReached, TextBadChars, TextNoLetter, NameEmpty, TextChanged,
    // ruling 725 (855 Q8): the reason line when this process cannot install
    UpdHeldNotHere,
    // «ضبط التاريخ والوقت» (1.0.6, E-1b): the button of the time tab, the boxes, the two lines of the review, and why «التالي» or «نعم» did not go on
    TimeSetOpen, TimeSetTitle, TimeSetDay, TimeSetMonth, TimeSetYear, TimeSetHour, TimeSetMinute, TimeSetAm, TimeSetPm, TimeSetOlder, TimeSetThisRun,
    TimeSetNoDate, TimeSetNoHour, TimeSetBeforeBuild, TimeSetVoid, TimeSetEmpty,
    kCount
};

/// Gregorian weekday (0 = Sunday) and month (1..12) names. The months are the wall's own (wall::strings::gregorianMonthName: يناير ... ديسمبر, G40).
QString weekdayName(int weekday0);
QString monthName(int month1);
// «٣ ساعات», «ساعتين», «ساعة»: a count with its unit, the one rule (ruling 865 U3). Brought in by name, not wrapped: a second function of the same
// shape would make every unqualified call ambiguous.
using common::countedUnit;
using common::Unit;
/// A length of time for a sentence: its two largest units («٣ ساعات و ١٠ دقائق»), rounded to the minute, never less than a minute.
QString durationText(std::int64_t ms);
/// The text of one string.
QString str(Str id);
/// Every string, with sample numbers filled in (the glyph test).
QStringList allStrings();
/// Entries in table order; the test proves that table index == enumerator.
int stringCount();
Str stringIdAt(int index);

}  // namespace mithnah::settings
