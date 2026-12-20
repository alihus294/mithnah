#!/usr/bin/env python3
"""Judgement of the time zone change measurement (ruling 600). Standard library only.

  check_tz_change.py --samples FILE --marks FILE [--tolerance-ms N]

FILE of --samples is what tests/integration/clock/tz_watch.cpp wrote while the CI step changed Windows' zone with `tzutil /s`: one line per
sample, `S <monotonic ms> <utc ms> <os offset seconds>`, from ONE process that kept running across every change. Other lines are ignored.
FILE of --marks is the JSON the step wrote about what it did:
  {"original_zone": "UTC",
   "changes": [{"zone": "Arab Standard Time", "offset_s": 10800, "tzutil_exit": 0, "zone_after": "Arab Standard Time",
                "t_start_utc_ms": 1760000000000, "t_end_utc_ms": 1760000000150}, ...]}
`offset_s` is the offset the step expects the zone to have; the two times are the UTC clock of the step just before `tzutil /s` and just after
it returned. UTC is the common scale of samples and marks (the process cannot be asked for its monotonic clock from outside), so the delays printed
for (b) are good to about one timer tick (15.6 ms). The samples and question (a) are judged FIRST and independently of the order of the marks: a UTC
that jumped (also backwards, which makes a mark look as if it ended before it began) is named by (a) with exit 1, and a scale that moved by more than
a minute stops the judgement there, before (b).

Three questions, each a FAIL with a sentence of its own:
  (c) tzutil took effect: exit code 0 and `tzutil /g` read back the zone that was asked for. If not, nothing else about that change is judged.
  (a) UTC minus the monotonic clock stayed steady across every change: no sample is further than the tolerance from the median of the baseline (the
      samples before the first mark and before the first sample whose UTC minus monotonic jumps). The tolerance is a parameter (default TOLERANCE_MS)
      with its reason below.
  (b) The offset read INSIDE the running process became the new zone's offset, and stayed there until the next change: at least MIN_AFTER_SEEN samples
      after the first one that showed it, all with it. The delay from the return of tzutil to the first sample with the new offset is printed for every
      change. A change the process did not show within the time the step waited is a finding, not a pass.
Missing or broken samples (too few, the program gone before the last change, the monotonic clock going back) are a FAIL too: a run that measured
nothing must not read as a run that measured the right thing. A pause between samples is only PRINTED (a stalled runner is not a finding about time
zones, and a false red costs a whole run); what a pause can break is the count of samples after the offset was seen.

Output: the numbers, one line each, then `TZ-CHANGE: PASS (...)` or `TZ-CHANGE: FAIL: <sentence>` (one FAIL line per problem). Exit 0 = pass, 1 = fail,
2 = a file cannot be read or is not what it says it is.
"""
import argparse
import json
import re
import statistics
import sys

# Tolerance on UTC minus monotonic. What moves it without any zone change: the system clock is read with the resolution of the Windows timer tick
# (up to 15.6 ms, so a sample is up to one tick off in either direction), the performance counter and the system clock drift against each other (some
# hundred ppm at most: a few ms over the twenty seconds of the step), and the runner's own time service (the VM's clock synchronisation) may slew or
# step the clock by small amounts while the step runs. 500 ms covers all of those with a wide margin. What it must catch is far larger: a zone change
# that leaked into UTC moves it by the offset difference, which is at least 1 800 000 ms for the smallest step the CI step makes (half an hour) and
# 3 600 000 ms and more for the others, so the limit is about 3600 times below the smallest effect looked for.
TOLERANCE_MS = 500
MIN_SAMPLES = 20           # a run shorter than this measured nothing (the step samples every 100 ms for about twenty seconds)
MIN_BASELINE_SAMPLES = 5   # before the first change: enough to know the offset and the median of UTC minus monotonic
GAP_NOTE_MS = 2000         # a pause longer than this between two samples is printed as a note (never a failure; the interval is 100 ms)
MIN_AFTER_SEEN = 5         # samples after the first one with the new offset, all with it: "it stayed" is judged on at least this many
SCALE_LOST_MS = 60000      # UTC moved by more than this: the marks (taken on the UTC scale) no longer line up with the samples, (b) is not judged

SAMPLE_RE = re.compile(r'^S (-?\d+) (-?\d+) (-?\d+)\s*$')
MARK_KEYS = ('zone', 'offset_s', 'tzutil_exit', 'zone_after', 't_start_utc_ms', 't_end_utc_ms')


class Sample:
    __slots__ = ('mono', 'utc', 'offset')

    def __init__(self, mono, utc, offset):
        self.mono, self.utc, self.offset = mono, utc, offset

    @property
    def drift(self):
        return self.utc - self.mono


def parse_samples(text):
    """The samples of a file, in file order. A line that is not a sample (a partial last line, a banner) is skipped."""
    out = []
    for line in text.splitlines():
        m = SAMPLE_RE.match(line)
        if m:
            out.append(Sample(int(m.group(1)), int(m.group(2)), int(m.group(3))))
    return out


def parse_marks(text):
    """Returns (original_zone, changes) or raises ValueError with the sentence."""
    try:
        data = json.loads(text)
    except ValueError as e:
        raise ValueError('the marks file is not JSON: %s' % e)
    if not isinstance(data, dict) or not isinstance(data.get('changes'), list):
        raise ValueError('the marks file has no "changes" list')
    for i, c in enumerate(data['changes']):
        if not isinstance(c, dict):
            raise ValueError('change %d is not an object' % i)
        for k in MARK_KEYS:
            if k not in c:
                raise ValueError('change %d has no "%s"' % (i, k))
        for k in ('offset_s', 'tzutil_exit', 't_start_utc_ms', 't_end_utc_ms'):
            if isinstance(c[k], bool) or not isinstance(c[k], int):
                raise ValueError('change %d: "%s" is not an integer' % (i, k))
    return str(data.get('original_zone', '')), data['changes']


def fmt_off(seconds):
    return '%+d s' % seconds


def judge(samples, changes, tolerance_ms=TOLERANCE_MS):
    """Returns (ok, lines). `lines` are the printed lines; the last one starts with TZ-CHANGE:."""
    lines = []
    fails = []

    def fail(sentence):
        fails.append(sentence)

    if not changes:
        fail('the step made no zone change, so there is nothing to judge')

    # --- (c) did tzutil itself take effect? Judged first: a zone that was not changed makes every other number meaningless ------------------------
    for c in changes:
        if c['tzutil_exit'] != 0:
            fail('tzutil /s "%s" failed (exit code %d): the zone was not changed, so this run says nothing about a zone change' % (c['zone'], c['tzutil_exit']))
        elif c['zone_after'] != c['zone']:
            fail('tzutil /s "%s" returned 0 but tzutil /g then read back "%s": the zone was not changed, so this run says nothing about a zone change'
                 % (c['zone'], c['zone_after']))
    if fails:
        return _verdict(lines, fails)

    # --- the samples themselves: enough of them, in order; a pause is printed, not judged -------------------------------------------------------
    if len(samples) < MIN_SAMPLES:
        fail('only %d samples were read (at least %d are needed): the program did not run, or stopped early' % (len(samples), MIN_SAMPLES))
    for a, b in zip(samples, samples[1:]):
        if b.mono < a.mono:
            fail('the monotonic clock went back from %d ms to %d ms: the samples are not from one steady process' % (a.mono, b.mono))
            break
    gaps = [(b.mono - a.mono, a.mono) for a, b in zip(samples, samples[1:])]
    if samples:
        span = (samples[-1].mono - samples[0].mono) / 1000.0
        lines.append('TZ-CHANGE: %d samples over %.1f s, longest gap %d ms' % (len(samples), span, max(gaps)[0] if gaps else 0))
    if gaps and max(gaps)[0] > GAP_NOTE_MS:
        lines.append('TZ-CHANGE: note: the process paused for %d ms after monotonic %d ms (the interval is 100 ms); not a failure, the samples after each change are counted instead'
                     % max(gaps))
    if not samples:
        return _verdict(lines, fails)

    # --- the baseline: from the first sample up to the first mark AND up to the first sample whose UTC minus monotonic jumps ---------------------------
    # By position, not by time: after a UTC jump back, later samples can carry a UTC below the first mark and must not be taken into the baseline.
    # When the jump came so early that the marks (taken from the same clock) put the first mark before the first sample, the samples before the jump
    # are the baseline for (a), so that the jump is still named; the offset checks below need the real baseline and stop the run in that case.
    first_start = changes[0]['t_start_utc_ms']
    lead = []
    for s in samples:
        if abs(s.drift - samples[0].drift) > tolerance_ms:
            break
        lead.append(s)
    before = [s for s in lead if s.utc < first_start]
    if len(lead) < MIN_BASELINE_SAMPLES:
        fail('only %d samples were read before the first jump of UTC or the first change (at least %d are needed): the baseline is missing'
             % (len(lead), MIN_BASELINE_SAMPLES))
        return _verdict(lines, fails)
    basis = before if len(before) >= MIN_BASELINE_SAMPLES else lead
    base_offset = basis[0].offset
    base_drift = statistics.median(s.drift for s in basis)

    # --- (a) UTC steady against the monotonic clock, across every change, whatever the order of the marks -------------------------------------------
    first_bad = next((s for s in samples if abs(s.drift - base_drift) > tolerance_ms), None)
    worst = max(samples, key=lambda s: abs(s.drift - base_drift))
    worst_dev = worst.drift - base_drift
    lines.append('TZ-CHANGE: UTC minus monotonic: baseline %d ms (median of %d samples before the first change); largest deviation over the whole run %+d ms (limit +-%d ms)'
                 % (base_drift, len(basis), worst_dev, tolerance_ms))
    if first_bad is not None:
        dev = first_bad.drift - base_drift
        hint = ''
        prev = base_offset
        for c in changes:
            if c['offset_s'] != prev and abs(abs(dev) - abs(c['offset_s'] - prev) * 1000) <= tolerance_ms:
                hint = (' - the size of the %s change of the zone to "%s": if it came with that change, Windows moved the UTC clock together with the zone'
                        % (fmt_off(c['offset_s'] - prev), c['zone']))
                break
            prev = c['offset_s']
        fail('UTC did not stay steady against the monotonic clock: it moved by %+d ms (limit +-%d ms) at monotonic %d ms%s'
             % (dev, tolerance_ms, first_bad.mono, hint))
        if abs(worst_dev) > SCALE_LOST_MS:
            lines.append("TZ-CHANGE: the offset inside the process is not judged: UTC moved so far that the step's marks and the samples are no longer on one time scale")
            return _verdict(lines, fails)

    if len(before) < MIN_BASELINE_SAMPLES:
        fail('only %d samples were read before the first change (at least %d are needed): the baseline is missing' % (len(before), MIN_BASELINE_SAMPLES))
        return _verdict(lines, fails)

    # --- the marks, now that UTC is known to be steady enough to order them by -------------------------------------------------------------------
    bad_marks = False
    for i, c in enumerate(changes):
        if c['t_end_utc_ms'] < c['t_start_utc_ms']:
            fail('the mark of "%s" ends before it starts' % c['zone'])
            bad_marks = True
        if i and c['t_start_utc_ms'] < changes[i - 1]['t_end_utc_ms']:
            fail('the marks overlap: "%s" starts before "%s" has returned' % (c['zone'], changes[i - 1]['zone']))
            bad_marks = True
    if bad_marks:
        return _verdict(lines, fails)

    if any(s.offset != base_offset for s in before):
        fail('the offset changed before any tzutil call (%s)' % ', '.join(sorted({fmt_off(s.offset) for s in before})))
    if changes[0]['offset_s'] == base_offset:
        fail('the first zone "%s" has the offset the runner already had (%s): the change cannot be observed, choose another zone' % (changes[0]['zone'], fmt_off(base_offset)))

    # --- (b) the offset inside the running process, change by change ---------------------------------------------------------------------------------
    old = base_offset         # the offset the process reports before this change (what it really reported: after an unseen change, still the older one)
    zone_prev = base_offset   # the offset of the zone set before this change
    delays = []
    for i, c in enumerate(changes):
        new = c['offset_s']
        start, end = c['t_start_utc_ms'], c['t_end_utc_ms']
        bound = changes[i + 1]['t_start_utc_ms'] if i + 1 < len(changes) else None
        seg = [s for s in samples if s.utc >= start and (bound is None or s.utc < bound)]
        name = '"%s" (%s)' % (c['zone'], fmt_off(new))
        if new == zone_prev and i:
            fail('%s has the same offset as the zone before it (%s): the change cannot be observed' % (name, fmt_off(new)))
            continue
        zone_prev = new
        if not [s for s in seg if s.utc >= end]:
            fail('no sample was read after tzutil returned for %s: the program stopped or was lost before the change could be observed' % name)
            continue
        seen = None
        stray = None
        flipped = None
        for s in seg:
            if seen is not None and s.offset != new:
                flipped = flipped or s
            elif s.offset == new:
                seen = seen or s
            elif s.offset != old:
                stray = stray or s
        if stray is not None:
            fail('the process reported %s for %s: neither the old offset (%s) nor the new one' % (fmt_off(stray.offset), name, fmt_off(old)))
        if seen is None:
            kept = sorted({fmt_off(s.offset) for s in seg if s.utc >= end})
            last = max(s.utc for s in seg) - end
            fail('the new offset was NOT seen by the running Qt process within %d ms after tzutil set "%s": it kept reporting %s, not %s. '
                 'This is a finding, not a pass: a zone change did not reach a running process in that time' % (last, c['zone'], ', '.join(kept), fmt_off(new)))
        else:
            after_end = seen.utc - end
            after_start = seen.utc - start
            later = sum(1 for s in seg if s.utc > seen.utc)
            delays.append(after_end)
            lines.append('TZ-CHANGE: %s: tzutil exit 0, zone read back "%s"; the running process saw offset %s %d ms after tzutil returned (%d ms after it was started), '
                         'and %d more samples followed; UTC minus monotonic at that sample %+d ms'
                         % (name, c['zone_after'], fmt_off(new), after_end, after_start, later, seen.drift - base_drift))
            if flipped is not None:
                fail('the offset did not stay at %s after it was seen for %s: it read %s at monotonic %d ms' % (fmt_off(new), name, fmt_off(flipped.offset), flipped.mono))
            elif later < MIN_AFTER_SEEN:
                fail('only %d samples followed the first sample with the new offset for %s (at least %d are needed): "it stayed" is not shown'
                     % (later, name, MIN_AFTER_SEEN))
        old = new if seen is not None else seg[-1].offset
    return _verdict(lines, fails, max(delays) if delays else None)


def _verdict(lines, fails, largest_delay=None):
    if fails:
        for f in fails:
            lines.append('TZ-CHANGE: FAIL: %s' % f)
        return False, lines
    lines.append('TZ-CHANGE: PASS (UTC steady against the monotonic clock across every tzutil /s, and the new offset seen inside the running process each time; '
                 'largest delay %s ms after tzutil returned)' % largest_delay)
    return True, lines


def main(argv=None):
    ap = argparse.ArgumentParser(description='Judge the time zone change measurement (ruling 600).')
    ap.add_argument('--samples', required=True)
    ap.add_argument('--marks', required=True)
    ap.add_argument('--tolerance-ms', type=int, default=TOLERANCE_MS)
    args = ap.parse_args(argv)
    try:
        with open(args.samples, 'r', encoding='utf-8', errors='replace') as fh:
            samples = parse_samples(fh.read())
        with open(args.marks, 'r', encoding='utf-8-sig') as fh:
            _, changes = parse_marks(fh.read())
    except (OSError, ValueError) as e:
        print('TZ-CHANGE: cannot judge: %s' % e, file=sys.stderr)
        return 2
    ok, lines = judge(samples, changes, args.tolerance_ms)
    print('\n'.join(lines))
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
