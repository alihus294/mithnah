#!/bin/sh
# Self-test of tools/ci/hygiene.sh: every rule must fire on a positive line and stay quiet on the near-miss negative lines.
here=$(cd "$(dirname "$0")" && pwd)
hyg="$here/../hygiene.sh"
tmp=$(mktemp -d) || exit 2
trap 'rm -rf "$tmp"' EXIT
fails=0
mk() { rm -rf "$tmp/t"; mkdir -p "$tmp/t/app" "$tmp/t/core/time" "$tmp/t/core/common" "$tmp/t/launcher"; }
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
echo "clean tree"
mk; out=$("$hyg" "$tmp/t" 2>&1); [ $? -eq 0 ] && echo "  ok   empty tree passes" || { echo "  FAIL empty tree"; fails=$((fails+1)); }
if [ "$fails" -ne 0 ]; then echo "$fails hygiene self-test case(s) FAILED"; exit 1; fi
echo "hygiene self-test: all cases passed"
