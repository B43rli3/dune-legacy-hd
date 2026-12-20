/*
 *  This file is part of Dune Legacy.
 *
 *  Dune Legacy is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  Dune Legacy is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with Dune Legacy.  If not, see <http://www.gnu.org/licenses/>.
 */

#ifndef HDSHADOW_H
#define HDSHADOW_H

#include <LightPass.h>

#include <SDL3/SDL.h>

#include <cstdint>
#include <vector>

struct HDImage;

/// where the shadow of an HD pack comes from
enum class HDShadowKind {
    Painted,        ///< stays in the color picture: craters, ruins, dead units, slabs
    Cast,           ///< taken out of the color picture, made longer and softer: structures, ground units
    CastShort,      ///< like Cast, but not as long: infantry, whose painted shadow is already long for its size
    Silhouette      ///< the picture has none, it is made from the outline: aircraft, guns
};

/// The shadow of one frame in a few pixels per tile for the processor: how dark is it at this point?
struct HDShadowGrid {
    int size = 0;                   ///< width and height
    float tiles = 0.0f;             ///< width in map tiles; the pivot of the sprite is the same as in the big picture
    std::vector<uint8_t> strength;

    /// strength 0..1 at a point, u and v = 0..1 inside the frame
    float sample(float u, float v) const;
};

namespace HDShadow {
    constexpr float FRAME_SCALE = 1.5f;     ///< the shadow needs a larger frame than the object

    struct Result {
        std::vector<uint8_t> strength;      ///< atlas, one byte per pixel
        int frameSize = 0;                  ///< of the shadow frames
        float frameScale = 1.0f;            ///< shadow frame / object frame
        std::vector<HDShadowGrid> grids;    ///< one per frame, only if wanted
    };

    /**
        Makes the shadows of an atlas.
        \param color        color atlas; with Cast and CastShort the painted shadow is removed from it
        \param columns      frames per row
        \param cells        number of frames
        \param frameSize    size of a frame in color
        \param worldScale   width of a frame in map tiles
        \param newSize      resolution of the object frame in the result
    */
    Result build(HDImage& color, int columns, int cells, int frameSize, float worldScale, int newSize, HDShadowKind kind, bool bGrids);

    /// the shadow pictures are drawn with this color
    constexpr SDL_Color COLOR = { 10, 9, 16, 255 };
}

/// Shadows that structures throw in this frame; units and other structures ask here how dark it is where they stand
class HDShadowScene {
public:
    void clear() { casters.clear(); }
    bool empty() const { return casters.empty(); }

    /// \param dest     place of the whole shadow frame on the screen
    /// \param x        pivot of the caster, see around()
    void add(const HDShadowGrid* pGrid, const SDL_FRect& dest, int x) { casters.push_back({ pGrid, dest, x }); }

    /// Only the shadows that may reach this rectangle. The light comes from the left: the pivot of the caster must be
    /// left of the pivot of the object, otherwise a wall would darken the next one below it
    HDShadowScene around(const SDL_FRect& rect, int pivotX) const;

    /// strength 0..1 at a point of the screen
    float sample(float x, float y) const;

private:
    struct Caster {
        const HDShadowGrid* pGrid;
        SDL_FRect dest;
        int x;
    };
    std::vector<Caster> casters;
};

/**
    Collects the shadows of all objects in one picture, where they do not add up, and puts it on the ground.
    Needs only blending, no shader. With Off and Low begin() returns false: then the shadows are drawn directly.
*/
class ShadowPass {
public:
    ShadowPass() = default;
    ~ShadowPass() { destroy(); }

    ShadowPass(const ShadowPass&) = delete;
    ShadowPass& operator=(const ShadowPass&) = delete;

    /// from now on the shadows are drawn into the picture, with the coordinates of the scene
    bool begin(SDL_Renderer* renderer, SDL_Texture* scene, LightQuality quality);

    /// draws the picture onto the scene, which is the render target again
    void end();
    void destroy();

    /// the darkest shadow wins
    static SDL_BlendMode blendMode();

private:
    SDL_Renderer* renderer = nullptr;
    SDL_Texture* scene = nullptr;
    SDL_Texture* map = nullptr;
    int failedWidth = 0;            ///< size of a scene for which it did not work
    float scaleX = 1.0f;
    float scaleY = 1.0f;
};

#endif // HDSHADOW_H
