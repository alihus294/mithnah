"""Results of an acceptance run: every step ends as pass, fail, waits (WAITS FOR COMMIT 3: the app lacks something 7-INT commit 3 adds) or skip
(NOT RUN HERE: the machine lacks something, e.g. Windows). Nothing is ever skipped silently; waits and skip are never a pass."""
import json
import os
import time


class Step:
    def __init__(self, name, title):
        self.name, self.title = name, title
        self.status = "pass"      # pass | fail | waits | skip
        self.notes = []
        self.checks = []          # (ok, text)
        self.data = {}
        self.t0 = time.monotonic()
        self.seconds = None

    def check(self, ok, text):
        self.checks.append((bool(ok), text))
        if not ok:
            self.status = "fail"
        print(("  PASS  " if ok else "  FAIL  ") + text, flush=True)
        return bool(ok)

    def note(self, text):
        self.notes.append(text)
        print("  INFO  " + text, flush=True)

    def waits(self, text):
        if self.status not in ("fail",):
            self.status = "waits"
        self.notes.append(text)
        print("  WAITS " + text, flush=True)

    def skip(self, text):
        """The step cannot run on this machine (never on the Windows CI runner). Not a pass; `--require-all` makes it a failure."""
        if self.status == "pass":
            self.status = "skip"
        self.notes.append(text)
        print("  SKIP  NOT RUN HERE: " + text, flush=True)


class Report:
    def __init__(self, out_dir):
        self.out_dir = out_dir
        self.steps = []
        os.makedirs(out_dir, exist_ok=True)

    def begin(self, name, title):
        print("=== %s: %s" % (name, title), flush=True)
        st = Step(name, title)
        self.steps.append(st)
        return st

    def end(self, st):
        st.seconds = round(time.monotonic() - st.t0, 1)
        print("=== %s -> %s (%.1f s)" % (st.name, st.status.upper(), st.seconds), flush=True)
        self.write()

    def counts(self):
        c = {"pass": 0, "fail": 0, "waits": 0, "skip": 0}
        for s in self.steps:
            c[s.status] += 1
        return c

    def write(self):
        data = [{"name": s.name, "title": s.title, "status": s.status, "seconds": s.seconds, "notes": s.notes, "checks": [{"ok": o, "text": t} for o, t in s.checks],
                 "data": s.data} for s in self.steps]
        with open(os.path.join(self.out_dir, "acceptance.json"), "w", encoding="utf-8") as f:
            json.dump({"counts": self.counts(), "steps": data}, f, indent=1, ensure_ascii=False)
        lines = ["| step | result | what |", "|---|---|---|"]
        for s in self.steps:
            res = {"pass": "pass", "fail": "**FAIL**", "waits": "**WAITS FOR COMMIT 3**", "skip": "**NOT RUN HERE**"}[s.status]
            what = "; ".join(s.notes[:2]) if s.status in ("waits", "skip") else ("%d checks" % len(s.checks))
            lines.append("| %s | %s | %s |" % (s.title, res, what.replace("|", "/")))
        with open(os.path.join(self.out_dir, "acceptance.md"), "w", encoding="utf-8") as f:
            f.write("\n".join(lines) + "\n")
        return "\n".join(lines)
