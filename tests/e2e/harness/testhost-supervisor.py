#!/usr/bin/env python3
"""Keeps one remote-testhost running for the Playwright container, which cannot run it itself (no Qt there).

Runs in the Qt image:  testhost-supervisor.py <remote-testhost binary> <state dir> [--pack file]
Shared with the tests through <state dir> (mounted in both containers):
  ready.json   written when the testhost printed its READY line: {"url","port","control"}
  fresh        created by a test: the next start wipes the data folder and picks a new port
  stop         created by the runner at the end: the supervisor exits
When the testhost exits (the test sent {"cmd":"quit"}) it is started again at once. Without `fresh` the data folder
and the port stay, which is what "reconnect after a restart" needs (paired phones live in the data folder).
"""
import json
import os
import re
import shutil
import subprocess
import sys
import time

binary, state = sys.argv[1], sys.argv[2]
extra = sys.argv[3:]
data = os.path.join(state, 'data')
ready = os.path.join(state, 'ready.json')
fresh = os.path.join(state, 'fresh')
stop = os.path.join(state, 'stop')
port = 0
os.makedirs(state, exist_ok=True)

while not os.path.exists(stop):
    if os.path.exists(fresh):
        shutil.rmtree(data, ignore_errors=True)
        os.remove(fresh)
        port = 0
    os.makedirs(data, exist_ok=True)
    if os.path.exists(ready):
        os.remove(ready)
    cmd = [binary, '--data', data, '--port', str(port), '--control', '0', '--fast', '--max-seconds', '3000'] + extra
    proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, text=True)
    line = proc.stdout.readline()
    m = re.match(r'REMOTE-TESTHOST READY (\{.*\})', line)
    if m:
        info = json.loads(m.group(1))
        port = info['port']
        with open(ready + '.tmp', 'w') as f:
            json.dump(info, f)
        os.replace(ready + '.tmp', ready)
    else:
        sys.stderr.write('testhost did not become ready: %r\n' % line)
        time.sleep(1)
    proc.wait()
