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

#include <FileClasses/HDShadow.h>

#include <FileClasses/HDSprite.h>
#include <misc/MemoryLog.h>

#include <algorithm>
#include <cmath>

namespace {

constexpr float LENGTH = 2.2f;              // the shadows become longer than painted: the sun is lower
constexpr float SHORT_LENGTH = 1.4f;        // a soldier must not throw a longer shadow than a tank
constexpr float NEAR_SOFTNESS = 0.02f;     // in tiles, where the shadow touches the object
constexpr float FAR_SOFTNESS = 0.06f;       // in tiles, at the distance FAR
constexpr float FAR = 0.6f;
constexpr float FAR_FADING = 0.2f;          // part of the strength that is lost at the distance FAR
constexpr int GRID_PIXELS_PER_TILE = 10;

struct Plane {
    int size;
    std::vector<float> values;
    explicit Plane(int size) : size(size), values(static_cast<size_t>(size) * size, 0.0f) { }
    float& at(int x, int y) { return values[static_cast<size_t>(y) * size + x]; }
    float at(int x, int y) const { return values[static_cast<size_t>(y) * size + x]; }
};

/// three box filters in each direction, nearly a Gaussian filter
Plane blur(const Plane& source, float sigma) {
    const int radius = static_cast<int>(std::lround(sigma));
    Plane result = source;
    if(radius < 1) {
        return result;
    }
    const int size = source.size;
    std::vector<float> line(size);
    const auto filter = [&](float* first, int step) {
        for(int pass = 0; pass < 3; pass++) {
            for(int i = 0; i < size; i++) {
                line[i] = first[static_cast<size_t>(i) * step];
            }
            float sum = 0.0f;
            for(int i = 0; i < radius && i < size; i++) {
                sum += line[i];
            }
            for(int i = 0; i < size; i++) {
                sum += (i + radius < size) ? line[i + radius] : 0.0f;
                first[static_cast<size_t>(i) * step] = std::max(0.0f, sum) / (2*radius + 1);
                sum -= (i - radius >= 0) ? line[i - radius] : 0.0f;
            }
        }
    };
    for(int i = 0; i < size; i++) {
        filter(&result.values[static_cast<size_t>(i) * size], 1);
    }
    for(int i = 0; i < size; i++) {
        filter(&result.values[i], size);
    }
    return result;
}

/// Splits a frame into object and painted shadow. The shadow is black and never as opaque as the object.
/// \param solid, shade     opacity of the object and of the shadow, 0..1, in the resolution of color
void split(HDImage& color, int originX, int originY, int frameSize, std::vector<float>& solid, std::vector<float>& shade) {
    constexpr int BLACK = 25;
    constexpr int OPAQUE_ALPHA = 215;
    const auto pixel = [&](int x, int y) { return &color.pixels[(static_cast<size_t>(originY + y) * color.width + originX + x) * 4]; };

    const size_t count = static_cast<size_t>(frameSize) * frameSize;
    solid.assign(count, 0.0f);
    shade.assign(count, 0.0f);
    std::vector<uint8_t> isShadow(count, 0);
    for(int y = 0; y < frameSize; y++) {
        for(int x = 0; x < frameSize; x++) {
            const uint8_t* p = pixel(x, y);
            isShadow[static_cast<size_t>(y) * frameSize + x] = (p[3] > 0) && (p[3] < OPAQUE_ALPHA) && (std::max({ p[0], p[1], p[2] }) < BLACK);
        }
    }
    // the smooth edge of a dark part looks like a shadow, but there is a solid pixel on one side and nothing on the other
    std::vector<size_t> edges;
    for(int y = 0; y < frameSize; y++) {
        for(int x = 0; x < frameSize; x++) {
            const size_t i = static_cast<size_t>(y) * frameSize + x;
            if(!isShadow[i]) {
                continue;
            }
            bool bSolid = false;
            bool bNothing = false;
            for(int dy = -2; dy <= 2; dy++) {
                for(int dx = -2; dx <= 2; dx++) {
                    const int nx = x + dx;
                    const int ny = y + dy;
                    if((nx < 0) || (ny < 0) || (nx >= frameSize) || (ny >= frameSize)) {
                        continue;
                    }
                    const int alpha = pixel(nx, ny)[3];
                    bSolid = bSolid || ((std::max(std::abs(dx), std::abs(dy)) == 1) && (alpha >= OPAQUE_ALPHA));
                    bNothing = bNothing || (alpha < 8);
                }
            }
            if(bSolid && bNothing) {
                edges.push_back(i);
            }
        }
    }
    for(const size_t i : edges) {
        isShadow[i] = 0;
    }
    for(int y = 0; y < frameSize; y++) {
        for(int x = 0; x < frameSize; x++) {
            const size_t i = static_cast<size_t>(y) * frameSize + x;
            uint8_t* p = pixel(x, y);
            if(isShadow[i]) {
                shade[i] = p[3] / 255.0f;
                p[3] = 0;
            } else {
                solid[i] = p[3] / 255.0f;
            }
        }
    }
}

/// reduces a frame to newSize and puts it into the middle of a larger one
Plane shrink(const std::vector<float>& source, int frameSize, int newSize, int padding) {
    Plane result(newSize + 2*padding);
    const float ratio = static_cast<float>(frameSize) / newSize;
    for(int y = 0; y < newSize; y++) {
        const int top = static_cast<int>(y * ratio);
        const int bottom = std::clamp(static_cast<int>(std::ceil((y + 1) * ratio - 0.001f)), top + 1, frameSize);
        for(int x = 0; x < newSize; x++) {
            const int left = static_cast<int>(x * ratio);
            const int right = std::clamp(static_cast<int>(std::ceil((x + 1) * ratio - 0.001f)), left + 1, frameSize);
            float sum = 0.0f;
            for(int sy = top; sy < bottom; sy++) {
                for(int sx = left; sx < right; sx++) {
                    sum += source[static_cast<size_t>(sy) * frameSize + sx];
                }
            }
            result.at(padding + x, padding + y) = sum / ((bottom - top) * (right - left));
        }
    }
    return result;
}

/// The light comes from the left: what is dark in a row belongs to the object left of it. Its length is the height of
/// the object, so stretching it is the same as a lower sun.
Plane castFrame(const Plane& solid, const Plane& shade, float pixelsPerTile, float length) {
    const int size = solid.size;
    const int rim = static_cast<int>(std::ceil(3.0f * NEAR_SOFTNESS * pixelsPerTile)) + 2;
    Plane stretched(size);
    Plane distance(size);
    for(int y = 0; y < size; y++) {
        const auto isSolid = [&](int x) { return solid.at(x, y) >= 0.5f; };
        // the pixel at the edge is partly object, partly shadow
        const auto strength = [&](int x) { return std::min(1.0f, shade.at(x, y) / std::max(0.25f, 1.0f - solid.at(x, y))); };
        for(int first = 0; first < size; ) {
            if(isSolid(first)) {
                first++;
                continue;
            }
            int last = first;       // behind the gap
            while((last < size) && !isSolid(last)) {
                last++;
            }
            constexpr float NO_SHADOW = 0.08f;
            if((first == 0) || (std::max(strength(first), strength(std::min(first + 1, last - 1))) < NO_SHADOW)) {
                // it comes from something in another row, e.g. a chimney behind a roof
                for(int x = first; x < last; x++) {
                    stretched.at(x, y) = std::max(stretched.at(x, y), strength(x));
                }
            } else {
                for(int x = first; x < last; x++) {
                    const float from = first + (x - first) / length;
                    const int i = std::min(last - 1, static_cast<int>(from));
                    const int j = std::min(last - 1, i + 1);
                    const float value = strength(i) + (strength(j) - strength(i)) * (from - i);
                    stretched.at(x, y) = std::max(stretched.at(x, y), value);
                    distance.at(x, y) = std::min(1.0f, (x - first) / pixelsPerTile / FAR);
                }
                // goes on below the object, otherwise softening would leave a bright line along the edge
                for(int x = std::max(0, first - rim); x < first; x++) {
                    stretched.at(x, y) = std::max(stretched.at(x, y), strength(first));
                }
            }
            first = last;
        }
    }

    const Plane sharp = blur(stretched, NEAR_SOFTNESS * pixelsPerTile);
    const Plane soft = blur(stretched, FAR_SOFTNESS * pixelsPerTile);
    const Plane smoothDistance = blur(distance, NEAR_SOFTNESS * pixelsPerTile);
    Plane result(size);
    for(int y = 0; y < size; y++) {
        for(int x = 0; x < size; x++) {
            const float t = std::min(1.0f, smoothDistance.at(x, y));
            const float end = std::clamp((size - 1 - x) / (0.1f * size), 0.0f, 1.0f);       // never cut off by the frame
            result.at(x, y) = (sharp.at(x, y) + (soft.at(x, y) - sharp.at(x, y)) * t) * (1.0f - FAR_FADING * t) * end;
        }
    }
    return result;
}

HDShadowGrid makeGrid(const Plane& shadow, const Plane& solid, float pixelsPerTile) {
    HDShadowGrid grid;
    grid.tiles = shadow.size / pixelsPerTile;
    grid.size = std::max(2, static_cast<int>(std::ceil(grid.tiles * GRID_PIXELS_PER_TILE)));
    grid.strength.resize(static_cast<size_t>(grid.size) * grid.size);
    const float ratio = static_cast<float>(shadow.size) / grid.size;
    for(int y = 0; y < grid.size; y++) {
        for(int x = 0; x < grid.size; x++) {
            float sum = 0.0f;
            int count = 0;
            for(int sy = static_cast<int>(y * ratio); sy < std::min(shadow.size, static_cast<int>(std::ceil((y + 1) * ratio))); sy++) {
                for(int sx = static_cast<int>(x * ratio); sx < std::min(shadow.size, static_cast<int>(std::ceil((x + 1) * ratio))); sx++) {
                    sum += shadow.at(sx, sy) * (1.0f - solid.at(sx, sy));       // nothing on the object itself
                    count++;
                }
            }
            grid.strength[static_cast<size_t>(y) * grid.size + x] = static_cast<uint8_t>(std::lround(255.0f * std::min(1.0f, sum / std::max(1, count))));
        }
    }
    return grid;
}

} // namespace

float HDShadowGrid::sample(float u, float v) const {
    const float x = u * size - 0.5f;
    const float y = v * size - 0.5f;
    if(!(x > 0.0f) || !(y > 0.0f) || (x >= size - 1) || (y >= size - 1)) {
        return 0.0f;        // the edge of a frame is empty
    }
    const int x0 = static_cast<int>(x);
    const int y0 = static_cast<int>(y);
    const float fx = x - x0;
    const float fy = y - y0;
    const uint8_t* p = &strength[static_cast<size_t>(y0) * size + x0];
    const float top = p[0] + (p[1] - p[0]) * fx;
    const float bottom = p[size] + (p[size + 1] - p[size]) * fx;
    return (top + (bottom - top) * fy) / 255.0f;
}

HDShadow::Result HDShadow::build(HDImage& color, int columns, int cells, int frameSize, float worldScale, int newSize, HDShadowKind kind, bool bGrids) {
    const int padding = static_cast<int>(std::ceil(newSize * (FRAME_SCALE - 1.0f) * 0.5f));
    const int rows = (cells + columns - 1) / columns;
    const float pixelsPerTile = newSize / worldScale;

    Result result;
    result.frameSize = newSize + 2*padding;
    result.frameScale = static_cast<float>(result.frameSize) / newSize;
    const size_t width = static_cast<size_t>(columns) * result.frameSize;
    result.strength.assign(width * rows * result.frameSize, 0);

    std::vector<float> solid;
    std::vector<float> shade;
    for(int cell = 0; cell < cells; cell++) {
        const int originX = (cell % columns) * frameSize;
        const int originY = (cell / columns) * frameSize;
        Plane shadow(1);
        if(kind != HDShadowKind::Silhouette) {
            split(color, originX, originY, frameSize, solid, shade);
            const Plane smallSolid = shrink(solid, frameSize, newSize, padding);
            shadow = castFrame(smallSolid, shrink(shade, frameSize, newSize, padding), pixelsPerTile,
                               (kind == HDShadowKind::CastShort) ? SHORT_LENGTH : LENGTH);
            if(bGrids) {
                result.grids.push_back(makeGrid(shadow, smallSolid, pixelsPerTile));
            }
        } else {
            solid.resize(static_cast<size_t>(frameSize) * frameSize);
            for(int y = 0; y < frameSize; y++) {
                for(int x = 0; x < frameSize; x++) {
                    solid[static_cast<size_t>(y) * frameSize + x] = color.pixels[(static_cast<size_t>(originY + y) * color.width + originX + x) * 4 + 3] / 255.0f;
                }
            }
            // an aircraft (big) is far above the ground, a gun just above its vehicle
            shadow = blur(shrink(solid, frameSize, newSize, padding), ((worldScale > 2.1f) ? 0.07f : 0.035f) * pixelsPerTile);
        }
        for(int y = 0; y < result.frameSize; y++) {
            uint8_t* to = &result.strength[((cell / columns) * static_cast<size_t>(result.frameSize) + y) * width
                                           + (cell % columns) * static_cast<size_t>(result.frameSize)];
            for(int x = 0; x < result.frameSize; x++) {
                to[x] = static_cast<uint8_t>(std::lround(255.0f * std::min(1.0f, shadow.at(x, y))));
            }
        }
    }
    return result;
}

HDShadowScene HDShadowScene::around(const SDL_FRect& rect, int pivotX) const {
    HDShadowScene result;
    for(const Caster& caster : casters) {
        if((caster.x < pivotX) && SDL_HasRectIntersectionFloat(&rect, &caster.dest)) {
            result.casters.push_back(caster);
        }
    }
    return result;
}

float HDShadowScene::sample(float x, float y) const {
    float strength = 0.0f;
    for(const Caster& caster : casters) {
        strength = std::max(strength, caster.pGrid->sample((x - caster.dest.x) / caster.dest.w, (y - caster.dest.y) / caster.dest.h));
    }
    return strength;
}

SDL_BlendMode ShadowPass::blendMode() {
    // color untouched, alpha = max(old, new)
    return SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_ZERO, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD,
                                      SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_MAXIMUM);
}

bool ShadowPass::begin(SDL_Renderer* newRenderer, SDL_Texture* newScene, LightQuality quality) {
    if((quality <= LightQuality::Low) || (newScene == nullptr) || (SDL_GetRenderTarget(newRenderer) != newScene) || (failedWidth == newScene->w)) {
        return false;
    }
    const int divisor = (quality == LightQuality::High) ? 2 : 4;
    const int width = std::max(1, newScene->w / divisor);
    const int height = std::max(1, newScene->h / divisor);
    if((newRenderer != renderer) || (map == nullptr) || (map->w != width) || (map->h != height)) {
        destroy();
        renderer = newRenderer;
        map = MemoryLog::track(MemoryLog::Category::Screen, SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, width, height));
        if((map == nullptr) || !SDL_SetTextureBlendMode(map, blendMode())) {        // only to see whether the renderer can do it
            SDL_Log("Shadows: no picture for all shadows together, they are drawn one by one (%s)", SDL_GetError());
            destroy();
            failedWidth = newScene->w;
            return false;
        }
        SDL_SetTextureBlendMode(map, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(map, SDL_SCALEMODE_LINEAR);
    }

    scene = newScene;
    SDL_GetRenderScale(renderer, &scaleX, &scaleY);
    Uint8 r, g, b, a;
    SDL_GetRenderDrawColor(renderer, &r, &g, &b, &a);
    SDL_SetRenderTarget(renderer, map);
    SDL_SetRenderScale(renderer, 1.0f, 1.0f);
    SDL_SetRenderDrawColor(renderer, HDShadow::COLOR.r, HDShadow::COLOR.g, HDShadow::COLOR.b, 0);
    SDL_RenderClear(renderer);
    SDL_SetRenderDrawColor(renderer, r, g, b, a);
    SDL_SetRenderScale(renderer, scaleX * map->w / scene->w, scaleY * map->h / scene->h);
    return true;
}

void ShadowPass::end() {
    SDL_SetRenderTarget(renderer, scene);
    SDL_SetRenderScale(renderer, 1.0f, 1.0f);
    SDL_RenderTexture(renderer, map, nullptr, nullptr);
    SDL_SetRenderScale(renderer, scaleX, scaleY);
}

void ShadowPass::destroy() {
    if(map != nullptr) {
        SDL_DestroyTexture(map);
        map = nullptr;
    }
    renderer = nullptr;
    failedWidth = 0;
}
