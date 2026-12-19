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
#include <vector>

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

    /// one picture of the size of the scene in a single color
    SDL_Texture* createPicture(SDL_Renderer* renderer, Uint8 r, Uint8 g, Uint8 b) {
        std::vector<Uint8> pixels(static_cast<size_t>(SIZE) * SIZE * 4, 255);
        for(size_t i = 0; i < pixels.size(); i += 4) {
            pixels[i] = r;
            pixels[i + 1] = g;
            pixels[i + 2] = b;
        }
        SDL_Texture* texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, SIZE, SIZE);
        SDL_UpdateTexture(texture, nullptr, pixels.data(), SIZE * 4);
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
        return texture;
    }

    /// level High: a light shines on surfaces that face the four directions, next to flat ground
    bool testRelief(SDL_Renderer* renderer, const char* driver) {
        struct Case { const char* name; float normal[3]; bool covered; };
        constexpr Case cases[] = {
            { "flat", { 0.0f, 0.0f, 1.0f }, false }, { "east", { 1.0f, 0.0f, 0.0f }, false }, { "west", { -1.0f, 0.0f, 0.0f }, false },
            { "north", { 0.0f, 1.0f, 0.0f }, false }, { "south", { 0.0f, -1.0f, 0.0f }, false }, { "covered", { 1.0f, 0.0f, 0.0f }, true }
        };
        bool ok = true;
        SDL_Texture* pCover = createPicture(renderer, 10, 20, 30);
        SDL_Texture* pScene = createTarget(renderer, SIZE, SIZE);
        LightPass lightPass;
        for(const Case& c : cases) {
            const auto encode = [](float v) { return static_cast<Uint8>(std::lround((v + 1.0f) * 127.5f)); };
            SDL_Texture* pNormals = createPicture(renderer, encode(c.normal[0]), encode(c.normal[1]), encode(c.normal[2]));
            SDL_SetRenderTarget(renderer, pScene);
            SDL_SetRenderDrawColor(renderer, SCENE[0], SCENE[1], SCENE[2], SCENE_ALPHA);
            SDL_RenderClear(renderer);
            lightPass.prepare(renderer, SIZE, SIZE, LightQuality::High);
            lightPass.addLight(LIGHT_X, LIGHT_Y, LIGHT_RADIUS, LIGHT[0], LIGHT[1], LIGHT[2]);
            const SDL_FRect all = { 0.0f, 0.0f, SIZE, SIZE };
            std::vector<LitSurface> surfaces = { { pNormals, true, all, all, 1.0f } };
            if(c.covered) {
                surfaces.push_back({ pCover, false, all, all, 1.0f });
            }
            const bool ready = lightPass.wantsSurfaces();
            lightPass.addSurfaces(surfaces);
            SDL_Surface* pPixels = lightPass.render(pScene, SDL_FColor{ 1.0f, 1.0f, 1.0f, 1.0f }) ? SDL_RenderReadPixels(renderer, nullptr) : nullptr;
            SDL_DestroyTexture(pNormals);
            if(!ready || (pPixels == nullptr)) {
                SDL_Log("%s: relief is not available: %s", driver, SDL_GetError());
                SDL_DestroySurface(pPixels);
                ok = false;
                break;
            }
            int maxError = 0;
            for(int y = 0; y < SIZE; y++) {
                for(int x = 0; x < SIZE; x++) {
                    // same formulas as LightPass::createRelief() and shaders/scene_light_relief.frag.hlsl
                    const float dx = (LIGHT_X - x - 0.5f) / LIGHT_RADIUS;
                    const float dy = (y + 0.5f - LIGHT_Y) / LIGHT_RADIUS;
                    if(dx*dx + dy*dy < 0.04f) {
                        continue;   // below the light its direction changes faster than the maps can show
                    }
                    const float length = std::sqrt(dx*dx + dy*dy + 0.35f*0.35f);
                    const float* n = c.covered ? cases[0].normal : c.normal;
                    const float facing = std::max(0.0f, 1.0f + 2.5f * ((n[0]*dx + n[1]*dy + (n[2] - 1.0f)*0.35f) / length));
                    Uint8 color[4] = {};
                    SDL_ReadSurfacePixel(pPixels, x, y, &color[0], &color[1], &color[2], &color[3]);
                    for(int i = 0; i < 3; i++) {
                        const float want = 255.0f * expected(LightQuality::High, SCENE[i] / 255.0f, lightAt(x, y) * LIGHT[i] * facing, 1.0f);
                        maxError = std::max(maxError, std::abs(static_cast<int>(color[i]) - static_cast<int>(std::lround(want))));
                    }
                }
            }
            SDL_DestroySurface(pPixels);
            const bool caseOk = (maxError <= 10);
            SDL_Log("%s: relief, surface facing %s %s, largest error %d", driver, c.name, caseOk ? "ok" : "FAILED", maxError);
            ok = caseOk && ok;
        }
        SDL_SetRenderTarget(renderer, nullptr);
        SDL_DestroyTexture(pScene);
        SDL_DestroyTexture(pCover);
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
        // a screen full of buildings and units
        SDL_Texture* pNormals = createPicture(renderer, 200, 100, 220);
        std::vector<LitSurface> surfaces;
        for(int i = 0; i < 60; i++) {
            surfaces.push_back({ pNormals, (i % 2) == 0, { 0.0f, 0.0f, SIZE, SIZE }, { 380.0f * (i % 10), 350.0f * (i / 10), 384.0f, 384.0f }, 1.0f });
        }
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
                    lightPass.addSurfaces(surfaces);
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
        SDL_DestroyTexture(pNormals);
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
        ok = testRelief(renderer, driver) && ok;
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
