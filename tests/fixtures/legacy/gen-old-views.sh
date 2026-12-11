#!/bin/bash
# Regenerates prayer-config/*.old-view.json from the old app's own code (oracle.js). Run from anywhere; needs node (any LTS).
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../../.." && pwd)"
for f in "$here"/prayer-config/*.input.json; do
  node "$here/oracle.js" "$root" "$f" > "${f%.input.json}.old-view.json"
done
