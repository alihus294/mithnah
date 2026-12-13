#!/usr/bin/env python3
"""Ruling 150: the phone server library must not depend, even through another header, on the secrets or the PIN.

  check_remote_deps.py <build-dir> [--target mithnah_remote_server] [--ninja ninja]

Finds the object files that make up the library target (`ninja -t query` on its archive), asks the build's own dependency log for every one of them
(`ninja -t deps <objects>`: the headers the compiler really read, transitively) and fails when any object depends on
core/security/secrets_store.h, pin_worker.h, usb_pin_reset.h or pin.h. It fails as well when it finds no object or no recorded dependency at all, because
a gate that reads nothing proves nothing: build the target first (cmake --build <build-dir> --target mithnah_remote_server).
tools/ci/hygiene.sh greps the sources; this is the check on what the compiler saw. Self-test: tools/ci/test/test_check_remote_deps.py.
Exit 0 = clean, 1 = a forbidden dependency or nothing to check, 2 = usage.
"""
import argparse
import os
import re
import subprocess
import sys

FORBIDDEN = ("secrets_store.h", "pin_worker.h", "usb_pin_reset.h", "security/pin.h")


def library_file(targets_output, target):
    """The archive/library file ninja lists for `target` (lib<target>.a / .so / .lib), or None."""
    for line in targets_output.splitlines():
        name = line.split(":", 1)[0].strip()
        if os.path.basename(name) in ("lib%s.a" % target, "lib%s.so" % target, "%s.lib" % target, "%s.a" % target):
            return name
    return None


def objects_of(query_output):
    """The object files in the `input:` section of `ninja -t query <lib>` (the order-only inputs after `||` are not objects)."""
    objs, in_inputs = [], False
    for line in query_output.splitlines():
        t = line.strip()
        if t.startswith("input:"):
            in_inputs = True
            continue
        if in_inputs and (t.startswith("outputs:") or not line.startswith(" ")):
            in_inputs = False
        if in_inputs and t and t != "||" and t.endswith((".o", ".obj")):
            objs.append(t)
    return objs


def parse_deps(deps_output):
    """{object: [header paths]} from `ninja -t deps`; an object without a log entry maps to None."""
    out, cur = {}, None
    for line in deps_output.splitlines():
        if not line.strip():
            continue
        if not line.startswith((" ", "\t")):
            m = re.match(r"^(.*?): (#deps (\d+)|deps not found)", line)
            if not m:
                cur = None
                continue
            cur = m.group(1)
            out[cur] = [] if m.group(3) is not None and int(m.group(3)) > 0 else None
        elif cur is not None and out.get(cur) is not None:
            out[cur].append(line.strip().replace("\\", "/"))
    return out


def forbidden_in(paths):
    return sorted({p for p in paths for f in FORBIDDEN if p == f or p.endswith("/" + f)})


def check(deps):
    """-> (problems, objects checked)"""
    problems = []
    if not deps:
        return ["no object file of the library was found"], 0
    for obj, paths in sorted(deps.items()):
        if paths is None:
            problems.append("%s has no recorded dependencies (not built?)" % obj)
            continue
        for p in forbidden_in(paths):
            problems.append("%s depends on %s" % (obj, p))
    return problems, len(deps)


def run(cmd, cwd):
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    if r.returncode != 0:
        print("FAIL  %s: %s" % (" ".join(cmd), (r.stderr or r.stdout).strip()[-300:]))
        sys.exit(1)
    return r.stdout


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("build_dir")
    ap.add_argument("--target", default="mithnah_remote_server")
    ap.add_argument("--ninja", default="ninja")
    a = ap.parse_args(argv)
    lib = library_file(run([a.ninja, "-t", "targets", "all"], a.build_dir), a.target)
    if lib is None:
        print("FAIL  ninja lists no library file for the target %s in %s" % (a.target, a.build_dir))
        return 1
    objs = objects_of(run([a.ninja, "-t", "query", lib], a.build_dir))
    if not objs:
        print("FAIL  no object files found for %s" % lib)
        return 1
    deps = parse_deps(run([a.ninja, "-t", "deps"] + objs, a.build_dir))
    for o in objs:
        deps.setdefault(o, None)
    problems, n = check(deps)
    for p in problems:
        print("FAIL  " + p)
    total = sum(len(v) for v in deps.values() if v)
    if problems:
        print("FAIL  %s: %d object files, %d dependency entries read, forbidden dependencies above" % (a.target, n, total))
    else:
        print("PASS  %s: %d object files, %d dependency entries read; none depends on %s" % (a.target, n, total, ", ".join(FORBIDDEN)))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
