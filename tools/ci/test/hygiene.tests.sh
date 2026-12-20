#!/bin/sh
# Self-test of tools/ci/hygiene.sh: every rule must fire on a positive line and stay quiet on the near-miss negative lines.
here=$(cd "$(dirname "$0")" && pwd)
hyg="$here/../hygiene.sh"
tmp=$(mktemp -d) || exit 2
trap 'rm -rf "$tmp"' EXIT
fails=0
mk() { rm -rf "$tmp/t"; mkdir -p "$tmp/t/app" "$tmp/t/core/time" "$tmp/t/core/common" "$tmp/t/launcher" "$tmp/t/remote/server" "$tmp/t/remote/web"; }
# expect <name> <0|1> <file> <line>   (the line is written to <file> inside a fresh tree)
expect() {
  mk
  printf '%s\n' "$4" > "$tmp/t/$3"
  out=$("$hyg" "$tmp/t" 2>&1); rc=$?
  if [ "$rc" -eq "$2" ]; then echo "  ok   $1"; else echo "  FAIL $1 (exit $rc, wanted $2)"; echo "$out" | sed 's/^/       /'; fails=$((fails+1)); fi
}
echo "ruling 14: headers"
expect "include <private/qfontengine_p.h> fails" 1 app/a.cpp '#include <private/qfontengine_p.h>'
expect "include <QtGui/private/qtextengine_p.h> fails" 1 core/time/a.cpp '#include <QtGui/private/qtextengine_p.h>'
expect "include <qpa/qplatformnativeinterface.h> fails" 1 app/a.cpp '#include <qpa/qplatformnativeinterface.h>'
expect "include <QtGui/qpa/qplatformwindow.h> fails" 1 launcher/a.cpp '#include <QtGui/qpa/qplatformwindow.h>'
expect "  # include \"qfont_p.h\" fails" 1 app/a.h '  #  include "qfont_p.h"'
expect "QT_QPA_PLATFORM string is fine" 0 app/a.cpp 'bool g = !qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM");'
expect "QPainter / private: are fine" 0 app/a.cpp '#include <QPainter>
class A { private: int x; };'
expect "include <QPaintEvent> is fine" 0 app/a.cpp '#include <QPaintEvent>'
echo "ruling 14: cmake"
expect "Qt5::GuiPrivate fails" 1 app/CMakeLists.txt 'target_link_libraries(mithnah PRIVATE mithnah_core Qt5::Widgets Qt5::GuiPrivate)'
expect "Qt5::CorePrivate in core fails" 1 core/CMakeLists.txt 'target_link_libraries(x PUBLIC Qt5::CorePrivate)'
expect "Qt${QT_VERSION_MAJOR}::GuiPrivate fails" 1 launcher/CMakeLists.txt 'target_link_libraries(x PRIVATE Qt${QT_VERSION_MAJOR}::GuiPrivate)'
expect "Qt5GuiPrivate fails" 1 app/CMakeLists.txt 'find_package(Qt5 REQUIRED COMPONENTS Qt5GuiPrivate)'
expect "Qt5Gui_PRIVATE_INCLUDE_DIRS fails" 1 app/CMakeLists.txt 'target_include_directories(x PRIVATE ${Qt5Gui_PRIVATE_INCLUDE_DIRS})'
expect "PRIVATE keyword + public modules is fine" 0 app/CMakeLists.txt 'target_link_libraries(mithnah PRIVATE mithnah_core Qt5::Widgets)'
echo "clock rule"
expect "QDateTime::currentDateTime fails" 1 core/time/a.cpp 'auto n = QDateTime::currentDateTime();'
expect "std::time(nullptr) fails" 1 core/time/a.cpp 'auto t = std::time(nullptr);'
expect "::time(0) fails" 1 core/time/a.cpp 'auto t = ::time(0);'
expect "bare time(NULL) fails" 1 core/time/a.cpp 'long t = time(NULL);'
expect "(time(nullptr)) fails" 1 core/time/a.cpp 'f(time(nullptr));'
expect "system_clock::now fails" 1 core/time/a.cpp 'auto n = std::chrono::system_clock::now();'
expect "GetSystemTime fails" 1 core/time/a.cpp 'GetSystemTime(&st);'
expect "dt.time() is fine" 0 core/time/a.cpp 'auto t = dt.time();'
expect "dt.time () is fine" 0 core/time/a.cpp 'auto t = dt.time ();'
expect "ev->time() is fine" 0 core/time/a.cpp 'auto t = ev->time();'
expect "QDateTime(d, dt.time()) is fine" 0 core/time/a.cpp 'return QDateTime(d, dt.time(), Qt::UTC);'
expect "runtime( / lifetime( / mktime_x( are fine" 0 core/time/a.cpp 'runtime(1); lifetime(2); local_time(3);'
expect "clock.cpp itself may read the clock" 0 core/common/clock.cpp 'auto n = QDateTime::currentDateTimeUtc(); time(nullptr);'
echo "rulings 607, 627: the raw clock of the PC only where the list says why"
# allowed <name> <0|1> <file> <line> <list line>: as expect, with tools/ci/os-clock-allowed.txt in the tree
allowed() {
  mk; mkdir -p "$tmp/t/tools/ci"
  printf '%s\n' "$4" > "$tmp/t/$3"
  printf '%s\n' '# a comment' '' "$5" > "$tmp/t/tools/ci/os-clock-allowed.txt"
  out=$("$hyg" "$tmp/t" 2>&1); rc=$?
  if [ "$rc" -eq "$2" ]; then echo "  ok   $1"; else echo "  FAIL $1 (exit $rc, wanted $2)"; echo "$out" | sed 's/^/       /'; fails=$((fails+1)); fi
}
expect "QDateTime::currentMSecsSinceEpoch in app fails" 1 app/a.cpp 'return common::UtcMs{QDateTime::currentMSecsSinceEpoch()};'
expect "QDateTime::currentDateTimeUtc in remote fails" 1 remote/server/a.cpp 'auto n = QDateTime::currentDateTimeUtc();'
expect "GetSystemTimePreciseAsFileTime in app fails" 1 app/a.cpp '    GetSystemTimePreciseAsFileTime(&now);'
expect "clock_gettime(CLOCK_REALTIME) in app fails" 1 app/a.cpp 'clock_gettime(CLOCK_REALTIME, &ts);'
expect "system_clock by another name fails" 1 app/a.cpp 'using Wall = std::chrono::system_clock;'
expect "currentDateTime as a bare word fails" 1 app/a.cpp 'const auto now = &QDateTime :: currentDateTime;'
expect "my_system_clock / currentDateTimeText are other names" 0 app/a.cpp 'int my_system_clock = 1; QString currentDateTimeText;'
expect "std::time (nullptr) with a space fails" 1 app/a.cpp 'auto t = std::time (nullptr);'
expect "time (NULL) with a space fails" 1 app/a.cpp 'long t = time (NULL);'
expect "time (&t) with a space fails" 1 app/a.cpp 'time (&t);'
expect "a comment may say the time (shown)" 0 app/a.cpp '// the time (shown on the wall)'
expect "clock_gettime (CLOCK_REALTIME) with a space fails" 1 app/a.cpp 'clock_gettime (CLOCK_REALTIME, &ts);'
expect "timespec_get fails" 1 app/a.cpp 'timespec_get(&ts, TIME_UTC);'
expect "_time64 fails" 1 app/a.cpp 'const __time64_t t = _time64(nullptr);'
expect "_ftime64_s fails" 1 app/a.cpp '_ftime64_s(&b);'
expect "strftime is not a clock" 0 app/a.cpp 'strftime(buf, sizeof buf, f, &tm);'
expect "NtQuerySystemTime fails" 1 app/a.cpp 'NtQuerySystemTime(&t);'
expect "an .hpp file is read too" 1 app/a.hpp 'auto n = QDateTime::currentDateTimeUtc();'
expect "a .cc file is read too" 1 core/time/a.cc 'x(host.osClock);'
expect "the processor time of a thread is not a clock" 0 app/a.cpp 'if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts) != 0) return -1;'
expect "the launcher has its own clock" 0 launcher/a.cpp '    GetSystemTimeAsFileTime(&now);'
expect "dt.time() in app is fine" 0 app/a.cpp 'const auto t = dt.time();'
expect "host.osClock in app fails" 1 app/a.cpp '    d.clock = &host.osClock;'
expect "osClock_ in core fails" 1 core/time/a.h '    const common::Clock& osClock_;'
expect "systemClock() in app fails" 1 app/a.cpp 'const auto n = common::systemClock().nowUtc();'
expect "systemClock() in remote fails" 1 remote/server/a.cpp 'const auto n = common::systemClock().nowUtc();'
expect "host.clock is fine" 0 app/a.cpp 'const auto n = host.clock.nowUtc();'
expect "osClockSpeed / theosClock are other names" 0 app/a.cpp 'int osClockSpeed = 1; int theosClock = 2;'
expect "core/common may name it" 0 core/common/clock.cpp 'const Clock& systemClock() {'
allowed "a listed file may name osClock" 0 app/a.cpp 'x(host.osClock);' 'app/a.cpp | raw | 1 | the stamp is only compared with itself'
allowed "a listed file may not read the OS itself" 1 app/a.cpp 'auto n = QDateTime::currentDateTime(); x(osClock);' 'app/a.cpp | raw | 1 | the stamp is only compared with itself'
allowed "a file listed for a direct read may do it" 0 app/a.cpp '    GetSystemTime(&t);' 'app/a.cpp | direct | 1 | may not call Qt'
allowed "a file listed for a direct read may not name osClock" 1 app/a.cpp '    GetSystemTime(&t); x(osClock);' 'app/a.cpp | direct | 1 | may not call Qt'
allowed "an entry for another file does not help" 1 app/a.cpp 'x(host.osClock);' 'app/ab.cpp | raw | 1 | another file'
allowed "the dot of a listed name is a dot" 1 app/aXcpp.h 'x(host.osClock);' 'app/a.cpp.h | raw | 1 | another file'
allowed "an entry without a reason fails" 1 app/a.cpp 'x(host.osClock);' 'app/a.cpp | raw | 1 |'
allowed "an entry with an unknown kind fails" 1 app/a.cpp 'x(host.osClock);' 'app/a.cpp | any | 1 | because'
allowed "an entry nobody needs any more fails" 1 app/a.cpp 'x(host.clock);' 'app/a.cpp | raw | 1 | it once did'
allowed "a new line in a listed file fails" 1 app/a.cpp 'x(host.osClock);
y(host.osClock);' 'app/a.cpp | raw | 1 | the stamp is only compared with itself'
allowed "as many lines as the list says are fine" 0 app/a.cpp 'x(host.osClock);
y(host.osClock);' 'app/a.cpp | raw | 2 | the stamp is only compared with itself'
allowed "fewer lines than the list says fail" 1 app/a.cpp 'x(host.osClock);' 'app/a.cpp | raw | 2 | the stamp is only compared with itself'
allowed "a second direct read in a listed file fails" 1 app/a.cpp 'GetSystemTime(&t);
GetLocalTime(&t);' 'app/a.cpp | direct | 1 | may not call Qt'
allowed "an entry without a number fails" 1 app/a.cpp 'x(host.osClock);' 'app/a.cpp | raw | the stamp is only compared with itself'
echo "ruling 108: PIN work only through PinWorker"
expect "secrets_->authorize(pin) fails" 1 app/a.cpp '    return statusOf(secrets_->authorize(pin));'
expect "store.setPin(new_, current_) fails" 1 app/a.cpp 'const auto r = store.setPin(new_, current_);'
expect "secrets_->clearPin(current_) fails" 1 app/a.cpp 'const security::PinResult c = secrets_->clearPin(current_);'
expect "gate_.attempt(pin) fails" 1 app/a.cpp '    applyGate(gate_.attempt(pin));'
expect "PinGate::attempt definition fails" 1 app/a.cpp 'GateStatus PinGate::attempt(const QString& rawPin) {'
expect "security::pinMatches fails" 1 app/a.cpp 'return security::pinMatches(pin, hash);'
expect "makePinHash fails" 1 app/a.h 'auto h = security::makePinHash(p, salt, 50);'
expect "beginPinCheck in app fails" 1 app/a.cpp 'security::PinCheckStart s = store_->beginPinCheck();'
expect "commitPin in app fails" 1 app/a.cpp 'r = store_->commitPin(job, ok, h);'
expect "panel_->clearPin() is fine" 0 app/a.cpp '        panel_->clearPin();'
expect "void clearPin() { pad_->clear(); } is fine" 0 app/a.h '    void clearPin() { pad_->clear(); }'
expect "a comment naming authorize(QString()) is fine" 0 app/a.cpp '            // asked of the store without any PIN attempt (authorize(QString()) could count an empty PIN)'
expect "a comment with ->authorize( is fine" 0 app/a.cpp '  // the old way was secrets_->authorize(pin)'
expect "worker_.checkPin / changePin / removePin are fine" 0 app/a.cpp 'worker_.checkPin(pin, done); worker_.changePin(n, c, done); worker_.removePin(c, done);'
expect "core may hash" 0 core/time/a.cpp 'bool ok = pinMatches(pin, hash); store.setPin(a, b);'
echo "ruling 143: the phone server never sees the PIN"
expect "remote includes secrets_store.h fails" 1 remote/server/a.h '#include "security/secrets_store.h"'
expect "remote includes <security/secrets_store.h> fails" 1 remote/server/a.cpp '#  include <security/secrets_store.h>'
expect "remote calls setPin fails" 1 remote/server/a.cpp 'deps_.x.setPin(p, q);'
expect "remote names clearPin fails" 1 remote/server/a.cpp 'auto f = &Store::clearPin;'
expect "remote names beginSetPin fails" 1 remote/server/a.cpp 'store.beginSetPin(job);'
expect "remote names commitPin fails" 1 remote/web/a.js 'send("commitPin")'
expect "remote calls authorize fails" 1 remote/server/a.cpp 'if (s.authorize(pin).granted()) {}'
expect "a comment naming authorize in remote fails too" 1 remote/server/a.cpp '// authorize(pin) is not ours'
expect "remote includes device_store.h is fine" 0 remote/server/a.h '#include "remote/server/device_store.h"'
expect "remote names authorized / setPinned / secrets_store_test is fine" 0 remote/server/a.cpp 'bool authorized = true; setPinned(1); // see secrets_store_test'
expect "app may name setPin in a comment" 0 app/a.cpp '// setPin(new, current) goes through the worker'
echo "ruling 184: no region in the code"
# region <name> <0|1> <file> <line>: as expect, with a profile in the tree
region() {
  mk; mkdir -p "$tmp/t/content/profiles" "$tmp/t/content/data" "$tmp/t/core/legacy_import" "$tmp/t/core/config"
  printf '%s\n' '{ "methods": [' '    {' '      "id": "Auto",' '      "en": "x"' '    },' '    {' '      "id": "JafariWide",' '      "en": "y"' '    }' '] }' > "$tmp/t/content/data/methods.json"
  printf '%s\n' '{ "id": "zz", "place": { "cityId": 1, "nameAr": "الزاوية", "lat": 25.36467, "lng": -49.5 }, "zone": "Asia/Riyadh" }' \
    > "$tmp/t/content/profiles/zz.json"
  printf '%s\n' "$4" > "$tmp/t/$3"
  out=$("$hyg" "$tmp/t" 2>&1); rc=$?
  if [ "$rc" -eq "$2" ]; then echo "  ok   $1"; else echo "  FAIL $1 (exit $rc, wanted $2)"; echo "$out" | sed 's/^/       /'; fails=$((fails+1)); fi
}
region "the place name in app fails" 1 app/a.cpp 'const QString n = QStringLiteral("الزاوية");'
region "the place name inside a longer text fails" 1 app/a.cpp '{Str::Skip, "استخدام موقع الزاوية الافتراضي"},'
region "the place name in a core comment fails" 1 core/config/a.h '// defaults: الزاوية'
region "the latitude fails" 1 core/config/a.cpp 'double lat = 25.36467;'
region "a negative longitude fails" 1 app/a.cpp 'f(-49.5);'
region "the latitude in Arabic-Indic digits fails" 1 app/a.h '// «العرض ٢٥٫٣٦٤٦٧»'
region "core/legacy_import may keep the old app's facts" 0 core/legacy_import/a.cpp 'double lat = 25.36467; QString n = QStringLiteral("الزاوية");'
region "buildRegion() is fine" 0 app/a.cpp 'const QString n = config::buildRegion().placeNameAr;'
region "a method label naming the place is fine" 0 app/a.cpp '    {"JafariWide", "الجعفري — تقويم الزاوية والقطيف"},'
region "a non-method key naming the place fails" 1 app/a.cpp '    {"Skip", "تقويم الزاوية"},'
region "other numbers are fine" 0 app/a.cpp 'double x = 25.3646; double y = 49.5;'
echo "clean tree"
mk; out=$("$hyg" "$tmp/t" 2>&1); [ $? -eq 0 ] && echo "  ok   empty tree passes" || { echo "  FAIL empty tree"; fails=$((fails+1)); }
if [ "$fails" -ne 0 ]; then echo "$fails hygiene self-test case(s) FAILED"; exit 1; fi
echo "hygiene self-test: all cases passed"
