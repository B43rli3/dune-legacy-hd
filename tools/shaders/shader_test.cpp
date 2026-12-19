/*
    Draws the light pass with known colors on every graphics API of this computer and compares the result with the
    formula on the CPU. Metal on macOS, Direct3D 12 and Vulkan on Windows, Vulkan on Linux must give the same picture.

    shader_test             all available drivers, exit code 0 = all good
    shader_test --bench     also measures the light pass in 4K for every quality level
*/
#include <LightPass.h>

#include <SDL3/SDL_main.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace {
    constexpr int SIZE = 128;
    constexpr Uint8 SCENE[3] = { 200, 150, 100 };
    constexpr Uint8 SCENE_ALPHA = 90;               // the game uses the alpha channel of the scene, it must survive
    constexpr float LIGHT[3] = { 0.5f, 0.25f, 0.125f };
    constexpr float LIGHT_X = 70.0f;                // not centered, so swapped or mirrored coordinates are noticed
    constexpr float LIGHT_Y = 44.0f;
    constexpr float LIGHT_RADIUS = 40.0f;

    /// brightness of the light at a point, same formula as LightPass::createShape()
    float lightAt(int x, int y) {
        const float dx = (x + 0.5f - LIGHT_X) / LIGHT_RADIUS;
        const float dy = (y + 0.5f - LIGHT_Y) / LIGHT_RADIUS;
        const float falloff = std::max(0.0f, 1.0f - std::sqrt(dx*dx + dy*dy) * 1.04f);
        return falloff * falloff;
    }

    float expected(LightQuality quality, float scene, float light, float ambient) {
        const float base = scene * ambient;
        if(quality == LightQuality::Low) {
            return std::min(1.0f, base * (1.0f + std::min(1.0f, light * 2.0f)));
        }
        return base + (1.0f - base) * (1.0f - std::exp(-scene * light * 2.0f / (1.0f - base)));
    }

    SDL_Texture* createTarget(SDL_Renderer* renderer, int w, int h) {
        return SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, w, h);
    }

    bool testLightPass(SDL_Renderer* renderer, const char* driver) {
        bool ok = true;
        for(const LightQuality quality : { LightQuality::Low, LightQuality::Medium, LightQuality::High }) {
            LightPass lightPass;
            SDL_Texture* pScene = createTarget(renderer, SIZE, SIZE);
            int maxErrorDark = 0;
            int maxErrorLit = 0;
            bool levelOk = true;
            for(const bool withLight : { false, true, false }) {        // the last one finds a light that was not removed
                for(const SDL_FColor& ambient : { SDL_FColor{ 1.0f, 1.0f, 1.0f, 1.0f }, SDL_FColor{ 0.5f, 0.6f, 0.8f, 1.0f } }) {
                    SDL_SetRenderTarget(renderer, pScene);
                    SDL_SetRenderScale(renderer, 2.0f, 2.0f);
                    SDL_SetRenderDrawColor(renderer, SCENE[0], SCENE[1], SCENE[2], SCENE_ALPHA);
                    SDL_RenderClear(renderer);

                    if(!lightPass.prepare(renderer, SIZE, SIZE, quality) || (lightPass.getQuality() != quality)) {
                        SDL_Log("%s: level %d is not available", driver, static_cast<int>(quality));
                        SDL_DestroyTexture(pScene);
                        return false;
                    }
                    if(withLight) {
                        lightPass.addLight(LIGHT_X, LIGHT_Y, LIGHT_RADIUS, LIGHT[0], LIGHT[1], LIGHT[2]);
                    }
                    const bool changed = lightPass.render(pScene, ambient);
                    float scaleX = 0.0f;
                    SDL_GetRenderScale(renderer, &scaleX, nullptr);
                    if((changed != (withLight || (ambient.r != 1.0f))) || (SDL_GetRenderTarget(renderer) != pScene) || (scaleX != 2.0f)) {
                        SDL_Log("%s: level %d: wrong result, target or scale: %s", driver, static_cast<int>(quality), SDL_GetError());
                        levelOk = false;
                    }

                    SDL_SetRenderScale(renderer, 1.0f, 1.0f);
                    SDL_Surface* pPixels = SDL_RenderReadPixels(renderer, nullptr);
                    if(pPixels == nullptr) {
                        SDL_Log("%s: cannot read the picture: %s", driver, SDL_GetError());
                        SDL_DestroyTexture(pScene);
                        return false;
                    }
                    const float a[3] = { ambient.r, ambient.g, ambient.b };
                    for(int y = 0; y < SIZE; y++) {
                        for(int x = 0; x < SIZE; x++) {
                            const float light = withLight ? lightAt(x, y) : 0.0f;
                            Uint8 c[4] = {};
                            SDL_ReadSurfacePixel(pPixels, x, y, &c[0], &c[1], &c[2], &c[3]);
                            for(int i = 0; i < 3; i++) {
                                const float want = 255.0f * expected(quality, SCENE[i] / 255.0f, light * LIGHT[i], a[i]);
                                int& maxError = (light > 0.0f) ? maxErrorLit : maxErrorDark;
                                maxError = std::max(maxError, std::abs(static_cast<int>(c[i]) - static_cast<int>(std::lround(want))));
                            }
                            levelOk = (c[3] == SCENE_ALPHA) && levelOk;
                        }
                    }
                    SDL_DestroySurface(pPixels);
                }
            }
            // the light map is smaller than the scene, so the peak of a light is a bit flatter
            levelOk = levelOk && (maxErrorDark <= 1) && (maxErrorLit <= 8);
            SDL_Log("%s: light level %d %s, largest error %d without light, %d inside the light", driver, static_cast<int>(quality),
                    levelOk ? "ok" : "FAILED", maxErrorDark, maxErrorLit);
            ok = levelOk && ok;
            SDL_SetRenderTarget(renderer, nullptr);
            SDL_DestroyTexture(pScene);
        }
        return ok;
    }

    void bench(SDL_Renderer* renderer, const char* driver) {
        constexpr int W = 3840;
        constexpr int H = 2160;
        constexpr int FRAMES = 200;
        // first, while the graphics card still sleeps: this is what the game meets at its start
        {
            LightPass lightPass;
            const Uint64 start = SDL_GetTicksNS();
            lightPass.prepare(renderer, W, H, LightQuality::Auto);
            SDL_Log("%s: 4K, automatic level: %d, found in %.0f ms", driver, static_cast<int>(lightPass.getQuality()),
                    static_cast<double>(SDL_GetTicksNS() - start) / 1e6);
        }
        const SDL_Rect onePixel = { 0, 0, 1, 1 };
        for(const int scenario : { 0, 1, 2 }) {
            const bool night = (scenario == 2);
            const int numLights = (scenario == 1) ? 20 : 3;     // a big battle or a normal moment
            const SDL_FColor ambient = night ? SDL_FColor{ 0.5f, 0.6f, 0.8f, 1.0f } : SDL_FColor{ 1.0f, 1.0f, 1.0f, 1.0f };
            for(const LightQuality quality : { LightQuality::High, LightQuality::Medium, LightQuality::Low }) {
                SDL_Texture* pScene = createTarget(renderer, W, H);
                LightPass lightPass;
                Uint64 start = 0;
                for(int i = -FRAMES; i < FRAMES; i++) {     // the first half only warms up
                    if(i == 0) {
                        SDL_DestroySurface(SDL_RenderReadPixels(renderer, &onePixel));      // waits for the GPU
                        start = SDL_GetTicksNS();
                    }
                    SDL_SetRenderTarget(renderer, pScene);
                    lightPass.prepare(renderer, W, H, quality);
                    for(int light = 0; light < numLights; light++) {
                        lightPass.addLight(200.0f + 180.0f * light, 300.0f + 400.0f * (light % 5), 300.0f, 0.5f, 0.3f, 0.2f);
                    }
                    lightPass.render(pScene, ambient);
                    SDL_FlushRenderer(renderer);
                }
                SDL_DestroySurface(SDL_RenderReadPixels(renderer, &onePixel));
                SDL_Log("%s: 4K, %d lights, %s, level %d: %.3f ms per frame", driver, numLights, night ? "night" : "day", static_cast<int>(quality),
                        static_cast<double>(SDL_GetTicksNS() - start) / 1e6 / FRAMES);
                SDL_SetRenderTarget(renderer, nullptr);
                SDL_DestroyTexture(pScene);
            }
        }
    }

    bool testDriver(const char* driver, bool withBench) {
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
        ok = testLightPass(renderer, driver) && ok;
        if(withBench && ok) {
            bench(renderer, driver);
        }
        SDL_DestroyRenderer(renderer);      // frees the textures too
        SDL_DestroyWindow(window);
        return ok;
    }
}

int main(int argc, char* argv[]) {
    const bool withBench = (argc > 1) && (std::strcmp(argv[1], "--bench") == 0);
    if(!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Log("SDL cannot be initialized: %s", SDL_GetError());
        return 1;
    }
    bool ok = true;
    int numTested = 0;
    for(int i = 0; i < SDL_GetNumGPUDrivers(); i++) {
        const char* driver = SDL_GetGPUDriver(i);
        // SDL also lists drivers that this computer does not have, e.g. Vulkan on a Mac
        SDL_SetHint(SDL_HINT_GPU_DRIVER, driver);
        SDL_GPUDevice* device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_DXIL | SDL_GPU_SHADERFORMAT_MSL, false, driver);
        if(device == nullptr) {
            SDL_Log("%s: skipped, not available on this computer", driver);
            continue;
        }
        SDL_DestroyGPUDevice(device);
        ok = testDriver(driver, withBench) && ok;
        numTested++;
    }
    if(numTested == 0) {
        SDL_Log("No graphics API could be tested");
    }
    SDL_Quit();
    return (ok && (numTested > 0)) ? 0 : 1;
}
