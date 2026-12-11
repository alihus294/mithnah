// Version unit. Pure C++17, no Qt types in the interface. Single source of the version: project(VERSION) in the root CMakeLists.txt.
#pragma once

#include <string>

namespace mithnah {

struct Version {
    int major = 0;
    int minor = 0;
    int patch = 0;
};

inline bool operator==(const Version& a, const Version& b) { return a.major == b.major && a.minor == b.minor && a.patch == b.patch; }
inline bool operator!=(const Version& a, const Version& b) { return !(a == b); }

/// Version this binary was built as.
Version currentVersion();
/// "MAJOR.MINOR.PATCH" of this build.
const char* versionString();
/// Short git revision of the build, or "unknown" when built outside a git checkout.
const char* gitRevision();

/// Strict parse of "N.N.N" (decimal digits only, no sign, no spaces, each part at most 9 digits). Returns false and leaves
/// `out` untouched on anything else. Never throws.
bool parseVersion(const std::string& text, Version* out);
/// Three-way compare: negative if a < b, 0 if equal, positive if a > b.
int compareVersions(const Version& a, const Version& b);
/// "MAJOR.MINOR.PATCH".
std::string versionToString(const Version& v);

}  // namespace mithnah
