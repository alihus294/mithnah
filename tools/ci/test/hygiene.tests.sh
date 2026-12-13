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
