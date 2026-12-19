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

HDImage decodePNG(const std::vector<uint8_t>& fileData) {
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
    free(out);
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
    // 80 px per tile keeps about 1.7x the size the largest zoom level (48 px per tile) shows;
    // displayScale = physical pixels per logical pixel (2-4 on 4K/Retina)
    return std::max(16, static_cast<int>(std::lround(info.worldScale * 80.0f * std::max(1.0f, displayScale))));
}

std::vector<LitSurface>* HDSprite::pRecordedSurfaces = nullptr;

HDSprite::HDSprite(const HDSpriteInfo& info, const HDImage& color, const HDImage& mask, int maxFrame, const HDImage& accent, const HDImage& emissive,
                   const HDImage& normal)
 : info(info) {

    if(info.directions <= 0 || info.frames <= 0 || info.frameSize <= 0 || info.columns <= 0) {
        throw std::runtime_error("HDSprite: invalid sprite.ini values");
    }
    const int cells = info.directions * info.frames;
    const int rows = (cells + info.columns - 1) / info.columns;
    if(color.width < info.columns * info.frameSize || color.height < rows * info.frameSize) {
        throw std::runtime_error("HDSprite: color atlas is smaller than Directions/Columns/FrameSize say");
    }

    hasPaint = !mask.empty();
    hasAccent = !accent.empty();
    hasGlow = !emissive.empty();
    if(hasGlow && (emissive.width != color.width || emissive.height != color.height)) {
        throw std::runtime_error("HDSprite: the emissive atlas must have the same size as color.png");
    }

    hasNormals = !normal.empty();
    if(hasNormals && (normal.width != color.width || normal.height != color.height)) {
        throw std::runtime_error("HDSprite: the normal atlas must have the same size as color.png");
    }

    HDImage c = color;
    HDImage p = hasPaint ? HDSpriteUtil::buildPaintImage(color, mask) : HDImage{};
    HDImage a = hasAccent ? HDSpriteUtil::buildPaintImage(color, accent) : HDImage{};
    HDImage e = hasGlow ? emissive : HDImage{};
    HDImage n = hasNormals ? normal : HDImage{};
    for(size_t i = 3; i < n.pixels.size(); i += 4) {
        n.pixels[i] = color.pixels[i];      // the opacity of the sprite
    }
    int frame = info.frameSize;

    // drop resolution we never show (the largest zoom level shows a tank at about 80 px)
    while(frame > maxFrame && frame % 2 == 0) {
        c = HDSpriteUtil::downscaleHalf(c);
        if(hasPaint) { p = HDSpriteUtil::downscaleHalf(p); }
        if(hasAccent) { a = HDSpriteUtil::downscaleHalf(a); }
        if(hasGlow) { e = HDSpriteUtil::downscaleHalf(e); }
        if(hasNormals) { n = HDSpriteUtil::downscaleHalf(n); }
        frame /= 2;
    }

    numLods = 0;
    while(numLods < NUM_LODS) {
        lodFrameSize[numLods] = frame;
        colorImg[numLods] = c;
        if(hasPaint) { paintImg[numLods] = p; }
        if(hasAccent) { accentImg[numLods] = a; }
        if(hasGlow) { emissiveImg[numLods] = e; }
        if(hasNormals) { normalImg[numLods] = n; }
        numLods++;

        if(frame < 32 || frame % 2 != 0) {
            break;
        }
        c = HDSpriteUtil::downscaleHalf(c);
        if(hasPaint) { p = HDSpriteUtil::downscaleHalf(p); }
        if(hasAccent) { a = HDSpriteUtil::downscaleHalf(a); }
        if(hasGlow) { e = HDSpriteUtil::downscaleHalf(e); }
        if(hasNormals) { n = HDSpriteUtil::downscaleHalf(n); }
        frame /= 2;
    }
}

static sdl2::texture_ptr createTextureFromImage(SDL_Renderer* renderer, const HDImage& img) {
    sdl2::texture_ptr tex{ SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, img.width, img.height) };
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
    for(int i = 0; i < numLods; i++) {
        colorTex[i] = createTextureFromImage(renderer, colorImg[i]);
        if(hasPaint) {
            paintTex[i] = createTextureFromImage(renderer, paintImg[i]);
        }
        // the pixels live on the GPU now: free the CPU copies
        colorImg[i] = HDImage{};
        paintImg[i] = HDImage{};
        if(hasAccent) {
            accentTex[i] = createTextureFromImage(renderer, accentImg[i]);
        }
        accentImg[i] = HDImage{};
        if(hasGlow) {
            emissiveTex[i] = createTextureFromImage(renderer, emissiveImg[i]);
            SDL_SetTextureBlendMode(emissiveTex[i].get(), SDL_BLENDMODE_ADD);
        }
        emissiveImg[i] = HDImage{};
        if(hasNormals) {
            normalTex[i] = createTextureFromImage(renderer, normalImg[i]);
        }
        normalImg[i] = HDImage{};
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

    const int frameSize = lodFrameSize[lod];
    const int dir = HDSpriteUtil::directionForAngle(angle8, info.directions);
    const int cell = (((frame % info.frames) + info.frames) % info.frames) * info.directions + dir;
    const SDL_Rect src = { (cell % info.columns) * frameSize, (cell / info.columns) * frameSize, frameSize, frameSize };
    const SDL_FRect dest = { screenX - info.anchorX * size, screenY - info.anchorY * size, size, size };
    return { lod, src, dest, scaleX, scaleY };
}

void HDSprite::drawShadow(SDL_Renderer* renderer, float angle8, int screenX, int screenY, int tilePixels, int frame, float alpha) const {
    if(!texturesCreated) {
        createTextures(renderer);
    }

    const Placement p = place(renderer, angle8, screenX, screenY, tilePixels, frame);
    SDL_Texture* pTexture = colorTex[p.lod].get();
    SDL_SetTextureColorMod(pTexture, 0, 0, 0);
    SDL_SetTextureAlphaModFloat(pTexture, alpha);
    sdl3::renderTexture(renderer, pTexture, &p.src, &p.dest);
    SDL_SetTextureColorMod(pTexture, 255, 255, 255);
}

void HDSprite::draw(SDL_Renderer* renderer, float angle8, int screenX, int screenY, int tilePixels, int house, int frame,
                    float alpha, float emissiveStrength) const {
    if(!texturesCreated) {
        createTextures(renderer);
    }

    const auto [lod, src, dest, scaleX, scaleY] = place(renderer, angle8, screenX, screenY, tilePixels, frame);

    if(pRecordedSurfaces != nullptr) {
        pRecordedSurfaces->push_back({ hasNormals ? normalTex[lod].get() : colorTex[lod].get(), hasNormals,
                                       { static_cast<float>(src.x), static_cast<float>(src.y), static_cast<float>(src.w), static_cast<float>(src.h) },
                                       { dest.x * scaleX, dest.y * scaleY, dest.w * scaleX, dest.h * scaleY }, alpha });
    }

    SDL_SetTextureAlphaModFloat(colorTex[lod].get(), alpha);
    sdl3::renderTexture(renderer, colorTex[lod].get(), &src, &dest);

    if(hasPaint && house >= 0 && house < static_cast<int>(HDSpriteUtil::houseColors.size())) {
        const SDL_Color& hc = HDSpriteUtil::houseColors[house];
        SDL_SetTextureColorMod(paintTex[lod].get(), hc.r, hc.g, hc.b);
        SDL_SetTextureAlphaModFloat(paintTex[lod].get(), alpha);
        sdl3::renderTexture(renderer, paintTex[lod].get(), &src, &dest);
    }

    if(hasAccent && house >= 0 && house < static_cast<int>(HDSpriteUtil::accentColors.size())) {
        const SDL_Color& ac = HDSpriteUtil::accentColors[house];
        SDL_SetTextureColorMod(accentTex[lod].get(), ac.r, ac.g, ac.b);
        SDL_SetTextureAlphaModFloat(accentTex[lod].get(), alpha);
        sdl3::renderTexture(renderer, accentTex[lod].get(), &src, &dest);
    }

    if(hasGlow && (emissiveStrength > 0.0f)) {
        SDL_SetTextureAlphaModFloat(emissiveTex[lod].get(), alpha * emissiveStrength);
        sdl3::renderTexture(renderer, emissiveTex[lod].get(), &src, &dest);
    }
}
