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
#include <HDUI.h>

#include <algorithm>
#include <cmath>

namespace {
    constexpr Uint64 ATTACKED_TIME = 3000;     ///< how long a hit structure blinks on the mini map (ms)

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

bool HDRadar::updateDetail(int mapSizeX, int mapSizeY) {
    if(!detailDraw || !detailKey) {
        return false;
    }
    // enough pixels per tile to stay sharp on a 4K screen (the radar is 128 logical pixels), at most 1024 texels
    const int px = std::clamp(1024 / std::max(mapSizeX, mapSizeY), 4, 16);
    const bool bNew = !detailTexture || px != detailPixels || mapSizeX != detailMapX || mapSizeY != detailMapY;
    if(bNew) {
        detailTexture = sdl2::texture_ptr{ MemoryLog::track(MemoryLog::Category::UserInterface,
                                           SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, mapSizeX * px, mapSizeY * px)) };
        if(!detailTexture) {
            detailDraw = nullptr;   // not supported: one color per tile from now on
            return false;
        }
        SDL_SetTextureScaleMode(detailTexture.get(), SDL_SCALEMODE_LINEAR);
        detailPixels = px;
        detailMapX = mapSizeX;
        detailMapY = mapSizeY;
        detailKeys.assign(static_cast<size_t>(mapSizeX) * mapSizeY, -1000);
    }

    // which tiles changed? the ground of a tile also depends on its neighbors (transitions), so they are drawn again too
    std::vector<char> redraw;
    bool bAny = false;
    for(int y = 0; y < mapSizeY; y++) {
        for(int x = 0; x < mapSizeX; x++) {
            const int key = detailKey(x, y);
            int& oldKey = detailKeys[static_cast<size_t>(y) * mapSizeX + x];
            if(key != oldKey) {
                oldKey = key;
                if(redraw.empty()) {
                    redraw.assign(static_cast<size_t>(mapSizeX) * mapSizeY, 0);
                }
                for(int ny = std::max(0, y - 1); ny <= std::min(mapSizeY - 1, y + 1); ny++) {
                    for(int nx = std::max(0, x - 1); nx <= std::min(mapSizeX - 1, x + 1); nx++) {
                        redraw[static_cast<size_t>(ny) * mapSizeX + nx] = 1;
                    }
                }
                bAny = true;
            }
        }
    }
    if(!bAny) {
        return true;
    }

    SDL_Texture* pOldTarget = SDL_GetRenderTarget(renderer);
    SDL_SetRenderTarget(renderer, detailTexture.get());
    for(int y = 0; y < mapSizeY; y++) {
        for(int x = 0; x < mapSizeX; x++) {
            if(redraw[static_cast<size_t>(y) * mapSizeX + x] == 0) {
                continue;
            }
            // opaque black first: the terrain layers blend with the destination alpha
            const SDL_FRect cell = { static_cast<float>(x * px), static_cast<float>(y * px), static_cast<float>(px), static_cast<float>(px) };
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
            SDL_RenderFillRect(renderer, &cell);
            detailDraw(x, y, x * px, y * px, px);
        }
    }
    SDL_SetRenderTarget(renderer, pOldTarget);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    return true;
}

void HDRadar::draw(const SDL_Rect& radarPosition, const RadarScaleInfo& scaleInfo, int mapSizeX, int mapSizeY,
                   const std::function<Uint32 (int, int)>& terrainColor, const std::vector<Mark>& marks, const SDL_FRect& viewTiles, bool bNewTerrain) {
    if(mapSizeX <= 0 || mapSizeY <= 0) {
        return;
    }

    const float originX = static_cast<float>(radarPosition.x + scaleInfo.offsetX);
    const float originY = static_cast<float>(radarPosition.y + scaleInfo.offsetY);
    const SDL_FRect mapRect = { originX, originY, static_cast<float>(scaleInfo.scaledWidth), static_cast<float>(scaleInfo.scaledHeight) };

    // without bNewTerrain the textures of the last time are drawn again (as long as there are any of the right size)
    if(!bNewTerrain && (mapSizeX <= MAX_TEXTURE_SIZE) && (mapSizeY <= MAX_TEXTURE_SIZE) && detailTexture && coverTexture
       && (detailMapX == mapSizeX) && (detailMapY == mapSizeY) && (textureWidth == mapSizeX) && (textureHeight == mapSizeY)) {
        SDL_RenderTexture(renderer, detailTexture.get(), nullptr, &mapRect);
        SDL_RenderTexture(renderer, coverTexture.get(), nullptr, &mapRect);
    } else if((mapSizeX <= MAX_TEXTURE_SIZE) && (mapSizeY <= MAX_TEXTURE_SIZE) && updateDetail(mapSizeX, mapSizeY)) {
        // detailed terrain, then the cover (unexplored black, fog darker) as a smoothly scaled texture: soft edges
        SDL_RenderTexture(renderer, detailTexture.get(), nullptr, &mapRect);

        if(!coverTexture || mapSizeX != textureWidth || mapSizeY != textureHeight) {
            coverTexture = sdl2::texture_ptr{ MemoryLog::track(MemoryLog::Category::UserInterface, SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, mapSizeX, mapSizeY)) };
            if(coverTexture) {
                SDL_SetTextureScaleMode(coverTexture.get(), SDL_SCALEMODE_LINEAR);
                SDL_SetTextureBlendMode(coverTexture.get(), SDL_BLENDMODE_BLEND);
            }
            textureWidth = mapSizeX;
            textureHeight = mapSizeY;
            terrainTexture.reset();
            coverPixels.assign(static_cast<size_t>(mapSizeX) * mapSizeY * 4, 0);
        }
        if(coverTexture) {
            Uint8* p = coverPixels.data();
            for(int y = 0; y < mapSizeY; y++) {
                for(int x = 0; x < mapSizeX; x++, p += 4) {
                    const bool bBlack = (terrainColor(x, y) == COLOR_BLACK);
                    p[0] = p[1] = p[2] = 0;
                    p[3] = bBlack ? 255 : (detailFog ? detailFog(x, y) : 0);
                }
            }
            SDL_UpdateTexture(coverTexture.get(), nullptr, coverPixels.data(), mapSizeX * 4);
            SDL_RenderTexture(renderer, coverTexture.get(), nullptr, &mapRect);
        }
    } else {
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
            bNewTerrain = true;
        }

        for(int y = 0; (y < texH) && bNewTerrain; y++) {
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
        if(bNewTerrain) {
            SDL_UpdateTexture(terrainTexture.get(), nullptr, pixels.data(), texW * 4);
        }

        SDL_RenderTexture(renderer, terrainTexture.get(), nullptr, &mapRect);
    }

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
    // one draw call for everything: hundreds of rectangles with changing colors would each be a draw call of their own
    vertices.clear();
    auto addRect = [&](float x, float y, float w, float h, SDL_Color c) {
        const SDL_FColor color = { c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, c.a / 255.0f };
        for(const SDL_FPoint corner : { SDL_FPoint{ x, y }, SDL_FPoint{ x + w, y }, SDL_FPoint{ x + w, y + h },
                                        SDL_FPoint{ x, y }, SDL_FPoint{ x + w, y + h }, SDL_FPoint{ x, y + h } }) {
            vertices.push_back({ corner, color, { 0.0f, 0.0f } });
        }
    };
    for(const Mark& mark : marks) {
        if(mark.bUnit && mark.angle >= 0) {
            continue;   // arrow heads get their own edge
        }
        const SDL_FRect r = markRect(mark);
        // selected: a light edge instead of the dark one (drawn below all fills, so the tiles of a structure join)
        const float e = mark.bSelected ? 1.0f : (mark.bUnit ? 0.75f : 0.5f);
        addRect(r.x - e, r.y - e, r.w + 2 * e, r.h + 2 * e, mark.bSelected ? SDL_Color{ 255, 246, 220, 235 } : SDL_Color{ 0, 0, 0, 160 });
    }
    // own structures that were hit a moment ago blink (twice per second, like the alert dot)
    const bool bBlinkOn = std::fmod(static_cast<float>(SDL_GetTicks() % 100000) / 1000.0f, 0.5f) < 0.25f;
    // a light warm white: stands out on every house color (red on the red Harkonnen blocks was hard to see, QS)
    const SDL_Color attackedColor = { 255, 238, 205, 255 };
    for(int pass = 0; pass < 2; pass++) {
        // structures below, units on top
        for(const Mark& mark : marks) {
            if(mark.bUnit != (pass == 1)) {
                continue;
            }
            const SDL_FRect r = markRect(mark);
            const SDL_Color c = RGBA2SDL(mark.color);
            if(mark.bUnit && mark.angle >= 0) {
                // vehicles: an arrow head in the direction they face, with a dark edge
                const float a = mark.angle * 0.785398163f;
                const float dx = std::cos(a);
                const float dy = -std::sin(a);
                const float cx = r.x + r.w / 2.0f;
                const float cy = r.y + r.h / 2.0f;
                const float len = std::clamp(s * 1.3f, 3.0f, 6.0f);
                const auto arrow = [&](float grow, SDL_Color col) {
                    const float l = len + grow;
                    const SDL_FColor fc = { col.r / 255.0f, col.g / 255.0f, col.b / 255.0f, col.a / 255.0f };
                    vertices.push_back({ SDL_FPoint{ cx + dx * l * 0.6f, cy + dy * l * 0.6f }, fc, SDL_FPoint{ 0.0f, 0.0f } });
                    vertices.push_back({ SDL_FPoint{ cx - dx * l * 0.4f - dy * l * 0.45f, cy - dy * l * 0.4f + dx * l * 0.45f }, fc, SDL_FPoint{ 0.0f, 0.0f } });
                    vertices.push_back({ SDL_FPoint{ cx - dx * l * 0.4f + dy * l * 0.45f, cy - dy * l * 0.4f - dx * l * 0.45f }, fc, SDL_FPoint{ 0.0f, 0.0f } });
                };
                if(mark.bAir) {
                    // aircraft: a soft shadow on the ground below and right of the arrow, so they read as flying
                    const float off = std::clamp(s * 0.8f, 1.5f, 3.0f);
                    const float sx = dx, sy = dy;
                    const float ox = cx + off, oy = cy + off;
                    const SDL_FColor shadow = { 0.0f, 0.0f, 0.0f, 0.45f };
                    vertices.push_back({ SDL_FPoint{ ox + sx * len * 0.6f, oy + sy * len * 0.6f }, shadow, SDL_FPoint{ 0.0f, 0.0f } });
                    vertices.push_back({ SDL_FPoint{ ox - sx * len * 0.4f - sy * len * 0.45f, oy - sy * len * 0.4f + sx * len * 0.45f }, shadow, SDL_FPoint{ 0.0f, 0.0f } });
                    vertices.push_back({ SDL_FPoint{ ox - sx * len * 0.4f + sy * len * 0.45f, oy - sy * len * 0.4f - sx * len * 0.45f }, shadow, SDL_FPoint{ 0.0f, 0.0f } });
                }
                // selected: a light edge instead of the dark one
                arrow(1.6f, mark.bSelected ? SDL_Color{ 255, 246, 220, 235 } : SDL_Color{ 0, 0, 0, 170 });
                arrow(0.0f, SDL_Color{ c.r, c.g, c.b, 255 });
                continue;
            }
            const SDL_Color fill = (mark.bAttacked && bBlinkOn) ? attackedColor : c;
            addRect(r.x, r.y, r.w, r.h, SDL_Color{ fill.r, fill.g, fill.b, 255 });
            if(mark.bUnit) {
                // light top edge: a hint of volume
                addRect(r.x, r.y, r.w, std::max(0.5f, r.h * 0.35f), SDL_Color{ 255, 255, 255, 70 });
            }
        }
    }
    if(!vertices.empty()) {
        SDL_RenderGeometry(renderer, nullptr, vertices.data(), static_cast<int>(vertices.size()), nullptr, 0);
    }

    // alerts: three rings run out from the place, then fade; the place keeps a small blinking dot meanwhile
    constexpr Uint64 PING_TIME = 3000;
    const Uint64 now = SDL_GetTicks();
    pings.erase(std::remove_if(pings.begin(), pings.end(), [now](const Ping& ping) { return now - ping.start > PING_TIME; }), pings.end());
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    HDUI* pUI = HDUI::get();
    for(const Ping& ping : pings) {
        const float t = static_cast<float>(now - ping.start) / 1000.0f;
        const float cx = originX + (ping.x + 0.5f) * s;
        const float cy = originY + (ping.y + 0.5f) * s;
        for(int ringIndex = 0; ringIndex < 3; ringIndex++) {
            const float rt = t - ringIndex * 0.33f;
            if(rt < 0.0f || rt > 2.3f) {
                continue;
            }
            const float local = std::fmod(rt, 1.0f);
            const float radius = 2.0f + local * 9.0f;
            const Uint8 alpha = static_cast<Uint8>(230.0f * (1.0f - local) * std::clamp(3.0f - t, 0.0f, 1.0f));
            if(pUI != nullptr && pUI->drawHud("ping", SDL_FRect{ cx - radius, cy - radius, 2.0f * radius, 2.0f * radius }, SDL_Color{ ping.color.r, ping.color.g, ping.color.b, alpha })) {
                continue;   // HUD variant A: the painted ring (Grafik), tinted
            }
            constexpr int SEGMENTS = 24;
            SDL_FPoint points[SEGMENTS + 1];
            SDL_SetRenderDrawColor(renderer, ping.color.r, ping.color.g, ping.color.b, alpha);
            for(const float width : { 0.0f, 0.6f }) {     // two lines: a ring that is visible on the sand too
                for(int i = 0; i <= SEGMENTS; i++) {
                    const float a = i * 6.2831853f / SEGMENTS;
                    points[i] = SDL_FPoint{ cx + std::cos(a) * (radius + width), cy + std::sin(a) * (radius + width) };
                }
                SDL_RenderLines(renderer, points, SEGMENTS + 1);
            }
        }
        if(std::fmod(t, 0.5f) < 0.3f) {
            SDL_SetRenderDrawColor(renderer, ping.color.r, ping.color.g, ping.color.b, 255);
            fillRect(cx - 1.5f, cy - 1.5f, 3.0f, 3.0f);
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

void HDRadar::addPing(float tileX, float tileY, SDL_Color color) {
    const Uint64 now = SDL_GetTicks();
    for(const Ping& ping : pings) {
        if((now - ping.start < 4000) && (std::abs(ping.x - tileX) < 6.0f) && (std::abs(ping.y - tileY) < 6.0f)) {
            return;
        }
    }
    pings.push_back(Ping{ tileX, tileY, now, color });
}

void HDRadar::addAttacked(Uint32 objectID) {
    const Uint64 now = SDL_GetTicks();
    for(auto& entry : attacked) {
        if(entry.first == objectID) {
            entry.second = now;
            return;
        }
    }
    attacked.erase(std::remove_if(attacked.begin(), attacked.end(), [now](const auto& entry) { return now - entry.second > ATTACKED_TIME; }), attacked.end());
    attacked.emplace_back(objectID, now);
}

bool HDRadar::isAttacked(Uint32 objectID) const {
    const Uint64 now = SDL_GetTicks();
    for(const auto& entry : attacked) {
        if(entry.first == objectID) {
            return now - entry.second <= ATTACKED_TIME;
        }
    }
    return false;
}

void HDRadar::drawViewFrame(const SDL_FRect& rect) {
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);

    // soft dark shadow around the frame
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 140);
    frameRect(SDL_FRect{ rect.x - 1.0f, rect.y - 1.0f, rect.w + 2.0f, rect.h + 2.0f }, 1.0f);

    // thin brass frame (HUD variant A: the camera frame is a brass frame on the war table)
    SDL_SetRenderDrawColor(renderer, 226, 186, 112, 210);
    frameRect(rect, 1.0f);

    // brighter polished brass corners
    const float len = std::clamp(std::min(rect.w, rect.h) * 0.3f, 2.0f, 7.0f);
    const float t = 1.5f;
    SDL_SetRenderDrawColor(renderer, 255, 226, 160, 255);
    fillRect(rect.x, rect.y, len, t);                               fillRect(rect.x, rect.y, t, len);
    fillRect(rect.x + rect.w - len, rect.y, len, t);                fillRect(rect.x + rect.w - t, rect.y, t, len);
    fillRect(rect.x, rect.y + rect.h - t, len, t);                  fillRect(rect.x, rect.y + rect.h - len, t, len);
    fillRect(rect.x + rect.w - len, rect.y + rect.h - t, len, t);   fillRect(rect.x + rect.w - t, rect.y + rect.h - len, t, len);
}
