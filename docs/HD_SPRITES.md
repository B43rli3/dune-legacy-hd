# HD unit sprites

Dune Legacy can draw units with HD true-color sprites instead of the original 8-bit
graphics. Packs are optional: every unit without a pack keeps its classic graphic.
Switch off with `HD Units = false` in the `[Video]` section of `Dune Legacy.ini`.

## Pack layout

One folder per graphic, named after the ObjPic (`Tank_Base`, `Tank_Gun`, `Siegetank_Base`, ...,
see `ObjPicNames` in `include/FileClasses/GFXManager.h`):

```
data/hd/units/Tank_Base/
  sprite.ini   [Sprite] Directions, FrameSize, Columns, AnchorX, AnchorY, WorldScale, Mask
  color.png    RGBA atlas, frames in a grid, direction 0 = east, counter-clockwise
  mask.png     greyscale atlas, white = painted in the house color (optional)
```

`WorldScale` is the frame width in map tiles. Anchor 0.5/0.5 = the unit's pivot is the frame center.

## From the design pipeline

`render_unit.py` + `compose.py` write `sheets/<unit>_<layer>_color.png` and `_mask.png`.
Convert them with:

```
python3 tools/hd/pack_unit.py out/tank/sheets tank \
    --layer hull=Tank_Base --layer turret=Tank_Gun --out data/hd/units
```

## How it is drawn

- Direction = `round(angle * Directions / 8)`, taken from the unit's continuous angle.
  The simulation keeps its 8 directions, so multiplayer, savegames and replays are unaffected.
- House color: the color atlas is drawn, then a paint atlas (luminance x 1.65, alpha = mask)
  with `SDL_SetTextureColorMod(house color)`. Same formula as `colorize()` in `compose.py`,
  no shaders, no per-house copies.
- Frames are reduced to at most 128 px and kept in 3 levels (128/64/32) to avoid shimmering
  when scaled down; the level is picked from the on-screen size.

## Checking a pack without the game data

```
cmake -B build -DDUNELEGACY_BUILD_HD_TOOLS=ON
cmake --build build --target hdsprite_preview
./build/bin/hdsprite_preview data/hd/units/Tank_Base data/hd/units/Tank_Gun preview.png
```

Renders all 6 houses x 32 angles at the three zoom levels with the game's own drawing code.

## Seeing it in the real game (needs the Dune II PAK files)

```
dunelegacy --window --test-map=tests/maps/hd_tank_test.ini --test-screenshot=hd_test.png [--test-seconds=3]
```

Starts the test map directly (battle tanks of all 6 houses in 8 directions, classic siege tanks
for comparison), saves a screenshot after the given game time and quits. Works headless, e.g.
`SDL_AUDIODRIVER=dummy xvfb-run ./dunelegacy ...`. On Linux the data directory is
`/usr/local/share/DuneLegacy` unless you install elsewhere; the PAK files can also go to
`~/.config/dunelegacy/data`. The zoom level comes from `Preferred Zoom Level` in `Dune Legacy.ini`.
