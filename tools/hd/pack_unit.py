#!/usr/bin/env python3
"""Pack sprite sheets from the design pipeline (render_unit.py / compose.py)
into Dune Legacy HD packs.

Input:  <sheets>/<unit>_<layer>_color.png and <unit>_<layer>_mask.png,
        one row of N direction frames (dir 0 = east, counter-clockwise).
        With --frames K the sheet has K such rows, one per animation frame.
        Optional <unit>_<layer>_accent.png: markings in the house's accent color.
Output: <out>/<ObjPicName>/sprite.ini, color.png, mask.png, accent.png
        frames re-arranged into a near-square grid so the atlas stays small.

Example (battle tank):
  python3 tools/hd/pack_unit.py out/tank/sheets tank \
      --layer hull=Tank_Base --layer turret=Tank_Gun --out data/hd/units
Example (animated harvester sand plume, 4 frames):
  python3 tools/hd/pack_unit.py out/harvester/sheets harvester \
      --layer sand=Harvester_Sand --frames 4 --out data/hd/units
"""
import argparse, math, os
from PIL import Image

ap = argparse.ArgumentParser()
ap.add_argument("sheets")
ap.add_argument("unit")
ap.add_argument("--layer", action="append", required=True,
                help="pipeline layer = Dune Legacy ObjPic name, e.g. hull=Tank_Base")
ap.add_argument("--out", default="data/hd/units")
ap.add_argument("--frames", type=int, default=1,
                help="animation frames per direction: rows in the input sheet, applies to all --layer of this call")
ap.add_argument("--tiles-per-256px", type=float, default=1.6,
                help="pixel density: map tiles covered by 256 px (battle tank reference, 1.6). "
                     "WorldScale = frame / 256 * this, so 320 px frames become 2.0 tiles at the same density")
ap.add_argument("--world-scale", type=float, default=None,
                help="override WorldScale (frame width in map tiles) directly")
a = ap.parse_args()
if a.frames < 1:
    ap.error("--frames must be at least 1")

def to_grid(strip, frame, dirs, cols):
    # cell = animation frame * dirs + direction, as HDSprite::draw expects
    cells = dirs * a.frames
    rows = math.ceil(cells / cols)
    g = Image.new("RGBA", (frame * cols, frame * rows), (0, 0, 0, 0))
    for c in range(cells):
        x, y = (c % dirs) * frame, (c // dirs) * frame
        g.paste(strip.crop((x, y, x + frame, y + frame)), ((c % cols) * frame, (c // cols) * frame))
    return g

for spec in a.layer:
    layer, objpic = spec.split("=")
    color = Image.open(os.path.join(a.sheets, f"{a.unit}_{layer}_color.png")).convert("RGBA")
    frame = color.height // a.frames
    if frame < 1 or color.height % a.frames or color.width % frame:
        raise SystemExit(f"{a.unit}_{layer}: {color.width}x{color.height} does not divide into {a.frames} rows of square frames")
    dirs = color.width // frame
    if dirs not in (1, 8, 16, 32):
        raise SystemExit(f"{a.unit}_{layer}: {dirs} directions, expected 1, 8, 16 or 32 (check --frames)")
    cols = math.ceil(math.sqrt(dirs * a.frames))
    dst = os.path.join(a.out, objpic)
    os.makedirs(dst, exist_ok=True)
    to_grid(color, frame, dirs, cols).save(os.path.join(dst, "color.png"), optimize=True)
    mpath = os.path.join(a.sheets, f"{a.unit}_{layer}_mask.png")
    has_mask = os.path.exists(mpath)
    if has_mask:
        m = Image.open(mpath).convert("RGBA")
        # house-paint weight = red channel where the mask render is opaque, as in compose.py
        r, _, _, al = m.split()
        w = Image.composite(r, Image.new("L", m.size, 0), al.point(lambda v: 255 if v > 2 else 0))
        to_grid(Image.merge("RGBA", (w, w, w, w)), frame, dirs, cols).getchannel("R").save(os.path.join(dst, "mask.png"), optimize=True)
    apath = os.path.join(a.sheets, f"{a.unit}_{layer}_accent.png")
    has_accent = os.path.exists(apath)
    if has_accent:
        # accent markings (second house color, e.g. Fremen blue): grayscale weight, white = accent
        # same alpha handling as the mask: only where the accent render is opaque
        src = Image.open(apath)
        if "A" in src.getbands() or "transparency" in src.info:
            la = src.convert("LA")
            l, al = la.split()
            acc = Image.composite(l, Image.new("L", la.size, 0), al.point(lambda v: 255 if v > 2 else 0))
        else:
            acc = src.convert("L")
        to_grid(Image.merge("RGBA", (acc, acc, acc, acc)), frame, dirs, cols).getchannel("R").save(os.path.join(dst, "accent.png"), optimize=True)
    elif os.path.exists(os.path.join(dst, "accent.png")):
        os.remove(os.path.join(dst, "accent.png"))
    with open(os.path.join(dst, "sprite.ini"), "w") as f:
        f.write("[Sprite]\n"
                f"Directions={dirs}\n"
                + (f"Frames={a.frames}\n" if a.frames > 1 else "") +
                f"FrameSize={frame}\n"
                f"Columns={cols}\n"
                "AnchorX=0.5\nAnchorY=0.5\n"
                f"WorldScale={(a.world_scale if a.world_scale else round(frame / 256 * a.tiles_per_256px, 4))}\n"
                # no empty values: INIFile logs "Mask=" as a syntax error
                + ("Mask=mask.png\n" if has_mask else "")
                + ("Accent=accent.png\n" if has_accent else ""))
    print(f"{objpic}: {dirs} directions, {a.frames} frames, {frame}px frames, {cols} columns, mask={has_mask}, accent={has_accent}")
