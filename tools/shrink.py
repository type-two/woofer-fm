#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.11"
# dependencies = ["pillow"]
# ///
"""Make the guides' screenshots small without changing a pixel.

    tools/shrink.py [APP ...]     every app when none is named

The simulator writes each 240 x 240 screen as a full-colour PNG of about 170 KB. A screen has few colours, so
the same picture as a palette PNG is a tenth of that. A picture with more than 256 colours is only recompressed.
Each result is compared with the original pixel for pixel and kept only if it is identical and smaller.
Run it after tests/screens.txt has been rendered again, before committing.
"""
import io, pathlib, sys
from PIL import Image, ImageChops

ROOT = pathlib.Path(__file__).resolve().parent.parent
apps = sys.argv[1:] or sorted(p.name for p in (ROOT / "apps").iterdir() if p.is_dir())
before = after = n = 0
for app in apps:
    for f in sorted((ROOT / "apps" / app / "docs").rglob("*.png")):
        raw = f.read_bytes()
        im = Image.open(io.BytesIO(raw)).convert("RGBA")
        small = im.convert("RGB") if im.getextrema()[3] == (255, 255) else im
        if small.getcolors(256):
            small = small.quantize(256, dither=Image.Dither.NONE)
        buf = io.BytesIO()
        small.save(buf, "PNG", optimize=True)
        same = ImageChops.difference(Image.open(io.BytesIO(buf.getvalue())).convert("RGBA"), im).getbbox() is None
        before += len(raw)
        if same and buf.tell() < len(raw):
            f.write_bytes(buf.getvalue())
            after += buf.tell()
            n += 1
        else:
            after += len(raw)
print(f"{n} pictures made smaller: {before // 1024} KB -> {after // 1024} KB")
