/*
    Draws every shader with known colors on every graphics API of this computer and compares the result with the
    formula on the CPU. Metal on macOS, Direct3D 12 and Vulkan on Windows, Vulkan on Linux must give the same picture.

    shader_test                 all drivers, exit code 0 = all good
    shader_test --bench         also measures the light pass in 4K
*/
#include <ShaderEffect.h>
#include <shaders/scene_light.frag.h>

#include <SDL3/SDL_main.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace {
    struct SceneLight {             // same layout as cbuffer SceneLight
        float ambient[3];
        float lightStrength;
        float shoulder;
        float unused[3];
    };
    static_assert(sizeof(SceneLight) == 32);

    float expected(float scene, float light, float ambient, const SceneLight& u) {
        const float c = scene * (ambient + light * u.lightStrength);
        const float range = std::max(1.0f - u.shoulder, 1e-4f);
        const float over = std::max(c - u.shoulder, 0.0f);
        return std::min(c, u.shoulder) + range * over / (over + range);
    }

    SDL_Texture* createTarget(SDL_Renderer* renderer, int w, int h) {
        SDL_Texture* pTexture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, w, h);
        if(pTexture != nullptr) {
            SDL_SetTextureBlendMode(pTexture, SDL_BLENDMODE_NONE);
        }
        return pTexture;
    }

    /// light map: top left quarter bright, the rest dark, so swapped or mirrored coordinates are noticed
    void drawLightMap(SDL_Renderer* renderer, SDL_Texture* pLight, int w, int h) {
        SDL_SetRenderTarget(renderer, pLight);
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        SDL_SetRenderDrawColor(renderer, 255, 128, 64, 255);
        const SDL_FRect quarter = { 0.0f, 0.0f, w/2.0f, h/2.0f };
        SDL_RenderFillRect(renderer, &quarter);
    }

    bool testDriver(const char* driver, bool bench) {
        SDL_SetHint(SDL_HINT_GPU_DRIVER, driver);
        SDL_Window* window = SDL_CreateWindow("shader_test", 64, 64, SDL_WINDOW_HIDDEN);
        SDL_Renderer* renderer = (window != nullptr) ? SDL_CreateRenderer(window, "gpu") : nullptr;
        if(renderer == nullptr) {
            SDL_Log("%s: no renderer: %s", driver, SDL_GetError());
            SDL_DestroyWindow(window);
            return false;
        }
        const char* used = SDL_GetGPUDeviceDriver(SDL_GetGPURendererDevice(renderer));
        bool ok = (std::strcmp(used, driver) == 0);
        if(!ok) {
            SDL_Log("%s: SDL uses '%s' instead", driver, used);
        }

        constexpr int SIZE = 64;
        constexpr Uint8 SCENE[3] = { 200, 150, 100 };
        constexpr Uint8 LIGHT[3] = { 255, 128, 64 };
        SDL_Texture* pScene = createTarget(renderer, SIZE, SIZE);
        SDL_Texture* pLight = createTarget(renderer, SIZE, SIZE);
        SDL_Texture* pOutput = createTarget(renderer, SIZE, SIZE);
        {
            ShaderEffect effect;
            ok = effect.create(renderer, SHADER_CODE(scene_light_frag), { pLight }, 1) && ok;

            SDL_SetRenderTarget(renderer, pScene);
            SDL_SetRenderDrawColor(renderer, SCENE[0], SCENE[1], SCENE[2], 255);
            SDL_RenderClear(renderer);
            drawLightMap(renderer, pLight, SIZE, SIZE);

            const SceneLight cases[] = {
                { { 1.0f, 1.0f, 1.0f }, 0.0f, 1.0f, {} },       // must not change the scene
                { { 0.5f, 0.6f, 0.8f }, 0.0f, 1.0f, {} },       // dusk
                { { 0.5f, 0.6f, 0.8f }, 1.5f, 0.8f, {} },       // dusk with a lamp and roll-off
                { { 2.0f, 2.0f, 2.0f }, 1.0f, 0.7f, {} },       // far too bright
            };
            int maxError = 0;
            int number = 0;
            for(const SceneLight& uniforms : cases) {
                number++;
                SDL_SetRenderTarget(renderer, pOutput);
                SDL_SetRenderDrawColor(renderer, 255, 0, 255, 255);
                SDL_RenderClear(renderer);
                bool drawn = effect.setUniforms(0, &uniforms, sizeof(uniforms)) && effect.begin();
                drawn = SDL_RenderTexture(renderer, pScene, nullptr, nullptr) && drawn;
                effect.end();
                SDL_Surface* pPixels = SDL_RenderReadPixels(renderer, nullptr);
                if(!drawn || (pPixels == nullptr)) {
                    SDL_Log("%s: case %d cannot be drawn: %s", driver, number, SDL_GetError());
                    SDL_DestroySurface(pPixels);
                    ok = false;
                    continue;
                }
                for(const SDL_Point p : { SDL_Point{ 8, 8 }, SDL_Point{ 56, 8 }, SDL_Point{ 8, 56 }, SDL_Point{ 56, 56 } }) {
                    const bool lit = (p.x < SIZE/2) && (p.y < SIZE/2);
                    Uint8 c[4] = {};
                    SDL_ReadSurfacePixel(pPixels, p.x, p.y, &c[0], &c[1], &c[2], &c[3]);
                    for(int i = 0; i < 3; i++) {
                        const float want = 255.0f * expected(SCENE[i] / 255.0f, lit ? LIGHT[i] / 255.0f : 0.0f, uniforms.ambient[i], uniforms);
                        const int error = std::abs(static_cast<int>(c[i]) - static_cast<int>(std::lround(want)));
                        maxError = std::max(maxError, error);
                        if(error > 2) {
                            SDL_Log("%s: case %d, pixel %d,%d, channel %d: %d instead of %.0f", driver, number, p.x, p.y, i, c[i], want);
                            ok = false;
                        }
                    }
                }
                SDL_DestroySurface(pPixels);
            }
            SDL_Log("%s: scene_light %s, largest error %d of 255", driver, ok ? "ok" : "FAILED", maxError);
        }

        if(bench && ok) {
            constexpr int W = 3840;
            constexpr int H = 2160;
            constexpr int FRAMES = 300;
            SDL_Texture* pBigScene = createTarget(renderer, W, H);
            SDL_Texture* pBigLight = createTarget(renderer, W/4, H/4);
            SDL_Texture* pBigOutput = createTarget(renderer, W, H);
            drawLightMap(renderer, pBigLight, W/4, H/4);
            ShaderEffect effect;
            if(effect.create(renderer, SHADER_CODE(scene_light_frag), { pBigLight }, 1)) {
                const SceneLight uniforms = { { 0.5f, 0.6f, 0.8f }, 1.5f, 0.8f, {} };
                effect.setUniforms(0, &uniforms, sizeof(uniforms));
                const SDL_Rect onePixel = { 0, 0, 1, 1 };
                Uint64 start = 0;
                for(int i = -20; i < FRAMES; i++) {     // the first frames only warm up
                    if(i == 0) {
                        SDL_DestroySurface(SDL_RenderReadPixels(renderer, &onePixel));  // waits for the GPU
                        start = SDL_GetTicksNS();
                    }
                    SDL_SetRenderTarget(renderer, pBigOutput);
                    effect.begin();
                    SDL_RenderTexture(renderer, pBigScene, nullptr, nullptr);
                    effect.end();
                    SDL_FlushRenderer(renderer);
                }
                SDL_DestroySurface(SDL_RenderReadPixels(renderer, &onePixel));
                SDL_Log("%s: light pass in 4K: %.3f ms", driver, static_cast<double>(SDL_GetTicksNS() - start) / 1e6 / FRAMES);
            }
            effect.destroy();
            SDL_SetRenderTarget(renderer, nullptr);
            SDL_DestroyTexture(pBigScene);
            SDL_DestroyTexture(pBigLight);
            SDL_DestroyTexture(pBigOutput);
        }

        SDL_DestroyRenderer(renderer);      // frees the textures too
        SDL_DestroyWindow(window);
        return ok;
    }
}

int main(int argc, char* argv[]) {
    const bool bench = (argc > 1) && (std::strcmp(argv[1], "--bench") == 0);
    if(!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Log("SDL cannot be initialized: %s", SDL_GetError());
        return 1;
    }
    bool ok = (SDL_GetNumGPUDrivers() > 0);
    for(int i = 0; i < SDL_GetNumGPUDrivers(); i++) {
        ok = testDriver(SDL_GetGPUDriver(i), bench) && ok;
    }
    SDL_Quit();
    return ok ? 0 : 1;
}
