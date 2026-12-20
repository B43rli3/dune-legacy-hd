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

#include <PostPass.h>

#include <shaders/post_blur.frag.h>
#include <misc/MemoryLog.h>
#include <shaders/post_bright.frag.h>
#include <shaders/post_grade.frag.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace {
    // same layouts as the cbuffers
    struct BrightUniforms {
        float tap[2];
        float threshold;
        float unused;
    };
    struct BlurUniforms {
        float pixelStep[2];
        float unused[2];
    };
    struct GradeUniforms {
        float tint[3];
        float glowStrength;
        float center[2];
        float perHalfSize[2];
        float saturation;
        float contrast;
        float vignette;
        float unused;
        float firstTile[2];
        float tilesPerPicture[2];
        float perMapSize[2];
        float veil;
        float heat;
        float drift[4];
    };
    static_assert((sizeof(BrightUniforms) == 16) && (sizeof(BlurUniforms) == 16) && (sizeof(GradeUniforms) == 96), "must match the shaders");

    constexpr int GLOW_ROWS = 360;
    constexpr int NOISE_SIZE = 256;

    /// smooth random field that repeats every period units
    float valueNoise(float x, float y, int period, Uint32 seed) {
        const auto corner = [&](int ix, int iy) {
            Uint32 h = seed * 2246822519u + static_cast<Uint32>(ix % period) * 374761393u + static_cast<Uint32>(iy % period) * 668265263u;
            h = (h ^ (h >> 13)) * 1274126177u;
            return static_cast<float>((h ^ (h >> 16)) & 0xFFFFu) / 65535.0f;
        };
        const int ix = static_cast<int>(x);
        const int iy = static_cast<int>(y);
        const float fx = x - ix;
        const float fy = y - iy;
        const float sx = fx*fx*(3.0f - 2.0f*fx);
        const float sy = fy*fy*(3.0f - 2.0f*fy);
        const float top = corner(ix, iy) + (corner(ix + 1, iy) - corner(ix, iy)) * sx;
        const float bottom = corner(ix, iy + 1) + (corner(ix + 1, iy + 1) - corner(ix, iy + 1)) * sx;
        return top + (bottom - top) * sy;
    }

    /// several sizes of noise on top of each other; u and v from 0 to 1, repeats
    float fractalNoise(float u, float v, int period, int octaves, Uint32 seed) {
        float sum = 0.0f;
        float strength = 0.5f;
        float total = 0.0f;
        for(int i = 0; i < octaves; i++) {
            sum += strength * valueNoise(u * period, v * period, period, seed + i);
            total += strength;
            strength *= 0.5f;
            period *= 2;
        }
        return sum / total;
    }

    SDL_Texture* createTarget(SDL_Renderer* renderer, SDL_PixelFormat format, int w, int h) {
        SDL_Texture* texture = MemoryLog::track(MemoryLog::Category::Screen, SDL_CreateTexture(renderer, format, SDL_TEXTUREACCESS_TARGET, w, h));
        if(texture != nullptr) {
            SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_NONE);
            SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
        }
        return texture;
    }
}

void PostPass::destroy() {
    // the effects use the textures
    bright.destroy();
    blur.destroy();
    grade.destroy();
    for(SDL_Texture** pTexture : { &glow, &glowRows, &spareScene, &noise, &groundTexture }) {
        if(*pTexture != nullptr) {
            SDL_DestroyTexture(*pTexture);
            *pTexture = nullptr;
        }
    }
    renderer = nullptr;
    failed = false;
}

bool PostPass::prepare(SDL_Renderer* newRenderer, const SDL_Texture* scene) {
    if((renderer == newRenderer) && (width == scene->w) && (height == scene->h)) {
        return !failed;
    }
    destroy();
    renderer = newRenderer;
    width = scene->w;
    height = scene->h;

    const float shrink = std::max(1.0f, static_cast<float>(height) / GLOW_ROWS);
    const int glowWidth = std::max(1, static_cast<int>(width / shrink));
    const int glowHeight = std::max(1, static_cast<int>(height / shrink));
    glow = createTarget(renderer, SDL_PIXELFORMAT_RGBA32, glowWidth, glowHeight);
    glowRows = createTarget(renderer, SDL_PIXELFORMAT_RGBA32, glowWidth, glowHeight);
    spareScene = createTarget(renderer, scene->format, width, height);
    failed = (glow == nullptr) || (glowRows == nullptr) || (spareScene == nullptr)
             || !createPatterns()
             || !bright.create(renderer, SHADER_CODE(post_bright_frag), {}, 1)
             || !blur.create(renderer, SHADER_CODE(post_blur_frag), {}, 1)
             || !grade.create(renderer, SHADER_CODE(post_grade_frag), { glow, groundTexture }, 1, { noise });
    if(failed) {
        SDL_Log("Glow and color grading are off");
    }
    return !failed;
}

bool PostPass::createPatterns() {
    std::vector<SDL_Color> pixels;
    pixels.reserve(static_cast<size_t>(NOISE_SIZE) * NOISE_SIZE);
    for(int y = 0; y < NOISE_SIZE; y++) {
        for(int x = 0; x < NOISE_SIZE; x++) {
            const float u = (x + 0.5f) / NOISE_SIZE;
            const float v = (y + 0.5f) / NOISE_SIZE;
            const auto toByte = [](float value) { return static_cast<Uint8>(std::lround(value * 255.0f)); };
            pixels.push_back({ toByte(fractalNoise(u, v, 4, 4, 11)), toByte(fractalNoise(u, v, 4, 4, 47)), toByte(fractalNoise(u, v, 32, 2, 83)), 255 });
        }
    }
    noise = MemoryLog::track(MemoryLog::Category::Screen, SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, NOISE_SIZE, NOISE_SIZE));
    groundTexture = MemoryLog::track(MemoryLog::Category::Screen, SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, groundWidth, groundHeight));
    groundChanged = true;
    return (noise != nullptr) && (groundTexture != nullptr) && SDL_UpdateTexture(noise, nullptr, pixels.data(), NOISE_SIZE * 4);
}

void PostPass::setGround(int mapWidth, int mapHeight, const std::vector<SDL_Color>& newGround) {
    if((mapWidth <= 0) || (mapHeight <= 0) || (newGround.size() != static_cast<size_t>(mapWidth) * mapHeight)) {
        return;
    }
    if((mapWidth != groundWidth) || (mapHeight != groundHeight)) {
        destroy();      // the shader is bound to the texture with the old size
        groundWidth = mapWidth;
        groundHeight = mapHeight;
    } else if(std::equal(newGround.begin(), newGround.end(), ground.begin(), [](const SDL_Color& a, const SDL_Color& b) { return (a.r == b.r) && (a.g == b.g); })) {
        return;
    }
    ground = newGround;
    groundChanged = true;
}

bool PostPass::drawWith(ShaderEffect& effect, SDL_Texture* source, SDL_Texture* target, const void* uniforms, Uint32 size) {
    // changing the target sends everything drawn so far, so the uniforms only count for this picture
    if(!SDL_SetRenderTarget(renderer, target) || !effect.setUniforms(0, uniforms, size) || !effect.begin()) {
        return false;
    }
    SDL_SetRenderScale(renderer, 1.0f, 1.0f);
    const bool drawn = SDL_RenderTexture(renderer, source, nullptr, nullptr);
    effect.end();
    return drawn;
}

bool PostPass::render(SDL_Renderer* newRenderer, SDL_Texture*& scene, const SDL_FRect& view, const MapView& map) {
    if((scene == nullptr) || (view.w <= 0.0f) || (view.h <= 0.0f) || !prepare(newRenderer, scene)) {
        return false;
    }

    if(groundChanged) {
        SDL_UpdateTexture(groundTexture, nullptr, ground.data(), groundWidth * 4);
        groundChanged = false;
    }

    float scaleX = 1.0f;
    float scaleY = 1.0f;
    SDL_GetRenderScale(renderer, &scaleX, &scaleY);
    SDL_BlendMode blendMode = SDL_BLENDMODE_NONE;
    SDL_ScaleMode scaleMode = SDL_SCALEMODE_LINEAR;
    SDL_GetTextureBlendMode(scene, &blendMode);
    SDL_GetTextureScaleMode(scene, &scaleMode);
    SDL_SetTextureBlendMode(scene, SDL_BLENDMODE_NONE);
    SDL_SetTextureScaleMode(scene, SDL_SCALEMODE_LINEAR);

    const BrightUniforms brightUniforms = { { 0.25f / glow->w, 0.25f / glow->h }, look.glowThreshold, 0.0f };
    bool ok = drawWith(bright, scene, glow, &brightUniforms, sizeof(brightUniforms));
    for(const float distance : { 1.0f, 2.5f }) {        // the second round makes the glow wide and soft
        const BlurUniforms rows = { { distance / glow->w, 0.0f }, {} };
        const BlurUniforms columns = { { 0.0f, distance / glow->h }, {} };
        ok = ok && drawWith(blur, glow, glowRows, &rows, sizeof(rows)) && drawWith(blur, glowRows, glow, &columns, sizeof(columns));
    }

    // the patterns repeat after 1, so the numbers stay small and exact in long games
    const auto drift = [&](double perSecond) { return static_cast<float>(std::fmod(map.seconds * perSecond, 1.0)); };
    const GradeUniforms gradeUniforms = {
        { look.tint[0], look.tint[1], look.tint[2] }, look.glowStrength,
        { (view.x + view.w * 0.5f) / width, (view.y + view.h * 0.5f) / height }, { 2.0f * width / view.w, 2.0f * height / view.h },
        look.saturation, look.contrast, look.vignette, 0.0f,
        { map.left, map.top }, { width / map.tilePixels, height / map.tilePixels }, { 1.0f / groundWidth, 1.0f / groundHeight },
        look.veil, look.heat, { drift(0.05), drift(0.14), drift(0.35), drift(0.04) }
    };
    ok = ok && drawWith(grade, scene, spareScene, &gradeUniforms, sizeof(gradeUniforms));

    SDL_SetTextureBlendMode(scene, blendMode);
    SDL_SetTextureScaleMode(scene, scaleMode);
    if(ok) {
        SDL_SetTextureBlendMode(spareScene, blendMode);
        SDL_SetTextureScaleMode(spareScene, scaleMode);
        std::swap(scene, spareScene);
    }
    SDL_SetRenderTarget(renderer, scene);
    SDL_SetRenderScale(renderer, scaleX, scaleY);
    return ok;
}
