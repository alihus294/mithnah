"""The city-weak step's measuring pieces (plan 3 of 1.0.2, rulings 469-480), kept apart from the step so that they run anywhere and have unit tests.

What is measured: how long the wall's UI thread could not answer while a phone asked for a city search. A second connection (the probe) asks
`state.get` at a fixed, slow rate and notes when each question was sent and when its own answer came; the longest stretch between two answers
is how long the thread was busy. Why the rate is slow: the server gives each connection 10 messages a second with a burst of 20 (remote/protocol/
README.md 7.2). The 1.0.0 probe asked every 20 ms, spent that bucket in half a second, was then refused without a `re` and heard nothing for the
whole search: "0 ms blocked" was measured over a silent probe. Here the probe sends at most 8 a second, counts an answer only when it is the
`state.snapshot` with `re` equal to its own id, and any `error` on its connection makes the pass "not measured".

Every clock here is time.perf_counter(): on Windows time.monotonic() ticks every 15.6 ms.
"""
import socket
import threading
import time

PROBE_INTERVAL_S = 0.125          # 8 questions a second at most, under the per-connection limit of 10 a second
PROBE_REPLY_TIMEOUT_S = 5.0
MIN_ANSWERS = 5                   # a pass is measured only when this many answers fall inside its window
MIN_WINDOW_S = 0.7
MAX_GAP_MS = 250                  # the limit of ruling 126; never raised


class ProbeError(Exception):
    pass


class Probe(threading.Thread):
    """Asks `state.get` on its own connection `ph` every `interval` seconds until stop(). `stamps` = [(sent, answered or None)] in `clock` seconds.
    A reply counts only when it is `state.snapshot` with `re` == the id of that question. Any `error` frame (with or without `re`), a closed
    connection or a socket error sets `error` and ends the probe: the pass is then "not measured"."""

    def __init__(self, ph, interval=PROBE_INTERVAL_S, clock=time.perf_counter, sleep=time.sleep, reply_timeout=PROBE_REPLY_TIMEOUT_S):
        super().__init__(daemon=True)
        self.ph, self.interval, self.clock, self.sleep, self.reply_timeout = ph, interval, clock, sleep, reply_timeout
        self.stamps = []
        self.error = None
        self.first_sent = threading.Event()
        self.first_sent_at = None   # clock time of the first question: the start of a cold window
        self._halt = threading.Event()

    def stop(self):
        self._halt.set()

    def run(self):
        next_at = self.clock()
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
            if self.error:
                return
            next_at = sent + self.interval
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
