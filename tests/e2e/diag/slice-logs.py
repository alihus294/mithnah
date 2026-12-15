#!/usr/bin/env python3
"""Cuts the testhost-supervisor log into one file per failing run, using the byte ranges revoke-close.spec.mjs recorded.

usage: slice-logs.py <revoke-close.jsonl> <supervisor log> <out dir>
Writes <out dir>/fail-<index>.log for every run whose result is "fail" (a little margin before and after the recorded range),
and prints a one-line count of passes and failures.
"""
import json
import os
import sys

summary, suplog, out = sys.argv[1], sys.argv[2], sys.argv[3]
os.makedirs(out, exist_ok=True)
data = open(suplog, 'rb').read() if os.path.exists(suplog) else b''
passes = fails = 0
for line in open(summary, encoding='utf-8'):
    line = line.strip()
    if not line:
        continue
    r = json.loads(line)
    if r.get('result') != 'fail':
        passes += 1
        continue
    fails += 1
    a, b = r.get('suplogStart', -1), r.get('suplogEnd', -1)
    if a < 0 or b < 0:
        chunk = b'(no byte range recorded for this run)\n'
    else:
        chunk = data[max(0, a - 2000):b + 2000]
    with open(os.path.join(out, 'fail-%s.log' % r['index']), 'wb') as f:
        f.write(chunk)
print('runs=%d pass=%d fail=%d' % (passes + fails, passes, fails))
