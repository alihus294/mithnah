// UI strings of the help screen (CONVENTIONS section 7). The KEY rows of an open screen are not here: they come from its key map (help_content.h).
#pragma once

#include <QString>
#include <QStringList>

namespace mithnah::help {

enum class Str {
    Title, Heading, TaskAnnounce, TaskTime, TaskDua, TaskTracker, TaskPhone, KeysLine, Close, SupportTitle, SupportNone, SupportAsk, KeyScroll, KeyPage,
    KeyEnds, TitleSettings, TitleLibrary, TitleFavourites, TitleTracker, TitlePairing, TitleSlideshow, TitleOnboarding, TitleMenu, TitleQuit, TitlePicker,
    TitleConfirm, kCount
};

QString str(Str id);
int stringCount();
Str stringIdAt(int index);
QStringList allStrings();

}  // namespace mithnah::help
