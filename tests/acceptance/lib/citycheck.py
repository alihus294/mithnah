"""The city-weak step's measuring pieces (plan 3 of 1.0.2, rulings 469-480), kept apart from the step so that they run anywhere and have unit tests.

What is measured: how long the wall's UI thread could not answer while a phone asked for a city search. A second connection (the probe) asks
`state.get` at a fixed, slow rate and notes when each question was sent and when its own answer came; the longest stretch between two answers
is how long the thread was busy. Why the rate is slow: the server gives each connection 10 messages a second with a burst of 20 (remote/protocol/
README.md 7.2). The 1.0.0 probe asked every 20 ms, spent that bucket in half a second, was then refused without a `re` and heard nothing for the
whole search: "0 ms blocked" was measured over a silent probe. Here the probe sends at most 8 a second, counts an answer only when it is the
`state.snapshot` with `re` equal to its own id, and any `error` on its connection makes the pass "not measured".

Every clock here is time.perf_counter(): on Windows time.monotonic() ticks every 15.6 ms.
"""
import datetime
import socket
import threading
import time

PROBE_INTERVAL_S = 0.125          # 8 questions a second at most, under the per-connection limit of 10 a second
PROBE_REPLY_TIMEOUT_S = 5.0
MIN_ANSWERS = 5                   # a pass is measured only when this many answers fall inside its window
MIN_WINDOW_S = 0.7
MAX_GAP_MS = 250                  # the limit of ruling 126; never raised

# The uncapped cold pass (ruling 506): the read of the city list is placed on the probe's clock from the wall's own log line.
FAST_INTERVAL_S = 0.06            # a probe every 60 ms while the read runs ...
FAST_PHASE_S = 2.4                # ... for this long: 40 probes + the auth.resume = 41 messages, against a bucket of 20 + 10/s (README 7.2) that holds 44 at 2.4 s (see Probe)
READ_MIN_MS = 80                  # a read shorter than this is not measured
READ_ANSWER_MS = 20               # every probe sent inside the read is answered within this
READ_PLACE_SLACK_S = 0.15         # the read may begin a little before the first probe (it starts when the app is up), not more
CLOCK_TICK_S = 0.016              # the coarsest clock a log stamp can come from (Windows: 15.6 ms); the stamp is truncated to its tick


class ProbeError(Exception):
    pass


class Probe(threading.Thread):
    """Asks `state.get` on its own connection `ph` every `interval` seconds until stop(). `stamps` = [(sent, answered or None)] in `clock` seconds.
    A reply counts only when it is `state.snapshot` with `re` == the id of that question. Any `error` frame (with or without `re`), a closed
    connection or a socket error sets `error` and ends the probe: the pass is then "not measured"."""

    def __init__(self, ph, interval=PROBE_INTERVAL_S, clock=time.perf_counter, sleep=time.sleep, reply_timeout=PROBE_REPLY_TIMEOUT_S,
                 fast_interval=None, fast_s=0.0):
        """`fast_interval`, `fast_s`: asks every `fast_interval` for the first `fast_s` seconds after the first question, then every `interval`. The
        fast phase must stay inside the bucket: with k = fast_interval, n = t/k + 2 messages (the auth.resume too) by time t against 20 + 10 t."""
        super().__init__(daemon=True)
        self.ph, self.interval, self.clock, self.sleep, self.reply_timeout = ph, interval, clock, sleep, reply_timeout
        self.fast_interval, self.fast_s = fast_interval, fast_s
        self.intervals = []         # the pause meant before each question (0 for the first): what `longest_gap_ms_cadence` takes off a silence
        self.stamps = []
        self.error = None
        self.first_sent = threading.Event()
        self.first_sent_at = None   # clock time of the first question: the start of a cold window
        self._halt = threading.Event()

    def stop(self):
        self._halt.set()

    def _pause_after(self, sent):
        """The pause before the next question: the fast one while the first `fast_s` seconds last."""
        if self.fast_interval is not None and self.first_sent_at is not None and sent - self.first_sent_at < self.fast_s:
            return self.fast_interval
        return self.interval

    def run(self):
        next_at = self.clock()
        pause = 0.0
        while not self._halt.is_set():
            now = self.clock()
            if now < next_at:
                self.sleep(min(next_at - now, 0.02))
                continue
            sent = self.clock()
            try:
                id_ = self.ph.send("state.get", {})
            except Exception as e:   # a closed or broken connection
                self.error = "send failed: %s" % e
                return
            if self.first_sent_at is None:
                self.first_sent_at = sent
            self.first_sent.set()
            answered = self._wait_for(id_, sent)
            self.stamps.append((sent, answered))
            self.intervals.append(pause)
            if self.error:
                return
            pause = self._pause_after(sent)
            next_at = sent + pause
            self.ph.pushes.clear()

    def _wait_for(self, id_, sent):
        """The clock time of the answer to `id_`, or None (timed out, or the probe failed: `error` is then set)."""
        end = sent + self.reply_timeout
        while True:
            left = end - self.clock()
            if left <= 0:
                return None
            try:
                m = self.ph.recv(timeout=left)
            except Exception as e:
                if isinstance(e, (socket.timeout, TimeoutError)):
                    return None
                self.error = "connection: %s" % e
                return None
            if m.get("type") == "error":
                p = m.get("payload", {})
                self.error = "error %s on the probe's connection (re=%s)" % (p.get("code"), m.get("re"))
                return None
            if m.get("type") == "state.snapshot" and m.get("re") == id_:
                return self.clock()


def longest_gap_ms(answers, w0, w1, interval=PROBE_INTERVAL_S):
    """The longest time the wall went without answering inside the window [w0, w1], minus the probe's own interval (ms, never below 0).
    `answers` are the clock times of the answered questions. The stretches counted: from the last answer at or before w0 (w0 itself when there was
    none) through each answer inside the window, and from the last of them to w1 (the end of the window counts: a wall still busy at the end
    has not answered yet)."""
    inside = sorted(a for a in answers if w0 < a <= w1)
    before = [a for a in answers if a <= w0]
    points = [max(before) if before else w0] + inside + [w1]
    gap = max(b - a for a, b in zip(points, points[1:]))
    return round(max(gap - interval, 0) * 1000)


def judge_window(stamps, w0, w1, error=None, first_busy_at=None, interval=PROBE_INTERVAL_S):
    """Is this pass measured, and if so how long was the wall silent? Returns a dict:
    measured (bool), reason (why not, else ""), gap_ms (or None), answers (inside the window), unanswered (questions sent inside the window that never
    got their answer), window_ms.
    Not measured when: the probe's connection had an error (rate_limited above all); the window is under 700 ms; fewer than 5 answers fall inside it;
    a question sent inside it was never answered; or (when `first_busy_at` is given) no probe sent before the first Busy was answered.
    The Busy rule judges on SEND time: the probe stamps its answers on its own thread after parsing a large snapshot, the main thread stamps the Busy after a
    tiny error frame, so on a capped wall the Busy stamp can come first although the probe was alive from the start (ruling 471's intent)."""
    answers = [b for _a, b in stamps if b is not None]
    inside = [b for b in answers if w0 <= b <= w1]
    unanswered = sum(1 for a, b in stamps if b is None and w0 <= a <= w1)
    out = {"measured": False, "reason": "", "gap_ms": None, "answers": len(inside), "unanswered": unanswered, "window_ms": round((w1 - w0) * 1000)}
    if error:
        out["reason"] = "the probe's connection failed: %s" % error
    elif w1 - w0 < MIN_WINDOW_S:
        out["reason"] = "the window is %d ms, under %d ms" % (out["window_ms"], MIN_WINDOW_S * 1000)
    elif len(inside) < MIN_ANSWERS:
        out["reason"] = "only %d answered probes inside the window (at least %d needed)" % (len(inside), MIN_ANSWERS)
    elif unanswered:
        out["reason"] = "%d probe(s) sent inside the window never got their answer" % unanswered
    elif first_busy_at is not None and not any(w0 <= a < first_busy_at and b is not None for a, b in stamps):
        out["reason"] = "no probe sent before the first Busy was answered"
    else:
        out["measured"] = True
        out["gap_ms"] = longest_gap_ms(answers, w0, w1, interval)
    return out


def longest_gap_ms_cadence(stamps, intervals, w0, w1):
    """`longest_gap_ms` for a probe whose pause changed (Probe with a fast phase): each stretch between two answers has its own question's pause taken off.
    The stretches: from the last answer at or before w0 (w0 itself when none) through every answer inside (w0, w1], then to w1; the closing one has
    the pause of the last question. `stamps` and `intervals` are the probe's (parallel lists)."""
    answered = [(b, intervals[i] if i < len(intervals) else PROBE_INTERVAL_S) for i, (_a, b) in enumerate(stamps) if b is not None]
    before = [t for t, _p in answered if t <= w0]
    inside = [(t, p) for t, p in answered if w0 < t <= w1]
    points = [(max(before) if before else w0, 0.0)] + inside + [(w1, inside[-1][1] if inside else PROBE_INTERVAL_S)]
    gap = max(b[0] - a[0] - b[1] for a, b in zip(points, points[1:]))
    return round(max(gap, 0) * 1000)


def log_stamp_to_epoch(stamp):
    """"2026-12-12T10:11:12.345Z" (the wall's log: UTC, milliseconds) as seconds since the epoch."""
    return datetime.datetime.strptime(stamp, "%Y-%m-%dT%H:%M:%S.%fZ").replace(tzinfo=datetime.timezone.utc).timestamp()


def sync_clocks(wall=time.time, perf=time.perf_counter, limit_s=0.1):
    """One pair (epoch seconds, perf_counter seconds) that belong together to within a hair: waits for the wall clock to tick (Windows: every 15.6 ms)
    and reads the perf clock at once, so the pair does not carry the tick's phase. Used to put perf_counter stamps on the wall's log clock."""
    first = wall()
    end = perf() + limit_s
    while True:
        w, p = wall(), perf()
        if w != first or p > end:
            return w, p


def place_read(log_stamp, read_ms, wall0, perf0):
    """Where the city list's read was on the probe's clock (perf_counter), from the wall's log line `event=city.list result=ready ms=<read_ms>`.
    The line is written by the worker as the read ends, so the end is the stamp's time, plus up to one clock tick (the stamp is cut to the tick);
    the start is the end minus the read's duration. (wall0, perf0) is one pair from `sync_clocks`. Returns (sure_start, sure_end): the span that was
    certainly inside the read, whatever the tick (it is `read_ms - tick` long)."""
    end_lo = perf0 + (log_stamp_to_epoch(log_stamp) - wall0)
    return end_lo + CLOCK_TICK_S - read_ms / 1000.0, end_lo


def judge_read(stamps, intervals, w0, w1, read_ms, sure_start, sure_end, error=None, first_busy_at=None):
    """The uncapped cold pass (ruling 506). Not measured (reason says why) unless: the probe's connection had no error and the window passes `judge_window`'s
    rules; the wall logged the read (read_ms not None) and it took at least 80 ms; its placed span lies in the window (sure_start no earlier than 150 ms before w0,
    sure_end no later than w1: otherwise the placement is wrong); and at least one probe was sent inside the read (sure_start..sure_end).
    Measured: `slow` = the probes sent inside the read that were not answered within 20 ms (None counted as slow), `gap_ms` the longest silence of the whole
    window, the cadence of the probe taken off. The hard rules: no `slow`, `gap_ms` <= 250. Returns a dict (all JSON)."""
    base = judge_window(stamps, w0, w1, error, first_busy_at)
    inside = [(a, b) for a, b in stamps if sure_start <= a <= sure_end] if read_ms is not None else []
    out = {"measured": False, "reason": "", "read_ms": read_ms, "probes_inside_read": len(inside), "slow": [], "max_latency_ms": None, "gap_ms": None,
           "window_ms": base["window_ms"], "answers": base["answers"], "unanswered": base["unanswered"],
           "read_window_ms": None if read_ms is None else [round((sure_start - w0) * 1000), round((sure_end - w0) * 1000)]}
    if not base["measured"]:
        out["reason"] = base["reason"]
    elif read_ms is None:
        out["reason"] = "the wall's log has no 'event=city.list result=ready' line for this read"
    elif read_ms < READ_MIN_MS:
        out["reason"] = "the read took %d ms, under %d ms: too short to see anything" % (read_ms, READ_MIN_MS)
    elif sure_start < w0 - READ_PLACE_SLACK_S or sure_end > w1:
        out["reason"] = "the read, placed from its log stamp, falls outside the probe's window (a wrong placement, not a measurement)"
    elif not inside:
        out["reason"] = "no probe was sent inside the read (%d ms, placed from its log stamp)" % read_ms
    else:
        out["measured"] = True
        lat = [None if b is None else round((b - a) * 1000, 1) for a, b in inside]
        out["slow"] = [[round((a - w0) * 1000), l] for (a, _b), l in zip(inside, lat) if l is None or l > READ_ANSWER_MS]
        out["max_latency_ms"] = None if None in lat else max(lat)
        out["gap_ms"] = longest_gap_ms_cadence(stamps, intervals, w0, w1)
    return out


def search_cities_retrying(ph, query, limit=10, wait_s=60.0, request_timeout=60, clock=time.perf_counter, sleep=time.sleep, on_busy=None):
    """location.searchCities; while the wall answers `busy` (the city list is still being read in the background) it asks again after the wall's own
    retryAfterSec, for at most `wait_s`. Returns (reply, busy): `busy` lists the retryAfterSec of every Busy shown. `on_busy(clock_time, retryAfterSec)`
    is called when one arrives. The request is `ph.request`: sent, then read until the reply carrying its own id."""
    start = clock()
    busy = []
    while True:
        r = ph.request("location.searchCities", {"query": query, "limit": limit}, timeout=request_timeout)
        p = r.get("payload", {}) if r.get("type") == "error" else {}
        if p.get("code") != "busy":
            return r, busy
        busy.append(p.get("retryAfterSec"))
        if on_busy:
            on_busy(clock(), p.get("retryAfterSec"))
        if clock() - start >= wait_s:
            return r, busy
        sleep(max(1, min(int(p.get("retryAfterSec") or 2), 10)))


def stamps_ms(stamps, origin):
    """For the artifact: each (sent, answered) as milliseconds after `origin`, answered None when it never came."""
    return [[round((a - origin) * 1000), None if b is None else round((b - origin) * 1000)] for a, b in stamps]
