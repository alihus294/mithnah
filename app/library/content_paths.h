// Where the shipped content lives next to the executable (work order 4-3; stage.ps1 puts the pack at app\content\content.pack):
//   <dir>/content.pack           the deck pack (core/content/pack_reader)
//   <dir>/data/display-order.json, aliases.json, tasbih.json, auto-content.json, events.json, regions.json   (the shipped content/data files)
// <dir> is MITHNAH_CONTENT_DIR when set (development, tests), otherwise <application folder>/content. tools/ci/stage.ps1 stages content/data
// next to the pack (ruling 22), so on an installed wall every file above is there. The library still works when one is missing (a file
// that is absent or unreadable means no display order, no aliases, no today's dua) and the tracker falls back to the built-in
// Tasbih al-Zahra wording only when tasbih.json is missing.
#pragma once

#include <QString>

namespace mithnah::library {

struct ContentPaths {
    QString dir;
    QString pack() const { return dir + QStringLiteral("/content.pack"); }
    QString data(const QString& name) const { return dir + QStringLiteral("/data/") + name; }
};

ContentPaths defaultContentPaths();

}  // namespace mithnah::library
