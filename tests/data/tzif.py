"""Minimal TZif (RFC 8536) reader used only by the tests: UTC instant -> UTC offset.

It reads the v2+ 64-bit block and the POSIX TZ footer. It never guesses: past the last explicit transition the
footer rule is evaluated, and if there is neither a transition nor a footer that covers the instant it raises
TzifError (it does NOT fall back to the last ttinfo).
"""
import bisect
import struct
from datetime import date, timedelta


class TzifError(Exception):
    pass


def _days_from_civil(y, m, d):
    return (date(y, m, d) - date(1970, 1, 1)).days


class PosixTz:
    """std offset [dst [offset] [,start[/time],end[/time]]] -> offset_at(utc_seconds)."""

    def __init__(self, s):
        self.text = s
        self.pos = 0
        self.std_name = self._name()
        self.std_off = -self._offset()  # POSIX offsets are west-positive; we want seconds east of UTC
        self.dst_name = None
        self.rules = None
        self.dst_off = None
        if self.pos < len(s):
            self.dst_name = self._name()
            if self.pos < len(s) and s[self.pos] != ",":
                self.dst_off = -self._offset()
            else:
                self.dst_off = self.std_off + 3600
            if self.pos >= len(s) or s[self.pos] != ",":
                raise TzifError(f"footer {s!r}: DST without rule (implementation-defined rule not supported)")
            self.pos += 1
            start = self._rule()
            if s[self.pos] != ",":
                raise TzifError(f"footer {s!r}: missing end rule")
            self.pos += 1
            end = self._rule()
            if self.pos != len(s):
                raise TzifError(f"footer {s!r}: trailing text")
            self.rules = (start, end)
        elif self.pos != len(s):
            raise TzifError(f"footer {s!r}: trailing text")

    def _name(self):
        s = self.text
        if s[self.pos] == "<":
            e = s.index(">", self.pos)
            n = s[self.pos + 1:e]
            self.pos = e + 1
            return n
        st = self.pos
        while self.pos < len(s) and s[self.pos].isalpha():
            self.pos += 1
        if self.pos - st < 3:
            raise TzifError(f"footer {s!r}: bad zone name")
        return s[st:self.pos]

    def _hms(self):
        s = self.text
        sign = 1
        if s[self.pos] in "+-":
            sign = -1 if s[self.pos] == "-" else 1
            self.pos += 1
        parts = []
        while True:
            st = self.pos
            while self.pos < len(s) and s[self.pos].isdigit():
                self.pos += 1
            if st == self.pos:
                raise TzifError(f"footer {s!r}: expected digits at {self.pos}")
            parts.append(int(s[st:self.pos]))
            if self.pos < len(s) and s[self.pos] == ":" and len(parts) < 3:
                self.pos += 1
                continue
            break
        while len(parts) < 3:
            parts.append(0)
        return sign * (parts[0] * 3600 + parts[1] * 60 + parts[2])

    def _offset(self):
        return self._hms()

    def _rule(self):
        s = self.text
        if s[self.pos] == "M":
            self.pos += 1
            vals = []
            for _ in range(3):
                st = self.pos
                while self.pos < len(s) and s[self.pos].isdigit():
                    self.pos += 1
                vals.append(int(s[st:self.pos]))
                if len(vals) < 3:
                    if s[self.pos] != ".":
                        raise TzifError(f"footer {s!r}: bad Mm.w.d")
                    self.pos += 1
            kind = ("M", vals[0], vals[1], vals[2])
        elif s[self.pos] == "J":
            self.pos += 1
            st = self.pos
            while self.pos < len(s) and s[self.pos].isdigit():
                self.pos += 1
            kind = ("J", int(s[st:self.pos]))
        else:
            st = self.pos
            while self.pos < len(s) and s[self.pos].isdigit():
                self.pos += 1
            kind = ("N", int(s[st:self.pos]))
        t = 7200
        if self.pos < len(s) and s[self.pos] == "/":
            self.pos += 1
            t = self._hms()
        return kind + (t,)

    @staticmethod
    def _rule_local_seconds(rule, year):
        """seconds since 1970-01-01 of the rule's local wall time in `year` (not yet shifted to UTC)."""
        kind, *args = rule
        tod = args[-1]
        if kind == "M":
            m, w, d = args[0], args[1], args[2]
            first = date(year, m, 1)
            wd = (first.weekday() + 1) % 7  # 0 = Sunday
            day = 1 + (d - wd) % 7 + (w - 1) * 7
            # last week (w == 5) means the last such weekday of the month
            nxt = date(year + (m == 12), m % 12 + 1, 1)
            ml = (nxt - first).days
            while day > ml:
                day -= 7
            days = _days_from_civil(year, m, day)
        elif kind == "J":  # 1..365, Feb 29 never counted
            n = args[0]
            leap = (year % 4 == 0 and year % 100 != 0) or year % 400 == 0
            days = _days_from_civil(year, 1, 1) + (n - 1) + (1 if leap and n >= 60 else 0)
        else:  # 0..365, Feb 29 counted
            days = _days_from_civil(year, 1, 1) + args[0]
        return days * 86400 + tod

    def offset_at(self, t):
        if self.rules is None:
            return self.std_off
        year = (date(1970, 1, 1) + timedelta(seconds=t + self.std_off)).year
        events = []
        for y in (year - 1, year, year + 1):
            s_local = self._rule_local_seconds(self.rules[0], y)
            e_local = self._rule_local_seconds(self.rules[1], y)
            events.append((s_local - self.std_off, self.dst_off))  # DST starts, local time is standard time
            events.append((e_local - self.dst_off, self.std_off))  # DST ends, local time is DST time
        events.sort()
        cur = None
        for at, off in events:
            if at <= t:
                cur = off
            else:
                break
        if cur is None:
            raise TzifError("footer evaluation before the first computed event")
        return cur


class Tzif:
    def __init__(self, data, name="?"):
        self.name = name
        if data[:4] != b"TZif":
            raise TzifError(f"{name}: bad magic")
        ver = data[4:5]
        if ver in (b"\0", b""):
            raise TzifError(f"{name}: v1 file, 64-bit data required")

        def counts(off):
            return struct.unpack(">6l", data[off + 20:off + 44])

        isut, isstd, leap, timecnt, typecnt, charcnt = counts(0)
        v1len = timecnt * 4 + timecnt + typecnt * 6 + charcnt + leap * 8 + isstd + isut
        off = 44 + v1len
        if data[off:off + 4] != b"TZif":
            raise TzifError(f"{name}: no v2 header")
        isut, isstd, leap, timecnt, typecnt, charcnt = counts(off)
        p = off + 44
        self.trans = list(struct.unpack(f">{timecnt}q", data[p:p + 8 * timecnt])); p += 8 * timecnt
        self.idx = list(data[p:p + timecnt]); p += timecnt
        self.types = []
        for i in range(typecnt):
            utoff, isdst, abbr = struct.unpack(">lBB", data[p:p + 6]); p += 6
            self.types.append((utoff, isdst, abbr))
        p += charcnt + leap * 12 + isstd + isut
        tail = data[p:]
        if not (tail.startswith(b"\n") and tail.endswith(b"\n")):
            raise TzifError(f"{name}: malformed footer {tail!r}")
        foot = tail[1:-1].decode("ascii")
        self.footer_text = foot
        self.footer = PosixTz(foot) if foot else None
        if any(not (0 <= i < typecnt) for i in self.idx):
            raise TzifError(f"{name}: bad type index")
        if timecnt == 0 and typecnt < 1:
            raise TzifError(f"{name}: no types")

    def offset_at(self, t, force_footer_from=None):
        """UTC offset (seconds east) at UTC instant t (integer seconds)."""
        if self.footer and force_footer_from is not None and t >= force_footer_from:
            return self.footer.offset_at(t)
        if not self.trans:
            if self.footer:
                return self.footer.offset_at(t)
            if len(self.types) == 1:
                return self.types[0][0]
            raise TzifError(f"{self.name}: no transitions and no footer")
        if t < self.trans[0]:
            return self.types[0][0]
        i = bisect.bisect_right(self.trans, t) - 1
        if i == len(self.trans) - 1:
            # at or after the last explicit transition the footer rule governs
            if not self.footer:
                raise TzifError(f"{self.name}: instant {t} is past the last transition and the file has no footer")
            return self.footer.offset_at(t)
        return self.types[self.idx[i]][0]

    def offset_changes(self, lo, hi):
        """[(utc, before, after)] for table transitions in [lo, hi) where the UTC offset really changes."""
        out = []
        for i, tt in enumerate(self.trans):
            if lo <= tt < hi:
                before = self.types[self.idx[i - 1]][0] if i > 0 else self.types[0][0]
                after = self.types[self.idx[i]][0]
                if before != after:
                    out.append((tt, before, after))
        return out
