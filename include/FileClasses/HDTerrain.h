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

#ifndef HDTERRAIN_H
#define HDTERRAIN_H

#include <FileClasses/HDSprite.h>
#include <DataTypes.h>

#include <array>
#include <functional>
#include <string>

class Tile;

/**
    HD terrain from data/hd/terrain (see docs/HD_SPRITES.md):
    - <Type>/color.png: seamless texture, Tiles x Tiles map tiles of TileSize px; tile (x mod Tiles, y mod Tiles) is drawn
    - <Type>/masks.png: 4x4 atlas of soft transition masks, cell = neighbor bits (up 1, right 2, down 4, left 8;
      bit set = that neighbor is of the same kind, so no edge there)
    - <Type>/corners.png: 2x2 atlas in index order (top row: 0 top left, 1 top right; bottom row: 2 bottom right, 3 bottom left); multiplied into the mask
      where both sides of a corner are the same kind but the diagonal neighbor is not (inner corners)
    - <Type>/shade.png (optional, only used together with corners.png): 4x4 atlas like masks.png, drop shadow
      darkening what lies below
    - <Type>/masks_1..3.png and shade_1..3.png (optional): variants of masks.png/shade.png (variant 0). Each tile
      picks one variant from an integer hash of its position (render only, sim untouched); masks and shade
      always use the same variant. A variant is used only if its masks (and, when shade.png exists, its shade) exist.
    - <Type>/corner_shade.png (optional, needs shade.png): 2x2 atlas like corners.png, shadow cast into inner corners.
      Per tile: corner = product of the needed corners cells (else 1), cornerShade = max of the needed corner_shade
      cells (else 0), shadow = max(shade * corner, cornerShade), below *= 1 - shadow,
      result = below * (1 - mask * corner) + color * mask * corner
    Layers from bottom to top: Sand, Spice, ThickSpice, Dunes, Rock, Mountain. Each layer is laid with its mask over what
    already lies below; a lower layer also runs under the edge of a higher one (e.g. spice under the soft edge of rock),
    so there is no sand seam between two non-sand kinds. Each layer is drawn with its mask as alpha:
    the mask is written into the destination alpha with a custom blend mode, then the color is blended with it.
    Without custom blend mode support (software renderer) HD terrain switches itself off.
*/
class HDTerrain {
public:
    enum Layer { Layer_Sand, Layer_Spice, Layer_ThickSpice, Layer_Dunes, Layer_Rock, Layer_Mountain, NUM_LAYERS };

    static constexpr int NUM_LODS = 3;
    static constexpr int MAX_VARIANTS = 4;

    /// loads all layers; returns false if the pack is missing or incomplete
    bool load();

    /// uploads the textures (done automatically on the first draw); must run on the render thread
    void preload(SDL_Renderer* renderer) const {
        if(loaded && !unsupported && !texturesCreated) {
            createTextures(renderer);
        }
    }

    /**
        Draws the HD ground of one tile.
        \return false if HD terrain cannot be used (caller draws the classic tile)
    */
    bool draw(SDL_Renderer* renderer, const Tile& tile, int xPos, int yPos, int tilePixels) const;

    /**
        The same for any map (e.g. the map editor): typeAt(x, y) gives the terrain type of a tile, -1 outside the map.
    */
    bool draw(SDL_Renderer* renderer, int tileX, int tileY, const std::function<int (int, int)>& typeAt,
              int xPos, int yPos, int tilePixels) const;

    /// true if the tile's terrain type is fully covered by HD terrain (slabs are not; blooms are sand with a mound on it)
    static bool coversTerrain(int terrainType);

private:
    struct LayerData {
        bool present = false;
        bool hasMasks = false;
        bool hasCorners = false;
        bool hasCornerShade = false;
        bool hasShade = false;
        std::array<HDImage, NUM_LODS> colorImg;
        int numVariants = 1;
        std::array<std::array<HDImage, NUM_LODS>, MAX_VARIANTS> maskImg;
        std::array<HDImage, NUM_LODS> cornerImg;
        std::array<HDImage, NUM_LODS> cornerShadeImg;
        std::array<std::array<HDImage, NUM_LODS>, MAX_VARIANTS> shadeImg;
        std::array<sdl2::texture_ptr, NUM_LODS> colorTex;
        std::array<std::array<sdl2::texture_ptr, NUM_LODS>, MAX_VARIANTS> maskTex;
        std::array<sdl2::texture_ptr, NUM_LODS> cornerTex;
        std::array<sdl2::texture_ptr, NUM_LODS> cornerShadeTex;
        std::array<std::array<sdl2::texture_ptr, NUM_LODS>, MAX_VARIANTS> shadeTex;
        std::array<int, NUM_LODS> lodTileSize = {};
        int numLods = 0;
    };

    bool createTextures(SDL_Renderer* renderer) const;

    /// Draws the mound of a spice bloom or a special bloom, which swells a little and sinks again
    void drawBloom(SDL_Renderer* renderer, int tileType, const Coord& loc, const SDL_Rect& dest) const;

    int tileSize = 256;
    int tilesPerTexture = 8;
    bool loaded = false;

    mutable bool texturesCreated = false;
    mutable bool unsupported = false;
    mutable SDL_BlendMode writeAlphaMode = SDL_BLENDMODE_INVALID;
    mutable SDL_BlendMode multiplyAlphaMode = SDL_BLENDMODE_INVALID;
    mutable SDL_BlendMode maxAlphaMode = SDL_BLENDMODE_INVALID;
    mutable SDL_BlendMode dstAlphaBlendMode = SDL_BLENDMODE_INVALID;
    mutable std::array<LayerData, NUM_LAYERS> layers;
    mutable std::array<sdl2::texture_ptr, 2> bloomTex;      ///< computed mounds: spice bloom, special bloom
};

#endif // HDTERRAIN_H
