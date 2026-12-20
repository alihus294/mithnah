#!/usr/bin/env python3
"""Glossary lint (ruling 461): finds the retired Arabic words of docs/rebuild/GLOSSARY.md in the shipped strings.

  glossary_lint.py [--strict | --report-only] [--root DIR] [--glossary FILE] [--no-summary]

The rules are NOT kept here. They are the tab-separated block in section 6 of docs/rebuild/GLOSSARY.md (the ```text fence whose first line starts
with "# id<TAB>scope"), read at every run: one source, no second copy. Five columns per rule:
  id | scope (S = string literals of app core remote launcher packaging/nsis, and the NAMED KEYS of content/data/methods.json; D = the three docs; P = only the phone page and its protocol messages)
     | path filter (regex on the file path, applies to S units only, - = all) | regex (Python re) | exempt (regex on "path:line:text", - = none)
What is read, by file type:
  .cpp  string literals "..." with the comments removed          .js    "..." and '...' with the comments removed
  .html attribute values (placeholder title aria-label alt value content) and the text between tags, comments removed
  .json .nsi  "..." as they stand                                docs/FOR-MOSQUE-OPERATORS.md, docs/CARD-AR.md and docs/card/card-ar.html  every line with an Arabic letter
  content/data/methods.json  only the values of the keys in NAMED_KEYS (ruling 493), never every string of the file
Only a literal or line that holds an Arabic-script character is looked at. A line is reported once per rule; a line a rule's exempt regex matches is
counted as exempt and not printed.

A rule's regex may name the text to show in a hit with a group (?P<hit>...); without one the whole match is shown. (Used where the match must look at the
whole string, as the rule of ruling 525 does, but only one phrase in it is the offender.)

Output: one line per hit, "path:line: Gnn: retired «x» -> «y»" (x the text that matched, y the term the glossary chose for that row), then a summary line.
Exit 0 by default (report-only until 1.0.4); 1 when there is any hit and the lint is failing; 2 for a usage or glossary-block problem.

HOW THE LINT IS MADE FAILING (one change, nothing else to edit): set FAIL_ON_HITS = True below. The ci step (.github/workflows/ci.yml, "Glossary lint")
runs `python3 tools/ci/glossary_lint.py` with no flag, so that one constant turns it from report-only into failing. The flags override the constant for a
single run: --strict fails on any hit, --report-only never fails on a hit (a crash, an unreadable glossary or a file that is not UTF-8 still exits 2).
FAIL_ON_HITS is False in 1.0.4 lane L: the lint reports and does not fail ci until the words lanes have changed the strings.
When GITHUB_STEP_SUMMARY is set a markdown summary is appended to that file.
Python 3.8+, standard library only.
"""
import html
import json
import os
import re
import sys

FAIL_ON_HITS = False   # False = report-only (exit 0 whatever is found); True = exit 1 on any hit. The single switch that makes ci fail (see the header).
ARABIC = re.compile("[؀-ۿ]")
ROOTS = ("app", "core", "remote", "launcher", "packaging/nsis")
EXTS = (".cpp", ".js", ".html", ".json", ".nsi")
DOCS = ("docs/FOR-MOSQUE-OPERATORS.md", "docs/CARD-AR.md", "docs/card/card-ar.html")
# Scope S also reads these keys of these content files, and nothing else in them (ruling 493). methods.json: "ar" is the Arabic label of a
# calculation method and of a madhab (the Settings screen shows it); its "description" is English developer text with two Arabic quotes, not shown.
# cities.json, countries-ar.json, marjas.json, the region profiles and content/decks/* are out (proper nouns, religious text: GLOSSARY section 6).
NAMED_KEYS = {"content/data/methods.json": ("ar",)}
GLOSSARY = "docs/rebuild/GLOSSARY.md"
HEADER = "# id\tscope\t"
COLUMNS = 5
SUMMARY_MAX_LINES = 400


def strip_comments_cpp(s):
    """Remove // and /* */ comments outside quoted text; newlines are kept so line numbers stay right."""
    out = []
    i = 0
    n = len(s)
    q = None
    while i < n:
        c = s[i]
        if q:
            out.append(c)
            if c == "\\" and i + 1 < n:
                out.append(s[i + 1])
                i += 2
                continue
            if c == q:
                q = None
            i += 1
            continue
        if c in "\"'":
            q = c
            out.append(c)
            i += 1
            continue
        if s.startswith("//", i):
            j = s.find("\n", i)
            i = n if j < 0 else j
            continue
        if s.startswith("/*", i):
            j = s.find("*/", i + 2)
            j = n - 2 if j < 0 else j
            out.append("\n" * s.count("\n", i, j))
            i = j + 2
            continue
        out.append(c)
        i += 1
    return "".join(out)


def literals(text, single_quote):
    """(line, content) of the string literals that hold an Arabic-script character."""
    res = []
    i = 0
    n = len(text)
    line = 1
    while i < n:
        c = text[i]
        if c == "\n":
            line += 1
            i += 1
            continue
        if c == '"' or (single_quote and c == "'"):
            q = c
            j = i + 1
            buf = []
            ln = line
            spliced = 0   # a backslash-newline continues the literal on the next line: the lines it eats still count
            while j < n and text[j] != q and text[j] != "\n":
                if text[j] == "\\" and j + 1 < n:
                    buf.append(text[j:j + 2])
                    if text[j + 1] == "\n":
                        spliced += 1
                    j += 2
                    continue
                buf.append(text[j])
                j += 1
            if j < n and text[j] == q:
                s = "".join(buf)
                if ARABIC.search(s):
                    res.append((ln, s))
                line += spliced
                i = j + 1
                continue
            i += 1
            continue
        i += 1
    return res


def html_units(text):
    res = []
    text2 = re.sub(r"<!--.*?-->", lambda m: "\n" * m.group(0).count("\n"), text, flags=re.S)
    for ln, l in enumerate(text2.split("\n"), 1):
        for m in re.finditer(r'(?:placeholder|title|aria-label|alt|value|content)="([^"]*)"', l):
            if ARABIC.search(m.group(1)):
                res.append((ln, m.group(1)))
        for m in re.finditer(r">([^<>]+)<", l):
            if ARABIC.search(m.group(1)):
                res.append((ln, m.group(1)))
        m = re.match(r"^\s*([^<>]+)$", l)   # text that starts a line (a multi-line element)
        if m and ARABIC.search(m.group(1)):
            res.append((ln, m.group(1)))
    return res


def named_key_units(text, keys):
    """(line, value) of every "key": "value" pair of the named keys that holds an Arabic letter (one pair per line as the content files are written)."""
    res = []
    rx = re.compile(r'"(?:%s)"\s*:\s*("(?:[^"\\]|\\.)*")' % "|".join(re.escape(k) for k in keys))
    for ln, l in enumerate(text.split("\n"), 1):
        for m in rx.finditer(l):
            try:
                v = json.loads(m.group(1))
            except ValueError:
                v = m.group(1)[1:-1]
            if ARABIC.search(v):
                res.append((ln, v))
    return res


def scope_files(root):
    fs = []
    for top in ROOTS:
        for r, dirs, files in os.walk(os.path.join(root, top)):
            rel = os.path.relpath(r, root).replace(os.sep, "/")
            if rel.startswith("remote/protocol/examples") or rel.startswith("remote/server/testhost") or "node_modules" in rel:
                dirs[:] = []
                continue
            for f in files:
                if f.endswith(EXTS):
                    fs.append(rel + "/" + f)
    return sorted(fs)


class DecodeError(Exception):
    """A file in scope is not UTF-8."""


def warn(msg):
    sys.stderr.write("glossary-lint: warning: %s\n" % msg)


def read(root, rel):
    try:
        with open(os.path.join(root, rel), encoding="utf-8") as f:
            return f.read()
    except UnicodeDecodeError:
        raise DecodeError(rel)


def collect_units(root):
    """[(kind, path, line, text)]: kind S = a string of a shipped source file or a named key of a content file, D = a line of one of the three docs."""
    return collect(root)[0]


def collect(root):
    """(units, number of files read). Raises DecodeError for a file that is not UTF-8; a missing doc is a warning."""
    units = []
    nfiles = 0
    for p in scope_files(root):
        nfiles += 1
        t = read(root, p)
        if p.endswith(".cpp"):
            found = literals(strip_comments_cpp(t), False)
        elif p.endswith(".js"):
            found = literals(strip_comments_cpp(t), True)
        elif p.endswith(".html"):
            found = html_units(t)
        else:
            found = literals(t, False)
        for ln, s in found:
            units.append(("S", p, ln, s))
    for p, keys in sorted(NAMED_KEYS.items()):
        if not os.path.isfile(os.path.join(root, p)):
            warn("%s not found under %s, its named keys are not checked" % (p, root))
            continue
        nfiles += 1
        for ln, v in named_key_units(read(root, p), keys):
            units.append(("S", p, ln, v))
    for p in DOCS:
        if not os.path.isfile(os.path.join(root, p)):
            warn("%s not found under %s, its lines are not checked" % (p, root))
            continue
        nfiles += 1
        for ln, l in enumerate(read(root, p).split("\n"), 1):
            if ARABIC.search(l):
                units.append(("D", p, ln, l))
    return units, nfiles


def is_phone(p):
    return p.startswith("remote/web/") or p == "remote/server/protocol.cpp" or p.startswith("remote/server/fallback")


def parse_block(md_text):
    """The rules of the TSV block: [(id, scope, pathfilter|None, regex, exempt|None, regex_source)]. Raises ValueError on a bad block."""
    lines = md_text.split("\n")
    start = None
    for i, l in enumerate(lines):
        if l.startswith("```") and i + 1 < len(lines) and lines[i + 1].startswith(HEADER):
            start = i + 2
            break
    if start is None:
        raise ValueError("no TSV block (a ``` fence whose first line starts with %r) in the glossary" % HEADER)
    rules = []
    for l in lines[start:]:
        l = l.rstrip("\r")
        if l.startswith("```"):
            break
        if not l.strip() or l.startswith("#"):
            continue
        cols = l.split("\t")
        if len(cols) != COLUMNS:
            raise ValueError("glossary lint row has %d columns, not %d: %r" % (len(cols), COLUMNS, l[:80]))
        rid, scope, pf, rx, ex = cols
        try:
            rules.append((rid, scope, None if pf == "-" else re.compile(pf), re.compile(rx), None if ex == "-" else re.compile(ex), rx))
        except re.error as e:
            raise ValueError("glossary lint row %s: bad regex: %s" % (rid, e))
    if not rules:
        raise ValueError("the glossary TSV block has no rules")
    return rules


def chosen_terms(md_text):
    """{'G01': 'chosen term', ...} from the section 1 table (3rd column), so a hit says what to write instead."""
    out = {}
    start = md_text.find("\n## 1. ")
    end = md_text.find("\n## 2. ")
    for l in md_text[start if start >= 0 else 0:end if end > start else len(md_text)].split("\n"):
        m = re.match(r"^\| (G\d+)(?: \([^)]*\))? \| [^|]*\| ((?:[^|]|\\\|)*)\|", l)
        if m:
            term = html.unescape(m.group(2)).replace("`", "").strip()
            term = re.sub(r"\s+", " ", term)
            out[m.group(1)] = term if len(term) <= 70 else term[:67].rstrip() + "..."
    return out


def scan(rules, units):
    """[(rule, [(path, line, text)] hits, [(path, line, text)] exempt)], one entry per rule, in the glossary's order."""
    results = []
    for rule in rules:
        rid, scope, pf, rx, ex, _src = rule
        hits = []
        exempt = []
        seen = set()
        for kind, p, ln, t in units:
            if kind == "S":
                if not ("S" in scope or ("P" in scope and is_phone(p))):
                    continue
                if pf and not pf.search(p):
                    continue
            elif "D" not in scope:
                continue
            if not rx.search(t):
                continue
            if (p, ln) in seen:
                continue
            seen.add((p, ln))
            (exempt if ex and ex.search("%s:%d:%s" % (p, ln, t)) else hits).append((p, ln, t))
        results.append((rule, hits, exempt))
    return results


def matched_text(rule, t):
    m = rule[3].search(t)
    shown = m.group("hit") if m and "hit" in rule[3].groupindex else (m.group(0) if m else "")
    s = (shown or "").strip() or t.strip()
    s = re.sub(r"\s+", " ", s)
    return s if len(s) <= 40 else s[:37] + "..."


def format_hit(rule, path, ln, t, terms):
    rid = rule[0]
    line = "%s:%d: %s: retired «%s»" % (path, ln, rid, matched_text(rule, t))
    if rid in terms:
        line += " -> " + terms[rid]
    return line


def summary_line(results, files, strict):   # strict = the lint is failing (FAIL_ON_HITS or --strict)
    nhits = sum(len(h) for _, h, _ in results)
    nrules = sum(1 for _, h, _ in results if h)
    nex = sum(len(x) for _, _, x in results)
    return "glossary-lint: %d hits in %d of %d rules, %d exempt, %d files with Arabic text (%s)" % (
        nhits, nrules, len(results), nex, files, "strict" if strict else "report-only")


def write_step_summary(path, results, lines, summary):
    md = ["## Glossary lint (docs/rebuild/GLOSSARY.md, report-only until 1.0.4)", "", summary, ""]
    rows = [(r[0], len(h), len(x)) for r, h, x in results if h or x]
    if rows:
        md += ["| Rule | Hits | Exempt |", "|---|---|---|"]
        md += ["| %s | %d | %d |" % row for row in rows]
        md.append("")
    if lines:
        md += ["<details><summary>%d hits</summary>" % len(lines), "", "```text"]
        md += lines[:SUMMARY_MAX_LINES]
        if len(lines) > SUMMARY_MAX_LINES:
            md.append("... %d more (see the job log)" % (len(lines) - SUMMARY_MAX_LINES))
        md += ["```", "", "</details>", ""]
    with open(path, "a", encoding="utf-8") as f:
        f.write("\n".join(md) + "\n")


def usage():
    sys.stderr.write("usage: glossary_lint.py [--strict | --report-only] [--root DIR] [--glossary FILE] [--no-summary]\n")
    return 2


def main(argv):
    strict = FAIL_ON_HITS
    summary = True
    root = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
    glossary = None
    args = list(argv[1:])
    while args:
        a = args.pop(0)
        if a == "--strict":
            strict = True
        elif a == "--report-only":
            strict = False
        elif a == "--no-summary":
            summary = False
        elif a in ("--root", "--glossary") and args:
            if a == "--root":
                root = args.pop(0)
            else:
                glossary = args.pop(0)
        else:
            return usage()
    glossary = glossary or os.path.join(root, GLOSSARY)
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    try:
        with open(glossary, encoding="utf-8") as f:
            md = f.read()
        rules = parse_block(md)
    except (OSError, ValueError) as e:
        print("glossary-lint: cannot read the rules: %s" % e)
        return 2
    terms = chosen_terms(md)
    try:
        units, nfiles = collect(root)
    except DecodeError as e:
        print("glossary-lint: cannot decode %s (not UTF-8)" % e)
        return 2
    if nfiles == 0:
        print("glossary-lint: no file to scan under %s (is --root the repository root?)" % root)
        return 2
    results = scan(rules, units)
    entries = []
    for idx, (rule, hits, _ex) in enumerate(results):
        for p, ln, t in hits:
            entries.append((p, ln, idx, format_hit(rule, p, ln, t, terms)))
    entries.sort(key=lambda e: e[:3])
    lines = [e[3] for e in entries]
    for l in lines:
        print(l)
    files = len(set(u[1] for u in units))
    line = summary_line(results, files, strict)
    print(line)
    path = os.environ.get("GITHUB_STEP_SUMMARY")
    if summary and path:
        try:
            write_step_summary(path, results, lines, line)
        except OSError as e:
            warn("cannot write the job summary %s: %s" % (path, e))
    return 1 if strict and lines else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
