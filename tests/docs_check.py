"""The documents' links and section numbers agree with their headings.

- Every link to a heading, [text](#anchor) or [text](FILE.md#anchor), finds the heading.
- Where a link's text is a section number, [7.5](#75-variables), the heading has it.
- So does [MANUAL.md](MANUAL.md#58-receive-level) 5.8, the number after the link.
- "MANUAL.md N.N" in any file names a section that exists.
- The Contents of MANUAL.md lists each numbered heading of levels 2 and 3, in order, and
  Appendix B lists the words in src/words.inc. --fix writes both.

Run from the repo root: python3 -I tests/docs_check.py [--fix]
"""

import re
import subprocess
import sys


def slug(text):
    """GitHub's anchor for a heading."""
    s = re.sub(r"[`*_]", "", text.strip().lower())
    s = re.sub(r"[^\w\- ]", "", s)
    return s.replace(" ", "-")


def headings(path):
    """anchor -> heading text, for one Markdown file."""
    out, seen, fence = {}, {}, False
    for line in open(path, encoding="utf-8"):
        if line.startswith("```"):
            fence = not fence
        m = None if fence else re.match(r"^(#{1,6})\s+(.*?)\s*$", line)
        if m:
            a = slug(m.group(2))
            n = seen.get(a, 0)
            seen[a] = n + 1
            out[a if n == 0 else f"{a}-{n}"] = m.group(2)
    return out


def number(heading):
    m = re.match(r"^((?:\d+\.)*\d+|[A-C](?:\.\d+)*)\.?\s", heading.replace("Appendix ", ""))
    return m.group(1) if m else None


def contents(text):
    """The Contents block as the headings give it, keeping the notes after each link."""
    lines = text.split("\n")
    start = lines.index("## Contents")
    end = lines.index("---", start)
    notes = {}
    for line in lines[start:end]:
        m = re.match(r"^\s*- (\[.*?\]\(#[^)]+\))(.*)$", line)
        if m:
            notes[m.group(1)] = m.group(2)
    out, fence = [], False
    for line in lines[end:]:
        if line.startswith("```"):
            fence = not fence
        m = None if fence else re.match(r"^#{2,3} (.*)$", line)
        if m and (number(m.group(1)) or m.group(1).startswith("Appendix ")):
            head = m.group(1)
            sub = re.match(r"^(\d+\.\d|[A-C]\.\d)", head)
            link = f"[{head}](#{slug(head)})"
            out.append(("  - " if sub else "- ") + link + notes.get(link, ""))
    return "\n".join(lines[:start + 2] + out + [""] + lines[end:])


CLIP_COLUMNS = 7


def flow(groups, height):
    """Cells for a table read down each column: the groups in order, a blank cell between
    two groups. height(n) is the number of rows in column n. A column never starts with a
    blank or ends with a header; a column that starts inside a group repeats its header,
    marked (cont.)."""
    cols, col = [], []
    for g in groups:
        if col:
            col.append("")
        for i, cell in enumerate(g):
            h = height(len(cols))
            if len(col) >= h or (i == 0 and len(col) == h - 1 and len(g) > 1):
                cols.append(col[:-1] if col and col[-1] == "" else col)
                col = [] if i == 0 else [f"{g[0]} <i>(cont.)</i>"]
            col.append(cell)
    cols.append(col)
    return cols


def fit(groups):
    """flow() in CLIP_COLUMNS columns of the same height, as short as possible."""
    height = -(-(sum(len(g) for g in groups) + len(groups) - 1) // CLIP_COLUMNS)
    while len(cols := flow(groups, lambda n: height)) > CLIP_COLUMNS:
        height += 1
    return cols


def table(cols):
    rows = max(len(c) for c in cols)
    cols = cols + [[]] * (CLIP_COLUMNS - len(cols))
    out = ["<table>"]
    for r in range(rows):
        out.append("<tr>" + "".join(f"<td>{c[r] if r < len(c) else ''}</td>" for c in cols) + "</tr>")
    return "\n".join(out + ["</table>"])


def clip_names():
    return sorted(n.lower() for n in re.findall(r"^WORD\((\w+),", open("src/words.inc", encoding="ascii").read(), re.M))


def standard_voice():
    """The standard voice clips by first letter, each group headed by its letter."""
    groups = {}
    for n in clip_names():
        if not n.startswith(("f_", "_")):
            groups.setdefault(n[0], []).append(n)
    return [[f"<b>{letter.upper()}</b>"] + [w for w in words if w != letter]
            for letter, words in groups.items()]


def clip_tables(text):
    """Appendix B as src/words.inc gives it: the standard voice by letter, the female voice
    and the word endings, each read down the columns."""
    names = clip_names()
    female = [n for n in names if n.startswith("f_")]
    endings = [n for n in names if n.startswith("_")]
    per_column = lambda cells: [cells[i:i + -(-len(cells) // CLIP_COLUMNS)]
                                for i in range(0, len(cells), -(-len(cells) // CLIP_COLUMNS))]
    for heading, cols in (("### Standard voice", fit(standard_voice())),
                          ("### Female voice", per_column(female)),
                          ("### Word endings", per_column(endings))):
        a = text.index("<table>", text.index(heading))
        b = text.index("</table>", a) + len("</table>")
        text = text[:a] + table(cols) + text[b:]
    return text


def manual_generated(path, fix):
    """Problems with the parts of MANUAL.md that are generated: the Contents and Appendix B."""
    text = open(path, encoding="utf-8").read()
    want = clip_tables(contents(text))
    if want == text:
        return []
    if fix:
        open(path, "w", encoding="utf-8").write(want)
        return []
    return [f"{path}: the Contents or the Appendix B tables are out of date. "
            "Run: python3 -I tests/docs_check.py --fix"]


def main(fix=False):
    files = subprocess.run(["git", "ls-files"], capture_output=True, text=True).stdout.split()
    docs = [f for f in files if f.endswith(".md")]
    heads = {f: headings(f) for f in docs}
    manual_numbers = {number(h) for h in heads["MANUAL.md"].values()} - {None}
    errors = []
    for f in docs:
        base = f.rsplit("/", 1)[0] + "/" if "/" in f else ""
        text = open(f, encoding="utf-8").read()
        for m in re.finditer(r"\[([^\]]*)\]\(([^)#\s]*)#([^)\s]+)\)(?:\s(\d+(?:\.\d+)*)\b(?!\.\d))?", text):
            label, target, anchor = m.group(1), m.group(2), m.group(3)
            if label == "MANUAL.md" and m.group(4):  # [MANUAL.md](MANUAL.md#58-receive-level) 5.8
                label = m.group(4)
            label = label.strip("`").removeprefix("MANUAL.md ")
            path = f if not target else re.sub(r"[^/]+/\.\./", "", base + target)
            line = text.count("\n", 0, m.start()) + 1
            if path not in heads:
                if path.endswith(".md"):
                    errors.append(f"{f}:{line}: no file {path}")
                continue
            if anchor not in heads[path]:
                errors.append(f"{f}:{line}: no heading #{anchor} in {path}")
                continue
            want = label.replace("section ", "")
            got = number(heads[path][anchor])
            if re.fullmatch(r"\d+(\.\d+)*|[A-C]\.\d+", want) and got and want != got:
                errors.append(f"{f}:{line}: [{label}] links to {got} {heads[path][anchor]!r}")
    for f in files:
        if f.endswith((".wav", ".pdf")) or f == "MANUAL.md":
            continue
        try:
            text = open(f, encoding="utf-8").read()
        except (UnicodeDecodeError, IsADirectoryError):
            continue
        for m in re.finditer(r"MANUAL\.md,? (?:section |sections )?(\d+(?:\.\d+)*)", text):
            if m.group(1) not in manual_numbers:
                line = text.count("\n", 0, m.start()) + 1
                errors.append(f"{f}:{line}: MANUAL.md has no section {m.group(1)}")
    errors += manual_generated("MANUAL.md", fix)
    for e in errors:
        print(e)
    print("docs: links and section numbers agree" if not errors else f"docs: {len(errors)} problem(s)")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main(fix="--fix" in sys.argv[1:]))
