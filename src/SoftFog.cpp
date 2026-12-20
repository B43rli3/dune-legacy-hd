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
#include <misc/MemoryLog.h>
#include <shaders/fog.frag.h>

#include <globals.h>

#include <Map.h>
#include <ScreenBorder.h>
#include <Tile.h>
#include <misc/draw_util.h>

#include <misc/draw_util.h>

#include <algorithm>
#include <cmath>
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

namespace {
    /// tileable value noise: lattice of period x period random values, smooth interpolation
    float valueNoise(float x, float y, int period, uint32_t seed) {
        const auto hash = [&](int ix, int iy) {
            ix = ((ix % period) + period) % period;
            iy = ((iy % period) + period) % period;
            uint32_t h = static_cast<uint32_t>(ix) * 374761393u + static_cast<uint32_t>(iy) * 668265263u + seed * 2246822519u;
            h = (h ^ (h >> 13)) * 1274126177u;
            return static_cast<float>((h ^ (h >> 16)) & 0xFFFF) / 65535.0f;
        };
        const int ix = static_cast<int>(std::floor(x));
        const int iy = static_cast<int>(std::floor(y));
        const float fx = x - ix;
        const float fy = y - iy;
        const float sx = fx * fx * (3.0f - 2.0f * fx);
        const float sy = fy * fy * (3.0f - 2.0f * fy);
        const float a = hash(ix, iy) + (hash(ix + 1, iy) - hash(ix, iy)) * sx;
        const float b = hash(ix, iy + 1) + (hash(ix + 1, iy + 1) - hash(ix, iy + 1)) * sx;
        return a + (b - a) * sy;
    }
}

SoftFog::~SoftFog() {
    fogEffect.destroy();     // its render state uses the cloud texture
    for(SDL_Texture* pTex : { pTexture, pCloudTexture, pLayerTexture }) {
        if(pTex != nullptr) {
            SDL_DestroyTexture(pTex);
        }
    }
}

bool SoftFog::createCloudTexture() {
    // fractal noise (5 octaves), billowy, in dusty brown-grey: like a sand storm seen from above
    std::vector<Uint32> pixels(static_cast<size_t>(CLOUD_SIZE * CLOUD_SIZE));
    const auto fbm = [](float u, float v, int basePeriod, uint32_t seed) {     // u, v in 0..1, tileable
        float sum = 0.0f;
        float amp = 0.5f;
        int period = basePeriod;
        for(int octave = 0; octave < 5; octave++) {
            // shift every octave by a fraction of a lattice cell, so the lattices do not line up (no grid look)
            const float shift = 0.37f * static_cast<float>(octave + 1);
            const float n = valueNoise(u * period + shift, v * period + shift * 1.7f, period, seed + octave);
            sum += amp * (1.0f - std::fabs(2.0f * n - 1.0f));     // billows
            amp *= 0.5f;
            period *= 2;
        }
        return sum;
    };
    for(int y = 0; y < CLOUD_SIZE; y++) {
        for(int x = 0; x < CLOUD_SIZE; x++) {
            const float u = static_cast<float>(x) / CLOUD_SIZE;
            const float v = static_cast<float>(y) / CLOUD_SIZE;
            // domain warp: swirls instead of blobs on a grid (the warp is tileable too)
            const float wu = u + 0.12f * (fbm(u, v, 3, 101) - 0.5f);
            const float wv = v + 0.12f * (fbm(u, v, 3, 202) - 0.5f);
            const float c = std::clamp((fbm(wu - std::floor(wu), wv - std::floor(wv), 4, 17) - 0.30f) * 1.5f, 0.0f, 1.0f);
            const float r = 38.0f + 92.0f * c;
            const float g = 33.0f + 76.0f * c;
            const float b = 29.0f + 56.0f * c;
            pixels[y * CLOUD_SIZE + x] = 0xFF000000u | (static_cast<Uint32>(r) << 16) | (static_cast<Uint32>(g) << 8) | static_cast<Uint32>(b);
        }
    }
    pCloudTexture = MemoryLog::track(MemoryLog::Category::Screen, SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, CLOUD_SIZE, CLOUD_SIZE));
    if((pCloudTexture == nullptr) || !SDL_UpdateTexture(pCloudTexture, nullptr, pixels.data(), CLOUD_SIZE * 4)) {
        return false;
    }
    SDL_SetTextureScaleMode(pCloudTexture, SDL_SCALEMODE_LINEAR);
    return true;
}

bool SoftFog::drawHaze(const SDL_Rect& dest) {
    if(hazeFailed) {
        return false;
    }
    if((pCloudTexture == nullptr) && !createCloudTexture()) {
        SDL_Log("Warning: soft fog haze is off, the cloud texture cannot be created: %s", SDL_GetError());
        hazeFailed = true;
        return false;
    }

    // the offscreen layer has the size of the screen texture, drawn with the same logical coordinates
    const float s = screenTextureScale;
    const int screenW = settings.video.width;
    const int screenH = settings.video.height;
    const int w = static_cast<int>(std::lround(screenW * s));
    const int h = static_cast<int>(std::lround(screenH * s));
    if((pLayerTexture == nullptr) || (w != layerW) || (h != layerH)) {
        if(pLayerTexture != nullptr) {
            SDL_DestroyTexture(pLayerTexture);
        }
        pLayerTexture = MemoryLog::track(MemoryLog::Category::Screen, SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, w, h));
        if(pLayerTexture == nullptr) {
            SDL_Log("Warning: soft fog haze is off, the layer texture cannot be created: %s", SDL_GetError());
            hazeFailed = true;
            return false;
        }
        layerW = w;
        layerH = h;
    }

    // mask: color = darkening factor (multiplied), alpha = coverage (multiplied); the layer keeps the haze where covered
    const SDL_BlendMode maskMode = SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_ZERO, SDL_BLENDFACTOR_SRC_COLOR, SDL_BLENDOPERATION_ADD,
                                                              SDL_BLENDFACTOR_ZERO, SDL_BLENDFACTOR_SRC_ALPHA, SDL_BLENDOPERATION_ADD);
    // onto the screen: normal blending of the colors, but the screen's alpha stays (the HD terrain uses it)
    const SDL_BlendMode overMode = SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_SRC_ALPHA, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD,
                                                              SDL_BLENDFACTOR_ZERO, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD);
    if(!SDL_SetTextureBlendMode(pTexture, maskMode) || !SDL_SetTextureBlendMode(pLayerTexture, overMode)) {
        SDL_Log("Warning: soft fog haze is off, the renderer has no custom blend modes: %s", SDL_GetError());
        SDL_SetTextureBlendMode(pTexture, SDL_BLENDMODE_BLEND);
        hazeFailed = true;
        return false;
    }

    SDL_Texture* pOldTarget = SDL_GetRenderTarget(renderer);
    SDL_SetRenderTarget(renderer, pLayerTexture);
    SDL_SetRenderScale(renderer, s, s);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 0);
    SDL_RenderClear(renderer);

    // two cloud layers that stick to the map and drift slowly in different directions
    const float tile = static_cast<float>(world2zoomedWorld(TILESIZE));
    const float seconds = static_cast<float>(SDL_GetTicks() % 3600000u) / 1000.0f;
    const float worldX = static_cast<float>(screenborder->getLeft()) / TILESIZE * tile;     // map position in zoomed pixels
    const float worldY = static_cast<float>(screenborder->getTop()) / TILESIZE * tile;
    struct CloudLayer { float tiles; float driftX; float driftY; Uint8 alpha; SDL_BlendMode mode; };
    const CloudLayer layers[] = {
        { 7.0f,  0.10f,  0.04f, 255, SDL_BLENDMODE_NONE },
        { 4.3f, -0.07f,  0.09f, 120, SDL_BLENDMODE_BLEND },
    };
    for(const CloudLayer& layer : layers) {
        const float period = layer.tiles * tile;
        const float offX = std::fmod(worldX + layer.driftX * tile * seconds, period);
        const float offY = std::fmod(worldY + layer.driftY * tile * seconds, period);
        SDL_SetTextureBlendMode(pCloudTexture, layer.mode);
        SDL_SetTextureAlphaMod(pCloudTexture, layer.alpha);
        // one tiled draw per layer: the tiles meet exactly, nothing is blended twice (no seams)
        const SDL_FRect area = { dest.x - offX - period, dest.y - offY - period, dest.w + 2.0f * period, dest.h + 2.0f * period };
        SDL_RenderTextureTiled(renderer, pCloudTexture, nullptr, period / CLOUD_SIZE, &area);
    }

    sdl3::renderTexture(renderer, pTexture, nullptr, &dest);

    setRenderTarget(pOldTarget);
    const SDL_FRect full = { 0.0f, 0.0f, static_cast<float>(screenW), static_cast<float>(screenH) };
    SDL_RenderTexture(renderer, pLayerTexture, nullptr, &full);
    return true;
}

bool SoftFog::isShaderFogAvailable() {
    if(!fogEffectTried) {
        fogEffectTried = true;
        if(((pCloudTexture != nullptr) || createCloudTexture())
           && fogEffect.create(renderer, SHADER_CODE(fog_frag), {}, 1, { pCloudTexture })) {
            SDL_Log("Fog: shader clouds");
        }
    }
    return fogEffect.isAvailable();
}

bool SoftFog::drawShaderFog(const SDL_Rect& dest, int firstTileX, int firstTileY, int tilesX, int tilesY) {
    struct FogUniforms {
        float firstTile[2];
        float tilesPerPicture[2];
        float drift[4];
        float warpDrift[4];
        float fogAlpha;
        float unused[3];
    } uniforms = {};

    // the layers drift in tiles per second; the shader repeats the cloud picture every 13, 5.5 and 17 tiles
    const double seconds = static_cast<double>(SDL_GetTicks() % 3600000u) / 1000.0;
    const auto repeats = [seconds](double tilesPerSecond, double period) {
        return static_cast<float>(std::fmod(seconds * tilesPerSecond / period, 1.0));
    };
    uniforms.firstTile[0] = static_cast<float>(firstTileX);
    uniforms.firstTile[1] = static_cast<float>(firstTileY);
    uniforms.tilesPerPicture[0] = static_cast<float>(tilesX);
    uniforms.tilesPerPicture[1] = static_cast<float>(tilesY);
    uniforms.drift[0] = repeats(0.10, 13.0);
    uniforms.drift[1] = repeats(0.04, 13.0);
    uniforms.drift[2] = repeats(-0.07, 5.5);
    uniforms.drift[3] = repeats(0.09, 5.5);
    uniforms.warpDrift[0] = repeats(0.05, 17.0);
    uniforms.warpDrift[1] = repeats(-0.03, 17.0);
    uniforms.warpDrift[2] = repeats(-0.04, 17.0);
    uniforms.warpDrift[3] = repeats(0.02, 17.0);
    uniforms.fogAlpha = FOG_ALPHA / 255.0f;

    // normal blending of the colors, the screen's alpha stays (the HD terrain uses it)
    const SDL_BlendMode overMode = SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_SRC_ALPHA, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD,
                                                              SDL_BLENDFACTOR_ZERO, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD);
    if(!SDL_SetTextureBlendMode(pTexture, overMode)) {
        SDL_SetTextureBlendMode(pTexture, SDL_BLENDMODE_BLEND);
    }
    SDL_SetTextureColorMod(pTexture, 255, 255, 255);
    if(!fogEffect.setUniforms(0, &uniforms, sizeof(uniforms)) || !fogEffect.begin()) {
        return false;
    }
    sdl3::renderTexture(renderer, pTexture, nullptr, &dest);
    fogEffect.end();
    return true;
}

bool SoftFog::updateTexture(int tilesX, int tilesY, bool bShader) {
    const int w = tilesX * TEXELS_PER_TILE;
    const int h = tilesY * TEXELS_PER_TILE;
    shroud.resize(static_cast<size_t>(w*h));
    fog.resize(static_cast<size_t>(w*h));
    tmp.resize(static_cast<size_t>(w*h));

    for(int y = 0; y < h; y++) {
        for(int x = 0; x < w; x++) {
            const int t = (y / TEXELS_PER_TILE)*tilesX + (x / TEXELS_PER_TILE);
            shroud[y*w + x] = (tiles[t] & TILE_SHROUD) ? 1.0f : 0.0f;
            fog[y*w + x] = (tiles[t] & TILE_FOG) ? 1.0f : 0.0f;
        }
    }

    // blur twice (close to a gaussian), then keep the hard value where it is higher: the gradient only reaches
    // into the open side, unexplored and fogged tiles stay completely covered. The hard mask is grown by one texel
    // into the open side first, so the linear filtering of the texture cannot lighten the covered tiles' edges.
    for(std::vector<float>* pGrid : { &shroud, &fog }) {
        if(std::find(pGrid->begin(), pGrid->end(), 1.0f) == pGrid->end()) {
            continue;       // stays empty
        }
        // the maximum of 3 x 3 texels: first along the rows, then along the columns
        hard.resize(pGrid->size());
        for(int y = 0; y < h; y++) {
            for(int x = 0; x < w; x++) {
                const float* p = &(*pGrid)[y*w + x];
                tmp[y*w + x] = std::max({ p[0], p[(x > 0) ? -1 : 0], p[(x < w - 1) ? 1 : 0] });
            }
        }
        for(int y = 0; y < h; y++) {
            for(int x = 0; x < w; x++) {
                const float* p = &tmp[y*w + x];
                hard[y*w + x] = std::max({ p[0], p[(y > 0) ? -w : 0], p[(y < h - 1) ? w : 0] });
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
        return false;
    }
    for(int y = 0; y < h; y++) {
        Uint32* row = reinterpret_cast<Uint32*>(static_cast<Uint8*>(pixels) + y*pitch);
        for(int x = 0; x < w; x++) {
            const float a = std::max(shroud[y*w + x], fog[y*w + x] * (FOG_ALPHA / 255.0f));
            const Uint32 alpha = static_cast<Uint32>(std::lround(std::clamp(a, 0.0f, 1.0f) * 255.0f));
            // color: how bright the haze stays (unexplored darker than fogged); unused by the black fallback
            const Uint32 shade = static_cast<Uint32>(std::lround(255.0f - (255.0f - SHROUD_SHADE) * std::clamp(shroud[y*w + x], 0.0f, 1.0f)));
            if(bShader) {
                // the shader wants unexplored and fogged apart: green and blue
                const Uint32 g = static_cast<Uint32>(std::lround(std::clamp(shroud[y*w + x], 0.0f, 1.0f) * 255.0f));
                const Uint32 b = static_cast<Uint32>(std::lround(std::clamp(fog[y*w + x], 0.0f, 1.0f) * 255.0f));
                row[x] = (alpha << 24) | (shade << 16) | (g << 8) | b;
            } else {
                row[x] = (alpha << 24) | (shade << 16) | (shade << 8) | shade;
            }
        }
    }
    SDL_UnlockTexture(pTexture);
    return true;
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
        drawnTiles.clear();
        if(pTexture != nullptr) {
            SDL_DestroyTexture(pTexture);
        }
        pTexture = MemoryLog::track(MemoryLog::Category::Screen, SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, w, h));
        if(pTexture == nullptr) {
            return;
        }
        SDL_SetTextureBlendMode(pTexture, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(pTexture, SDL_SCALEMODE_LINEAR);
        textureW = w;
        textureH = h;
    }

    // hard values per tile
    tiles.resize(static_cast<size_t>(tilesX*tilesY));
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
            tiles[ty*tilesX + tx] = (bShroud ? TILE_SHROUD : 0) | (bFog ? TILE_FOG : 0);
        }
    }

    // the texture depends only on these values: most pictures can use the one of the picture before
    const bool bShader = isShaderFogAvailable();
    if((bShader != bShaderTexture) || (tiles != drawnTiles)) {
        if(!updateTexture(tilesX, tilesY, bShader)) {
            drawnTiles.clear();
            return;
        }
        bShaderTexture = bShader;
        drawnTiles = tiles;
    }

    const int zoomedTileSize = world2zoomedWorld(TILESIZE);
    SDL_Rect dest = { screenborder->world2screenX(tx1*TILESIZE), screenborder->world2screenY(ty1*TILESIZE),
                      tilesX*zoomedTileSize, tilesY*zoomedTileSize };
    if(bShader && drawShaderFog(dest, tx1, ty1, tilesX, tilesY)) {
        return;
    }
    if(!drawHaze(dest)) {
        // black fog: the mask color must not show
        SDL_SetTextureColorMod(pTexture, 0, 0, 0);
        sdl3::renderTexture(renderer, pTexture, nullptr, &dest);
    }
}
