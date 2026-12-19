/*
 *  This file is part of Dune Legacy.
 *
 *  Dune Legacy is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 of the License, or
 *  (at your option) any later version.
 */

#ifndef SOFTFOG_H
#define SOFTFOG_H

#include <misc/SDL2pp.h>

#include <vector>

/**
    Soft shroud and fog of war for the HD look (UI concept package F2).

    Instead of the classic hard 16 edge tiles, the visible tiles get a small alpha texture (a few texels per tile)
    that is blurred and drawn with linear filtering, so the border to unexplored or fogged land is a smooth gradient.
    The gradient only reaches into explored (or visible) tiles: unexplored tiles stay fully black and fogged tiles
    fully fogged, so nothing is revealed that the classic look hides.
*/
class SoftFog {
public:
    SoftFog() = default;
    ~SoftFog();

    SoftFog(const SoftFog&) = delete;
    SoftFog& operator=(const SoftFog&) = delete;

    /**
        Draws shroud and fog over the tiles from (x1,y1) to (x2,y2) (inclusive) for the given team.
        \param  teamID      the team whose view is drawn
        \param  bFogOfWar   is fog of war switched on for this game?
    */
    void draw(int x1, int y1, int x2, int y2, int teamID, bool bFogOfWar);

private:
    static constexpr int TEXELS_PER_TILE = 4;   ///< resolution of the alpha texture
    static constexpr int BLUR_RADIUS = 1;       ///< box blur radius in texels, applied twice
    static constexpr int FOG_ALPHA = 140;       ///< darkness of fogged (explored, not visible) land

    SDL_Texture*        pTexture = nullptr;
    int                 textureW = 0;
    int                 textureH = 0;

    std::vector<float>  shroud;     ///< 1 = unexplored, per texel
    std::vector<float>  fog;        ///< 1 = fogged, per texel
    std::vector<float>  tmp;        ///< scratch buffer for the blur
};

#endif // SOFTFOG_H
