#!/usr/bin/env python3
"""W2, linker half: every executable we built must carry the Windows 7 SP1 x86 floor in its PE header, exactly.

  assert_pe_floor.py <build-dir>              checks every *.exe under it (CMakeFiles/ excluded); at least 4 must exist (mithnah, launcher, tests)
  assert_pe_floor.py <dir> --expect N         the same checks, but exactly N executables must exist (for a folder that holds a known small set,
                                              e.g. the one control program); the main call without --expect keeps its floor of 4

Required in each: Machine i386, PE32, OS version 6.1, subsystem version 6.1 (the CMake link options -Wl,--major-os-version,6 ... put them
there), DEP (NX_COMPAT 0x100) and ASLR (DYNAMIC_BASE 0x40). The PE audit (tools/pe-audit/audit.py) only requires "<= 6.1", so a
silently lowered value would pass it; this check requires equality, on the real binaries instead of on the flag text. Needs pefile.
"""
import os
import sys

import pefile

WANT_OS = (6, 1)
WANT_SUBSYSTEM = (6, 1)
NX_COMPAT = 0x0100
DYNAMIC_BASE = 0x0040


def check(path):
    pe = pefile.PE(path, fast_load=True)
    problems = []
    oh = pe.OPTIONAL_HEADER
    if pe.FILE_HEADER.Machine != 0x014C:
        problems.append("machine 0x%04x is not i386" % pe.FILE_HEADER.Machine)
    if oh.Magic != 0x10B:
        problems.append("not a PE32 image")
    os_ver = (oh.MajorOperatingSystemVersion, oh.MinorOperatingSystemVersion)
    sub_ver = (oh.MajorSubsystemVersion, oh.MinorSubsystemVersion)
    if os_ver != WANT_OS:
        problems.append("OS version %d.%d, expected %d.%d" % (os_ver + WANT_OS))
    if sub_ver != WANT_SUBSYSTEM:
        problems.append("subsystem version %d.%d, expected %d.%d" % (sub_ver + WANT_SUBSYSTEM))
    if not oh.DllCharacteristics & NX_COMPAT:
        problems.append("NX_COMPAT (DEP) not set")
    if not oh.DllCharacteristics & DYNAMIC_BASE:
        problems.append("DYNAMIC_BASE (ASLR) not set")
    pe.close()
    return problems, os_ver, sub_ver


def main():
    args = sys.argv[1:]
    expect = None
    if len(args) == 3 and args[1] == "--expect" and args[2].isdigit() and int(args[2]) > 0:
        expect = int(args[2])
        args = args[:1]
    if len(args) != 1:
        sys.exit(__doc__)
    root_dir = args[0]
    exes = []
    for root, dirs, files in os.walk(root_dir):
        dirs[:] = [d for d in dirs if d != "CMakeFiles"]
        exes += [os.path.join(root, f) for f in files if f.lower().endswith(".exe")]
    exes.sort()
    if expect is None and len(exes) < 4:
        sys.exit("W2 FAIL: found only %d executables under %s (expected mithnah, launcher and the tests)" % (len(exes), root_dir))
    if expect is not None and len(exes) != expect:
        sys.exit("W2 FAIL: found %d executables under %s, expected exactly %d" % (len(exes), root_dir, expect))
    bad = 0
    for p in exes:
        problems, osv, sub = check(p)
        status = "FAIL" if problems else "PASS"
        print("W2-PE %s %s os=%d.%d subsystem=%d.%d%s" % (status, os.path.relpath(p, root_dir), osv[0], osv[1], sub[0], sub[1],
                                                         (" :: " + "; ".join(problems)) if problems else ""))
        bad += bool(problems)
    if bad:
        sys.exit("W2 FAIL: %d of %d executables miss the Windows 7 floor in the PE header" % (bad, len(exes)))
    print("W2-PE PASS: %d executables carry OS/subsystem 6.1, i386, DEP, ASLR" % len(exes))


if __name__ == "__main__":
    main()
