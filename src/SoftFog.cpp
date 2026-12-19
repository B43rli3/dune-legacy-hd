/*
 *  This file is part of Dune Legacy.
 *
 *  Dune Legacy is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 of the License, or
 *  (at your option) any later version.
 */

#include <misc/SDL3Compat.h>
#include <SoftFog.h>

#include <globals.h>

#include <Map.h>
#include <ScreenBorder.h>
#include <Tile.h>
#include <misc/draw_util.h>

#include <algorithm>
#include <cstdint>

namespace {
    /// box blur of radius r along one direction, values outside count as the nearest edge value
    void boxBlur(const std::vector<float>& src, std::vector<float>& dst, int w, int h, int r, bool horizontal) {
        const int n = horizontal ? w : h;
        const int lines = horizontal ? h : w;
        const float norm = 1.0f / static_cast<float>(2*r + 1);
        for(int line = 0; line < lines; line++) {
            const auto at = [&](int i) {
                i = std::clamp(i, 0, n - 1);
                return horizontal ? src[line*w + i] : src[i*w + line];
            };
            float sum = 0.0f;
            for(int i = -r; i <= r; i++) {
                sum += at(i);
            }
            for(int i = 0; i < n; i++) {
                (horizontal ? dst[line*w + i] : dst[i*w + line]) = sum * norm;
                sum += at(i + r + 1) - at(i - r);
            }
        }
    }
}

SoftFog::~SoftFog() {
    if(pTexture != nullptr) {
        SDL_DestroyTexture(pTexture);
    }
}

void SoftFog::draw(int x1, int y1, int x2, int y2, int teamID, bool bFogOfWar) {
    // one extra tile on every side, so the blur at the screen border sees the neighbors
    const int tx1 = x1 - 1;
    const int ty1 = y1 - 1;
    const int tilesX = x2 - x1 + 3;
    const int tilesY = y2 - y1 + 3;
    if(tilesX <= 0 || tilesY <= 0) {
        return;
    }

    const int w = tilesX * TEXELS_PER_TILE;
    const int h = tilesY * TEXELS_PER_TILE;

    if((pTexture == nullptr) || (w != textureW) || (h != textureH)) {
        if(pTexture != nullptr) {
            SDL_DestroyTexture(pTexture);
        }
        pTexture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, w, h);
        if(pTexture == nullptr) {
            return;
        }
        SDL_SetTextureBlendMode(pTexture, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(pTexture, SDL_SCALEMODE_LINEAR);
        textureW = w;
        textureH = h;
    }

    shroud.assign(static_cast<size_t>(w*h), 0.0f);
    fog.assign(static_cast<size_t>(w*h), 0.0f);
    tmp.resize(static_cast<size_t>(w*h));

    // hard values per tile
    std::vector<uint8_t> tileShroud(static_cast<size_t>(tilesX*tilesY));
    std::vector<uint8_t> tileFog(static_cast<size_t>(tilesX*tilesY));
    for(int ty = 0; ty < tilesY; ty++) {
        for(int tx = 0; tx < tilesX; tx++) {
            const int x = tx1 + tx;
            const int y = ty1 + ty;
            bool bShroud = true;
            bool bFog = false;
            if(currentGameMap->tileExists(x, y)) {
                const Tile* pTile = currentGameMap->getTile(x, y);
                bShroud = !pTile->isExploredByTeam(teamID);
                bFog = bFogOfWar && !bShroud && pTile->isFoggedByTeam(teamID);
            }
            tileShroud[ty*tilesX + tx] = bShroud ? 1 : 0;
            tileFog[ty*tilesX + tx] = bFog ? 1 : 0;
        }
    }

    for(int y = 0; y < h; y++) {
        for(int x = 0; x < w; x++) {
            const int t = (y / TEXELS_PER_TILE)*tilesX + (x / TEXELS_PER_TILE);
            shroud[y*w + x] = tileShroud[t];
            fog[y*w + x] = tileFog[t];
        }
    }

    // blur twice (close to a gaussian), then keep the hard value where it is higher: the gradient only reaches
    // into the open side, unexplored and fogged tiles stay completely covered. The hard mask is grown by one texel
    // into the open side first, so the linear filtering of the texture cannot lighten the covered tiles' edges.
    for(std::vector<float>* pGrid : { &shroud, &fog }) {
        std::vector<float> hard = *pGrid;
        for(int y = 0; y < h; y++) {
            for(int x = 0; x < w; x++) {
                float v = (*pGrid)[y*w + x];
                for(int dy = -1; dy <= 1; dy++) {
                    for(int dx = -1; dx <= 1; dx++) {
                        const int nx = x + dx;
                        const int ny = y + dy;
                        if(nx >= 0 && nx < w && ny >= 0 && ny < h) {
                            v = std::max(v, (*pGrid)[ny*w + nx]);
                        }
                    }
                }
                hard[y*w + x] = v;
            }
        }
        *pGrid = hard;
        for(int pass = 0; pass < 2; pass++) {
            boxBlur(*pGrid, tmp, w, h, BLUR_RADIUS, true);
            boxBlur(tmp, *pGrid, w, h, BLUR_RADIUS, false);
        }
        for(size_t i = 0; i < pGrid->size(); i++) {
            // the blur is 0.5 right at the border and fades out about half a tile into the open tile
            const float soft = std::clamp((*pGrid)[i] * 1.6f, 0.0f, 1.0f);
            (*pGrid)[i] = std::max(hard[i], soft * soft * (3.0f - 2.0f * soft));
        }
    }

    void* pixels = nullptr;
    int pitch = 0;
    if(!SDL_LockTexture(pTexture, nullptr, &pixels, &pitch)) {
        return;
    }
    for(int y = 0; y < h; y++) {
        Uint32* row = reinterpret_cast<Uint32*>(static_cast<Uint8*>(pixels) + y*pitch);
        for(int x = 0; x < w; x++) {
            const float a = std::max(shroud[y*w + x], fog[y*w + x] * (FOG_ALPHA / 255.0f));
            const Uint32 alpha = static_cast<Uint32>(std::lround(std::clamp(a, 0.0f, 1.0f) * 255.0f));
            row[x] = alpha << 24;   // black with alpha (ARGB8888)
        }
    }
    SDL_UnlockTexture(pTexture);

    const int zoomedTileSize = world2zoomedWorld(TILESIZE);
    SDL_Rect dest = { screenborder->world2screenX(tx1*TILESIZE), screenborder->world2screenY(ty1*TILESIZE),
                      tilesX*zoomedTileSize, tilesY*zoomedTileSize };
    sdl3::renderTexture(renderer, pTexture, nullptr, &dest);
}
