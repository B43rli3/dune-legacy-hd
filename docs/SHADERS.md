# Shaders

The HD effects that need shaders run on SDL's "gpu" renderer. One HLSL source per shader in `shaders/` is compiled
for every graphics API, so Metal, Direct3D 12 and Vulkan show the same picture:

| API | Format | System |
| --- | --- | --- |
| Metal | MSL | macOS |
| Direct3D 12 | DXIL | Windows |
| Vulkan | SPIR-V | Windows, Linux |

The compiled shaders are committed as headers in `src/shaders/`. Building the game needs no shader compiler.

## Light

`LightPass` lights the finished world picture. A frame without lights in daylight costs nothing.

| Level | What happens | Cost |
| --- | --- | --- |
| 3 High | shader, light map with 1/2 of the resolution, light has a direction (relief) | every pixel of the screen once, every HD sprite once more |
| 2 Medium | shader, light map with 1/4 of the resolution | nearly the same, less video memory |
| 1 Low | lights are multiplied straight onto the scene, no shader, works with every renderer except software | only the lit pixels; bright places can clip |
| 0 Off | caller draws its lights in the classic way | |

Relief (level High, `scene_light_relief.frag.hlsl`): between `ParticleSystem::beginFrame()` and `draw()` every
`HDSprite::draw()` is recorded. The light pass draws the `normal.png` of these sprites into a map of the whole scene;
sprites without normals erase what they cover, so they and the ground count as flat. A second small map stores from
which direction the light comes. Flat surfaces look exactly the same as with Medium, walls that face an explosion become
brighter and the others stay dark. Frames without lights skip all of this.

In the game `ParticleSystem::draw()` hands the light of explosions, rockets and muzzle flashes to the light pass, after
the smoke and before sparks and fire, aircraft, fog and user interface. `LightPass::render()` may exchange the global
`screenTexture`: do not keep the pointer across `drawScreen()`.

`Light Quality = auto | off | low | medium | high` in `[Video]` of `Dune Legacy.ini`. For auto, medium and high the game asks
SDL for the "gpu" renderer on Windows and macOS (Direct3D 11 or Metal renderer if that fails); on Linux it keeps SDL's
choice, so the level is Low there unless `SDL_RENDER_DRIVER=gpu` is set. Changes need a restart.

Automatic detection measures the full-screen pass once at the real resolution: below 1.5 ms High, below 3 ms Medium,
otherwise Low.

## Flying sand, glow and color grading

`PostPass` finishes the picture of the world: thin veils of sand drift over the map, hot air trembles over rock, what is brighter than sand in the sun (fire, shots, lamps) glows a little,
the colors become warmer, the corners a bit darker. It runs only with the light quality High, after the aircraft and
before selection marks, fog and user interface, so those keep their colors and unexplored land stays black.

1. `post_bright.frag.hlsl` shrinks the scene to 360 rows and keeps the bright parts.
2. `post_blur.frag.hlsl` blurs rows and columns, twice.
3. `post_grade.frag.hlsl` draws the veils and the hot air, adds the glow and changes the colors, every pixel of the
   screen once. `Game::updatePostGround()` tells it where rock and sand are; there is no hot air over structures and in
   the fog, because a gap in it would give away a hidden structure, and no flying sand in the fog, so the fog looks the same
   over sand and rock. Everything moves with the game cycles, so it stands
   still while the game is paused.

The same step also draws:

- **Glittering spice**: a fine grid of three by three cells per tile, a few cells on spice flash for a moment like
  crystals in the sun, each at its own time; more on thick spice. Blue channel of the ground texture (Game::updatePostGround()).
  Not in the fog.
- **Shock waves**: big explosions of destroyed units and structures send a ring outwards that bends the picture for about
  half a second and is a little brighter (`ParticleSystem::getShockWaves()`, up to 8 at once). A structure that explodes on all
  its tiles gives one wave from its middle. Not in the fog.
- **Sand storms**: now and then (about every 7 minutes, not every time, never in the first 7 minutes) a storm blows for
  55 seconds: the veils become thicker, move faster and also cover rock, the light turns ochre. It is only a picture: it
  depends only on the game cycle and the map, so every player sees the same, also after loading a game. `Sand Storms = false`
  in `[Video]` turns it off, `--test-storm` keeps it on all the time.

- **Hot air above fire**: above burning wrecks and explosions the picture trembles faster and finer than over rock; the
  hot zone reaches higher than it is wide (`ParticleSystem::getHeatSpots()`, from the visible HD explosion animations).
- **Dust devils**: small whirls of sand wander with the wind over open sand for 14 to 24 seconds, turn the ground below
  them a little and throw a soft shadow. Up to one per 32 x 32 tiles, never on rock, under structures, in the fog or during
  a sand storm. Only a picture like the storm, and `Sand Storms = false` turns them off too. `--test-devil` puts one in
  the middle of the view.

- **Embers**: where a vehicle or structure was destroyed the ground is scorched and embers glow in cracks for 9 or 14
  seconds, flicker and light what stands next to them (`ParticleSystem::getEmbers()`, up to 12 on the screen).
- **Spice blooms** breathe a warm light (alpha channel of the ground texture: 255 minus bloom). Not in the fog.
- **Sandworms** push a ridge of sand through the ground, lit from the north-west; behind them the sand sinks back rough
  and darker and calms down within 6 seconds (`ParticleSystem::getWormTrack()`, up to 16 points on the screen). Not in the
  fog.

- **Sonic waves**: the wave of a sonic tank ripples the air: crests run ahead in its direction and a widening wake
  follows it for a few tiles; the crests catch a little light (`ParticleSystem::getSonicWaves()`, up to 4). Not in the fog.

Particles of the HD look (`ParticleSystem`, not in the fog, fewer with a lower effect strength):

- A sandworm that eats throws a fountain of sand clumps and a ring of dust (`addSandFountain()`).
- Shells leave a short glowing trace (`addTracer()`); rockets keep their trail of smoke.
- Hits throw up what is there (`addImpact()`): sand sprays and hangs in the air, spice sprays orange, rock splinters with
  a few sparks, a vehicle or structure throws sparks.
- Damaged structures smoke below half of their health and burn below a quarter, with flickering light and hot air
  (`showDamage()`, the HD flames animation). Like the smoke of damaged units it depends only on the object and the game
  cycle, so it looks the same after loading a game. Test map: `tests/maps/hd_damage_test.ini`.
- Working structures puff from their chimneys (`showWork()`): steam while a refinery unloads spice, smoke while a
  factory builds; the last puffs fade when the work stops. Harvesters keep a cloud of spice dust at their scoop, and a
  carryall that hovers to pick up or drop off blows a ring of dust over the ground (`addDownwash()`).
- Fast aircraft leave thin trails behind their wing tips (`addContrails()`), none while hovering or landing.
- A deviator rocket trails smoke in the color of its house, and its gas lingers as a thin veil for a few seconds.

**Daylight** (`Light Mood` in `[Video]`, options menu "Daylight"): noon (the default look), morning (cool, fresh),
evening (low golden sun, deeper colors) or haze (dust in the air, flat light, more veils). `auto` gives every map its own,
always the same for the same map (campaign: house and mission, otherwise the map file); noon is the most common.
Only colors, the game is the same.

**Effect strength** (`Effect Strength` in `[Video]`, 0 to 150 percent, options menu "Effects": off, low, normal,
strong) scales veils, hot air, glitter, storms, dust devils, shock waves, embers, sandworm tracks and the new particles
of shells, hits, sandworms and damaged structures together. The colors of the daylight,
the glow and the darker corners stay.

The strength of everything is in `PostPass::Look`. Like the light pass it may exchange the global `screenTexture`.

## Changing a shader

Needs [dxc](https://github.com/microsoft/DirectXShaderCompiler/releases) and `spirv-cross` (MSYS2, Homebrew or apt). The Linux
release of dxc works too and signs DXIL with its own `libdxil.so`. Other versions of dxc give other bytes for the same
source, so commit only the headers of the shaders you changed:

    python tools/shaders/build_shaders.py --dxc path/to/dxc --spirv-cross path/to/spirv-cross

`--check` only reports headers that do not belong to the current source.

Rules for SDL's renderer: the inputs are `TEXCOORD0` (color) and `TEXCOORD1` (texture coordinates), textures and
samplers are in `space2`, uniforms in `space3`, and `t0` is the texture that is drawn.

## Test

`shader_test` draws each shader with known colors on every graphics API of the computer and compares the pixels with
the formula on the CPU. It needs only SDL 3.4:

    cmake -S tools/shaders -B build-shaders
    cmake --build build-shaders
    build-shaders/shader_test --bench

APIs the computer does not have are skipped. Exit code 0 = all others are right; `--bench` also prints the time of the light pass and of the glow in 4K.
