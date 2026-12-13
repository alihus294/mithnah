"""What the real app can do for the tests today: found by looking inside the exe, never assumed (7-INT commit 3 is written at the same time).

A step that needs a switch the exe does not know does not pass and does not fail: it says WAITS FOR COMMIT 3 with the switch it is waiting for.
"""
import json
import os

HERE = os.path.dirname(os.path.abspath(__file__))
CONTRACT_PATH = os.path.join(HERE, "..", "contract.json")


def load_contract(path=CONTRACT_PATH):
    with open(path, encoding="utf-8") as f:
        return json.load(f)


def exe_mentions(exe, name):
    """True when the exe holds the text `name` as ASCII or as UTF-16LE (Qt keeps its string literals in UTF-16)."""
    a = name.encode("ascii")
    w = name.encode("utf-16-le")
    try:
        with open(exe, "rb") as f:
            data = f.read()
    except OSError:
        return False
    return a in data or w in data


class Capabilities:
    def __init__(self, exe, contract=None):
        self.exe = exe
        self.contract = contract or load_contract()
        self.have = {}
        for key, sw in self.contract["switches"].items():
            self.have[key] = bool(exe) and exe_mentions(exe, sw["name"])

    def has(self, *keys):
        return all(self.have.get(k, False) for k in keys)

    def missing(self, *keys):
        return [self.contract["switches"][k]["name"] for k in keys if not self.have.get(k, False)]

    def flag(self, key, value=None):
        """The command-line text of a switch: ['--name'] or ['--name', value]."""
        sw = self.contract["switches"][key]
        return ["--" + sw["name"]] + ([str(value)] if sw["takes_value"] and value is not None else [])

    def test_args(self, *extra):
        """['--test-hooks', ...] when the app has the test switch, else []. `extra` = [(key, value), ...] for the switches that exist."""
        if not self.has("test_hooks"):
            return []
        out = self.flag("test_hooks")
        for key, value in extra:
            if self.has(key):
                out += self.flag(key, value)
        return out

    def pairing_file(self, data_dir):
        return os.path.join(data_dir, self.contract["pairing_file"]["name"])

    def summary(self):
        return {self.contract["switches"][k]["name"]: v for k, v in self.have.items()}


class Waits(Exception):
    """Raised by a step that cannot run yet. `needs` is the list of switch names it is waiting for."""

    def __init__(self, needs, what=""):
        self.needs = list(needs)
        super().__init__("WAITS FOR COMMIT 3: " + (what + "; " if what else "") + "the app has no switch " + ", ".join("--" + n for n in self.needs))
