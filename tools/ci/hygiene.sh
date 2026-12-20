#!/bin/sh
# Source hygiene greps (Phase 2 ruling 6 / Phase 3 ruling 14, plus the clock rule). Usage: tools/ci/hygiene.sh [repo-root]
# Every finding is an ::error:: and the script exits 1; the self-test with positive and negative lines is tools/ci/test/hygiene.tests.sh.
set -u
root="${1:-.}"
cd "$root" || exit 2
rc=0
dirs=""
for d in app core launcher; do [ -d "$d" ] && dirs="$dirs $d"; done
[ -n "$dirs" ] || { echo "hygiene: none of app/ core/ launcher/ under $root"; exit 2; }

# 1. No Qt private or platform-abstraction headers in shipped code (the font-engine probe test is the one user, and lives in tests/).
#    Anchored on the #include directive: QT_QPA_PLATFORM, QPainter, "private:" and friends do not match.
inc='#[[:space:]]*include[[:space:]]*[<"]'
# shellcheck disable=SC2086
if grep -rnE "${inc}([^>\"]*/)?(private|qpa)/|${inc}[^>\"]*_p\.h[>\"]" $dirs --include='*.cpp' --include='*.h' --include='*.hpp' --include='*.cc' --include='*.mm'; then
  echo "::error::Qt private (private/, *_p.h) or QPA (qpa/) headers are included under app/, core/ or launcher/ (Phase 2 ruling 6, Phase 3 ruling 14)"; rc=1
fi

# 2. No *Private Qt module in a shipped target (it only adds the private include path, which is the same violation one step earlier).
# shellcheck disable=SC2086
if grep -rnE 'Qt[0-9]*(::|\$\{[A-Za-z_]+\}::)?[A-Za-z]+Private([^A-Za-z]|$)|_PRIVATE_INCLUDE_DIRS' $dirs --include=CMakeLists.txt --include='*.cmake'; then
  echo "::error::a shipped target links a Qt *Private module (Phase 3 ruling 14): remove it"; rc=1
fi

# 3. Time model (phase 8 rulings 605, 607, 627). What asks for "now" takes the time the wall shows (FeatureHost::clock). The PC's own clock can be
#    years off while the wall is right, so in app/, core/ and remote/:
#    a) nothing reads the OS clock itself: core/common/clock.cpp does, and the files listed as "direct";
#    b) `osClock` (the raw clock as it is handed round) and `systemClock()` are named only in the files listed as "raw". Comments count.
#    The list is tools/ci/os-clock-allowed.txt, one line a file: path | raw or direct | how many lines of it do so |
#    why this file may not use the wall's time. An entry without a number or a reason, or one its file no longer needs, fails too. The launcher is not covered: it has no time source and runs before the app.
#    The number is exact (ruling 809): a NEW line with the raw clock in a file that is already listed fails until somebody raises the number, which
#    a reviewer sees; a line less fails too, or the number would leave room for the next one. A second use on a line that counts already passes.
#    `time(` is matched as a call to the C function: not after a letter/digit/underscore, '.' or '->' (so dt.time(), ev->time(), runtime( do not match;
#    std::time( and ::time( do). With a space before the bracket it is matched after `::` or before NULL, nullptr, 0 or &, so that a comment may
#    say "the time (shown)". The processor time of a thread (clock_gettime(CLOCK_THREAD_CPUTIME_ID)) is not a clock.
clock_dirs=""
for d in app core remote; do [ -d "$d" ] && clock_dirs="$clock_dirs $d"; done
if [ -n "$clock_dirs" ]; then   # (awk: `first`, not NR == FNR, which takes the second input for the first one when the first is empty)
  direct='QDateTime::current|QDate::currentDate|QTime::currentTime|GetSystemTime|GetLocalTime|NtQuerySystemTime|gettimeofday|clock_gettime[[:space:]]*\([[:space:]]*CLOCK_REALTIME'
  direct="$direct|(^|[^_a-zA-Z0-9])(system_clock|currentDateTime(Utc)?|timespec_get)([^_a-zA-Z0-9]|\$)"
  direct="$direct|(^|[^_a-zA-Z0-9.>])(time\(|time[[:space:]]+\([[:space:]]*(NULL|nullptr|0|&)|_time(32|64)[[:space:]]*\(|_?ftime(32|64)?(_s)?[[:space:]]*\()|::[[:space:]]*time[[:space:]]*\("
  raw='(^|[^_a-zA-Z0-9])(osClock_?|systemClock)([^_a-zA-Z0-9]|$)'
  list=tools/ci/os-clock-allowed.txt
  allowed=$(mktemp) || exit 2
  [ -f "$list" ] && sed 's/[[:space:]]*|[[:space:]]*/|/g; s/[[:space:]]*$//' "$list" | grep -vE '^(#|$)' > "$allowed"
  if grep -vE '^[^|]+\|(raw|direct)\|[1-9][0-9]*\|.+$' "$allowed"; then
    echo "::error::$list: an entry is path | raw or direct | number of lines | reason (rulings 607, 809)"; rc=1
  fi
  for kind in direct raw; do
    if [ "$kind" = direct ]; then pattern=$direct; else pattern=$raw; fi
    # shellcheck disable=SC2086
    hits=$(grep -rnE "$pattern" $clock_dirs --include='*.cpp' --include='*.h' --include='*.hpp' --include='*.cc' | grep -vE '^core/(common|third_party)/')
    bad=$(printf '%s\n' "$hits" | awk -F'[|]' -v kind="$kind" 'first { if ($2 == kind) ok[$1] = 1; next }
      { file = $0; sub(/:.*/, "", file); if (file != "" && !(file in ok)) print }' first=1 "$allowed" first=0 -)
    if [ -n "$bad" ]; then
      echo "$bad"
      if [ "$kind" = direct ]; then echo "::error::the OS clock is read directly: take the wall's time (FeatureHost::clock) or an injected mithnah::common::Clock (rulings 607, 627)"
      else echo "::error::the raw clock of the PC is named in a file that is not on $list: take FeatureHost::clock, or add the file with its reason (rulings 607, 627)"; fi
      rc=1
    fi
    unused=$(printf '%s\n' "$hits" | awk -F'[|]' -v kind="$kind" 'first { sub(/:.*/, "", $0); seen[$0] = 1; next }
      $2 == kind && !($1 in seen) { print $1 }' first=1 - first=0 "$allowed")
    if [ -n "$unused" ]; then
      echo "$unused"
      echo "::error::$list lists a file as '$kind' that no longer needs it: remove the line"; rc=1
    fi
    other=$(printf '%s\n' "$hits" | awk -F'[|]' -v kind="$kind" 'first { sub(/:.*/, "", $0); n[$0]++; next }
      $2 == kind && ($1 in n) && n[$1] != $3 + 0 { print $1 ": " n[$1] " lines, the list says " $3 }' first=1 - first=0 "$allowed")
    if [ -n "$other" ]; then
      echo "$other"
      echo "::error::$list gives another number of '$kind' lines: take the wall's time for the new one, or correct the number and say why in the reason (ruling 809)"; rc=1
    fi
  done
  rm -f "$allowed"
fi

# 4. No PBKDF2 on the UI thread (phase 7 ruling 108): app/ checks, sets, changes and clears the PIN only through
#    core/security/pin_worker.h (security::PinWorker). Neither the synchronous store calls (authorize, setPin, clearPin with a PIN, the
#    old PinGate::attempt) nor the hashing functions or the store's halves may appear there. Comment lines do not count;
#    `panel_->clearPin()` without an argument is the keypad's and is fine.
if [ -d app ]; then
  hits=$(grep -rnE '\b(makePinHash|pinMatches|pbkdf2HmacSha256|beginPinCheck|finishPinCheck|beginSetPin|beginClearPin|commitPin|commitClearPin)\b|(->|\.|::)(authorize|attempt|setPin)[[:space:]]*\(|(->|\.)clearPin[[:space:]]*\([[:space:]]*[^)[:space:]]' app --include='*.cpp' --include='*.h' \
    | grep -vE '^[^:]+:[0-9]+:[[:space:]]*//')
  if [ -n "$hits" ]; then
    echo "$hits"
    echo "::error::app/ hashes or checks a PIN itself: use security::PinWorker (core/security/pin_worker.h; phase 7 ruling 108)"; rc=1
  fi
fi

# 5. The phone server never sees the PIN (phase 7 ruling 143): nothing under remote/ includes security/secrets_store.h or names a PIN
#    operation. remote/server/device_store.h is all the server knows of the secrets (the paired devices); the app adapts the store to it.
#    Comment lines count here too: the names have no business in remote/ at all.
if [ -d remote ]; then
  hits=$(grep -rnE "${inc}([^>\"]*/)?secrets_store\.h[>\"]|\b(setPin|clearPin|beginSetPin|commitPin|authorize)\b" remote)
  if [ -n "$hits" ]; then
    echo "$hits"
    echo "::error::remote/ reaches the secrets store or names a PIN operation: use remote::DeviceStore (phase 7 ruling 143)"; rc=1
  fi
fi

# 6. No region in the code (phase 7 ruling 184): the place name and coordinates of every profile in content/profiles/ appear in app/ and
#    core/ only through the generated header (config::buildRegion()). Exempt: core/legacy_import (the old app's own defaults, needed for
#    import fidelity); tests, the profiles and the generated header live outside app/ and core/ sources. Comments count: an example
#    place in a comment is written with neutral values. Coordinates are matched as written in the profile and in Arabic-Indic digits.
#    A method label (a line with a method id of content/data/methods.json in quotes) may name a region.
if [ -d content/profiles ]; then
  needles=$(mktemp) || exit 2
  for f in content/profiles/*.json; do
    [ -f "$f" ] || continue
    sed -n 's/.*"nameAr"[[:space:]]*:[[:space:]]*"\([^"]*\)".*/\1/p' "$f"
    for k in lat lng; do
      n=$(sed -n "s/.*\"$k\"[[:space:]]*:[[:space:]]*\(-\{0,1\}[0-9][0-9.]*\).*/\1/p" "$f")
      [ -n "$n" ] || continue
      echo "$n"
      echo "$n" | sed 's/0/٠/g; s/1/١/g; s/2/٢/g; s/3/٣/g; s/4/٤/g; s/5/٥/g; s/6/٦/g; s/7/٧/g; s/8/٨/g; s/9/٩/g; s/\./٫/g'
    done
  done | grep -v '^$' > "$needles"
  if [ -s "$needles" ]; then
    hits=$(for d in app core; do [ -d "$d" ] && echo "$d"; done | xargs -r grep -rnIF -f "$needles" | grep -v '^core/legacy_import/')
    # A method label is not a default: a line holding a method id of content/data/methods.json as a string literal is skipped
    # ({"JafariWide", "الجعفري — تقويم ..."}).
    ids=$(sed -n 's/^[[:space:]]*"id"[[:space:]]*:[[:space:]]*"\([A-Za-z0-9_]*\)".*/\1/p' content/data/methods.json 2>/dev/null | paste -sd'|' -)
    [ -n "$ids" ] && hits=$(printf '%s\n' "$hits" | grep -vE "^[^:]+:[0-9]+:.*\"($ids)\"")
    if [ -n "$hits" ]; then
      echo "$hits"
      echo "::error::app/ or core/ names a region profile's place or coordinates: use config::buildRegion() (config/region_profile.h; phase 7 ruling 184)"; rc=1
    fi
  fi
  rm -f "$needles"
fi

[ "$rc" -eq 0 ] && echo "hygiene OK"
exit "$rc"
