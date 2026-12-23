"""The settings table in src/config.c is the one source of every setting and its default.
This holds usrp-rc.conf.full and MANUAL.md section 13 to it: the same settings, and
the same defaults.

Run from the repo root: python3 -I tests/settings_check.py build/tests/settings_list
"""

import re
import subprocess
import sys

# rx_carrier is "not set" in the code, so --check can see that it was set when rx_access
# doesn't use it. The documents give cos, what it is when it is used.
SAME_AS = {"rb-nano.rx_carrier": "cos"}
# Settings by pattern, not in the table: read_00 to read_99.
PATTERN = re.compile(r"^dtmf\.read_\d\d$")
UNSET = {"", "None", "Empty", "Not set", "None. Necessary.", "The highest value"}


def same(a, b):
    try:
        return float(a) == float(b)
    except ValueError:
        return a == b


def table(lister):
    out = subprocess.run([lister], capture_output=True, text=True, check=True).stdout
    rows = {}
    for line in out.splitlines():
        key, default = line.split("\t")
        rows[key] = SAME_AS.get(key, default)
    return rows


def conf_full(path):
    """Each setting: (its value, whether the line is commented out)."""
    found, section = {}, ""
    for line in open(path):
        m = re.match(r"^#?\[([a-z_-]+)\]", line)
        if m:
            section = m.group(1)
            continue
        m = re.match(r"^(#?)([a-z_0-9]+)\s*=\s*([^#]*?)\s*(#.*)?$", line)
        if m and section not in ("messages", "macros", "schedule"):
            key = (section + "." if section else "") + m.group(2)
            found[key] = (m.group(3), m.group(1) == "#")
    return found


def manual(path):
    lines = open(path).read().split("\n")
    start = next(i for i, l in enumerate(lines) if l.startswith("## 13."))
    end = next(i for i, l in enumerate(lines) if l.startswith("## 14."))
    found, section, header = {}, "", None
    for line in lines[start:end]:
        m = re.match(r"^### 13\.\d+ (.*)", line)
        if m:
            names = re.findall(r"`\[([a-z_-]+)\]`", m.group(1))
            section, header = names[0] if len(names) == 1 else "", None
            continue
        if line.startswith("| Setting"):
            header = [c.strip() for c in line.strip("|").split("|")]
            continue
        if line.startswith("| `") and header:
            cells = dict(zip(header, [c.strip() for c in line.strip().strip("|").split("|")]))
            for key in re.findall(r"`([a-z_0-9]+)`", cells["Setting"]):
                found[(section + "." if section else "") + key] = cells.get("Default", "").strip("`")
    return found


def main():
    rows = table(sys.argv[1])
    errors = []

    full = conf_full("usrp-rc.conf.full")
    keys = {k for k in full if not PATTERN.match(k) and not k.startswith("external.") or k == "external.dir"}
    errors += [f"usrp-rc.conf.full is missing {k}" for k in sorted(set(rows) - keys)]
    errors += [f"usrp-rc.conf.full has unknown {k}" for k in sorted(keys - set(rows))]
    for k in sorted(keys & set(rows)):
        value, commented = full[k]
        if commented and not same(value, rows[k]):
            errors.append(f"usrp-rc.conf.full: {k} = {value!r}, the default is {rows[k]!r}")
        if not commented and rows[k]:
            errors.append(f"usrp-rc.conf.full: {k} is set, but it has a default: comment it out")

    man = manual("MANUAL.md")
    keys = {k for k in man if not PATTERN.match(k)}
    errors += [f"MANUAL.md 13 is missing {k}" for k in sorted(set(rows) - keys)]
    errors += [f"MANUAL.md 13 has unknown {k}" for k in sorted(keys - set(rows))]
    for k in sorted(keys & set(rows)):
        want = rows[k]
        if (man[k] in UNSET) != (want == "") or (want and not same(man[k], want)):
            errors.append(f"MANUAL.md 13: {k} default {man[k]!r}, the code's is {want!r}")

    for e in errors:
        print(e)
    print("settings: usrp-rc.conf.full and MANUAL.md agree with the table" if not errors
          else f"settings: {len(errors)} problem(s)")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
