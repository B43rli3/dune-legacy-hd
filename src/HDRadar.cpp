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

#include <HDRadar.h>

#include <globals.h>
#include <misc/MemoryLog.h>
#include <Colors.h>

#include <algorithm>
#include <cmath>

namespace {
    constexpr int MAX_TEXTURE_SIZE = 256;

    void fillRect(float x, float y, float w, float h) {
        const SDL_FRect r = { x, y, w, h };
        SDL_RenderFillRect(renderer, &r);
    }

    void frameRect(const SDL_FRect& r, float t) {
        fillRect(r.x, r.y, r.w, t);
        fillRect(r.x, r.y + r.h - t, r.w, t);
        fillRect(r.x, r.y + t, t, r.h - 2 * t);
        fillRect(r.x + r.w - t, r.y + t, t, r.h - 2 * t);
    }
}

void HDRadar::draw(const SDL_Rect& radarPosition, const RadarScaleInfo& scaleInfo, int mapSizeX, int mapSizeY,
                   const std::function<Uint32 (int, int)>& terrainColor, const std::vector<Mark>& marks, const SDL_FRect& viewTiles) {
    if(mapSizeX <= 0 || mapSizeY <= 0) {
        return;
    }

    // terrain: one texel per tile (large maps are sampled down to 256 texels)
    const int texW = std::min(mapSizeX, MAX_TEXTURE_SIZE);
    const int texH = std::min(mapSizeY, MAX_TEXTURE_SIZE);
    if(!terrainTexture || texW != textureWidth || texH != textureHeight) {
        terrainTexture = sdl2::texture_ptr{ MemoryLog::track(MemoryLog::Category::UserInterface, SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, texW, texH)) };
        if(!terrainTexture) {
            return;
        }
        SDL_SetTextureScaleMode(terrainTexture.get(), SDL_SCALEMODE_LINEAR);
        textureWidth = texW;
        textureHeight = texH;
        pixels.assign(static_cast<size_t>(texW) * texH * 4, 0);
    }

    for(int y = 0; y < texH; y++) {
        const int tileY = (texH == mapSizeY) ? y : (y * mapSizeY) / texH;
        Uint8* p = pixels.data() + static_cast<size_t>(y) * texW * 4;
        for(int x = 0; x < texW; x++, p += 4) {
            const int tileX = (texW == mapSizeX) ? x : (x * mapSizeX) / texW;
            const SDL_Color c = RGBA2SDL(terrainColor(tileX, tileY));
            p[0] = c.r;
            p[1] = c.g;
            p[2] = c.b;
            p[3] = 255;
        }
    }
    SDL_UpdateTexture(terrainTexture.get(), nullptr, pixels.data(), texW * 4);

    const float originX = static_cast<float>(radarPosition.x + scaleInfo.offsetX);
    const float originY = static_cast<float>(radarPosition.y + scaleInfo.offsetY);
    const SDL_FRect mapRect = { originX, originY, static_cast<float>(scaleInfo.scaledWidth), static_cast<float>(scaleInfo.scaledHeight) };
    SDL_RenderTexture(renderer, terrainTexture.get(), nullptr, &mapRect);

    // a faint dark edge around the map, so the map stands out from the field
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 120);
    frameRect(SDL_FRect{ mapRect.x - 1.0f, mapRect.y - 1.0f, mapRect.w + 2.0f, mapRect.h + 2.0f }, 1.0f);

    // structures as crisp blocks, units as dots, a little larger than a tile on small radars so they stay readable;
    // all dark edges first, so the tiles of one structure join into one block
    const float s = scaleInfo.scale;
    const float dot = std::clamp(s * 0.9f, 2.0f, 4.0f);
    auto markRect = [&](const Mark& mark) {
        if(mark.bUnit) {
            const float cx = originX + (mark.x + 0.5f) * s;
            const float cy = originY + (mark.y + 0.5f) * s;
            return SDL_FRect{ cx - dot / 2.0f, cy - dot / 2.0f, dot, dot };
        }
        return SDL_FRect{ originX + mark.x * s, originY + mark.y * s, std::max(1.5f, mark.w * s), std::max(1.5f, mark.h * s) };
    };
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 160);
    for(const Mark& mark : marks) {
        const SDL_FRect r = markRect(mark);
        const float e = mark.bUnit ? 0.75f : 0.5f;
        fillRect(r.x - e, r.y - e, r.w + 2 * e, r.h + 2 * e);
    }
    for(int pass = 0; pass < 2; pass++) {
        // structures below, units on top
        for(const Mark& mark : marks) {
            if(mark.bUnit != (pass == 1)) {
                continue;
            }
            const SDL_FRect r = markRect(mark);
            const SDL_Color c = RGBA2SDL(mark.color);
            SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, 255);
            fillRect(r.x, r.y, r.w, r.h);
            if(mark.bUnit) {
                // light top edge: a hint of volume
                SDL_SetRenderDrawColor(renderer, 255, 255, 255, 70);
                fillRect(r.x, r.y, r.w, std::max(0.5f, r.h * 0.35f));
            }
        }
    }

    // camera frame, clipped to the map
    float left = std::max(0.0f, viewTiles.x);
    float top = std::max(0.0f, viewTiles.y);
    float right = std::min(static_cast<float>(mapSizeX), viewTiles.x + viewTiles.w);
    float bottom = std::min(static_cast<float>(mapSizeY), viewTiles.y + viewTiles.h);
    if(right > left && bottom > top) {
        drawViewFrame(SDL_FRect{ originX + left * s, originY + top * s, (right - left) * s, (bottom - top) * s });
    }
}

void HDRadar::drawViewFrame(const SDL_FRect& rect) {
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);

    // soft dark shadow around the frame
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 140);
    frameRect(SDL_FRect{ rect.x - 1.0f, rect.y - 1.0f, rect.w + 2.0f, rect.h + 2.0f }, 1.0f);

    // thin light frame
    SDL_SetRenderDrawColor(renderer, 255, 244, 220, 170);
    frameRect(rect, 1.0f);

    // brighter corner marks
    const float len = std::clamp(std::min(rect.w, rect.h) * 0.3f, 2.0f, 7.0f);
    const float t = 1.5f;
    SDL_SetRenderDrawColor(renderer, 255, 250, 235, 255);
    fillRect(rect.x, rect.y, len, t);                               fillRect(rect.x, rect.y, t, len);
    fillRect(rect.x + rect.w - len, rect.y, len, t);                fillRect(rect.x + rect.w - t, rect.y, t, len);
    fillRect(rect.x, rect.y + rect.h - t, len, t);                  fillRect(rect.x, rect.y + rect.h - len, t, len);
    fillRect(rect.x + rect.w - len, rect.y + rect.h - t, len, t);   fillRect(rect.x + rect.w - t, rect.y + rect.h - len, t, len);
}
