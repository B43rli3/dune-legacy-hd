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
#include <ShaderEffect.h>

#include <cstdint>
#include <vector>

/**
    Soft shroud and fog of war for the HD look (UI concept package F2).

    Instead of the classic hard 16 edge tiles, the visible tiles get a small alpha texture (a few texels per tile)
    that is blurred and drawn with linear filtering, so the border to unexplored or fogged land is a smooth gradient.
    The gradient only reaches into explored (or visible) tiles: unexplored tiles stay fully black and fogged tiles
    fully fogged, so nothing is revealed that the classic look hides.

    F2b: the covered land is not plain black but drifting, dusty haze. A tileable cloud texture is made once at
    startup (no art files needed), drawn in two slowly drifting layers that stick to the map, and cut out with the
    soft alpha mask in an offscreen layer. Unexplored land stays fully opaque (only the texture moves), fogged land
    shows the same haze at FOG_ALPHA. If the renderer has no custom blend modes it falls back to the black fog.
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
    bool createCloudTexture();
    /// calculates the soft borders from tiles and writes them into pTexture
    bool updateTexture(int tilesX, int tilesY, bool bShader);
    bool drawHaze(const SDL_Rect& dest);
    /// shader clouds (gpu renderer only); creates the effect on the first call; false = not available
    bool isShaderFogAvailable();
    bool drawShaderFog(const SDL_Rect& dest, int firstTileX, int firstTileY, int tilesX, int tilesY);

    static constexpr int TEXELS_PER_TILE = 4;   ///< resolution of the alpha texture
    static constexpr int BLUR_RADIUS = 1;       ///< box blur radius in texels, applied twice
    static constexpr int FOG_ALPHA = 140;       ///< darkness of fogged (explored, not visible) land

    static constexpr int CLOUD_SIZE = 256;      ///< size of the generated cloud texture in pixels
    static constexpr int SHROUD_SHADE = 150;    ///< unexplored haze is darker than fogged haze (255 = same)

    SDL_Texture*        pTexture = nullptr;
    SDL_Texture*        pCloudTexture = nullptr;
    SDL_Texture*        pLayerTexture = nullptr;    ///< offscreen layer: haze cut out by the mask
    int                 layerW = 0;
    int                 layerH = 0;
    bool                hazeFailed = false;     ///< renderer cannot do it: plain black fog
    ShaderEffect        fogEffect;              ///< shader clouds, see shaders/fog.frag.hlsl
    bool                fogEffectTried = false;
    int                 textureW = 0;
    int                 textureH = 0;

    static constexpr uint8_t TILE_SHROUD = 1;
    static constexpr uint8_t TILE_FOG = 2;
    std::vector<uint8_t> tiles;                 ///< what covers the visible tiles
    std::vector<uint8_t> drawnTiles;            ///< the tiles pTexture was made from
    bool                bShaderTexture = false; ///< pTexture was made for the shader clouds

    std::vector<float>  shroud;     ///< 1 = unexplored, per texel
    std::vector<float>  fog;        ///< 1 = fogged, per texel
    std::vector<float>  hard;       ///< the covered texels and their neighbors
    std::vector<float>  tmp;        ///< scratch buffer for the blur
};

#endif // SOFTFOG_H
