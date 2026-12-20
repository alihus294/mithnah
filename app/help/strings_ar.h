// UI strings of the help screen (CONVENTIONS section 7). The KEY rows are not here: they come from the key maps (help_content.h).
#pragma once

#include <QString>
#include <QStringList>

namespace mithnah::help {

enum class Str {
    Title, Subtitle, SectionGlobal, SectionConfig, SectionHelp, SectionOthers, CollapsedHint, CfgMosque, CfgImam, CfgMethod, CfgPlace, CfgSource, CfgAccuracy, CfgCalendar,
    CfgHijri, CfgClock, CfgNone, Clock12, Clock24, SrcGps, SrcPhoneGps, SrcManual, SrcTimezone, SrcCity, SrcPhone, SrcImport, SrcUnknown, AccExcellent,
    AccGood, AccFair, AccWeak, CalJafari, CalUmmAlQura, CalCivil, HijriNone, HijriLater, HijriEarlier, SupportTitle, SupportNone, SupportAsk, KeyScroll, KeyPage,
    KeyEnds, TitleSettings, TitleLibrary, TitleFavourites, TitleTracker, TitlePairing, TitleSlideshow, TitleOnboarding, TitleMenu, TitleQuit, TitlePicker,
    TitleConfirm, kCount
};

QString str(Str id);
int stringCount();
Str stringIdAt(int index);
QStringList allStrings();

}  // namespace mithnah::help
