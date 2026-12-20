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
#include <FileClasses/HDSprite.h>
#include <misc/MemoryLog.h>

#include <structures/Wall.h>

#include <FileClasses/lodepng.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <stdexcept>
#include <sstream>

namespace HDSpriteUtil {

// Harkonnen, Atreides, Ordos, Fremen, Sardaukar, Mercenary (see HOUSETYPE)
const std::array<SDL_Color, 6> houseColors = { {
    { 190,  30,  25, 255 },
    {  40,  80, 200, 255 },
    {  40, 150,  60, 255 },
    { 212, 170,  90, 255 },   // Fremen: sand, same as the palette ramp (initHouseRampColors)
    { 130,  50, 160, 255 },
    {  20, 190, 200, 255 },   // Mercenaries: turquoise (Christian, 2026-12-19; gold was too close to the Fremen sand, orange to Harkonnen)
} };

// Fremen: "Ibad blue" markings on the sand paint (design pipeline preview: 25,105,255)
const std::array<SDL_Color, 6> accentColors = { {
    houseColors[0], houseColors[1], houseColors[2],
    {  25, 105, 255, 255 },
    houseColors[4], houseColors[5],
} };

HDImage decodePNG(const ByteBuffer& fileData) {
    HDImage img;
    unsigned char* out = nullptr;
    unsigned int w = 0;
    unsigned int h = 0;
    unsigned int error = lodepng_decode32(&out, &w, &h, fileData.data(), fileData.size());
    if(error != 0) {
        throw std::runtime_error(std::string("HDSprite: PNG decoding failed: ") + lodepng_error_text(error));
    }
    img.width = static_cast<int>(w);
    img.height = static_cast<int>(h);
    img.pixels.assign(out, out + static_cast<size_t>(w) * h * 4);
    LargeMemory::release(out);      // allocated by lodepng
    return img;
}

HDImage buildPaintImage(const HDImage& color, const HDImage& mask) {
    if(color.width != mask.width || color.height != mask.height) {
        throw std::runtime_error("HDSprite: color and mask atlas differ in size");
    }

    HDImage paint;
    paint.width = color.width;
    paint.height = color.height;
    paint.pixels.resize(color.pixels.size());

    const size_t numPixels = static_cast<size_t>(color.width) * color.height;
    for(size_t i = 0; i < numPixels; i++) {
        const uint8_t* c = &color.pixels[i*4];
        const uint8_t* m = &mask.pixels[i*4];
        uint8_t* p = &paint.pixels[i*4];

        // compose.py: m = mask.R * (mask.A > 0.01); lum = mean(R,G,B)
        const float weight = (m[3] > 2) ? m[0] / 255.0f : 0.0f;
        const float lum = (c[0] + c[1] + c[2]) / (3.0f * 255.0f);
        const auto v = static_cast<uint8_t>(std::lround(std::min(1.0f, lum * PaintGain) * 255.0f));

        p[0] = p[1] = p[2] = v;
        p[3] = static_cast<uint8_t>(std::lround(weight * c[3]));
    }
    return paint;
}

HDImage downscaleHalf(const HDImage& src) {
    HDImage dst;
    dst.width = src.width / 2;
    dst.height = src.height / 2;
    dst.pixels.resize(static_cast<size_t>(dst.width) * dst.height * 4);

    for(int y = 0; y < dst.height; y++) {
        for(int x = 0; x < dst.width; x++) {
            float rgb[3] = { 0.0f, 0.0f, 0.0f };
            float alphaSum = 0.0f;
            for(int dy = 0; dy < 2; dy++) {
                for(int dx = 0; dx < 2; dx++) {
                    const uint8_t* s = &src.pixels[(static_cast<size_t>(2*y+dy) * src.width + (2*x+dx)) * 4];
                    const float a = s[3];
                    rgb[0] += s[0] * a;
                    rgb[1] += s[1] * a;
                    rgb[2] += s[2] * a;
                    alphaSum += a;
                }
            }
            uint8_t* d = &dst.pixels[(static_cast<size_t>(y) * dst.width + x) * 4];
            if(alphaSum > 0.0f) {
                for(int k = 0; k < 3; k++) {
                    d[k] = static_cast<uint8_t>(std::lround(rgb[k] / alphaSum));
                }
            } else {
                d[0] = d[1] = d[2] = 0;
            }
            d[3] = static_cast<uint8_t>(std::lround(alphaSum / 4.0f));
        }
    }
    return dst;
}

HDImage resizeFrames(const HDImage& src, int columns, int rows, int frameSize, int newSize) {
    HDImage dst;
    dst.width = columns * newSize;
    dst.height = rows * newSize;
    dst.pixels.assign(static_cast<size_t>(dst.width) * dst.height * 4, 0);

    // the pixels of the old frame that are covered by each new pixel, and how much of them
    struct Span { int first; int count; float weights[4]; };
    const float ratio = static_cast<float>(frameSize) / newSize;
    std::vector<Span> spans(newSize);
    for(int i = 0; i < newSize; i++) {
        const float from = i * ratio;
        const float to = std::min(static_cast<float>(frameSize), (i + 1) * ratio);
        Span& span = spans[i];
        span.first = std::min(frameSize - 1, static_cast<int>(from));
        span.count = std::clamp(static_cast<int>(std::ceil(to - 0.0001f)) - span.first, 1, 4);
        for(int k = 0; k < span.count; k++) {
            span.weights[k] = (std::min(to, span.first + k + 1.0f) - std::max(from, static_cast<float>(span.first + k))) / ratio;
        }
    }

    for(int y = 0; y < dst.height; y++) {
        const Span& spanY = spans[y % newSize];
        const int originY = (y / newSize) * frameSize + spanY.first;
        uint8_t* d = &dst.pixels[static_cast<size_t>(y) * dst.width * 4];
        for(int x = 0; x < dst.width; x++, d += 4) {
            const Span& spanX = spans[x % newSize];
            const int originX = (x / newSize) * frameSize + spanX.first;
            float sum[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
            for(int ky = 0; ky < spanY.count; ky++) {
                const uint8_t* s = &src.pixels[(static_cast<size_t>(originY + ky) * src.width + originX) * 4];
                for(int kx = 0; kx < spanX.count; kx++, s += 4) {
                    if(s[3] != 0) {
                        const float a = s[3] * spanY.weights[ky] * spanX.weights[kx];
                        sum[0] += s[0] * a;
                        sum[1] += s[1] * a;
                        sum[2] += s[2] * a;
                        sum[3] += a;
                    }
                }
            }
            if(sum[3] > 0.0f) {
                for(int k = 0; k < 3; k++) {
                    d[k] = static_cast<uint8_t>(std::min(255L, std::lround(sum[k] / sum[3])));
                }
                d[3] = static_cast<uint8_t>(std::min(255L, std::lround(sum[3])));
            }
        }
    }
    return dst;
}

std::vector<int> parseClassicFrames(const std::string& list, int frames) {
    std::vector<int> result;
    std::istringstream stream(list);
    std::string entry;
    while(std::getline(stream, entry, ',')) {
        std::istringstream number(entry);
        int frame = -1;
        if(!(number >> frame) || (frame < 0) || (frame >= frames)) {
            throw std::runtime_error("HDSprite: invalid entry in ClassicFrames: " + entry);
        }
        result.push_back(frame);
    }
    return result;
}

int structureFrame(const HDSpriteInfo& info, int classicFrame) {
    const int index = std::max(0, classicFrame - 2);
    if(info.classicFrames.empty()) {
        return index % std::max(1, info.frames);
    }
    return info.classicFrames[std::min(static_cast<size_t>(index), info.classicFrames.size() - 1)];
}

int directionForAngle(float angle8, int directions) {
    const int dir = static_cast<int>(std::lround(angle8 * directions / 8.0f));
    return ((dir % directions) + directions) % directions;
}

int wallFrame(int classicFrame) {
    // last classic frame of each group with broken ends, see Wall::fixWall()
    struct Group { int last; int shape; };
    static constexpr Group groups[] = { { 16, Wall::Wall_LeftRight }, { 19, Wall::Wall_UpDown }, { 22, Wall::Wall_UpRight },
                                        { 25, Wall::Wall_DownRight }, { 28, Wall::Wall_DownLeft }, { 31, Wall::Wall_UpLeft },
                                        { 38, Wall::Wall_UpDownRight }, { 45, Wall::Wall_DownLeftRight }, { 52, Wall::Wall_UpDownLeft },
                                        { 59, Wall::Wall_UpLeftRight } };
    if(classicFrame <= Wall::Wall_Full) {
        return std::max(classicFrame, static_cast<int>(Wall::Wall_Standalone)) - Wall::Wall_Standalone;
    }
    for(const Group& group : groups) {
        if(classicFrame <= group.last) {
            return group.shape - Wall::Wall_Standalone;
        }
    }
    return Wall::Wall_Full - Wall::Wall_Standalone;
}

SDL_FPoint cannonOffset(const HDSpriteInfo& info, float angle8) {
    HDSpriteInfo cannon;
    cannon.directions = info.directions;
    cannon.muzzleForward = info.cannonForward;
    cannon.muzzleHeight = info.cannonHeight;
    return muzzleOffset(cannon, angle8, 0);
}

SDL_FPoint muzzleOffset(const HDSpriteInfo& info, float angle8, int barrel) {
    constexpr float CAMERA_TILT = 0.9f;     // the sprites are rendered slightly from the front: depth looks shorter
    const float a = static_cast<float>(directionForAngle(angle8, info.directions)) * 6.2831853f / static_cast<float>(info.directions);
    const float side = info.muzzleSpread * static_cast<float>(barrel);
    return { info.muzzleForward * std::cos(a) + side * std::sin(a),
             (side * std::cos(a) - info.muzzleForward * std::sin(a)) * CAMERA_TILT - info.muzzleHeight };
}

} // namespace HDSpriteUtil


int HDSpriteUtil::maxFrameForScreen(const HDSpriteInfo& info, float displayScale) {
    // 56 px per tile keeps about 1.2x the size the largest zoom level (48 px per tile) shows;
    // displayScale = physical pixels per logical pixel (2-4 on 4K/Retina). Divisible by 4 for the smaller levels
    return std::max(16, static_cast<int>(std::ceil(info.worldScale * 56.0f * std::max(1.0f, displayScale) / 4.0f)) * 4);
}

std::vector<LitSurface>* HDSprite::pRecordedSurfaces = nullptr;
bool HDSprite::bShadowsSeparate = false;
SDL_BlendMode HDSprite::shadowBlendMode = SDL_BLENDMODE_BLEND;
const HDShadowScene* HDSprite::pShadowScene = nullptr;
float HDSprite::shadedHeight = 0.0f;

HDSprite::HDSprite(const HDSpriteInfo& info, HDImage colorAtlas, HDImage maskAtlas, int maxFrame, HDImage accentAtlas, HDImage emissiveAtlas,
                   HDImage normalAtlas, HDShadowKind shadowKind)
 : info(info), shadowKind(shadowKind) {

    if(info.directions <= 0 || info.frames <= 0 || info.frameSize <= 0 || info.columns <= 0) {
        throw std::runtime_error("HDSprite: invalid sprite.ini values");
    }
    const int cells = info.directions * info.frames;
    const int rows = (cells + info.columns - 1) / info.columns;
    if(colorAtlas.width < info.columns * info.frameSize || colorAtlas.height < rows * info.frameSize) {
        throw std::runtime_error("HDSprite: color atlas is smaller than Directions/Columns/FrameSize say");
    }
    if(!emissiveAtlas.empty() && (emissiveAtlas.width != colorAtlas.width || emissiveAtlas.height != colorAtlas.height)) {
        throw std::runtime_error("HDSprite: the emissive atlas must have the same size as color.png");
    }
    if(!normalAtlas.empty() && (normalAtlas.width != colorAtlas.width || normalAtlas.height != colorAtlas.height)) {
        throw std::runtime_error("HDSprite: the normal atlas must have the same size as color.png");
    }
    if(!maskAtlas.empty()) {
        maskAtlas = HDSpriteUtil::buildPaintImage(colorAtlas, maskAtlas);
    }
    if(!accentAtlas.empty()) {
        accentAtlas = HDSpriteUtil::buildPaintImage(colorAtlas, accentAtlas);
    }
    // drop resolution we never show (the largest zoom level shows a tank at about 80 px)
    int firstFrame = info.frameSize;
    int halvings = 0;
    while(firstFrame >= 2 * maxFrame && firstFrame % 2 == 0) {
        firstFrame /= 2;
        halvings++;
    }
    firstFrame = std::min(firstFrame, maxFrame);
    numLods = 1;
    lodFrameSize[0] = firstFrame;
    while((numLods < NUM_LODS) && (lodFrameSize[numLods - 1] >= 32) && (lodFrameSize[numLods - 1] % 2 == 0)) {
        lodFrameSize[numLods] = lodFrameSize[numLods - 1] / 2;
        numLods++;
    }

    if(shadowKind != HDShadowKind::Painted) {
        buildShadow(colorAtlas, std::max(8, firstFrame / 2));
    }
    for(size_t i = 3; i < normalAtlas.pixels.size(); i += 4) {
        normalAtlas.pixels[i] = colorAtlas.pixels[i];       // the opacity of the sprite
    }

    // one picture after the other, so that the big ones are freed early
    const auto build = [&](Layer& layer, HDImage& atlas, bool bHalfSize, bool bAdditive = false) {
        layer.used = !atlas.empty();
        if(!layer.used) {
            return;
        }
        int frame = info.frameSize;
        const auto halve = [&]() {
            atlas = HDSpriteUtil::downscaleHalf(atlas);
            frame /= 2;
        };
        for(int i = 0; i < halvings; i++) {
            halve();
        }
        if(frame > firstFrame) {
            atlas = HDSpriteUtil::resizeFrames(atlas, info.columns, rows, frame, firstFrame);
            frame = firstFrame;
        }
        if(bHalfSize && (frame >= 32) && (frame % 2 == 0)) {
            halve();
        }
        for(int lod = 0; lod < numLods; lod++) {
            pack(layer, lod, atlas, frame, bAdditive);
            if((lod + 1 < numLods) && (frame > lodFrameSize[lod + 1]) && (frame % 2 == 0)) {
                halve();
            } else if((lod + 1 < numLods) && bHalfSize && (frame >= 32) && (frame % 2 == 0)) {
                halve();
            }
        }
        atlas = HDImage{};
    };
    build(color, colorAtlas, false);
    build(paint, maskAtlas, false);
    build(accent, accentAtlas, false);
    build(emissive, emissiveAtlas, info.softEmissive, true);
    build(normal, normalAtlas, true);       // the light is soft anyway
}

void HDSprite::buildShadow(HDImage& colorAtlas, int objectFrame) {
    const int cells = info.directions * info.frames;
    HDShadow::Result result = HDShadow::build(colorAtlas, info.columns, cells, info.frameSize, info.worldScale, objectFrame, shadowKind,
                                              (info.directions == 1));
    shadowFrameScale = result.frameScale;
    shadowGrids = std::move(result.grids);

    HDImage atlas;
    atlas.width = info.columns * result.frameSize;
    atlas.height = static_cast<int>(result.strength.size() / atlas.width);
    atlas.pixels.resize(result.strength.size() * 4);
    for(size_t i = 0; i < result.strength.size(); i++) {
        atlas.pixels[i*4 + 0] = HDShadow::COLOR.r;
        atlas.pixels[i*4 + 1] = HDShadow::COLOR.g;
        atlas.pixels[i*4 + 2] = HDShadow::COLOR.b;
        atlas.pixels[i*4 + 3] = result.strength[i];
    }
    int frame = result.frameSize;
    for(int lod = 0; lod < numLods; lod++) {
        pack(shadow, lod, atlas, frame, false);
        if((frame >= 32) && (frame % 2 == 0)) {
            atlas = HDSpriteUtil::downscaleHalf(atlas);
            frame /= 2;
        }
    }
    shadow.used = true;
}

void HDSprite::pack(Layer& layer, int lod, const HDImage& atlas, int frameSize, bool bAdditive) const {
    // most of a frame is transparent, above all in the masks: keep only the part that is needed
    constexpr int Invisible = 2;    // of 255; some masks have such a haze over the whole frame
    constexpr int Padding = 1;      // repeats the edge, otherwise the neighbor would shine through when scaled
    const int numCells = info.directions * info.frames;
    std::vector<Cell>& cells = layer.cells[lod];
    cells.assign(numCells, Cell{});

    int widest = 1;
    size_t area = 0;
    std::vector<int> order;
    for(int i = 0; i < numCells; i++) {
        const int originX = (i % info.columns) * frameSize;
        const int originY = (i / info.columns) * frameSize;
        int left = frameSize, top = frameSize, right = -1, bottom = -1;
        for(int y = 0; y < frameSize; y++) {
            const uint8_t* row = &atlas.pixels[(static_cast<size_t>(originY + y) * atlas.width + originX) * 4];
            for(int x = 0; x < frameSize; x++) {
                const uint8_t* pixel = row + x*4;
                if((pixel[3] > Invisible) && (!bAdditive || (std::max({ pixel[0], pixel[1], pixel[2] }) > Invisible))) {
                    left = std::min(left, x);
                    right = std::max(right, x);
                    top = std::min(top, y);
                    bottom = y;
                }
            }
        }
        Cell& cell = cells[i];
        cell.frameSize = frameSize;
        if(right < 0) {
            continue;
        }
        // one transparent pixel around it, so that the edge is as smooth as before
        cell.x = std::max(0, left - 1);
        cell.y = std::max(0, top - 1);
        cell.src.w = std::min(frameSize, right + 2) - cell.x;
        cell.src.h = std::min(frameSize, bottom + 2) - cell.y;
        widest = std::max(widest, cell.src.w + 2*Padding);
        area += static_cast<size_t>(cell.src.w + 2*Padding) * (cell.src.h + 2*Padding);
        order.push_back(i);
    }

    // rows of similar height
    std::stable_sort(order.begin(), order.end(), [&cells](int a, int b) { return cells[a].src.h > cells[b].src.h; });
    HDImage& image = layer.image;
    if(lod == 0) {
        // the smaller levels need a third more space
        image.width = std::max(widest, static_cast<int>(std::ceil(std::sqrt(static_cast<double>(area) * 1.33) * 1.02)));
    }
    int& x = layer.rowX;
    int& y = layer.rowY;
    int& rowHeight = layer.rowHeight;
    for(const int i : order) {
        Cell& cell = cells[i];
        if(x + cell.src.w + 2*Padding > image.width) {
            x = 0;
            y += rowHeight;
            rowHeight = 0;
        }
        cell.src.x = x + Padding;
        cell.src.y = y + Padding;
        x += cell.src.w + 2*Padding;
        rowHeight = std::max(rowHeight, cell.src.h + 2*Padding);
    }

    image.height = std::max(1, y + rowHeight);
    image.pixels.resize(static_cast<size_t>(image.width) * image.height * 4, 0);
    for(const int i : order) {
        const Cell& cell = cells[i];
        const int originX = (i % info.columns) * frameSize + cell.x;
        const int originY = (i / info.columns) * frameSize + cell.y;
        for(int row = -Padding; row < cell.src.h + Padding; row++) {
            const uint8_t* from = &atlas.pixels[(static_cast<size_t>(originY + std::clamp(row, 0, cell.src.h - 1)) * atlas.width + originX) * 4];
            uint8_t* to = &image.pixels[(static_cast<size_t>(cell.src.y + row) * image.width + cell.src.x) * 4];
            std::copy_n(from, cell.src.w * 4, to);
            std::copy_n(from, 4, to - 4);
            std::copy_n(from + (cell.src.w - 1) * 4, 4, to + cell.src.w * 4);
        }
    }
}

static sdl2::texture_ptr createTextureFromImage(SDL_Renderer* renderer, const HDImage& img, MemoryLog::Category category) {
    sdl2::texture_ptr tex{ MemoryLog::track(category, SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, img.width, img.height)) };
    if(tex == nullptr) {
        throw std::runtime_error(std::string("HDSprite: SDL_CreateTexture failed: ") + SDL_GetError());
    }
    SDL_UpdateTexture(tex.get(), nullptr, img.pixels.data(), img.width * 4);
    SDL_SetTextureBlendMode(tex.get(), SDL_BLENDMODE_BLEND);
#if SDL_VERSION_ATLEAST(2, 0, 12)
    SDL_SetTextureScaleMode(tex.get(), SDL_SCALEMODE_LINEAR);
#endif
    return tex;
}

void HDSprite::createTextures(SDL_Renderer* renderer) const {
    if(texturesCreated) {
        return;
    }
    using MemoryLog::Category;
    const std::pair<const Layer*, Category> layers[] = { { &color, Category::SpriteColor }, { &paint, Category::SpritePaint }, { &accent, Category::SpriteAccent },
                                                         { &emissive, Category::SpriteEmissive }, { &normal, Category::SpriteNormal },
                                                         { &shadow, Category::SpriteShadow } };
    for(const auto& [pLayer, category] : layers) {
        if(pLayer->used) {
            pLayer->texture = createTextureFromImage(renderer, pLayer->image, category);
            pLayer->image = HDImage{};          // the pixels live on the GPU now
            if(pLayer == &emissive) {
                SDL_SetTextureBlendMode(pLayer->texture.get(), SDL_BLENDMODE_ADD);
            }
        }
    }
    texturesCreated = true;
}

HDSprite::Placement HDSprite::place(SDL_Renderer* renderer, float angle8, int screenX, int screenY, int tilePixels, int frame) const {
    const float size = std::max(1.0f, info.worldScale * tilePixels);

    // the game may render at a higher resolution than its logical coordinates (4K, Retina):
    // pick the level by the size in physical pixels
    float scaleX = 1.0f;
    float scaleY = 1.0f;
    SDL_GetRenderScale(renderer, &scaleX, &scaleY);
    const float physicalSize = size * std::max(1.0f, std::max(scaleX, scaleY));

    // smallest level that is still at least as big as the frame on screen
    int lod = 0;
    while(lod + 1 < numLods && lodFrameSize[lod + 1] >= physicalSize) {
        lod++;
    }

    const int dir = HDSpriteUtil::directionForAngle(angle8, info.directions);
    const int cell = (((frame % info.frames) + info.frames) % info.frames) * info.directions + dir;
    const SDL_FRect dest = { screenX - info.anchorX * size, screenY - info.anchorY * size, size, size };
    return { lod, static_cast<size_t>(cell), dest, scaleX, scaleY };
}

SDL_FRect HDSprite::cellDest(const Cell& cell, const SDL_FRect& frameDest) {
    const float scale = frameDest.w / cell.frameSize;
    return { frameDest.x + cell.x * scale, frameDest.y + cell.y * scale, cell.src.w * scale, cell.src.h * scale };
}

void HDSprite::drawLayer(SDL_Renderer* renderer, const Layer& layer, const Placement& placement) {
    const Cell& cell = layer.cells[placement.lod][placement.cell];
    if(cell.src.w > 0) {
        const SDL_FRect dest = cellDest(cell, placement.dest);
        sdl3::renderTexture(renderer, layer.texture.get(), &cell.src, &dest);
    }
}

void HDSprite::drawShadow(SDL_Renderer* renderer, float angle8, int screenX, int screenY, int tilePixels, int frame, float alpha) const {
    if(!texturesCreated) {
        createTextures(renderer);
    }

    const Placement p = place(renderer, angle8, screenX, screenY, tilePixels, frame);
    if(!shadow.used) {
        return;
    }
    SDL_Texture* pTexture = shadow.texture.get();
    SDL_SetTextureBlendMode(pTexture, shadowBlendMode);
    SDL_SetTextureAlphaModFloat(pTexture, alpha);
    drawLayer(renderer, shadow, shadowPlacement(p));
}

HDSprite::Placement HDSprite::shadowPlacement(const Placement& placement) const {
    Placement result = placement;
    const float border = placement.dest.w * (shadowFrameScale - 1.0f) * 0.5f;
    result.dest = { placement.dest.x - border, placement.dest.y - border, placement.dest.w + 2*border, placement.dest.h + 2*border };
    return result;
}

void HDSprite::addToShadowScene(HDShadowScene& scene, int screenX, int screenY, int tilePixels, int frame) const {
    if(shadowGrids.empty()) {
        return;
    }
    const size_t cell = static_cast<size_t>(((frame % info.frames) + info.frames) % info.frames);
    const float size = std::max(1.0f, info.worldScale * tilePixels);
    const float border = size * (shadowFrameScale - 1.0f) * 0.5f;
    const SDL_FRect dest = { screenX - info.anchorX * size - border, screenY - info.anchorY * size - border, size + 2*border, size + 2*border };
    scene.add(&shadowGrids[cell], dest, screenX, screenY);
}

HDSprite::Shade HDSprite::getShade(const Placement& placement, int screenX, int screenY, int tilePixels) const {
    Shade shade;
    const Cell& cell = color.cells[placement.lod][placement.cell];
    if((pShadowScene == nullptr) || (cell.src.w <= 0)) {
        return shade;
    }
    // The shadow of a structure gets shorter with the height above the ground: there it is like the shadow further right
    const float shift = shadedHeight * tilePixels;
    shade.area = cellDest(cell, placement.dest);
    const SDL_FRect shifted = { shade.area.x + shift, shade.area.y, shade.area.w, shade.area.h };
    const HDShadowScene scene = pShadowScene->around(shifted, screenX, screenY);
    if(scene.empty()) {
        return shade;
    }

    constexpr float STEPS_PER_TILE = 6.0f;
    constexpr float DARKNESS[3] = { 0.80f, 0.79f, 0.74f };      // what remains is the light of the sky
    shade.columns = std::clamp(static_cast<int>(std::ceil(shade.area.w / tilePixels * STEPS_PER_TILE)), 1, Shade::MAX_STEPS);
    shade.rows = std::clamp(static_cast<int>(std::ceil(shade.area.h / tilePixels * STEPS_PER_TILE)), 1, Shade::MAX_STEPS);
    for(int row = 0; row <= shade.rows; row++) {
        for(int column = 0; column <= shade.columns; column++) {
            const float strength = scene.sample(shifted.x + shifted.w * column / shade.columns, shifted.y + shifted.h * row / shade.rows);
            shade.used = shade.used || (strength > 0.01f);
            shade.colors[static_cast<size_t>(row) * (shade.columns + 1) + column] =
                { 1.0f - DARKNESS[0] * strength, 1.0f - DARKNESS[1] * strength, 1.0f - DARKNESS[2] * strength, 1.0f };
        }
    }
    return shade;
}

void HDSprite::drawLayerShaded(SDL_Renderer* renderer, const Layer& layer, const Placement& placement, const Shade& shade, const SDL_Color& tint, float alpha) {
    const Cell& cell = layer.cells[placement.lod][placement.cell];
    if(cell.src.w <= 0) {
        return;
    }
    // the net belongs to the color layer; the other layers are smaller, but lie inside of it
    const SDL_FRect dest = cellDest(cell, placement.dest);
    SDL_Texture* pTexture = layer.texture.get();
    std::array<SDL_Vertex, (Shade::MAX_STEPS + 1) * (Shade::MAX_STEPS + 1)> vertices;
    std::array<int, Shade::MAX_STEPS * Shade::MAX_STEPS * 6> indices;
    const int stride = shade.columns + 1;
    for(int row = 0; row <= shade.rows; row++) {
        for(int column = 0; column <= shade.columns; column++) {
            const size_t i = static_cast<size_t>(row) * stride + column;
            const float x = std::clamp(shade.area.x + shade.area.w * column / shade.columns, dest.x, dest.x + dest.w);
            const float y = std::clamp(shade.area.y + shade.area.h * row / shade.rows, dest.y, dest.y + dest.h);
            SDL_Vertex& vertex = vertices[i];
            vertex.position = { x, y };
            vertex.tex_coord = { (cell.src.x + (x - dest.x) / dest.w * cell.src.w) / pTexture->w, (cell.src.y + (y - dest.y) / dest.h * cell.src.h) / pTexture->h };
            const SDL_FColor& light = shade.colors[i];
            vertex.color = { light.r * tint.r / 255.0f, light.g * tint.g / 255.0f, light.b * tint.b / 255.0f, alpha };
        }
    }
    int numIndices = 0;
    for(int row = 0; row < shade.rows; row++) {
        for(int column = 0; column < shade.columns; column++) {
            const int first = row * stride + column;
            for(const int offset : { 0, 1, stride + 1, 0, stride + 1, stride }) {
                indices[numIndices++] = first + offset;
            }
        }
    }
    SDL_RenderGeometry(renderer, pTexture, vertices.data(), (shade.rows + 1) * stride, indices.data(), numIndices);
}

void HDSprite::draw(SDL_Renderer* renderer, float angle8, int screenX, int screenY, int tilePixels, int house, int frame,
                    float alpha, float emissiveStrength) const {
    if(!texturesCreated) {
        createTextures(renderer);
    }

    const Placement placement = place(renderer, angle8, screenX, screenY, tilePixels, frame);

    if(pRecordedSurfaces != nullptr) {
        const Layer& layer = normal.used ? normal : color;
        const Cell& cell = layer.cells[placement.lod][placement.cell];
        if(cell.src.w > 0) {
            const SDL_FRect dest = cellDest(cell, placement.dest);
            pRecordedSurfaces->push_back({ layer.texture.get(), normal.used,
                                           { static_cast<float>(cell.src.x), static_cast<float>(cell.src.y), static_cast<float>(cell.src.w), static_cast<float>(cell.src.h) },
                                           { dest.x * placement.scaleX, dest.y * placement.scaleY, dest.w * placement.scaleX, dest.h * placement.scaleY }, alpha });
        }
    }

    if(shadow.used && (shadowKind == HDShadowKind::Cast) && !bShadowsSeparate) {
        SDL_SetTextureBlendMode(shadow.texture.get(), SDL_BLENDMODE_BLEND);
        SDL_SetTextureAlphaModFloat(shadow.texture.get(), alpha);
        drawLayer(renderer, shadow, shadowPlacement(placement));
    }

    const Shade shade = getShade(placement, screenX, screenY, tilePixels);
    const auto drawPart = [&](const Layer& layer, const SDL_Color& tint) {
        if(shade.used) {
            drawLayerShaded(renderer, layer, placement, shade, tint, alpha);
            return;
        }
        SDL_SetTextureColorMod(layer.texture.get(), tint.r, tint.g, tint.b);
        SDL_SetTextureAlphaModFloat(layer.texture.get(), alpha);
        drawLayer(renderer, layer, placement);
    };

    drawPart(color, SDL_Color{ 255, 255, 255, 255 });

    if(paint.used && house >= 0 && house < static_cast<int>(HDSpriteUtil::houseColors.size())) {
        drawPart(paint, HDSpriteUtil::houseColors[house]);
    }

    if(accent.used && house >= 0 && house < static_cast<int>(HDSpriteUtil::accentColors.size())) {
        drawPart(accent, HDSpriteUtil::accentColors[house]);
    }

    if(emissive.used && (emissiveStrength > 0.0f)) {
        SDL_SetTextureAlphaModFloat(emissive.texture.get(), alpha * emissiveStrength);
        drawLayer(renderer, emissive, placement);
    }
}
