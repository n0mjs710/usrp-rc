"""MANUAL.md as a PDF for print: 12 pt text, US Letter, no break inside a table row, a code
block or a note, headings kept with their text, page numbers in the Contents.

Needs WeasyPrint and Python-Markdown (Debian: weasyprint, python3-markdown).
Run from the repo root: python3 -I tools/manual_pdf.py [MANUAL.md] [build/MANUAL.pdf]
"""

import re
import sys

import markdown
import weasyprint

sys.path.insert(0, "tests")
from docs_check import CLIP_COLUMNS, flow, slug, standard_voice, table  # noqa: E402

# Rows of the Appendix B standard voice table on its first page and on each page after.
# Each page has its own table, so that each column reads down one page only.
CLIP_ROWS_FIRST, CLIP_ROWS = 64, 68

CSS = """
@page {
    size: letter;
    margin: 0.75in 0.75in 0.8in 0.75in;
    @top-right { content: string(chapter); font: 9pt "DejaVu Sans"; color: #555; }
    @bottom-center { content: counter(page); font: 9pt "DejaVu Sans"; }
}
@page :first { @top-right { content: none; } @bottom-center { content: none; } }

html { font: 12pt/1.4 "DejaVu Serif"; color: #000; }
h1, h2, h3, h4 { font-family: "DejaVu Sans"; break-after: avoid; line-height: 1.2; }
/* The cover: the logo, the title below the middle, and WA0EDA in the lower right corner */
img { width: 100%; margin: 0.6in 0 0; }
img.maker { position: absolute; right: 8px; bottom: 0; width: 4.25in; margin: 0; }
h1 { font-size: 19pt; margin: 3in 0 0.2in; }
h2 { font-size: 17pt; break-before: page; string-set: chapter content(); margin: 0 0 0.15in; }
h3 { font-size: 13.5pt; margin: 0.25in 0 0.08in; }
h4 { font-size: 12pt; margin: 0.18in 0 0.06in; bookmark-level: none; }
p { margin: 0 0 0.09in; orphans: 3; widows: 3; }
ul, ol { margin: 0 0 0.09in; padding-left: 0.3in; }
li { margin: 0.02in 0; orphans: 2; widows: 2; }
a { color: #003c8f; text-decoration: none; }

code, pre { font-family: "DejaVu Sans Mono"; }
code { font-size: 10pt; overflow-wrap: anywhere; }
pre {
    font-size: 9.5pt; line-height: 1.3; white-space: pre-wrap; overflow-wrap: anywhere;
    background: #f3f3f3; border: 0.5pt solid #ccc; padding: 0.06in 0.1in;
    margin: 0.04in 0 0.1in; break-inside: avoid;
}
pre code { font-size: inherit; }

table {
    border-collapse: collapse; width: 100%; margin: 0.04in 0 0.12in;
    font: 10pt/1.3 "DejaVu Sans";
}
li table { width: 100%; }
thead { display: table-header-group; }
tr { break-inside: avoid; }
th, td {
    border: 0.5pt solid #999; padding: 0.03in 0.06in; vertical-align: top; text-align: left;
    overflow-wrap: break-word;
}
th { background: #e8e8e8; }
td code, th code { font-size: 9pt; overflow-wrap: break-word; }
li td:last-child code { overflow-wrap: anywhere; }   /* or a wide one pushes the table off the page */
table.clips { font-size: 8.5pt; line-height: 1.15; }
table.clips tr { height: 1.15em; }
table.clips td { border: none; padding: 0 0.04in; width: 14.28%; }
table.clips tr { break-inside: auto; }
#standard-voice { break-before: page; }
table.page + table.page { break-before: page; }

blockquote {
    margin: 0.04in 0 0.12in; padding: 0.05in 0.12in; border-left: 3pt solid #888;
    background: #f7f7f7; break-inside: avoid;
}
blockquote p { margin: 0; }
hr { display: none; }

/* The Contents: a dotted leader to each page number */
nav.contents ul { list-style: none; padding-left: 0; }
nav.contents ul ul { padding-left: 0.3in; }
nav.contents li { margin: 0; }
nav.contents a { color: #000; }
nav.contents a::after { content: leader(".") target-counter(attr(href), page); }
nav.contents .note { font-weight: normal; font-style: italic; }
nav.contents > ul > li { margin-top: 0.06in; font-weight: bold; }
nav.contents > ul > li li { font-weight: normal; }
"""

MAKER = '<img class="maker" src="logo/wa0eda_long2.png" alt="WA0EDA">'


def github_to_python_markdown(text):
    """Python-Markdown differs from GitHub where the manual depends on it:

    - It nests by 4 spaces, not 2 or 3: indent each nested line to the next multiple of 4.
    - It has fenced code only at the root: make a nested fence an indented code block.
    - A table goes on to the next line that is not blank: end each table with a blank line.
    - A bullet list directly after a numbered list joins it: put a comment between them.
    """
    out, fence, inner, root = [], None, "", False
    last_list = None
    for line in text.split("\n"):
        stripped = line.strip()
        if out and out[-1].strip().startswith("|") and not stripped.startswith("|") and stripped:
            out.append("")
        kind = "ol" if re.match(r"^\d+\. ", line) else "ul" if re.match(r"^[-*] ", line) else None
        if kind:
            if last_list and kind != last_list:
                out += ["<!-- -->", ""]
            last_list = kind
        elif stripped and not line.startswith(" "):
            last_list = None
        indent = len(line) - len(line.lstrip(" "))
        if line.startswith("```"):
            root = not root
        if root or line.startswith("```"):
            out.append(line)
            continue
        if fence is not None:
            if line.strip().startswith("```"):
                fence = None
            else:
                out.append(inner + "    " + line[min(indent, fence):])
            continue
        if indent and line.strip().startswith("```"):
            fence, inner = indent, " " * (-(-indent // 4) * 4)
            continue
        out.append(" " * (-(-indent // 4) * 4) + line.lstrip(" ") if indent else line)
    return "\n".join(out)


def clip_pages(text):
    """The Appendix B standard voice as one table for each page."""
    cols = flow(standard_voice(), lambda n: CLIP_ROWS_FIRST if n < CLIP_COLUMNS else CLIP_ROWS)
    pages = [table(cols[i:i + CLIP_COLUMNS]).replace("<table>", '<table class="clips page">')
             for i in range(0, len(cols), CLIP_COLUMNS)]
    a = text.index("<table>", text.index("### Standard voice"))
    b = text.index("</table>", a) + len("</table>")
    return text[:a] + "\n\n".join(pages) + text[b:]


def html(text):
    body = markdown.markdown(
        github_to_python_markdown(clip_pages(text)),
        extensions=["tables", "fenced_code", "toc"],
        extension_configs={"toc": {"slugify": lambda value, sep: slug(value)}},
    )
    # The Contents list: page numbers. The Appendix B tables: compact, no borders.
    body = re.sub(r'(<h2 id="contents">Contents</h2>)(.*?)(<hr />)',
                  r'\1<nav class="contents">\2</nav>\3', body, count=1, flags=re.S)
    body = re.sub(r"<table>(\s*<tr><td>)", r'<table class="clips">\1', body)
    body = re.sub(r'(<nav class="contents">.*?</nav>)',
                  lambda m: re.sub(r"(</a>): ([^<]*)", r' <span class="note">(\2)</span>\1', m.group(1)),
                  body, count=1, flags=re.S)
    return f"<!DOCTYPE html><html><head><meta charset='utf-8'><title>usrp-rc manual</title>" \
           f"<style>{CSS}</style></head><body>{MAKER}{body}</body></html>"


def main(src="MANUAL.md", dst="build/MANUAL.pdf"):
    doc = weasyprint.HTML(string=html(open(src, encoding="utf-8").read()), base_url=".")
    doc.write_pdf(dst)
    print(f"manual-pdf: {dst}")


if __name__ == "__main__":
    main(*sys.argv[1:])
