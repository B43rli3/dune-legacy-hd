# HD unit and structure sprites

Dune Legacy can draw units and structures with HD true-color sprites instead of the original 8-bit
graphics. Packs are optional: everything without a pack keeps its classic graphic.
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

Sprites with a weapon (turret packs, Trike, Quad) also need the end of the barrel in `sprite.ini`, in map tiles:
`MuzzleForward` = distance from the pivot, `MuzzleHeight` = how far the barrel is drawn above the pivot,
`MuzzleSpread` = distance of each barrel from the middle (twin barrels only). Muzzle flash and shells start there;
without these keys they start at the pivot. Keep the keys when a pack is replaced, adjust them if the barrel changes.

`WorldScale` is the frame width in map tiles. Anchor 0.5/0.5 = the unit's pivot is the frame center.
`Frames` (default 1) = animation frames per direction; the atlas holds frame 0 for all directions,
then frame 1 for all directions, and so on (cell = frame x Directions + direction).
`Directions=1` is for graphics that do not rotate (structures).

## Which units use HD packs

| Unit | Packs | Note |
| --- | --- | --- |
| Battle tank | `Tank_Base` + `Tank_Gun` | turret turns on its own |
| Siege tank | `Siegetank_Base` + `Siegetank_Gun` | turret turns on its own |
| Devastator | `Devastator_Base` + `Devastator_Gun` | turret follows the hull, as in Dune II |
| Sonic tank | `Tank_Base` + `Sonictank_Gun` | shares the battle tank hull |
| Rocket launcher | `Tank_Base` + `Launcher_Gun` | shares the battle tank hull |
| Deviator | `Tank_Base` + `Deviator_Gun` (falls back to `Launcher_Gun`) | shares the battle tank hull |
| Harvester | `Harvester`, optional `Harvester_Sand` | sand plume: Frames = 4 played as a loop (0,1,2,3), same pivot as the body |
| Raider trike | `RaiderTrike` (falls back to `Trike`) | |
| Trike, Quad, MCV and all other units using the default drawing | their ObjPic | e.g. `Trike`, `Quad`, `MCV` |
| Sandworm | `Sandworm` | only the mouth while it eats, see below |
| Structures except walls and turrets | their ObjPic | e.g. `ConstructionYard`, see below |

Units with a turret switch to HD only when hull **and** turret packs exist, so a classic
pixel-art turret never sits on an HD hull. Units not listed
still draw classic graphics.

## From the design pipeline

`render_unit.py` + `compose.py` write `sheets/<unit>_<layer>_color.png` and `_mask.png`.
Convert them with:

```
python3 tools/hd/pack_unit.py out/tank/sheets tank \
    --layer hull=Tank_Base --layer turret=Tank_Gun --out data/hd/units
```

Animated graphics have one row per animation frame in the input sheet. Pass `--frames`:

```
python3 tools/hd/pack_unit.py out/harvester/sheets harvester \
    --layer sand=Harvester_Sand --frames 4 --out data/hd/units
```

## Shadows

The packs keep their painted shadow: black (RGB below 25), alpha below 215, light from the left and a little from above, no shadow
cut off at the edge of the frame. When a pack is loaded, `src/FileClasses/HDShadow.cpp` takes this shadow out of the picture, makes it
2.2 times as long and softer with the distance. Four kinds, chosen by the name of the pack in `HDSpriteManager.cpp`:

- `Cast`: structures and ground vehicles, as described above.
- `CastShort`: infantry. The same, but only 1.4 times as long, otherwise a soldier throws a longer shadow than a tank.
- `Silhouette`: aircraft and `*_Gun`. The pack has no shadow, the game makes it from the outline.
- `Painted`: slabs, tracks, craters, ruins, dead units, bullets, the sandworm and the harvester's sand. The picture stays as it is.

In the game all shadows lie on the ground below all structures and units. With the light quality Medium and High they are collected in
one picture of 1/4 or 1/2 of the resolution, so that they do not add up where two meet; with Low and Off they are drawn one by one.
Units and structures that stand in the shadow of a structure get darker, with every quality. Units on a structure (repair yard,
refinery) throw their shadow on it. The classic graphics are not affected. Test map: `tests/maps/hd_shadow_test.ini`.

## Structures

- `Directions=1`, pivot = center of the structure's tiles. At 160 px per tile a 2x2 structure uses a
  480 px frame (`WorldScale` 3.0), which leaves room for the shadow and an overhanging roof.
- The background is transparent: the game draws the ground underneath.
- HD frame 0 is classic frame 2, HD frame 1 is classic frame 3, and so on; the index wraps around `Frames`.
  Every idle structure alternates between classic frames 2 and 3, so a pack whose second frame means something else
  needs `ClassicFrames`: the HD frames for classic frame 2, 3, 4, ... (the last entry counts for all later ones).
  The refinery uses classic 2-3 when idle, 2-7 while it waits for a harvester and 8-9 with a harvester in the dock,
  so a pack with an empty and a full dock has `Frames = 2` and `ClassicFrames = 0,0,0,0,0,0,1,1`.
- Turrets have two packs, like tanks: `GunTurret_Base` and `RocketTurret_Base` (one picture) and `GunTurret_Gun` and
  `RocketTurret_Gun` (16 directions, pivot in the middle). Both must exist, otherwise the classic turret is drawn. At close
  range the rocket turret shoots shells out of a cannon between the rockets: `MuzzleCannonForward`, `MuzzleCannonHeight`.
- `Wall` has 12 frames in the classic order: alone, left-right, up-right, up-down, down-right, up-down-right, up-left,
  up-left-right, down-left, up-down-left, down-left-right, all four. Broken ends show the same shape without damage.
  Test map for both: `tests/maps/hd_walls_test.ini`.
- Infantry (`Soldier`, `Trooper`, `Saboteur`) has 16 directions and 3 frames: 0 = standing, 1 = left step, 2 = right step, played
  as 0, 1, 0, 2. Groups need no pack, the game splits them into single soldiers. Test map: `tests/maps/hd_infantry_test.ini`.
- Aircraft (`Ornithopter` with 3 wing frames, `Carryall` with frame 0 = empty and 1 = with cargo, `Frigate`) have no shadow in the
  picture: the game makes it from the outline, see Shadows. Test map: `tests/maps/hd_aircraft_test.ini`.
- `ConstructionSite_<width>x<height>` (tiles) is shown while a new structure is set up, for every structure of that size
  except walls: frame 0, then frame 1, then the structure, about 4 seconds in all. The classic graphics blink instead.
- Structures are drawn from the upper left to the lower right, so a building covers the shadow of its left
  neighbor and its roof covers the building above it.
- Pack them like units: `pack_unit.py <sheets> bauhof --layer base=ConstructionYard --out data/hd/units`.
  More than one frame: `--frames 2`, and `--classic-frames 0,0,0,0,0,0,1,1` writes `ClassicFrames`.
  A `_glow.png` sheet becomes `emissive.png`, a `_normal.png` sheet becomes `normal.png`.
  The `Muzzle...` values of an existing `sprite.ini` are kept.
- `normal.png` (RGB, same size as `color.png`) is the direction of the surface on the map: R = east, G = north, B = up,
  value / 127.5 - 1, flat ground = 128,128,255. Only the light of explosions and shots uses it (docs/SHADERS.md),
  the daylight stays baked into `color.png`. It works for units too: the directions are those of the map, not of the unit.

Test map: `tests/maps/hd_structures_test.ini` (use `--test-reveal` to see all houses).
`tests/maps/hd_buildings_test.ini` and `hd_buildings2_test.ini` show every building with an HD pack in four house colors.
`tests/maps/hd_refinery_test.ini` shows a harvester docking at a refinery.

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
for comparison; `tests/maps/hd_vehicles_test.ini` has every vehicle type), saves a screenshot after the given game time and quits. Works headless, e.g.
`SDL_AUDIODRIVER=dummy xvfb-run ./dunelegacy ...`. On Linux the data directory is
`/usr/local/share/DuneLegacy` unless you install elsewhere; the PAK files can also go to
`~/.config/dunelegacy/data`. The zoom level comes from `Preferred Zoom Level` in `Dune Legacy.ini`.

## Frame size per unit

Units can use larger frames than the battle tank (e.g. 320 or 640 px for launcher, devastator,
harvester, MCV). Keep the same pixel density: `pack_unit.py` sets `WorldScale = FrameSize / 256 * 1.6`
(`--tiles-per-256px`), so a 320 px frame covers 2.0 tiles. Every frame is drawn centered on the unit's
pivot; hull and turret packs may have different frame sizes. The classic turret offset tables are not
used for HD units: bake the turret position into the turret sheet.

## Effects

Particles (sparks, smoke, light, dust), rocket trails, muzzle flashes, the dust of vehicles and the smoke of damaged units and buildings live in `src/ParticleSystem.cpp`. They are only
drawn: nothing is saved and the simulation never reads them. Switch off with `HD Effects = false` in `[Video]`.

Vehicles and structures that blow up also throw broken pieces and dust, and the explosion is larger than the classic one
(`ParticleSystem::addDestruction()`, not with `Light Quality = off`). Big explosions in view shake the picture for less
than half a second; only the drawing moves, not the mouse. `Screen Shake = false` in `[Video]` turns off this and the
classic shaking (death hand, devastator, ...).

`data/hd/fx/<ObjPicName>/` replaces a classic explosion with an HD animation: `sprite.ini` as for units (`Directions=1`),
`color.png` and `glow.png` (fire on black, added weakly). The names are `Hit_Gas`, `Hit_ShellSmall`, `Hit_ShellMedium`,
`Hit_ShellLarge`, `ExplosionSmall`, `ExplosionMedium1`, `ExplosionMedium2`, `ExplosionLarge1`, `ExplosionLarge2`,
`ExplosionSmallUnit`, `ExplosionFlames` (a loop) and `ExplosionSpiceBloom`. The duration is set in
`src/ParticleSystem.cpp`; the classic explosion object keeps its own, so savegames do not change.

Visual tests: `--test-construction` (map `tests/maps/hd_construction_test.ini`) sets up all structures again and again, `--test-effects` shows all explosions and rockets, `--test-muzzle` with `tests/maps/hd_muzzle_test.ini`
lets every unit with an HD weapon fire in 16 directions and holds the flashes for a second.

## Camera

Only in the HD look (F8): the view scrolls in every frame with a short ease in and out, as fast as the classic
scrolling at normal game speed (`Game::updateCamera()`). F1 to F3 and the mouse wheel change the zoom level with an
animation of 0.22 seconds; the wheel zooms at the mouse position. There are still three zoom levels, because the
classic sprites only exist for those. During the animation `Game::drawWorldZooming()` draws the world at the level that
shows more and enlarges the part in view. Mouse input uses the new level at once, and nothing of this is saved or part
of the game state.

## Spice blooms

Blooms need no pack: `HDTerrain` draws HD sand and puts a computed mound on it, which swells and sinks a little. As in
the classic graphics the special bloom differs only a little in its shape, so it does not give away what it is. When a
bloom bursts, its animation is followed by spice dust over the new field. Test map: `tests/maps/hd_bloom_test.ini`.

## Sandworm

`Sandworm` (Directions=1, any number of Frames) shows the mouth while the worm eats; without the pack the classic
picture is drawn. The frames are spread over 90 game cycles, the length of the classic animation. The victim disappears
after the first 10 cycles, so the mouth should close there for the first time, and the last frame should be almost empty.
While the worm moves, the ground shimmers (`ParticleSystem::drawShimmer()`, also used for the sonic bullet) and a little sand is thrown up. Test map: `tests/maps/hd_worm_test.ini`.

## Ground: concrete, ruins, craters, tracks, wrecks; shells and rockets

All packs are optional and lie in `data/hd/units`; without a pack the classic picture is drawn. House colors only where it says `mask.png`.

| Pack | Directions | Frames | Size |
| --- | --- | --- | --- |
| `DestroyedStructure` | 1 | 21: 0 wall, 1 1x1, 2-5 2x2, 6-11 3x2, 12-20 3x3, row by row | exactly one tile (`WorldScale` 1), transparent, HD ground below |
| `RockDamage` | 1 | 6: first half small (small rocket), second half large craters | 2 tiles, crater in the middle |
| `SandDamage` | 1 | 4: first half small, second half large craters | 2 tiles |
| `Terrain_Tracks` | 1 | 8: driving up, up-right, right, down-right, down, down-left, left, up-left | one tile, or 240 px with `WorldScale` 1.5: only the diagonal tracks may reach over the edge |
| `Concrete` | 1 | 4 variants, chosen by the place: 60%, 20%, 10%, 10% | exactly one tile, opaque, every variant fits to every other; without the pack concrete looks like rock |
| `DeadInfantry` | 1 | 4: 0 shot, 1 shot on sand after half of the time, 2-3 run over | like the infantry packs, with `mask.png` |
| `DeadAirUnit` | 1 | 6: ornithopter on rock, on sand, on sand later, carryall on rock, on sand, on sand later | like the aircraft packs, with shadow and `mask.png` |
| `Bullet_SmallRocket`, `Bullet_MediumRocket`, `Bullet_LargeRocket` | 16 | 1 | pivot in the middle, no smoke, no shadow |
| `Bullet_Small`, `Bullet_Medium`, `Bullet_Large` | 1 | 1 | pivot in the middle |

- The map stores the 14 classic numbers of a ruin, which structures of different sizes share. The game finds out the size from
  the tiles around, so a piece can change its picture when the rest of the ruin is built over.
  A `DestroyedStructure` pack with fewer than 21 frames is used in the classic order.
- Which of the small or large craters is drawn depends on its place on the map.
- Straight tracks must meet at the middle of the tile edges, diagonal ones at the corners. The game fades them out.

Test map: `tests/maps/hd_ground_marks_test.ini` (with `--test-select`, then key A and a click on a building).
