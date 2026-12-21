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

#ifndef HDRADAR_H
#define HDRADAR_H

#include <RadarViewBase.h>
#include <misc/SDL2pp.h>

#include <SDL3/SDL.h>

#include <functional>
#include <vector>

/**
    The mini map in the HD look (F8), shared by the game and the map editor:
    - the terrain is one texel per tile (at most 256 x 256) and is scaled smoothly,
    - units and structures are drawn on top as crisp marks (structures as blocks, units as dots with a dark edge),
    - the camera frame is a light frame with a dark shadow and corner marks.
    The classic look does not use this class.
*/
class HDRadar {
public:
    /// a unit or structure on the radar, in tiles
    struct Mark {
        float x;
        float y;
        float w;
        float h;
        Uint32 color;       ///< dune color (RGBA as in Colors.h)
        bool bUnit;         ///< units are dots, structures are blocks
        int angle = -1;     ///< vehicles: direction 0..7 (0 = east, counter clockwise) drawn as an arrow head; -1 = dot
        bool bSelected = false;     ///< selected by the local player: light outline
        bool bAir = false;          ///< aircraft: a small shadow below and right of the arrow
        bool bAttacked = false;     ///< own structure that was hit a moment ago: blinks
    };

    /**
        Draws the HD radar.
        \param radarPosition    the 128 x 128 area of the radar on the screen
        \param scaleInfo        scale and offsets of the map inside the radar
        \param mapSizeX         map width in tiles
        \param mapSizeY         map height in tiles
        \param terrainColor     color (RGBA as in Colors.h) of a tile without units and structures
        \param marks            units and structures
        \param viewTiles        the visible part of the map, in tiles (left, top, width, height)
        \param bNewTerrain      false: the terrain has not changed since the last time, terrainColor is not asked
                                (unless there is no picture of it yet)
    */
    void draw(const SDL_Rect& radarPosition, const RadarScaleInfo& scaleInfo, int mapSizeX, int mapSizeY,
              const std::function<Uint32 (int, int)>& terrainColor, const std::vector<Mark>& marks, const SDL_FRect& viewTiles, bool bNewTerrain = true);

    /**
        Detailed terrain (HUD variant A, "a real mini map"): the HD terrain is drawn into a texture with several pixels
        per tile and kept up to date tile by tile. Without it the radar shows one color per tile.
        \param drawTile    draws the ground of a tile at (x, y) with px pixels per tile into the current render target
        \param tileKey     a number that changes whenever the drawn ground of a tile changes (e.g. its terrain type)
        \param fogCover    darkening (0 = none .. 255 = black) of an explored tile, e.g. for the fog of war;
                           tiles whose radar color is black are always covered fully
    */
    void setDetail(std::function<void (int, int, int, int, int)> drawTile, std::function<int (int, int)> tileKey,
                   std::function<Uint8 (int, int)> fogCover) {
        detailDraw = std::move(drawTile);
        detailKey = std::move(tileKey);
        detailFog = std::move(fogCover);
    }

    /// an alert on the mini map (e.g. "under attack"): rings pulse out from the tile for a few seconds;
    /// a new alert close to a recent one (6 tiles, 4 seconds) is skipped so a battle does not flood the map
    void addPing(float tileX, float tileY, SDL_Color color);

    /// remembers that the object was hit now (drawing only): its mark blinks for a few seconds, see isAttacked
    void addAttacked(Uint32 objectID);

    /// true while the object was hit during the last few seconds
    bool isAttacked(Uint32 objectID) const;

    /// draws only the camera frame (also used while the radar shows its static animation)
    static void drawViewFrame(const SDL_FRect& rect);

private:
    /// updates the detail texture (whole map on the first call, afterwards only changed tiles); false if not possible
    bool updateDetail(int mapSizeX, int mapSizeY);

    sdl2::texture_ptr terrainTexture;

    std::function<void (int, int, int, int, int)> detailDraw;
    std::function<int (int, int)> detailKey;
    std::function<Uint8 (int, int)> detailFog;
    sdl2::texture_ptr detailTexture;        ///< render target, detailPixels per tile
    sdl2::texture_ptr coverTexture;         ///< one texel per tile: black with the cover as alpha, scaled smoothly (soft fog edges)
    int detailPixels = 0;
    int detailMapX = 0;
    int detailMapY = 0;
    std::vector<int> detailKeys;            ///< tile keys the detail texture was drawn with
    std::vector<Uint8> coverPixels;

    struct Ping {
        float x;
        float y;
        Uint64 start;
        SDL_Color color;
    };
    std::vector<Ping> pings;
    std::vector<std::pair<Uint32, Uint64>> attacked;     ///< object id and time of the last hit
    int textureWidth = 0;
    int textureHeight = 0;
    std::vector<Uint8> pixels;
    std::vector<SDL_Vertex> vertices;       ///< all marks as triangles, drawn with one draw call
};

#endif // HDRADAR_H
