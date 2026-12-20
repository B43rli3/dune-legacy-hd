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
   the fog, because a gap in it would give away a hidden structure. Everything moves with the game cycles, so it stands
   still while the game is paused.

The strength of everything is in `PostPass::Look`. Like the light pass it may exchange the global `screenTexture`.

## Changing a shader

Needs [dxc](https://github.com/microsoft/DirectXShaderCompiler/releases) and `spirv-cross` (MSYS2, Homebrew or apt):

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
