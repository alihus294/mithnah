"""The launcher's event table and the producer's fixtures, read for the tests of everything that reads update\\launcher.log.

The table is launcher/client/events.h (MITHNAH_LAUNCHER_EVENTS), owned by the launcher. The fixtures are tests/fixtures/launcher/*.log: what the
real supervisor and update applier wrote in the stories of tests/unit/launcher/launcher_scenarios.cpp, byte for byte (time stamps, CR LF). The ctest
`test_launcher_events` makes sure they are what the launcher writes now, so a test of a consumer (tools/ci/rehearsal.py, tests/acceptance, tests/soak,
tests/integration) that reads a fixture is tested against the producer's own output, never against a line somebody typed.

    from launcher_events import table, fixture
"""
import os
import re

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", ".."))
HEADER = os.path.join(REPO, "launcher", "client", "events.h")
FIXTURES = os.path.join(REPO, "tests", "fixtures", "launcher")

NORMAL = "Normal"
FAULT = "Fault"
_ROW = re.compile(r'^\s*X\(\s*(\w+)\s*,\s*"([a-z0-9_.]+)"\s*,\s*(Normal|Fault)\s*\)', re.M)
_cache = {}


def table():
    """{name: "Normal" or "Fault"} in the order of the header."""
    if "table" not in _cache:
        with open(HEADER, encoding="utf-8") as f:
            rows = _ROW.findall(f.read())
        if not rows:
            raise AssertionError("no X(...) rows found in %s" % HEADER)
        names = [name for _id, name, _kind in rows]
        if len(set(names)) != len(names):
            raise AssertionError("a name occurs twice in %s" % HEADER)
        _cache["table"] = {name: kind for _id, name, kind in rows}
    return dict(_cache["table"])


def identifiers():
    """{C++ identifier: name}, for the tests that read the sources."""
    with open(HEADER, encoding="utf-8") as f:
        return {i: n for i, n, _k in _ROW.findall(f.read())}


def require(name):
    """`name` if the launcher writes it (it is in the table); else a KeyError. Consumers name events through this, so a typo cannot go unnoticed."""
    if name not in table():
        raise KeyError("%r is not an event of launcher/client/events.h" % name)
    return name


def ev(name):
    """"event=<name>", the start of a launcher.log line's event."""
    return "event=" + require(name)


def names_in(text):
    """The event names of every `event=<name>` in `text`, in order."""
    return re.findall(r"\bevent=([a-z][a-z0-9_.]*)", text)


def fixture_names():
    """The stories of the producer, in the order of tests/fixtures/launcher/index.txt."""
    with open(os.path.join(FIXTURES, "index.txt"), encoding="utf-8", newline="") as f:
        return [line.split("\t", 1)[0] for line in f.read().split("\n") if line]


def fixture(name):
    """The launcher.log of one story, exactly as the file holds it (CR LF line ends included)."""
    with open(os.path.join(FIXTURES, name + ".log"), encoding="utf-8", newline="") as f:
        return f.read()


def fixture_lf(name):
    """The same with LF line ends: what a text-mode read gives on Windows, and what most of the consumers' code is written for."""
    return fixture(name).replace("\r\n", "\n")
