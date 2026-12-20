"""How the integration scenarios, the acceptance run and the soak read update\\launcher.log.

Every event is named through the launcher's own table (launcher/client/events.h, read by tools/ci/launcher_events.py): a name that the launcher does not
write raises KeyError at the first use, and tests/acceptance/test_launcher_log_consumers.py runs these helpers over what the real launcher code wrote
(tests/fixtures/launcher). Nobody types `event=app.started` into a check any more.
"""
import os
import sys

_HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(_HERE, "..", "..", "..", "tools", "ci"))
import launcher_events as table  # noqa: E402

ev = table.ev


def count(log, name):
    """How many lines of `log` carry event=<name>."""
    return log.count(ev(name))


def has(log, name, tail=""):
    """`event=<name><tail>` is in `log`; `tail` is what follows the name on the line, e.g. " reason=crash"."""
    return (ev(name) + tail) in log


def lines(log, *names):
    """The lines of `log` that carry one of these events."""
    marks = [ev(n) for n in names]
    return [l for l in log.splitlines() if any(m in l for m in marks)]


def app_starts(log):
    return count(log, "app.started")


def shows_kill_or_restart(log):
    """The app was killed or crashed (app.failed) or the launcher waited before a restart (backoff): what "0 kills and 0 restarts" must not find."""
    return has(log, "app.failed") or has(log, "backoff")


def shows_start_failure(log):
    return has(log, "app.start_failed")
