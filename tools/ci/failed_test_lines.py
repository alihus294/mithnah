"""Print, compactly, why the Qt tests of a ctest run failed, from their per-test log files (1.0.4 row 65).

    python3 tools/ci/failed_test_lines.py <test-logs dir> [--max-lines N] [--newer-than FILE]

cmake/MithnahModules.cmake makes every test write QtTest's text output to <build>/test-logs/<name>.txt. This reads those files and, for every
FAILED test, prints a header and only the lines that say why:

    ===== FAILED test_clock (test_clock.txt)
    FAIL!  : TestClock::tzEnvironmentIsEffective() 'x' returned FALSE. ()
       Loc: [../tests/unit/common/test_clock.cpp(88)]

A test failed when its log has a FAIL!, XPASS or QFATAL line, a "Totals:" line with a non-zero failed count, or no "Totals:" line at all (the test
crashed or was cut off). Per failure the line itself, what a QCOMPARE saw and the place after it are kept;
at most --max-lines lines per test are printed (default 12), and the rest are counted in one "... N more" line. A crash without a result line
prints a NO-TOTALS line with the last line of the log (with a QFATAL, the NO-TOTALS line stands alone). Long lines are cut at 240 characters.

--newer-than FILE keeps only the logs written at or after that file's modification time: tools/ci/ctest-tz.sh runs the suite once per time
zone into the same log files, and uses it to leave out a log that an earlier zone's pass left behind.

It only reports: the exit code is 0 whatever it finds (the caller's own exit code is the verdict, and a broken report must never hide or change
it). One grep of the job log for "FAIL!", "XPASS", "QFATAL", "Loc:" or "FAILED test_" finds the output.
"""
import argparse
import os
import re
import sys

DEFAULT_MAX_LINES = 12
CUT = 240
RESULT = re.compile(r"^(FAIL!|XPASS|QFATAL)")
# a line that starts the next result of QtTest's text format: the Loc: of a failure is looked for only up to there
NEXT_RESULT = re.compile(r"^(PASS|FAIL!|XPASS|XFAIL|SKIP|QFATAL|QWARN|QDEBUG|QSYSTEM|INFO|WARNING|RESULT|BENCHMARK|\*{9}|Totals:)")
LOC = re.compile(r"^\s*Loc:|\) : failure location\s*$")   # the second is how QtTest writes it on Windows
VALUE = re.compile(r"^\s*(Actual|Expected)\b")   # what a QCOMPARE saw
TOTALS = re.compile(r"^Totals:\s*(\d+)\s+passed,\s*(\d+)\s+failed")


def cut(line):
    line = line.rstrip("\r\n").rstrip()
    return line if len(line) <= CUT else line[: CUT - 3] + "..."


def read_lines(path):
    with open(path, encoding="utf-8", errors="replace") as f:
        return f.read().splitlines()


def failure_lines(lines):
    """[(result line, [its Actual, Expected and place lines])] of every FAIL!, XPASS and QFATAL of one log."""
    out = []
    for i, line in enumerate(lines):
        if not RESULT.match(line):
            continue
        more = []
        for nxt in lines[i + 1:]:
            if LOC.search(nxt):
                more.append(nxt)
                break
            if NEXT_RESULT.match(nxt):
                break
            if VALUE.match(nxt):
                more.append(nxt)
        out.append((line, more))
    return out


def summarize(lines, max_lines):
    """The lines to print for one log, or None when the log shows no failure."""
    fails = failure_lines(lines)
    totals = [m for m in (TOTALS.match(x) for x in lines) if m]
    failed_total = int(totals[-1].group(2)) if totals else None
    if not fails and totals and failed_total == 0:
        return None
    out = []
    if not totals:
        why = "NO-TOTALS: the log has no Totals: line (the test crashed or was cut off)"
        if not fails:
            why += "; last line: " + cut(next((x for x in reversed(lines) if x.strip()), "(empty log)"))
        out.append(why)
    elif not fails:
        out.append("Totals: %d failed but the log has no FAIL!, XPASS or QFATAL line" % failed_total)
    body = []
    for line, more in fails:
        body.append(cut(line))
        body.extend(cut(x) for x in more)
    room = max(max_lines - len(out), 0)
    if len(body) > room:
        hidden = len(body) - room
        body = body[:room] + ["... %d more FAIL!/XPASS/QFATAL/Loc: line(s) in the log" % hidden]
    return out + body


def report(logdir, max_lines=DEFAULT_MAX_LINES, newer_than=None):
    """The whole output as a list of lines."""
    if not os.path.isdir(logdir):
        return ["failed-test-lines: no test log directory at %s (nothing ran, or the build failed first)" % logdir]
    floor = os.stat(newer_than).st_mtime if newer_than and os.path.exists(newer_than) else None
    out = []
    names = sorted(n for n in os.listdir(logdir) if n.endswith(".txt"))
    for name in names:
        path = os.path.join(logdir, name)
        if floor is not None and os.stat(path).st_mtime < floor:
            continue
        try:
            body = summarize(read_lines(path), max_lines)
        except OSError as e:
            body = ["unreadable log: %s" % e]
        if body is None:
            continue
        out.append("===== FAILED %s (%s)" % (name[:-4], name))
        out.extend(body)
    if not out:
        out.append("failed-test-lines: no failing test log in %s (%d log file(s) read)" % (logdir, len(names)))
    return out


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("logdir")
    ap.add_argument("--max-lines", type=int, default=DEFAULT_MAX_LINES)
    ap.add_argument("--newer-than", default=None)
    args = ap.parse_args(argv)
    try:
        lines = report(args.logdir, max(args.max_lines, 1), args.newer_than)
    except Exception as e:  # a report must never change the verdict of the step that calls it
        lines = ["failed-test-lines: could not build the report: %r" % (e,)]
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(errors="replace")
    print("\n".join(lines))
    return 0


if __name__ == "__main__":
    sys.exit(main())
