// Proof that mithnah_update links on its own (item 3 of the 1.0.3 coherence fixes). Until then every consumer also linked mithnah_core,
// which links every module and mithnah_update back (a static-library cycle), so an undeclared dependency of the module was satisfied by
// the repeated link line and never showed. This program is linked against mithnah_update ONLY (see CMakeLists.txt next to it: a plain
// add_executable, not mithnah_add_unit_test, which adds mithnah_core). A missing link is an "undefined reference" at link time.
//
// Taking the address of each entry point pulls in the object files that hold it, and with them everything those need: version.cpp
// (compareVersions), manifest/feed/package/staging/usb_scan/usb_verdict/arming/resumable_download (every source of the module; on Windows also wininet_http_client), crypto (Monocypher), zip_reader (miniz), path_rules, quiet_time (decideQuiet, prayerInstantsAround) and with it
// core/prayer (and fdlibm), the file primitives (core/storage). Exit 0 = the checks below passed.
#include <QByteArray>
#include <QString>

#include <cstdio>

#include "mithnah/version.h"
#include "update/feed.h"
#include "update/manifest.h"
#include "update/arming.h"
#include "update/package.h"
#include "update/resumable_download.h"
#include "update/quiet_time.h"
#include "update/staging.h"
#include "update/usb_scan.h"
#include "update/usb_verdict.h"
#ifdef _WIN32
#include "update/wininet_http_client.h"
#endif

namespace {

using AnyFn = void (*)();  // casting between function pointer types is defined (and -Wcast-function-type accepts void (*)())

template <typename F>
AnyFn addressOf(F* fn) {
    return reinterpret_cast<AnyFn>(fn);
}

}  // namespace

int main() {
    using namespace mithnah;
    // Volatile: the compiler may not drop the references, so the linker has to resolve every one of them.
    volatile AnyFn refs[] = {
        addressOf(&update::parseManifest), addressOf(&update::parseSignedFeed),  addressOf(&update::choosePackage),
        addressOf(&update::verifyPackage), addressOf(&update::stagePackage),     addressOf(&update::decideQuiet),
        addressOf(&update::prayerInstantsAround), addressOf(&update::findPackageFiles), addressOf(&update::armStagedUpdate),
        addressOf(&update::downloadResumable), addressOf(&update::refusalToAnnounce), addressOf(&compareVersions)};
    for (volatile AnyFn& ref : refs) {
        if (ref == nullptr) {
            std::fprintf(stderr, "an entry point has no address\n");
            return 1;
        }
    }
#ifdef _WIN32
    // The WinINet client: constructing it (no network access, two member initialisations) pulls in wininet_http_client.cpp through its
    // vtable, and with it the wininet import that mithnah_update declares PRIVATE (propagated to the link as a link-only dependency).
    update::WinInetHttpClient wininet(true);
    (void)wininet;
#endif
    // One real call into the version unit (the code that used to come through mithnah_core) and one into the parser.
    if (compareVersions(Version{1, 0, 0}, Version{1, 0, 1}) >= 0) {
        std::fprintf(stderr, "compareVersions(1.0.0, 1.0.1) is not negative\n");
        return 1;
    }
    if (update::parseManifest(QByteArray()).ok()) {
        std::fprintf(stderr, "an empty manifest was accepted\n");
        return 1;
    }
    return 0;
}
