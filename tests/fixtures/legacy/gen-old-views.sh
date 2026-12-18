#!/bin/bash
# Regenerates prayer-config/*.old-view.json from the old app's own code (oracle.js). Run from anywhere; needs node (any LTS).
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$here/../legacy-src"   # the frozen copy of the old app (tests/fixtures/legacy-src), not the Electron-era src/ tree
[ -f "$root/main/prayer-times/config.js" ] || { echo "legacy-src fixture is missing"; exit 1; }
for f in "$here"/prayer-config/*.input.json; do
  node "$here/oracle.js" "$root" "$f" > "${f%.input.json}.old-view.json"
done
