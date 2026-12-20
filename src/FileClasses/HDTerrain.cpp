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

#include <misc/SDL3Compat.h>
#include <FileClasses/HDTerrain.h>
#include <misc/MemoryLog.h>

#include <FileClasses/FileManager.h>
#include <FileClasses/INIFile.h>

#include <globals.h>
#include <Game.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <exception>

namespace {
    const char* const layerNames[HDTerrain::NUM_LAYERS] = { "Sand", "Spice", "ThickSpice", "Dunes", "Rock", "Mountain" };

    ByteBuffer readFile(const std::string& filename) {
        sdl2::RWops_ptr rw = pFileManager->openFile(filename);
        ByteBuffer data;
        const Sint64 size = SDL_GetIOSize(rw.get());
        if(size > 0) {
            data.resize(static_cast<size_t>(size));
            if(sdl3::readIO(rw.get(), data.data(), data.size(), 1) != 1) {
                data.clear();
            }
        }
        return data;
    }

    /// grayscale mask (decoded as RGBA with r=g=b=value) -> white with alpha = value
    HDImage maskToAlpha(HDImage img) {
        const size_t n = static_cast<size_t>(img.width) * img.height;
        for(size_t i = 0; i < n; i++) {
            uint8_t* p = &img.pixels[i*4];
            p[3] = p[0];
            p[0] = p[1] = p[2] = 255;
        }
        return img;
    }

    /// does this tile belong to the layer? (tiles outside the map count as belonging, so the map edge has no seam)
    bool inLayer(int type, int layer) {
        if(type < 0) {
            return true;
        }
        switch(layer) {
            case HDTerrain::Layer_Sand:       return true;
            case HDTerrain::Layer_Dunes:      return type == Terrain_Dunes;
            case HDTerrain::Layer_Spice:      return (type == Terrain_Spice) || (type == Terrain_ThickSpice);
            case HDTerrain::Layer_ThickSpice: return type == Terrain_ThickSpice;
            case HDTerrain::Layer_Rock:       return (type == Terrain_Rock) || (type == Terrain_Slab) || (type == Terrain_Mountain);
            case HDTerrain::Layer_Mountain:   return type == Terrain_Mountain;
            default:                          return false;
        }
    }

    /// highest layer the tile belongs to
    int topLayer(int type) {
        for(int l = HDTerrain::NUM_LAYERS - 1; l > 0; l--) {
            if(type >= 0 && inLayer(type, l)) {
                return l;
            }
        }
        return HDTerrain::Layer_Sand;
    }

    /// for the masks of layer l: a neighbor counts as "same" if it belongs to l or is covered by a higher layer
    /// (the lower layer continues underneath it)
    bool sameFor(int type, int layer) {
        return (type < 0) || inLayer(type, layer) || (topLayer(type) > layer);
    }

    sdl2::texture_ptr createTexture(SDL_Renderer* renderer, const HDImage& img) {
        sdl2::texture_ptr tex{ MemoryLog::track(MemoryLog::Category::Terrain, SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, img.width, img.height)) };
        if(tex == nullptr) {
            throw std::runtime_error(std::string("HDTerrain: SDL_CreateTexture failed: ") + SDL_GetError());
        }
        SDL_UpdateTexture(tex.get(), nullptr, img.pixels.data(), img.width * 4);
#if SDL_VERSION_ATLEAST(2, 0, 12)
        SDL_SetTextureScaleMode(tex.get(), SDL_SCALEMODE_LINEAR);
#endif
        return tex;
    }
}

namespace {
    /// smooth random field between 0 and 1
    float noise(float x, float y) {
        const auto corner = [](int ix, int iy) {
            uint32_t h = static_cast<uint32_t>(ix + 64) * 374761393u + static_cast<uint32_t>(iy + 64) * 668265263u;
            h = (h ^ (h >> 13)) * 1274126177u;
            return static_cast<float>((h ^ (h >> 16)) & 0xFFFFu) / 65535.0f;
        };
        const int ix = static_cast<int>(std::floor(x));
        const int iy = static_cast<int>(std::floor(y));
        const float fx = x - ix;
        const float fy = y - iy;
        const float sx = fx*fx*(3.0f - 2.0f*fx);
        const float sy = fy*fy*(3.0f - 2.0f*fy);
        const float top = corner(ix, iy) + (corner(ix + 1, iy) - corner(ix, iy)) * sx;
        const float bottom = corner(ix, iy + 1) + (corner(ix + 1, iy + 1) - corner(ix, iy + 1)) * sx;
        return top + (bottom - top) * sy;
    }

    /// height of the mound of a bloom, x and y from -1 to 1 in the tile
    float bloomHeight(float x, float y, bool special) {
        const float angle = std::atan2(y, x);
        const float edge = special ? 0.76f + 0.07f * std::cos(4.0f * angle) : 0.78f + 0.04f * std::sin(3.0f * angle + 0.6f);
        const float r = std::sqrt(x*x + y*y) / edge;
        if(r >= 1.0f) {
            return 0.0f;
        }
        const float dome = std::pow(1.0f - r*r, 1.3f);
        const float grain = 0.18f * noise(x * 4.0f, y * 4.0f) + 0.03f * noise(x * 14.0f, y * 14.0f);
        return dome * (0.85f + grain);
    }

    /// a mound of sand with spice below; the special bloom differs only in its shape, as in the classic graphics, lit from the upper left like all HD graphics, with its shadow
    HDImage computeBloom(bool special) {
        constexpr int SIZE = 128;
        const float sand[3] = { 226.0f, 176.0f, 112.0f };
        const float spice[3] = { 204.0f, 104.0f, 44.0f };
        const auto smooth = [](float from, float to, float value) {
            const float t = std::min(1.0f, std::max(0.0f, (value - from) / (to - from)));
            return t*t*(3.0f - 2.0f*t);
        };

        HDImage img;
        img.width = SIZE;
        img.height = SIZE;
        img.pixels.resize(static_cast<size_t>(SIZE) * SIZE * 4);
        for(int py = 0; py < SIZE; py++) {
            for(int px = 0; px < SIZE; px++) {
                const float x = (px + 0.5f) / SIZE * 2.0f - 1.0f;
                const float y = (py + 0.5f) / SIZE * 2.0f - 1.0f;
                constexpr float D = 2.0f / SIZE;
                const float h = bloomHeight(x, y, special);
                const float slopeX = (bloomHeight(x + D, y, special) - bloomHeight(x - D, y, special)) / (2.0f * D) * 0.55f;
                const float slopeY = (bloomHeight(x, y + D, special) - bloomHeight(x, y - D, special)) / (2.0f * D) * 0.55f;
                const float length = std::sqrt(slopeX*slopeX + slopeY*slopeY + 1.0f);
                const float light = std::max(0.0f, (0.55f * slopeX + 0.42f * slopeY + 0.72f) / length);

                float shadow = 0.0f;
                for(int i = 1; i <= 8; i++) {
                    shadow = std::max(shadow, smooth(0.0f, 0.25f, bloomHeight(x - 0.04f * i, y - 0.01f * i, special) - 0.05f * i));
                }

                // sand with patches where the spice below shows through
                const float patch = smooth(0.42f, 0.75f, 0.7f * noise(x * 4.2f + 7.0f, y * 4.2f) + 0.3f * noise(x * 11.0f, y * 11.0f + 5.0f));
                const float amount = (0.15f + 0.6f * patch) * smooth(0.2f, 0.7f, h);
                const float brightness = 0.34f + 0.92f * light;
                const float body = smooth(0.0f, 0.22f, h);
                const float alpha = body + (1.0f - body) * 0.3f * shadow;
                uint8_t* p = &img.pixels[(static_cast<size_t>(py) * SIZE + px) * 4];
                for(int c = 0; c < 3; c++) {
                    const float color = (sand[c] + (spice[c] - sand[c]) * amount) * brightness;
                    p[c] = static_cast<uint8_t>(std::lround(std::min(255.0f, (alpha > 0.0f) ? color * body / alpha : 0.0f)));
                }
                p[3] = static_cast<uint8_t>(std::lround(255.0f * std::min(1.0f, alpha)));
            }
        }
        return img;
    }
}

void HDTerrain::drawBloom(SDL_Renderer* renderer, int tileType, const Coord& loc, const SDL_Rect& dest) const {
    const bool special = (tileType == Terrain_SpecialBloom);
    sdl2::texture_ptr& texture = bloomTex[special ? 1 : 0];
    if(texture == nullptr) {
        try {
            // in half sizes it stays smooth at the smallest zoom level, too
            texture = createTexture(renderer, computeBloom(special));
        } catch(std::exception& e) {
            SDL_Log("Warning: %s", e.what());
            return;
        }
        SDL_SetTextureBlendMode(texture.get(), SDL_BLENDMODE_BLEND);
    }

    // the mound swells; not all blooms at the same time
    const Uint32 cycle = (currentGame != nullptr) ? currentGame->getGameCycleCount() : 0;
    const float phase = static_cast<float>((cycle + static_cast<Uint32>(loc.x * 37 + loc.y * 71)) % 186) / 186.0f;
    const float size = dest.w * (0.965f + 0.035f * std::sin(phase * 6.2831853f));
    const SDL_FRect target = { dest.x + (dest.w - size) * 0.5f, dest.y + (dest.h - size) * 0.5f, size, size };
    SDL_RenderTexture(renderer, texture.get(), nullptr, &target);
}

bool HDTerrain::coversTerrain(int terrainType) {
    switch(terrainType) {
        case Terrain_Sand:
        case Terrain_Dunes:
        case Terrain_Rock:
        case Terrain_Mountain:
        case Terrain_Spice:
        case Terrain_ThickSpice:
        case Terrain_SpiceBloom:
        case Terrain_SpecialBloom:
            return true;
        default:
            return false;   // slabs keep their classic graphic (drawn on top)
    }
}

bool HDTerrain::load() {
    const std::string dir = "hd/terrain/";
    if(!pFileManager->exists(dir + "terrain.ini")) {
        return false;
    }

    try {
        INIFile ini(pFileManager->openFile(dir + "terrain.ini").get());
        tileSize = ini.getIntValue("Terrain", "TileSize", 256);
        tilesPerTexture = ini.getIntValue("Terrain", "Tiles", 8);
        if(tileSize <= 0 || tilesPerTexture <= 0) {
            throw std::runtime_error("invalid terrain.ini");
        }

        // keep about 1.3x the size of the largest zoom level (48 px per tile) at the display scale
        const int maxTile = std::max(32, static_cast<int>(std::lround(64.0f * std::max(1.0f, screenTextureScale))));

        for(int l = 0; l < NUM_LAYERS; l++) {
            LayerData& layer = layers[l];
            const std::string layerDir = dir + layerNames[l] + "/";
            if(!pFileManager->exists(layerDir + "color.png")) {
                if(l == Layer_Sand) {
                    throw std::runtime_error("Sand/color.png is missing");
                }
                continue;
            }

            HDImage color = HDSpriteUtil::decodePNG(readFile(layerDir + "color.png"));
            if(color.width != tileSize * tilesPerTexture || color.height != tileSize * tilesPerTexture) {
                throw std::runtime_error(std::string(layerNames[l]) + "/color.png has the wrong size");
            }
            std::array<HDImage, MAX_VARIANTS> masks;
            std::array<HDImage, MAX_VARIANTS> shades;
            HDImage corners;
            HDImage cornerShade;
            int numVariants = 1;
            if(l != Layer_Sand) {
                auto loadAtlas = [&](const std::string& name, int cells) {
                    HDImage img = maskToAlpha(HDSpriteUtil::decodePNG(readFile(layerDir + name)));
                    if(img.width != cells * tileSize || img.height != cells * tileSize) {
                        throw std::runtime_error(std::string(layerNames[l]) + "/" + name + " must be a " + std::to_string(cells) + "x" + std::to_string(cells) + " atlas of TileSize cells");
                    }
                    return img;
                };
                masks[0] = loadAtlas("masks.png", 4);
                const bool withShade = pFileManager->exists(layerDir + "shade.png") && pFileManager->exists(layerDir + "corners.png");
                if(withShade) {
                    shades[0] = loadAtlas("shade.png", 4);
                }
                for(int v = 1; v < MAX_VARIANTS; v++) {
                    const std::string suffix = "_" + std::to_string(v) + ".png";
                    if(!pFileManager->exists(layerDir + "masks" + suffix) || (withShade && !pFileManager->exists(layerDir + "shade" + suffix))) {
                        break;
                    }
                    masks[v] = loadAtlas("masks" + suffix, 4);
                    if(withShade) {
                        shades[v] = loadAtlas("shade" + suffix, 4);
                    }
                    numVariants = v + 1;
                }
                if(pFileManager->exists(layerDir + "corners.png")) {
                    corners = loadAtlas("corners.png", 2);
                }
                if(withShade && pFileManager->exists(layerDir + "corner_shade.png")) {
                    cornerShade = loadAtlas("corner_shade.png", 2);
                }
            }
            layer.numVariants = numVariants;
            layer.hasMasks = !masks[0].empty();
            layer.hasCorners = !corners.empty();
            layer.hasShade = !shades[0].empty();
            layer.hasCornerShade = !cornerShade.empty();

            auto halve = [&]() {
                color = HDSpriteUtil::downscaleHalf(color);
                for(int v = 0; v < numVariants; v++) {
                    if(layer.hasMasks) { masks[v] = HDSpriteUtil::downscaleHalf(masks[v]); }
                    if(layer.hasShade) { shades[v] = HDSpriteUtil::downscaleHalf(shades[v]); }
                }
                if(layer.hasCorners) { corners = HDSpriteUtil::downscaleHalf(corners); }
                if(layer.hasCornerShade) { cornerShade = HDSpriteUtil::downscaleHalf(cornerShade); }
            };

            int size = tileSize;
            while(size > maxTile && size % 2 == 0) {
                halve();
                size /= 2;
            }

            layer.numLods = 0;
            while(layer.numLods < NUM_LODS) {
                layer.lodTileSize[layer.numLods] = size;
                layer.colorImg[layer.numLods] = color;
                for(int v = 0; v < numVariants; v++) {
                    layer.maskImg[v][layer.numLods] = masks[v];
                    layer.shadeImg[v][layer.numLods] = shades[v];
                }
                layer.cornerImg[layer.numLods] = corners;
                layer.cornerShadeImg[layer.numLods] = cornerShade;
                layer.numLods++;
                if(size < 32 || size % 2 != 0) {
                    break;
                }
                halve();
                size /= 2;
            }
            layer.present = true;
        }

        loaded = true;
        SDL_Log("HD terrain loaded: %d px per tile (kept up to %d px), %d tiles per texture", tileSize, std::min(tileSize, maxTile), tilesPerTexture);
        return true;
    } catch(std::exception& e) {
        SDL_Log("Warning: HD terrain could not be loaded, using the classic terrain: %s", e.what());
        loaded = false;
        return false;
    }
}

bool HDTerrain::createTextures(SDL_Renderer* renderer) const {
    texturesCreated = true;

    // dst.alpha = mask.alpha, color untouched
    writeAlphaMode = SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_ZERO, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD,
                                                SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ZERO, SDL_BLENDOPERATION_ADD);
    // dst.alpha *= corner.alpha
    multiplyAlphaMode = SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_ZERO, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD,
                                                   SDL_BLENDFACTOR_ZERO, SDL_BLENDFACTOR_SRC_ALPHA, SDL_BLENDOPERATION_ADD);
    // dst.alpha = max(dst.alpha, src.alpha) (min/max ignore the factors)
    maxAlphaMode = SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_ZERO, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD,
                                              SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_MAXIMUM);
    // dst.color = color * dst.alpha + dst.color * (1 - dst.alpha); dst.alpha untouched
    dstAlphaBlendMode = SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_DST_ALPHA, SDL_BLENDFACTOR_ONE_MINUS_DST_ALPHA, SDL_BLENDOPERATION_ADD,
                                                   SDL_BLENDFACTOR_ZERO, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD);

    try {
        for(LayerData& layer : layers) {
            if(!layer.present) {
                continue;
            }
            for(int i = 0; i < layer.numLods; i++) {
                layer.colorTex[i] = createTexture(renderer, layer.colorImg[i]);
                layer.colorImg[i] = HDImage{};
                bool variantsOk = true;
                for(int v = 0; v < layer.numVariants; v++) {
                    if(layer.hasMasks) {
                        layer.maskTex[v][i] = createTexture(renderer, layer.maskImg[v][i]);
                        layer.maskImg[v][i] = HDImage{};
                        variantsOk = variantsOk && SDL_SetTextureBlendMode(layer.maskTex[v][i].get(), writeAlphaMode);
                    }
                    if(layer.hasShade) {
                        layer.shadeTex[v][i] = createTexture(renderer, layer.shadeImg[v][i]);
                        layer.shadeImg[v][i] = HDImage{};
                        variantsOk = variantsOk && SDL_SetTextureBlendMode(layer.shadeTex[v][i].get(), writeAlphaMode);
                    }
                }
                if(layer.hasCorners) {
                    layer.cornerTex[i] = createTexture(renderer, layer.cornerImg[i]);
                    layer.cornerImg[i] = HDImage{};
                }
                if(layer.hasCornerShade) {
                    layer.cornerShadeTex[i] = createTexture(renderer, layer.cornerShadeImg[i]);
                    layer.cornerShadeImg[i] = HDImage{};
                    if(!SDL_SetTextureBlendMode(layer.cornerShadeTex[i].get(), maxAlphaMode)) {
                        // optional: without a max blend the inner corners just get no extra shadow
                        SDL_Log("Warning: The renderer does not support max blending, HD terrain corner shadows are off (%s)", SDL_GetError());
                        layer.hasCornerShade = false;
                    }
                }

                const bool ok = variantsOk
                                && SDL_SetTextureBlendMode(layer.colorTex[i].get(), (&layer == &layers[Layer_Sand]) ? SDL_BLENDMODE_NONE : dstAlphaBlendMode)
                                && (!layer.hasCorners || SDL_SetTextureBlendMode(layer.cornerTex[i].get(), multiplyAlphaMode));
                if(!ok) {
                    SDL_Log("Warning: The renderer does not support the blend modes HD terrain needs (%s), using the classic terrain", SDL_GetError());
                    unsupported = true;
                    return false;
                }
            }
        }
    } catch(std::exception& e) {
        SDL_Log("Warning: %s, using the classic terrain", e.what());
        unsupported = true;
        return false;
    }
    return true;
}

void HDTerrain::drawStep(SDL_Renderer* renderer, SDL_Texture* texture, std::vector<SDL_Vertex>& vertices) const {
    if(vertices.empty()) {
        return;
    }
    const int numTiles = static_cast<int>(vertices.size() / 4);
    for(int i = static_cast<int>(indices.size() / 6); i < numTiles; i++) {
        for(const int corner : { 0, 1, 2, 0, 2, 3 }) {
            indices.push_back(4*i + corner);
        }
    }
    SDL_RenderGeometry(renderer, texture, vertices.data(), static_cast<int>(vertices.size()), indices.data(), 6*numTiles);
    vertices.clear();
}

bool HDTerrain::draw(SDL_Renderer* renderer, int tileX, int tileY, const std::function<int (int, int)>& typeAt,
                     int xPos, int yPos, int tilePixels) const {
    return coversTerrain(typeAt(tileX, tileY))
           && drawArea(renderer, SDL_Rect{ tileX, tileY, 1, 1 }, typeAt, [](int, int) { return true; }, xPos, yPos, tilePixels);
}

bool HDTerrain::drawArea(SDL_Renderer* renderer, const SDL_Rect& area, const std::function<int (int, int)>& typeAt,
                         const std::function<bool (int, int)>& isWanted, int xPos, int yPos, int tilePixels) const {
    if(!loaded || unsupported) {
        return false;
    }
    if(!texturesCreated && !createTextures(renderer)) {
        return false;
    }

    float scaleX = 1.0f;
    float scaleY = 1.0f;
    SDL_GetRenderScale(renderer, &scaleX, &scaleY);
    const float physicalTile = tilePixels * std::max(1.0f, std::max(scaleX, scaleY));
    std::array<int, NUM_LAYERS> lods = {};
    for(int l = 0; l < NUM_LAYERS; l++) {
        while(lods[l] + 1 < layers[l].numLods && layers[l].lodTileSize[lods[l] + 1] >= physicalTile) {
            lods[l]++;
        }
    }

    // every tile is asked for by all of its neighbors: look the types up once
    const int stride = area.w + 2;
    types.resize(static_cast<size_t>(stride) * (area.h + 2));
    for(int y = -1; y <= area.h; y++) {
        for(int x = -1; x <= area.w; x++) {
            types[(y + 1) * stride + (x + 1)] = typeAt(area.x + x, area.y + y);
        }
    }

    for(int y = 0; y < area.h; y++) {
        for(int x = 0; x < area.w; x++) {
            const int* pType = &types[(y + 1) * stride + (x + 1)];
            const int tileType = *pType;
            const Coord loc(area.x + x, area.y + y);
            if(!coversTerrain(tileType) || !isWanted(loc.x, loc.y)) {
                continue;
            }
            const int tx = ((loc.x % tilesPerTexture) + tilesPerTexture) % tilesPerTexture;
            const int ty = ((loc.y % tilesPerTexture) + tilesPerTexture) % tilesPerTexture;
            const SDL_FRect dest = { static_cast<float>(xPos + x * tilePixels), static_cast<float>(yPos + y * tilePixels),
                                     static_cast<float>(tilePixels), static_cast<float>(tilePixels) };

            // one cell of a texture with cells x cells cells
            const auto add = [&dest](std::vector<SDL_Vertex>& vertices, int cellX, int cellY, int cells, float brightness) {
                const SDL_FColor color = { brightness, brightness, brightness, 1.0f };
                const float u1 = static_cast<float>(cellX) / cells;
                const float v1 = static_cast<float>(cellY) / cells;
                const float u2 = static_cast<float>(cellX + 1) / cells;
                const float v2 = static_cast<float>(cellY + 1) / cells;
                vertices.push_back({ { dest.x, dest.y }, color, { u1, v1 } });
                vertices.push_back({ { dest.x + dest.w, dest.y }, color, { u2, v1 } });
                vertices.push_back({ { dest.x + dest.w, dest.y + dest.h }, color, { u2, v2 } });
                vertices.push_back({ { dest.x, dest.y + dest.h }, color, { u1, v2 } });
            };

            // terrain type of a neighbor, -1 outside the map
            const auto neighbor = [pType, stride](int dx, int dy) { return pType[dy * stride + dx]; };
            const int nUp = neighbor(0, -1);
            const int nRight = neighbor(1, 0);
            const int nDown = neighbor(0, 1);
            const int nLeft = neighbor(-1, 0);
            const int top = topLayer(tileType);

            int lastMaskedLayer = -1;
            for(int l = 0; l < NUM_LAYERS; l++) {
                const LayerData& layer = layers[l];
                if(!layer.present) {
                    continue;
                }
                // draw the layer on tiles that belong to it, and under the edges of higher layers next to it
                bool drawLayer = inLayer(tileType, l);
                if(!drawLayer && top > l) {
                    for(int dy = -1; dy <= 1 && !drawLayer; dy++) {
                        for(int dx = -1; dx <= 1 && !drawLayer; dx++) {
                            const int n = neighbor(dx, dy);
                            drawLayer = (n >= 0) && ((dx != 0) || (dy != 0)) && inLayer(n, l);
                        }
                    }
                }
                if(!drawLayer) {
                    continue;
                }

                auto& layerSteps = steps[l];
                if(l == Layer_Sand || !layer.hasMasks) {
                    add(layerSteps[Step_Color], tx, ty, tilesPerTexture, 1.0f);
                    continue;
                }

                const bool up = sameFor(nUp, l);
                const bool right = sameFor(nRight, l);
                const bool down = sameFor(nDown, l);
                const bool left = sameFor(nLeft, l);
                const int maskIndex = (up ? 1 : 0) | (right ? 2 : 0) | (down ? 4 : 0) | (left ? 8 : 0);
                // fixed per position (render only, MP safe): integer hash, masks and shade use the same variant
                uint32_t h = (static_cast<uint32_t>(loc.x) * 73856093u) ^ (static_cast<uint32_t>(loc.y) * 19349663u);
                h ^= h >> 13;
                h *= 0x5bd1e995u;
                h ^= h >> 15;
                const int variant = static_cast<int>(h % static_cast<uint32_t>(layer.numVariants));

                // inner corners: both sides belong to the layer, the diagonal neighbor does not
                const bool cornerNeeded[4] = {
                    layer.hasCorners && up && left && !sameFor(neighbor(-1, -1), l),
                    layer.hasCorners && up && right && !sameFor(neighbor(1, -1), l),
                    layer.hasCorners && down && right && !sameFor(neighbor(1, 1), l),
                    layer.hasCorners && down && left && !sameFor(neighbor(-1, 1), l),
                };
                const auto addCorners = [&](std::vector<SDL_Vertex>& vertices) {
                    for(int i = 0; i < 4; i++) {
                        if(cornerNeeded[i]) {
                            add(vertices, i % 2, i / 2, 2, 1.0f);       // atlas in index order: top row 0 1, bottom row 2 3
                        }
                    }
                };

                if(layer.hasShade) {
                    // drop shadow: below *= 1 - max(shade * corner, cornerShade) (black drawn with the shadow as alpha)
                    add(layerSteps[Step_Shade + variant], maskIndex % 4, maskIndex / 4, 4, 1.0f);
                    addCorners(layerSteps[Step_ShadeCorners]);
                    if(layer.hasCornerShade) {
                        addCorners(layerSteps[Step_CornerShade]);
                    }
                    add(layerSteps[Step_Darken], tx, ty, tilesPerTexture, 0.0f);
                }

                // below * (1 - mask * corner) + color * mask * corner
                add(layerSteps[Step_Mask + variant], maskIndex % 4, maskIndex / 4, 4, 1.0f);
                addCorners(layerSteps[Step_MaskCorners]);
                add(layerSteps[Step_Color], tx, ty, tilesPerTexture, 1.0f);
                lastMaskedLayer = l;
            }

            // the screen texture must stay opaque (it is copied to the window and read by effects):
            // write alpha = 1 again with mask cell 15 (no edge on any side = fully opaque)
            if(lastMaskedLayer >= 0) {
                add(opaqueAgain[lastMaskedLayer], 3, 3, 4, 1.0f);
            }
        }
    }

    // the order of the steps is the same for every tile
    for(int l = 0; l < NUM_LAYERS; l++) {
        const LayerData& layer = layers[l];
        const int lod = lods[l];
        auto& layerSteps = steps[l];
        for(int v = 0; v < MAX_VARIANTS; v++) {
            drawStep(renderer, layer.shadeTex[v][lod].get(), layerSteps[Step_Shade + v]);
        }
        drawStep(renderer, layer.cornerTex[lod].get(), layerSteps[Step_ShadeCorners]);
        drawStep(renderer, layer.cornerShadeTex[lod].get(), layerSteps[Step_CornerShade]);
        drawStep(renderer, layer.colorTex[lod].get(), layerSteps[Step_Darken]);
        for(int v = 0; v < MAX_VARIANTS; v++) {
            drawStep(renderer, layer.maskTex[v][lod].get(), layerSteps[Step_Mask + v]);
        }
        drawStep(renderer, layer.cornerTex[lod].get(), layerSteps[Step_MaskCorners]);
        drawStep(renderer, layer.colorTex[lod].get(), layerSteps[Step_Color]);
    }
    for(int l = 0; l < NUM_LAYERS; l++) {
        drawStep(renderer, layers[l].maskTex[0][lods[l]].get(), opaqueAgain[l]);
    }

    for(int y = 0; y < area.h; y++) {
        for(int x = 0; x < area.w; x++) {
            const int type = types[(y + 1) * stride + (x + 1)];
            const Coord loc(area.x + x, area.y + y);
            if(((type == Terrain_SpiceBloom) || (type == Terrain_SpecialBloom)) && isWanted(loc.x, loc.y)) {
                drawBloom(renderer, type, loc, SDL_Rect{ xPos + x * tilePixels, yPos + y * tilePixels, tilePixels, tilePixels });
            }
        }
    }
    return true;
}
