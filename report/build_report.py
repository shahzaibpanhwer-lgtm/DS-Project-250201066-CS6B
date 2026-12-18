#!/usr/bin/env python3
"""
ChessTrie - build the technical report PDF
===========================================

    pip install markdown
    python3 report/build_report.py

Converts report/report.md to report/report.html (styled for A4 print), then
prints it to report/ChessTrie_Technical_Report.pdf with headless Chromium via
Node's Playwright (report/print_pdf.js). If Node/Playwright is not available,
open report.html in any browser and use Print -> Save as PDF instead.
"""

from __future__ import annotations

import os
import re
import shutil
import subprocess
import sys

try:
    import markdown
except ImportError:  # pragma: no cover
    sys.exit("error: the markdown package is required.  pip install markdown")

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "report.md")
HTML = os.path.join(HERE, "report.html")
PDF = os.path.join(HERE, "ChessTrie_Technical_Report.pdf")

CSS = """
@page { size: A4; margin: 18mm 17mm 18mm 17mm; }
html { font-size: 10pt; }
body { font-family: "Charter", "Georgia", "DejaVu Serif", serif; color: #191919;
       line-height: 1.45; max-width: 820px; margin: 0 auto; }
h1 { font-size: 21pt; margin: 0 0 4px 0; line-height: 1.2; }
.subtitle { font-size: 12pt; color: #555; margin: 0 0 14px 0; }
h2 { font-size: 14pt; margin: 22px 0 8px 0; border-bottom: 1px solid #ccc;
     padding-bottom: 3px; break-after: avoid; }
h3 { font-size: 11.5pt; margin: 16px 0 6px 0; break-after: avoid; }
p, li { text-align: left; }
code { font-family: "DejaVu Sans Mono", "Consolas", monospace; font-size: 8.6pt;
       background: #f3f3f3; padding: 0 3px; border-radius: 3px; }
pre { background: #f5f5f5; padding: 8px 10px; border-radius: 4px; font-size: 8.3pt;
      overflow-x: auto; break-inside: avoid; }
pre code { background: none; padding: 0; }
table { border-collapse: collapse; margin: 8px 0 12px 0; font-size: 8.6pt;
        break-inside: avoid; }
th, td { border-bottom: 1px solid #ddd; padding: 3px 7px; vertical-align: top; }
th { border-bottom: 1.5px solid #888; text-align: left; }
img { display: block; max-width: 92%; margin: 8px auto 4px auto; break-inside: avoid; }
hr { border: none; border-top: 1px solid #ddd; margin: 18px 0; }
.titleblock table { font-size: 10pt; margin-top: 6px; }
.titleblock td, .titleblock th { border: none; padding: 2px 10px 2px 0; }
blockquote { border-left: 3px solid #ccc; margin: 8px 0; padding: 2px 12px; color: #444; }
"""


def main() -> int:
    text = open(SRC, encoding="utf-8").read()

    # Front matter: title and subtitle.
    title = subtitle = ""
    m = re.match(r"^---\n(.*?)\n---\n", text, re.S)
    if m:
        for line in m.group(1).splitlines():
            key, _, value = line.partition(":")
            value = value.strip().strip('"')
            if key.strip() == "title":
                title = value
            elif key.strip() == "subtitle":
                subtitle = value
        text = text[m.end():]

    body = markdown.markdown(text, extensions=["tables", "fenced_code", "md_in_html"])
    html = (f"<!DOCTYPE html>\n<html lang=\"en\"><head><meta charset=\"utf-8\">"
            f"<title>{title}</title><style>{CSS}</style></head><body>"
            f"<h1>{title}</h1><p class=\"subtitle\">{subtitle}</p>{body}</body></html>")
    with open(HTML, "w", encoding="utf-8") as fh:
        fh.write(html)
    print(f"wrote {HTML}")

    node = shutil.which("node")
    if not node:
        print("node not found: open report.html in a browser and print to PDF")
        return 0
    result = subprocess.run([node, os.path.join(HERE, "print_pdf.js"), HTML, PDF])
    if result.returncode == 0:
        print(f"wrote {PDF}")
    return result.returncode


if __name__ == "__main__":
    raise SystemExit(main())
