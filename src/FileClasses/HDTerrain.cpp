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

#include <FileClasses/FileManager.h>
#include <FileClasses/INIFile.h>

#include <globals.h>
#include <Map.h>
#include <Tile.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <exception>

namespace {
    const char* const layerNames[HDTerrain::NUM_LAYERS] = { "Sand", "Spice", "ThickSpice", "Dunes", "Rock", "Mountain" };

    std::vector<uint8_t> readFile(const std::string& filename) {
        sdl2::RWops_ptr rw = pFileManager->openFile(filename);
        std::vector<uint8_t> data;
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
    bool inLayer(const Tile* pTile, int layer) {
        if(pTile == nullptr) {
            return true;
        }
        const int type = pTile->getDrawnType();     // fogged tiles: as the player saw them last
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
    int topLayer(const Tile* pTile) {
        for(int l = HDTerrain::NUM_LAYERS - 1; l > 0; l--) {
            if(pTile != nullptr && inLayer(pTile, l)) {
                return l;
            }
        }
        return HDTerrain::Layer_Sand;
    }

    /// for the masks of layer l: a neighbor counts as "same" if it belongs to l or is covered by a higher layer
    /// (the lower layer continues underneath it)
    bool sameFor(const Tile* pTile, int layer) {
        return (pTile == nullptr) || inLayer(pTile, layer) || (topLayer(pTile) > layer);
    }

    sdl2::texture_ptr createTexture(SDL_Renderer* renderer, const HDImage& img) {
        sdl2::texture_ptr tex{ SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, img.width, img.height) };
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

bool HDTerrain::coversTerrain(int terrainType) {
    switch(terrainType) {
        case Terrain_Sand:
        case Terrain_Dunes:
        case Terrain_Rock:
        case Terrain_Mountain:
        case Terrain_Spice:
        case Terrain_ThickSpice:
            return true;
        default:
            return false;   // slabs and spice blooms keep their classic graphic (drawn on top)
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

bool HDTerrain::draw(SDL_Renderer* renderer, const Tile& tile, int xPos, int yPos, int tilePixels) const {
    if(!loaded || unsupported || !coversTerrain(tile.getDrawnType())) {
        return false;
    }
    if(!texturesCreated && !createTextures(renderer)) {
        return false;
    }

    float scaleX = 1.0f;
    float scaleY = 1.0f;
    SDL_GetRenderScale(renderer, &scaleX, &scaleY);
    const float physicalTile = tilePixels * std::max(1.0f, std::max(scaleX, scaleY));

    const Coord& loc = tile.getLocation();
    const int tx = ((loc.x % tilesPerTexture) + tilesPerTexture) % tilesPerTexture;
    const int ty = ((loc.y % tilesPerTexture) + tilesPerTexture) % tilesPerTexture;
    const SDL_Rect dest = { xPos, yPos, tilePixels, tilePixels };

    auto neighbor = [&](int dx, int dy) -> const Tile* {
        const int nx = loc.x + dx;
        const int ny = loc.y + dy;
        return currentGameMap->tileExists(nx, ny) ? currentGameMap->getTile(nx, ny) : nullptr;
    };
    const Tile* nUp = neighbor(0, -1);
    const Tile* nRight = neighbor(1, 0);
    const Tile* nDown = neighbor(0, 1);
    const Tile* nLeft = neighbor(-1, 0);

    const LayerData* pAlphaRestore = nullptr;
    int alphaRestoreLod = 0;

    for(int l = 0; l < NUM_LAYERS; l++) {
        const LayerData& layer = layers[l];
        if(!layer.present) {
            continue;
        }
        // draw the layer on tiles that belong to it, and under the edges of higher layers next to it
        bool drawLayer = inLayer(&tile, l);
        if(!drawLayer && topLayer(&tile) > l) {
            for(int dy = -1; dy <= 1 && !drawLayer; dy++) {
                for(int dx = -1; dx <= 1 && !drawLayer; dx++) {
                    const Tile* pN = neighbor(dx, dy);
                    drawLayer = (pN != nullptr) && ((dx != 0) || (dy != 0)) && inLayer(pN, l);
                }
            }
        }
        if(!drawLayer) {
            continue;
        }

        int lod = 0;
        while(lod + 1 < layer.numLods && layer.lodTileSize[lod + 1] >= physicalTile) {
            lod++;
        }
        const int ts = layer.lodTileSize[lod];
        const SDL_Rect colorSrc = { tx * ts, ty * ts, ts, ts };

        if(l == Layer_Sand || !layer.hasMasks) {
            sdl3::renderTexture(renderer, layer.colorTex[lod].get(), &colorSrc, &dest);
            continue;
        }

        const bool up = sameFor(nUp, l);
        const bool right = sameFor(nRight, l);
        const bool down = sameFor(nDown, l);
        const bool left = sameFor(nLeft, l);
        const int maskIndex = (up ? 1 : 0) | (right ? 2 : 0) | (down ? 4 : 0) | (left ? 8 : 0);
        const SDL_Rect maskSrc = { (maskIndex % 4) * ts, (maskIndex / 4) * ts, ts, ts };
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
        auto multiplyCorners = [&]() {
            static const int cellX[4] = { 0, 1, 0, 1 };   // atlas in index order: top row 0 1, bottom row 2 3
            static const int cellY[4] = { 0, 0, 1, 1 };
            for(int c = 0; c < 4; c++) {
                if(cornerNeeded[c]) {
                    const SDL_Rect cornerSrc = { cellX[c] * ts, cellY[c] * ts, ts, ts };
                    sdl3::renderTexture(renderer, layer.cornerTex[lod].get(), &cornerSrc, &dest);
                }
            }
        };

        if(layer.hasShade) {
            // drop shadow: below *= 1 - max(shade * corner, cornerShade) (black drawn with the shadow as alpha)
            sdl3::renderTexture(renderer, layer.shadeTex[variant][lod].get(), &maskSrc, &dest);
            multiplyCorners();
            if(layer.hasCornerShade) {
                static const int cellX[4] = { 0, 1, 0, 1 };   // atlas in index order: top row 0 1, bottom row 2 3
                static const int cellY[4] = { 0, 0, 1, 1 };
                for(int c = 0; c < 4; c++) {
                    if(cornerNeeded[c]) {
                        const SDL_Rect cornerSrc = { cellX[c] * ts, cellY[c] * ts, ts, ts };
                        sdl3::renderTexture(renderer, layer.cornerShadeTex[lod].get(), &cornerSrc, &dest);
                    }
                }
            }
            SDL_SetTextureColorMod(layer.colorTex[lod].get(), 0, 0, 0);
            sdl3::renderTexture(renderer, layer.colorTex[lod].get(), &colorSrc, &dest);
            SDL_SetTextureColorMod(layer.colorTex[lod].get(), 255, 255, 255);
        }

        // below * (1 - mask * corner) + color * mask * corner
        sdl3::renderTexture(renderer, layer.maskTex[variant][lod].get(), &maskSrc, &dest);
        multiplyCorners();

        sdl3::renderTexture(renderer, layer.colorTex[lod].get(), &colorSrc, &dest);
        pAlphaRestore = &layer;
        alphaRestoreLod = lod;
    }

    // the screen texture must stay opaque (it is copied to the window and read by effects):
    // write alpha = 1 again with mask cell 15 (no edge on any side = fully opaque)
    if(pAlphaRestore != nullptr) {
        const int ts = pAlphaRestore->lodTileSize[alphaRestoreLod];
        const SDL_Rect fullSrc = { 3 * ts, 3 * ts, ts, ts };
        sdl3::renderTexture(renderer, pAlphaRestore->maskTex[0][alphaRestoreLod].get(), &fullSrc, &dest);
    }

    return true;
}
