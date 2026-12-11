#!/usr/bin/env python3
"""PE audit for the Windows 7 SP1 x86 floor (work order 0b, check W3).

For every .exe/.dll/.drv/.sys-free PE found under the given paths:
  1. Machine must be i386 (0x014c) and the image PE32 (not PE32+).
  2. Subsystem version and OS version must be <= 6.1.
  3. Every imported DLL (normal + delay-load) must be either shipped in the audited set or on the Win7 SP1
     allowlist; api-ms-win-*, ext-ms-win-*, ucrtbase*, vcruntime*, msvcp*, concrt*, vccorlib* are always banned.
  4. Every imported symbol whose minimum OS is known from Microsoft win32metadata
     (SupportedOSPlatform attribute, data file win32-minos.json.gz, built by build_osdb.sh) must be <= 6.1.
     Where Microsoft's own API docs (sdk-api, "Windows 8.1, Windows Vista [desktop apps | UWP apps]") give a lower
     DESKTOP minimum than the metadata (which keeps the UWP one), win32-minos-overrides.json (build_overrides.py)
     takes precedence; each such use is counted as "overridden" in the output.
     Symbols unknown to the metadata (e.g. msvcrt/CRT exports, ordinals) are counted and reported, not failed.
Exit status 0 only if every file passes. Requires: pefile.
"""
import argparse
import gzip
import json
import os
import sys

import pefile

MAX_OS = (6, 1)
HERE = os.path.dirname(os.path.abspath(__file__))

# System DLLs present in a stock Windows 7 SP1 32-bit install (System32 / SysWOW64). Curated, conservative:
# anything newer (shcore, dcomp, bcryptprimitives, d3d12, api-ms-*, ucrtbase ...) is intentionally absent.
WIN7_ALLOWLIST = {
    "advapi32.dll", "authz.dll", "avrt.dll", "bcrypt.dll", "cabinet.dll", "cfgmgr32.dll", "clbcatq.dll",
    "comctl32.dll", "comdlg32.dll", "credui.dll", "crypt32.dll", "cryptbase.dll", "cryptsp.dll", "cryptui.dll",
    "d2d1.dll", "d3d10.dll", "d3d10_1.dll", "d3d10core.dll", "d3d11.dll", "d3d9.dll", "dbghelp.dll",
    "devobj.dll", "dhcpcsvc.dll", "dnsapi.dll", "dsound.dll", "dwmapi.dll", "dwrite.dll", "dxgi.dll",
    "gdi32.dll", "gdiplus.dll", "glu32.dll", "hid.dll", "imagehlp.dll", "imm32.dll", "iphlpapi.dll",
    "kernel32.dll", "ksuser.dll", "ktmw32.dll", "lz32.dll", "mfplat.dll", "mmdevapi.dll", "mpr.dll",
    "mscms.dll", "msctf.dll", "msi.dll", "msimg32.dll", "msvcrt.dll", "mswsock.dll", "netapi32.dll",
    "normaliz.dll", "ntdll.dll", "ntmarta.dll", "odbc32.dll", "ole32.dll", "oleacc.dll", "oleaut32.dll",
    "opengl32.dll", "powrprof.dll", "profapi.dll", "propsys.dll", "psapi.dll", "rasapi32.dll", "rpcrt4.dll",
    "samlib.dll", "secur32.dll", "sensapi.dll", "setupapi.dll", "shell32.dll", "shlwapi.dll", "sspicli.dll",
    "urlmon.dll", "user32.dll", "userenv.dll", "usp10.dll", "uxtheme.dll", "version.dll", "wevtapi.dll",
    "wininet.dll", "winhttp.dll", "winmm.dll", "winspool.drv", "wintrust.dll", "wldap32.dll", "ws2_32.dll",
    "ws2help.dll", "wsock32.dll", "wtsapi32.dll", "xinput9_1_0.dll",
}
BANNED_PREFIXES = ("api-ms-win-", "ext-ms-win-", "ucrtbase", "vcruntime", "msvcp", "concrt", "vccorlib")
EXTS = (".exe", ".dll", ".drv")


def vkey(s):
    p = str(s).split(".")
    return (int(p[0]), int(p[1]) if len(p) > 1 else 0)


def load_minos(path):
    with gzip.open(path, "rt", encoding="utf-8") as f:
        data = json.load(f)
    per_dll = data["dlls"]
    by_name = {}
    for dll, syms in per_dll.items():
        for sym, ver in syms.items():
            if not ver:
                continue
            cur = by_name.get(sym)
            if cur is None or vkey(ver) < vkey(cur):
                by_name[sym] = ver
    return data, per_dll, by_name


def load_overrides(path):
    if not path or not os.path.exists(path):
        return {}, None
    with open(path, encoding="utf-8") as f:
        d = json.load(f)
    return {dll: {sym: v["min"] for sym, v in syms.items()} for dll, syms in d["overrides"].items()}, d.get("source")


def collect(paths):
    files = []
    for p in paths:
        if os.path.isdir(p):
            for root, _, names in os.walk(p):
                for n in sorted(names):
                    if n.lower().endswith(EXTS):
                        files.append(os.path.join(root, n))
        else:
            files.append(p)
    return sorted(files)


def audit_file(path, shipped, per_dll, by_name, overrides):
    res = {"file": path, "violations": [], "warnings": [], "imports": {}, "unknown_symbols": 0,
           "ordinal_imports": 0, "checked_symbols": 0, "fallback_symbols": 0, "overridden_symbols": 0}
    pe = pefile.PE(path, fast_load=True)
    pe.parse_data_directories(directories=[pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_IMPORT"],
                                           pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT"]])
    machine = pe.FILE_HEADER.Machine
    res["machine"] = hex(machine)
    if machine != 0x14C:
        res["violations"].append("machine %s is not i386 (0x14c)" % hex(machine))
    if pe.OPTIONAL_HEADER.Magic != 0x10B:
        res["violations"].append("not a PE32 image (magic %s)" % hex(pe.OPTIONAL_HEADER.Magic))
    sub = (pe.OPTIONAL_HEADER.MajorSubsystemVersion, pe.OPTIONAL_HEADER.MinorSubsystemVersion)
    osv = (pe.OPTIONAL_HEADER.MajorOperatingSystemVersion, pe.OPTIONAL_HEADER.MinorOperatingSystemVersion)
    res["subsystem_version"] = "%d.%d" % sub
    res["os_version"] = "%d.%d" % osv
    if sub > MAX_OS:
        res["violations"].append("subsystem version %d.%d > 6.1" % sub)
    if osv > MAX_OS:
        res["violations"].append("OS version %d.%d > 6.1" % osv)

    entries = []
    for attr, kind in (("DIRECTORY_ENTRY_IMPORT", "import"), ("DIRECTORY_ENTRY_DELAY_IMPORT", "delay-import")):
        for e in getattr(pe, attr, []) or []:
            entries.append((kind, e))
    for kind, e in entries:
        dll = e.dll.decode("ascii", "replace").lower()
        res["imports"].setdefault(dll, 0)
        res["imports"][dll] += len(e.imports)
        local = dll in shipped
        if dll.startswith(BANNED_PREFIXES):
            res["violations"].append("%s of banned DLL %s" % (kind, dll))
            continue
        if not local and dll not in WIN7_ALLOWLIST:
            res["violations"].append("%s of DLL not on Win7 allowlist and not shipped: %s" % (kind, dll))
            continue
        if local:
            continue  # intra-package dependency; that file is audited itself
        table = per_dll.get(dll, {})
        for imp in e.imports:
            if imp.name is None:
                res["ordinal_imports"] += 1
                continue
            sym = imp.name.decode("ascii", "replace")
            ver = table.get(sym)
            via = dll
            ov = overrides.get(dll, {}).get(sym)
            if ov is not None and ver and vkey(ov) < vkey(ver):
                ver, via = ov, "sdk-api docs override of metadata"
                res["overridden_symbols"] += 1
            if ver is None or ver == "":
                fb = by_name.get(sym)
                if fb is not None:
                    ver, via = fb, "symbol-name fallback"
                    res["fallback_symbols"] += 1
            if ver is None or ver == "":
                res["unknown_symbols"] += 1
                continue
            res["checked_symbols"] += 1
            if vkey(ver) > MAX_OS:
                res["violations"].append("%s %s!%s requires Windows NT %s (> 6.1) [%s]" % (kind, dll, sym, ver, via))
    pe.close()
    res["pass"] = not res["violations"]
    return res


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("paths", nargs="+", help="files or directories (recursed) to audit")
    ap.add_argument("--minos", default=os.path.join(HERE, "win32-minos.json.gz"))
    ap.add_argument("--overrides", default=os.path.join(HERE, "win32-minos-overrides.json"))
    ap.add_argument("--report", help="write a JSON report here")
    args = ap.parse_args()

    files = collect(args.paths)
    if not files:
        print("audit: no PE files found", file=sys.stderr)
        return 2
    data, per_dll, by_name = load_minos(args.minos)
    overrides, ov_source = load_overrides(args.overrides)
    shipped = {os.path.basename(f).lower() for f in files}
    results = [audit_file(f, shipped, per_dll, by_name, overrides) for f in files]

    ok = all(r["pass"] for r in results)
    for r in results:
        print("%-5s %s  [machine %s, subsystem %s, os %s, checked %d syms (%d via name fallback, %d doc-overridden), %d unknown, %d ordinals]" % (
            "PASS" if r["pass"] else "FAIL", r["file"], r["machine"], r["subsystem_version"], r["os_version"],
            r["checked_symbols"], r["fallback_symbols"], r["overridden_symbols"], r["unknown_symbols"], r["ordinal_imports"]))
        for v in r["violations"]:
            print("        - " + v)
    print("AUDIT %s: %d file(s), %d failed; minos data: %s %s" % (
        "PASS" if ok else "FAIL", len(results), sum(not r["pass"] for r in results),
        data.get("source", {}).get("package"), data.get("source", {}).get("version")))
    if args.report:
        with open(args.report, "w", encoding="utf-8") as f:
            json.dump({"pass": ok, "max_os": "6.1", "minos_source": data.get("source"), "overrides_source": ov_source, "files": results}, f, indent=2)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
