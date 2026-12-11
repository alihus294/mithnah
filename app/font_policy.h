// Font policy shared by the app and the font-engine probe test (tests/unit/font_engine_probe.cpp), so the probe checks the very code the
// app runs. Public Qt API only: the production exe must not use Qt private headers (Phase 2 ruling 6, enforced by a CI grep).
#pragma once

#include <QApplication>
#include <QFont>

#include <cstring>
#include <vector>

namespace mithnah::fontpolicy {

/// The platform argument that selects the FreeType engine on Windows (Phase 0 decision 4).
inline const char* freetypePlatformValue() { return "windows:fontengine=freetype"; }

/// argv plus (Windows only, and only when the caller did not choose a platform itself) `-platform windows:fontengine=freetype`.
/// MUST be called before QApplication exists. The returned vector (terminated by nullptr) and `storage` must outlive the application;
/// `pinned` reports whether the argument was added.
inline std::vector<char*> pinnedArguments(int argc, char** argv, std::vector<char>* storage, bool* pinned) {
    std::vector<char*> args(argv, argv + argc);
    *pinned = false;
#ifdef Q_OS_WIN
    bool platformGiven = !qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM");
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], "-platform") == 0) platformGiven = true;
    if (!platformGiven) {
        static const char kArg[] = "-platform";
        const char* val = freetypePlatformValue();
        storage->assign(kArg, kArg + sizeof(kArg));
        const size_t valOffset = storage->size();
        storage->insert(storage->end(), val, val + std::strlen(val) + 1);
        args.push_back(storage->data());
        args.push_back(storage->data() + valOffset);
        *pinned = true;
    }
#else
    (void)storage;
#endif
    args.push_back(nullptr);
    return args;
}

/// Hinting off, explicitly, for every font that derives from the application font. Call once after the QApplication object exists.
inline void applyHintingPolicy() {
    QFont f = QApplication::font();
    f.setHintingPreference(QFont::PreferNoHinting);
    QApplication::setFont(f);
}

}  // namespace mithnah::fontpolicy
