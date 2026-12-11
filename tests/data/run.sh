#!/bin/sh
# All phase-1C data checks (offline; needs `npm ci` in tools/golden for adhan 4.4.3).
set -e
cd "$(dirname "$0")/../.."
node --test tests/data/legacy-compare.test.mjs
python3 -m unittest discover -s tests/data -p 'test_*.py' -v
