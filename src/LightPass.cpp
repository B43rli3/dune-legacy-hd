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

#include <LightPass.h>

#include <shaders/scene_light.frag.h>

#include <algorithm>

namespace {
    struct SceneLightUniforms {         // same layout as cbuffer SceneLight
        float ambient[3];
        float lightStrength;
    };
    static_assert(sizeof(SceneLightUniforms) == 16, "must match the shader");

    /// switches to another render target and back, including the scale
    class TargetGuard {
    public:
        TargetGuard(SDL_Renderer* renderer, SDL_Texture* target) : renderer(renderer), oldTarget(SDL_GetRenderTarget(renderer)) {
            SDL_GetRenderScale(renderer, &scaleX, &scaleY);
            ok = SDL_SetRenderTarget(renderer, target);
            SDL_SetRenderScale(renderer, 1.0f, 1.0f);
        }
        ~TargetGuard() {
            SDL_SetRenderTarget(renderer, oldTarget);
            SDL_SetRenderScale(renderer, scaleX, scaleY);
        }
        TargetGuard(const TargetGuard&) = delete;
        TargetGuard& operator=(const TargetGuard&) = delete;

        bool ok = false;

    private:
        SDL_Renderer*   renderer;
        SDL_Texture*    oldTarget;
        float           scaleX = 1.0f;
        float           scaleY = 1.0f;
    };

    int lightMapDivisor(LightQuality quality) {
        switch(quality) {
            case LightQuality::High:    return 2;
            case LightQuality::Medium:  return 4;
            default:                    return 8;
        }
    }
}

bool LightPass::prepare(SDL_Renderer* newRenderer, int sceneWidth, int sceneHeight, LightQuality wanted) {
    if((renderer != newRenderer) || (width != sceneWidth) || (height != sceneHeight) || (wantedQuality != wanted)) {
        // a new window size keeps the level that was measured before
        const bool measured = (renderer == newRenderer) && (wanted == LightQuality::Auto) && (wantedQuality == LightQuality::Auto);
        const LightQuality measuredQuality = quality;
        destroy();
        renderer = newRenderer;
        width = sceneWidth;
        height = sceneHeight;
        wantedQuality = wanted;

        if(measured) {
            create(measuredQuality);
        } else if(wanted != LightQuality::Auto) {
            create(wanted);
        } else if(create(LightQuality::High)) {
            const double ms = measure();
            const LightQuality best = (ms < 0.0) ? LightQuality::Off : (ms < 1.0) ? LightQuality::High : (ms < 2.0) ? LightQuality::Medium
                                    : (ms < 4.0) ? LightQuality::Low : LightQuality::Off;
            SDL_Log("Light pass: %.2f ms in %dx%d, quality level %d", ms, width, height, static_cast<int>(best));
            if(best != quality) {
                create(best);
            }
        }
    }

    if(isActive() && !isClear) {
        clearLightMap();
    }
    return isActive();
}

bool LightPass::create(LightQuality newQuality) {
    effect.destroy();
    if(lightMap != nullptr) {
        SDL_DestroyTexture(lightMap);
        lightMap = nullptr;
    }
    quality = LightQuality::Off;
    if((newQuality <= LightQuality::Off) || (width <= 0) || (height <= 0)) {
        return false;
    }

    const int divisor = lightMapDivisor(newQuality);
    lightMap = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET,
                                 std::max(1, width / divisor), std::max(1, height / divisor));
    if((lightMap == nullptr) || !effect.create(renderer, SHADER_CODE(scene_light_frag), { lightMap }, 1)) {
        if(lightMap != nullptr) {
            SDL_DestroyTexture(lightMap);
            lightMap = nullptr;
        }
        return false;
    }
    quality = newQuality;
    clearLightMap();
    return true;
}

void LightPass::destroy() {
    effect.destroy();
    if(lightMap != nullptr) {
        SDL_DestroyTexture(lightMap);
        lightMap = nullptr;
    }
    quality = LightQuality::Off;
    wantedQuality = LightQuality::Off;
    renderer = nullptr;
    width = 0;
    height = 0;
    hasLights = false;
    isClear = false;
}

void LightPass::clearLightMap() {
    TargetGuard guard(renderer, lightMap);
    if(guard.ok) {
        Uint8 r, g, b, a;
        SDL_GetRenderDrawColor(renderer, &r, &g, &b, &a);
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        SDL_SetRenderDrawColor(renderer, r, g, b, a);
    }
    hasLights = false;
    isClear = guard.ok;
}

void LightPass::drawLights(SDL_Texture* texture, const SDL_Vertex* vertices, int numVertices, const int* indices, int numIndices, float scale) {
    if(!isActive() || (numIndices <= 0)) {
        return;
    }
    SDL_BlendMode oldBlendMode = SDL_BLENDMODE_BLEND;
    SDL_GetTextureBlendMode(texture, &oldBlendMode);
    {
        TargetGuard guard(renderer, lightMap);
        if(guard.ok) {
            SDL_SetRenderScale(renderer, scale * lightMap->w / width, scale * lightMap->h / height);
            SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_ADD);
            SDL_RenderGeometry(renderer, texture, vertices, numVertices, indices, numIndices);
            SDL_SetRenderScale(renderer, 1.0f, 1.0f);
            hasLights = true;
            isClear = false;
        }
    }
    SDL_SetTextureBlendMode(texture, oldBlendMode);
}

bool LightPass::apply(SDL_Texture* scene, SDL_Texture* target, const SDL_FColor& ambient) {
    if(!isActive() || (scene == target)) {
        return false;
    }
    const SceneLightUniforms uniforms = { { ambient.r, ambient.g, ambient.b }, LIGHT_STRENGTH };
    SDL_BlendMode oldBlendMode = SDL_BLENDMODE_NONE;
    SDL_GetTextureBlendMode(scene, &oldBlendMode);

    TargetGuard guard(renderer, target);
    if(!guard.ok || !effect.setUniforms(0, &uniforms, sizeof(uniforms)) || !effect.begin()) {
        return false;
    }
    SDL_SetTextureBlendMode(scene, SDL_BLENDMODE_NONE);
    const bool drawn = SDL_RenderTexture(renderer, scene, nullptr, nullptr);
    effect.end();
    SDL_SetTextureBlendMode(scene, oldBlendMode);
    return drawn;
}

double LightPass::measure() {
    SDL_Texture* textures[2] = {};
    for(SDL_Texture*& pTexture : textures) {
        pTexture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, width, height);
    }
    double ms = -1.0;
    if((textures[0] != nullptr) && (textures[1] != nullptr)) {
        // reading a pixel back waits until the graphics card has finished
        const auto waitForGPU = [&]() {
            TargetGuard guard(renderer, textures[1]);
            const SDL_Rect onePixel = { 0, 0, 1, 1 };
            SDL_Surface* pPixel = SDL_RenderReadPixels(renderer, &onePixel);
            const bool ok = (pPixel != nullptr);
            SDL_DestroySurface(pPixel);
            return ok;
        };
        const auto run = [&](int passes) {
            const Uint64 start = SDL_GetTicksNS();
            for(int i = 0; i < passes; i++) {
                apply(textures[i % 2], textures[(i + 1) % 2], SDL_FColor{ 0.9f, 0.9f, 0.9f, 1.0f });
            }
            return waitForGPU() ? static_cast<double>(SDL_GetTicksNS() - start) / 1e6 / passes : -1.0;
        };
        // the first passes also build the pipeline
        run(2);
        ms = run(2);
        // an idle graphics card needs a moment to speed up: the fastest of several runs counts
        for(int i = 0; (i < 6) && (ms >= 1.0) && (ms < 20.0); i++) {
            ms = std::min(ms, run(8));
        }
    }
    for(SDL_Texture* pTexture : textures) {
        if(pTexture != nullptr) {
            SDL_DestroyTexture(pTexture);
        }
    }
    return ms;
}
