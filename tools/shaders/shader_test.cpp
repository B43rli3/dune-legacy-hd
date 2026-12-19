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
    constexpr int SIZE = 64;
    constexpr Uint8 SCENE[3] = { 200, 150, 100 };
    constexpr Uint8 LIGHT[3] = { 255, 128, 64 };
    constexpr float LIGHT_STRENGTH = 2.0f;
    constexpr int QUAD[6] = { 0, 1, 2, 0, 2, 3 };

    float expected(float scene, float light, float ambient) {
        const float base = scene * ambient;
        return base + (1.0f - base) * (1.0f - std::exp(-scene * light * LIGHT_STRENGTH));
    }

    SDL_Texture* createTarget(SDL_Renderer* renderer, int w, int h) {
        return SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, w, h);
    }

    /// one rectangle in scene coordinates
    void drawLight(LightPass& lightPass, SDL_Texture* pWhite, float w, float h, float scale) {
        const SDL_FColor color = { LIGHT[0] / 255.0f, LIGHT[1] / 255.0f, LIGHT[2] / 255.0f, 1.0f };
        const SDL_Vertex v[4] = { { { 0, 0 }, color, { 0, 0 } }, { { w, 0 }, color, { 1, 0 } }, { { w, h }, color, { 1, 1 } }, { { 0, h }, color, { 0, 1 } } };
        lightPass.drawLights(pWhite, v, 4, QUAD, 6, scale);
    }

    bool testLightPass(SDL_Renderer* renderer, const char* driver, SDL_Texture* pWhite) {
        bool ok = true;
        int maxError = 0;
        SDL_Texture* pScene = createTarget(renderer, SIZE, SIZE);
        SDL_Texture* pOutput = createTarget(renderer, SIZE, SIZE);
        SDL_SetRenderTarget(renderer, pScene);
        SDL_SetRenderDrawColor(renderer, SCENE[0], SCENE[1], SCENE[2], 255);
        SDL_RenderClear(renderer);
        // the pass must leave target and scale of the caller alone
        SDL_SetRenderScale(renderer, 2.0f, 2.0f);

        for(const LightQuality quality : { LightQuality::Low, LightQuality::Medium, LightQuality::High }) {
            LightPass lightPass;
            for(const bool withLight : { false, true, false }) {        // the last one finds a forgotten clear
                for(const SDL_FColor& ambient : { SDL_FColor{ 1.0f, 1.0f, 1.0f, 1.0f }, SDL_FColor{ 0.5f, 0.6f, 0.8f, 1.0f } }) {
                    if(!lightPass.prepare(renderer, SIZE, SIZE, quality)) {
                        SDL_Log("%s: light pass is not available", driver);
                        return false;
                    }
                    if(withLight) {
                        // top left quarter, so swapped or mirrored coordinates are noticed; 1 unit = 2 pixels
                        drawLight(lightPass, pWhite, SIZE/4.0f, SIZE/4.0f, 2.0f);
                    }
                    ok = (lightPass.isNeeded(ambient) == (withLight || ambient.r != 1.0f)) && ok;
                    const bool drawn = lightPass.apply(pScene, pOutput, ambient);
                    float scaleX = 0.0f;
                    SDL_GetRenderScale(renderer, &scaleX, nullptr);
                    if(!drawn || (SDL_GetRenderTarget(renderer) != pScene) || (scaleX != 2.0f)) {
                        SDL_Log("%s: not drawn, or target and scale were not restored: %s", driver, SDL_GetError());
                        ok = false;
                    }

                    SDL_SetRenderTarget(renderer, pOutput);
                    SDL_Surface* pPixels = SDL_RenderReadPixels(renderer, nullptr);
                    SDL_SetRenderTarget(renderer, pScene);
                    SDL_SetRenderScale(renderer, 2.0f, 2.0f);
                    if(pPixels == nullptr) {
                        SDL_Log("%s: cannot read the picture: %s", driver, SDL_GetError());
                        return false;
                    }
                    for(const SDL_Point p : { SDL_Point{ 8, 8 }, SDL_Point{ 56, 8 }, SDL_Point{ 8, 56 }, SDL_Point{ 56, 56 } }) {
                        const bool lit = withLight && (p.x < SIZE/2) && (p.y < SIZE/2);
                        Uint8 c[4] = {};
                        SDL_ReadSurfacePixel(pPixels, p.x, p.y, &c[0], &c[1], &c[2], &c[3]);
                        const float a[3] = { ambient.r, ambient.g, ambient.b };
                        for(int i = 0; i < 3; i++) {
                            const float want = 255.0f * expected(SCENE[i] / 255.0f, lit ? LIGHT[i] / 255.0f : 0.0f, a[i]);
                            const int error = std::abs(static_cast<int>(c[i]) - static_cast<int>(std::lround(want)));
                            maxError = std::max(maxError, error);
                            if(error > 1) {
                                SDL_Log("%s: level %d, light %d, pixel %d,%d, channel %d: %d instead of %.0f", driver, static_cast<int>(quality),
                                        withLight, p.x, p.y, i, c[i], want);
                                ok = false;
                            }
                        }
                    }
                    SDL_DestroySurface(pPixels);
                }
            }
        }
        SDL_SetRenderTarget(renderer, nullptr);
        SDL_DestroyTexture(pScene);
        SDL_DestroyTexture(pOutput);
        SDL_Log("%s: scene_light %s, largest error %d of 255", driver, ok ? "ok" : "FAILED", maxError);
        return ok;
    }

    void bench(SDL_Renderer* renderer, const char* driver, SDL_Texture* pWhite) {
        constexpr int W = 3840;
        constexpr int H = 2160;
        constexpr int FRAMES = 200;
        SDL_Texture* pScene = createTarget(renderer, W, H);
        SDL_Texture* pOutput = createTarget(renderer, W, H);
        const SDL_FColor ambient = { 0.5f, 0.6f, 0.8f, 1.0f };
        const SDL_Rect onePixel = { 0, 0, 1, 1 };
        SDL_SetRenderTarget(renderer, pOutput);
        // first, while the graphics card still sleeps: this is what the game meets at its start
        {
            LightPass lightPass;
            const Uint64 start = SDL_GetTicksNS();
            lightPass.prepare(renderer, W, H, LightQuality::Auto);
            SDL_Log("%s: 4K, automatic level: %d, found in %.0f ms", driver, static_cast<int>(lightPass.getQuality()),
                    static_cast<double>(SDL_GetTicksNS() - start) / 1e6);
        }
        for(const LightQuality quality : { LightQuality::High, LightQuality::Medium, LightQuality::Low }) {
            LightPass lightPass;
            Uint64 start = 0;
            for(int i = -FRAMES; i < FRAMES; i++) {     // the first half only warms up
                if(i == 0) {
                    SDL_DestroySurface(SDL_RenderReadPixels(renderer, &onePixel));      // waits for the GPU
                    start = SDL_GetTicksNS();
                }
                lightPass.prepare(renderer, W, H, quality);
                for(int light = 0; light < 20; light++) {
                    drawLight(lightPass, pWhite, 600.0f, 600.0f, 1.0f);
                }
                lightPass.apply(pScene, pOutput, ambient);
                SDL_FlushRenderer(renderer);
            }
            SDL_DestroySurface(SDL_RenderReadPixels(renderer, &onePixel));
            SDL_Log("%s: 4K, 20 lights, level %d: %.3f ms per frame", driver, static_cast<int>(quality),
                    static_cast<double>(SDL_GetTicksNS() - start) / 1e6 / FRAMES);
        }
        SDL_SetRenderTarget(renderer, nullptr);
        SDL_DestroyTexture(pScene);
        SDL_DestroyTexture(pOutput);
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
        SDL_Texture* pWhite = createTarget(renderer, 4, 4);
        SDL_SetRenderTarget(renderer, pWhite);
        SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
        SDL_RenderClear(renderer);
        SDL_SetRenderTarget(renderer, nullptr);

        ok = testLightPass(renderer, driver, pWhite) && ok;
        if(withBench && ok) {
            bench(renderer, driver, pWhite);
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
