#!/usr/bin/env python3
"""Add words to the stock voice, src/words.inc, from a Talkie-format vocabulary of
TI LPC Speech Tools (github.com/n0mjs710/lpc):

    tools/words.py Vocab_Master.cpp WORD [WORD ...]     add or replace words
    tools/words.py                                      sort, and work out the peaks

It builds and runs build/tests/words_test for the peaks. Then run
python3 -I tests/docs_check.py --fix for MANUAL.md, Appendix B."""

import re
import subprocess
import sys

INC = "src/words.inc"
HEAD = ("/* The stock voice, as TMS5220 LPC data: WORD(name, peak, data). Sorted by name. Made by\n"
        " * tools/words.py; words.h explains the peak. */\n")


def read_inc():
    try:
        text = open(INC, encoding="ascii").read()
    except FileNotFoundError:
        return {}
    return {n: (int(p), re.sub(r"\s", "", d)) for n, p, d in re.findall(r"^WORD\((\w+), (\d+),([^)]*)\)", text, re.M)}


def write_inc(words):
    with open(INC, "w", encoding="ascii") as f:
        f.write(HEAD)
        for name in sorted(words):
            peak, data = words[name]
            f.write(f"WORD({name}, {peak},")
            b = data.split(",")
            for i in range(0, len(b), 18):
                f.write("\n  " + ",".join(b[i:i + 18]) + ("," if i + 18 < len(b) else ""))
            f.write(")\n")


def main(args):
    words = read_inc()
    if args:
        text = open(args[0], encoding="utf-8").read()
        source = {n: re.sub(r"\s", "", d).strip(",")
                  for n, d in re.findall(r"const uint8_t sp_(\w+)\[\][^=]*=\s*\{([^}]*)\}", text)}
        missing = [n for n in args[1:] if n not in source]
        if missing:
            sys.exit(f"not in {args[0]}: {' '.join(missing)}")
        for n in args[1:]:
            words[n.upper()] = (0, source[n])
    write_inc(words)
    subprocess.run(["make", "-s", "build/tests/words_test"], check=True)
    out = subprocess.run(["build/tests/words_test", "--peaks"], check=True, capture_output=True, text=True).stdout
    peaks = dict(line.split() for line in out.splitlines())
    write_inc({n: (int(peaks[n]), d) for n, (_, d) in words.items()})
    print(f"{INC}: {len(words)} words")


if __name__ == "__main__":
    main(sys.argv[1:])
