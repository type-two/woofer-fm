#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.11"
# dependencies = ["markdown", "pillow"]
# ///
"""Turn an app's user guide into one HTML file that opens anywhere.

    tools/guide.py APP        apps/APP/docs/MANUAL.md -> apps/APP/docs/guide.html

The guide is plain Markdown with its screenshots in docs/img (made by the simulator from tests/screens.txt).
Every picture is put inside the HTML file, so the one file can be sent to someone on its own. Screens are
240 x 240 on the synth; they are shown at twice that, with hard pixel edges.
"""
import base64, html, io, mimetypes, pathlib, re, sys
import markdown
from PIL import Image

ROOT = pathlib.Path(__file__).resolve().parent.parent

CSS = """
:root { color-scheme: light dark; --bg:#f6f4ef; --fg:#1d1c1a; --dim:#6b675f; --line:#d9d4c8; --card:#fffdf8; --accent:#b4530a; }
@media (prefers-color-scheme: dark) { :root { --bg:#151412; --fg:#ece8df; --dim:#a39d90; --line:#34312c; --card:#1e1c19; --accent:#f2a33c; } }
* { box-sizing: border-box; }
body { margin:0; background:var(--bg); color:var(--fg); font:17px/1.6 -apple-system, "Segoe UI", system-ui, sans-serif; }
main { max-width: 760px; margin: 0 auto; padding: 40px 22px 80px; }
h1 { font-size: 2.1em; line-height:1.15; margin: 0 0 .2em; letter-spacing:-.01em; }
h2 { font-size: 1.4em; margin: 2.2em 0 .5em; padding-top: .9em; border-top: 1px solid var(--line); }
h3 { font-size: 1.1em; margin: 1.7em 0 .4em; }
p, li { max-width: 68ch; }
a { color: var(--accent); }
code, kbd { font: .88em ui-monospace, Menlo, monospace; background: var(--card); border:1px solid var(--line); border-radius:4px; padding:.08em .35em; }
img { image-rendering: pixelated; width: 480px; max-width: 100%; height: auto; display:block; margin: 1em 0; border-radius: 10px; border: 1px solid var(--line); }
table { border-collapse: collapse; margin: 1em 0; width:100%; font-size:.95em; }
th, td { text-align:left; vertical-align:top; padding:.5em .7em; border-bottom:1px solid var(--line); }
th { color: var(--dim); font-weight:600; }
blockquote { margin:1em 0; padding:.6em 1em; border-left:3px solid var(--accent); background:var(--card); border-radius:0 8px 8px 0; }
.shots { display:grid; grid-template-columns: repeat(auto-fit, minmax(220px, 1fr)); gap: 14px; }
.shots img { width:100%; margin:0; }
footer { margin-top:3em; color:var(--dim); font-size:.85em; }
@media print { body { background:#fff; color:#000; } img { width: 320px; } h2 { break-after: avoid; } img, table { break-inside: avoid; } }
"""


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    app = ROOT / "apps" / sys.argv[1]
    src = app / "docs" / "MANUAL.md"
    if not src.is_file():
        sys.exit(f"guide.py: no {src}")
    text = src.read_text()
    body = markdown.markdown(text, extensions=["tables", "fenced_code", "sane_lists", "attr_list", "md_in_html"])
    missing = []

    def embed(m):
        ref = m.group(2)
        if re.match(r"^(https?:|data:)", ref):
            return m.group(0)
        f = (src.parent / ref).resolve()
        if not f.is_file():
            missing.append(ref)
            return m.group(0)
        kind, data = mimetypes.guess_type(f.name)[0] or "image/png", f.read_bytes()
        if kind == "image/png":                 # screens are flat colour: a palette PNG is a tenth of the size
            im = Image.open(f)
            if im.getcolors(256) or im.convert("RGB").getcolors(256):
                buf = io.BytesIO()
                im.convert("RGB").quantize(256, dither=Image.Dither.NONE).save(buf, "PNG", optimize=True)
                data = min(data, buf.getvalue(), key=len)
        return f'{m.group(1)}data:{kind};base64,{base64.b64encode(data).decode()}{m.group(3)}'

    body = re.sub(r'(<img[^>]*\ssrc=")([^"]+)(")', embed, body)
    if missing:
        sys.exit("guide.py: pictures the guide names but docs/ does not have: " + ", ".join(missing))
    m = re.search(r"^#\s+(.+)$", text, re.M)
    title = html.escape(m.group(1).strip() if m else sys.argv[1])
    out = app / "docs" / "guide.html"
    out.write_text(
        f'<!doctype html><html lang="en"><head><meta charset="utf-8">'
        f'<meta name="viewport" content="width=device-width, initial-scale=1"><title>{title}</title>'
        f"<style>{CSS}</style></head><body><main>{body}"
        f"<footer>Made from <code>apps/{sys.argv[1]}/docs/MANUAL.md</code> by <code>tools/guide.py</code>.</footer>"
        f"</main></body></html>\n")
    n = len(re.findall(r"<img", body))
    print(f"{out.relative_to(ROOT)}  {out.stat().st_size // 1024} KB, {n} pictures")


if __name__ == "__main__":
    main()
