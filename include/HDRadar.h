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
    */
    void draw(const SDL_Rect& radarPosition, const RadarScaleInfo& scaleInfo, int mapSizeX, int mapSizeY,
              const std::function<Uint32 (int, int)>& terrainColor, const std::vector<Mark>& marks, const SDL_FRect& viewTiles);

    /// draws only the camera frame (also used while the radar shows its static animation)
    static void drawViewFrame(const SDL_FRect& rect);

private:
    sdl2::texture_ptr terrainTexture;
    int textureWidth = 0;
    int textureHeight = 0;
    std::vector<Uint8> pixels;
};

#endif // HDRADAR_H
