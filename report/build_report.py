#!/usr/bin/env python3
"""
ChessTrie - build the technical report PDF
===========================================
    pip install markdown
    python3 report/build_report.py
"""
from __future__ import annotations
import os, re, shutil, subprocess, sys

try:
    import markdown
except ImportError:
    sys.exit("error: pip install markdown")

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "report.md")
HTML = os.path.join(HERE, "report.html")
PDF = os.path.join(HERE, "ChessTrie_Technical_Report.pdf")

CSS = """
@page { size: A4; margin: 16mm 15mm 10mm 15mm; @bottom-left { content: none; } @bottom-center { content: none; } @bottom-right { content: none; } }
html { font-size: 9.5pt; }
body { font-family: "Segoe UI", "Helvetica Neue", Arial, sans-serif; color: #1a1a2e;
       line-height: 1.4; max-width: 820px; margin: 0 auto; }
h1 { font-size: 20pt; margin: 0 0 2px 0; line-height: 1.15; color: #2c3e50;
     font-weight: 700; }
.subtitle { font-size: 11pt; color: #7f8c8d; margin: 0 0 10px 0; font-weight: 400; }
h2 { font-size: 12.5pt; margin: 18px 0 6px 0; padding: 0 0 3px 0;
     border-bottom: 2px solid #2c3e50; color: #2c3e50;
     font-weight: 700; break-after: avoid; letter-spacing: 0.3px; }
h3 { font-size: 10.5pt; margin: 12px 0 4px 0; color: #2c3e50; font-weight: 600;
     border-left: 3px solid #3498db; padding-left: 8px; break-after: avoid; }
p, li { text-align: left; font-size: 9pt; }
code { font-family: "Consolas", "DejaVu Sans Mono", monospace; font-size: 8pt;
       background: #ecf0f1; padding: 1px 4px; border-radius: 3px; }
pre { background: #f8f9fa; padding: 6px 10px; border-radius: 4px; font-size: 7.8pt;
      border-left: 3px solid #3498db; break-inside: avoid; }
pre code { background: none; padding: 0; }
table { border-collapse: collapse; margin: 6px 0 10px 0; font-size: 8pt;
        break-inside: avoid; width: 100%; }
th { background: #2c3e50; color: #fff; padding: 4px 6px; text-align: left;
     font-weight: 600; font-size: 8pt; }
td { border-bottom: 1px solid #dfe6e9; padding: 3px 6px; vertical-align: top; }
tr:nth-child(even) { background: #f8f9fa; }
img { display: block; max-width: 90%; margin: 6px auto 4px auto; break-inside: avoid; }
hr { border: none; border-top: 1px solid #dfe6e9; margin: 12px 0; }
.titleblock table { font-size: 9pt; margin-top: 4px; }
.titleblock td, .titleblock th { border: none; padding: 2px 8px 2px 0;
     background: transparent; color: #1a1a2e; }
.titleblock th { color: #1a1a2e; }
blockquote { border-left: 3px solid #3498db; margin: 6px 0; padding: 2px 10px; color: #555; }
a { color: inherit; text-decoration: none; pointer-events: none; }
strong { color: #2c3e50; }
.fig-pair { display: flex; gap: 8px; align-items: flex-start; margin: 6px 0; break-inside: avoid; }
.fig-pair img { max-width: 48%; margin: 0; flex: 1; }
.verdict-box { background: linear-gradient(135deg, #eaf2f8, #d5e8d4); border-left: 4px solid #27ae60;
     border-radius: 6px; padding: 10px 14px; margin: 8px 0 10px 0; break-inside: avoid; }
.verdict-box strong:first-child { font-size: 11pt; color: #27ae60; display: block; margin-bottom: 4px; }
.verdict-box li { font-size: 8.5pt; margin: 2px 0; }
"""


def main() -> int:
    text = open(SRC, encoding="utf-8").read()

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

    # Pair consecutive images side-by-side
    body = re.sub(
        r'(<img\s[^>]+>)\s*\n?\s*(<img\s[^>]+>)',
        r'<div class="fig-pair">\1\2</div>',
        body
    )

    html = (f'<!DOCTYPE html>\n<html lang="en"><head><meta charset="utf-8">'
            f'<title>{title}</title><style>{CSS}</style></head><body>'
            f'<h1>{title}</h1><p class="subtitle">{subtitle}</p>{body}</body></html>')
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
