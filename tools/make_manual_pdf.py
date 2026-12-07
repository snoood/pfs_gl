#!/usr/bin/env python3
"""Turn docs/MANUAL.md into docs/MANUAL.pdf.

    python3 tools/make_manual_pdf.py [input.md] [output.pdf]

Converts the markdown to HTML with a small built-in converter (it covers
what the manual uses: headings, paragraphs, lists, tables, fenced code,
inline code, bold, italics and links) and prints the HTML to PDF with a
headless Chrome / Chromium, or wkhtmltopdf if no Chrome is found. No
Python packages are needed.
"""
import html, os, re, shutil, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)


def slug(text):
    """GitHub-style heading anchor."""
    text = re.sub(r"[`*]", "", text).strip().lower()
    text = re.sub(r"[^\w\- ]", "", text)
    return text.replace(" ", "-")


def inline(text):
    """Inline markdown -> HTML. Code spans are swapped out for placeholders
    first, so their contents stay literal and bold/links can wrap them."""
    codes = []

    def keep(m):
        codes.append("<code>" + html.escape(m.group(1)) + "</code>")
        return f"\x01{len(codes) - 1}\x02"
    s = re.sub(r"`([^`]+)`", keep, text)
    s = html.escape(s, quote=False)
    s = re.sub(r"\[([^\]]+)\]\(([^)]+)\)", r'<a href="\2">\1</a>', s)
    s = re.sub(r"\*\*(.+?)\*\*", r"<strong>\1</strong>", s)
    s = re.sub(r"(?<![\w*])\*(?!\s)(.+?)(?<!\s)\*(?![\w*])", r"<em>\1</em>", s)
    return re.sub(r"\x01(\d+)\x02", lambda m: codes[int(m.group(1))], s)


def convert(md):
    lines = md.split("\n")
    out, i = [], 0
    para = []
    in_entry = [False]

    def flush_para():
        if para:
            out.append("<p>" + inline(" ".join(para)) + "</p>")
            para.clear()

    while i < len(lines):
        line = lines[i]
        s = line.strip()
        if s.startswith("```"):
            flush_para()
            lang = s[3:].strip()
            i += 1
            code = []
            while i < len(lines) and not lines[i].strip().startswith("```"):
                code.append(lines[i])
                i += 1
            out.append(f'<pre class="{html.escape(lang)}"><code>' +
                       html.escape("\n".join(code)) + "</code></pre>")
            i += 1
            continue
        m = re.match(r"^(#{1,6})\s+(.*)$", s)
        if m:
            flush_para()
            n, text = len(m.group(1)), m.group(2)
            if in_entry[0]:
                out.append("</section>")
                in_entry[0] = False
            if n == 3:                       # one command: keep it on one page
                out.append('<section class="entry">')
                in_entry[0] = True
            out.append(f'<h{n} id="{slug(text)}">{inline(text)}</h{n}>')
            i += 1
            continue
        if s == "---":
            flush_para()
            i += 1
            continue
        if s.startswith("|") and i + 1 < len(lines) and re.match(r"^\|[\s:|-]+\|$", lines[i + 1].strip()):
            flush_para()
            def cells(row):
                return [c.strip() for c in row.strip().strip("|").split("|")]
            head = cells(s)
            i += 2
            rows = []
            while i < len(lines) and lines[i].strip().startswith("|"):
                rows.append(cells(lines[i]))
                i += 1
            t = ["<table><thead><tr>"] + [f"<th>{inline(c)}</th>" for c in head] + ["</tr></thead><tbody>"]
            for r in rows:
                t.append("<tr>" + "".join(f"<td>{inline(c)}</td>" for c in r) + "</tr>")
            t.append("</tbody></table>")
            out.append("".join(t))
            continue
        lm = re.match(r"^(\s*)([*-]|\d+\.)\s+(.*)$", line)
        if lm:
            flush_para()
            ordered = lm.group(2)[0].isdigit()
            tag = "ol" if ordered else "ul"
            items = []
            while i < len(lines):
                lm = re.match(r"^(\s*)([*-]|\d+\.)\s+(.*)$", lines[i])
                if lm:
                    items.append([lm.group(3)])
                    i += 1
                elif lines[i].startswith("  ") and lines[i].strip() and items:
                    if lines[i].strip().startswith("```"):          # code inside an item
                        j = i + 1
                        code = []
                        while j < len(lines) and not lines[j].strip().startswith("```"):
                            code.append(lines[j][2:] if lines[j].startswith("  ") else lines[j])
                            j += 1
                        items[-1].append("\x00" + "\n".join(code))
                        i = j + 1
                    else:
                        items[-1].append(lines[i].strip())
                        i += 1
                else:
                    break
            out.append(f"<{tag}>")
            for it in items:
                text = " ".join(x for x in it if not x.startswith("\x00"))
                codes = "".join("<pre><code>" + html.escape(x[1:]) + "</code></pre>"
                                for x in it if x.startswith("\x00"))
                out.append(f"<li>{inline(text)}{codes}</li>")
            out.append(f"</{tag}>")
            continue
        if not s:
            flush_para()
            i += 1
            continue
        para.append(s)
        i += 1
    flush_para()
    if in_entry[0]:
        out.append("</section>")
    return "\n".join(out)


CSS = """
@page { size: A4; margin: 16mm 15mm 18mm 15mm; }
body { font-family: "DejaVu Sans", "Liberation Sans", Arial, sans-serif; font-size: 9.6pt;
       line-height: 1.42; color: #1a1c2c; }
h1 { font-size: 22pt; margin: 0 0 6pt; color: #29366f; }
h2 { font-size: 15pt; color: #29366f; border-bottom: 2px solid #3b5dc9; padding-bottom: 3pt;
     margin-top: 0; page-break-before: always; }
h1 + p + p + h2, #contents { page-break-before: avoid; }
h3 { font-size: 11.5pt; margin: 16pt 0 4pt; padding: 3pt 6pt; background: #eef2fb;
     border-left: 4px solid #3b5dc9; page-break-after: avoid; font-family: "DejaVu Sans Mono", monospace; }
h3 code { background: none; padding: 0; font-size: inherit; }
p { margin: 4pt 0; }
section.entry { page-break-inside: avoid; }
p:has(> strong:only-child) { page-break-after: avoid; }
code { font-family: "DejaVu Sans Mono", "Liberation Mono", monospace; font-size: 8.6pt;
       background: #f1f2f6; padding: 0 2pt; border-radius: 2pt; }
pre { background: #f6f7fa; border: 1px solid #d8dbe5; border-radius: 3pt; padding: 5pt 7pt;
      margin: 3pt 0 6pt; white-space: pre-wrap; page-break-inside: avoid; }
pre code { background: none; padding: 0; font-size: 8.4pt; }
table { border-collapse: collapse; width: 100%; margin: 3pt 0 7pt; page-break-inside: auto; }
tr { page-break-inside: avoid; }
th, td { border: 1px solid #d8dbe5; padding: 2.5pt 5pt; text-align: left; vertical-align: top; }
th { background: #eef2fb; }
ul, ol { margin: 3pt 0 6pt; padding-left: 18pt; }
li { margin: 1.5pt 0; }
a { color: #3b5dc9; text-decoration: none; }
strong { color: #111; }
"""


def find_printer():
    for name in ("google-chrome", "google-chrome-stable", "chromium", "chromium-browser", "chrome"):
        p = shutil.which(name)
        if p:
            return "chrome", p
    p = shutil.which("wkhtmltopdf")
    return ("wkhtmltopdf", p) if p else (None, None)


def main():
    src = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "docs", "MANUAL.md")
    dst = sys.argv[2] if len(sys.argv) > 2 else os.path.splitext(src)[0] + ".pdf"
    with open(src, encoding="utf-8") as f:
        md = f.read()
    title = "pfs_gl Command Reference"
    doc = (f"<!DOCTYPE html><html><head><meta charset='utf-8'><title>{title}</title>"
           f"<style>{CSS}</style></head><body>{convert(md)}</body></html>")
    kind, exe = find_printer()
    if not kind:
        sys.exit("make_manual_pdf: no google-chrome, chromium or wkhtmltopdf found")
    with tempfile.TemporaryDirectory() as tmp:
        page = os.path.join(tmp, "manual.html")
        with open(page, "w", encoding="utf-8") as f:
            f.write(doc)
        if kind == "chrome":
            cmd = [exe, "--headless", "--disable-gpu", "--no-sandbox",
                   f"--user-data-dir={os.path.join(tmp, 'profile')}",
                   "--no-pdf-header-footer", "--print-to-pdf-no-header",
                   f"--print-to-pdf={os.path.abspath(dst)}", "file://" + page]
        else:
            cmd = [exe, "--enable-internal-links", "--footer-center", "[page]", page, dst]
        r = subprocess.run(cmd, capture_output=True, text=True)
        if r.returncode != 0 or not os.path.exists(dst):
            sys.stderr.write(r.stdout + r.stderr)
            sys.exit(f"make_manual_pdf: {kind} failed")
    print("wrote", dst)


if __name__ == "__main__":
    main()
