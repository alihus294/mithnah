"""install-info.ini, the installer's record next to launcher.exe ([install] firewall=ok|declined|unconfirmed|skipped; packaging/nsis/mithnah.nsi).

Ruling 120: the app starts its phone server only when the record says firewall=ok (so Windows never shows its own firewall prompt over the wall).
Ruling 136: the acceptance and soak runners write firewall=ok, like tests/integration/app/run_installed.py, for the runs that need the server; ONE
separate run (the `no-firewall` stage) leaves the installer's own value and proves there is no server and no prompt.
The other lines of the file are kept.
"""
import os


def path_of(install_dir):
    return os.path.join(install_dir, "install-info.ini")


def read_firewall(install_dir):
    try:
        with open(path_of(install_dir), encoding="utf-8", errors="replace") as f:
            section = None
            for line in f.read().splitlines():
                t = line.strip().lower()
                if t.startswith("["):
                    section = t
                elif section == "[install]" and "=" in t and t.split("=", 1)[0].strip() == "firewall":
                    return t.split("=", 1)[1].strip()
    except OSError:
        pass
    return None


def set_firewall(install_dir, value):
    """Writes `firewall=<value>` into [install] (adding the section or the line), keeping every other line. Returns the text written."""
    p = path_of(install_dir)
    try:
        with open(p, encoding="utf-8", errors="replace") as f:
            lines = f.read().splitlines()
    except OSError:
        lines = []
    out, section, done, seen_install = [], None, False, False
    for line in lines:
        t = line.strip().lower()
        if t.startswith("["):
            if section == "[install]" and not done:
                out.append("firewall=" + value)
                done = True
            section = t
            seen_install = seen_install or t == "[install]"
        elif section == "[install]" and "=" in t and t.split("=", 1)[0].strip() == "firewall":
            if not done:
                out.append("firewall=" + value)
                done = True
            continue
        out.append(line)
    if not done:
        if not seen_install:
            out.append("[install]")
        out.append("firewall=" + value)
    text = "\r\n".join(out) + "\r\n"
    with open(p, "wb") as f:
        f.write(text.encode("utf-8"))
    return text
