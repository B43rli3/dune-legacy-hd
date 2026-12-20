/*
    Draws the light pass with known colors on every graphics API of this computer and compares the result with the
    formula on the CPU. Metal on macOS, Direct3D 12 and Vulkan on Windows, Vulkan on Linux must give the same picture.

    shader_test             all available drivers, exit code 0 = all good
    shader_test --bench     also measures the light pass in 4K for every quality level
*/
#include <LightPass.h>
#include <PostPass.h>

#include <SDL3/SDL_main.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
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

    /// color grading of a pixel without glow, same formula as shaders/post_grade.frag.hlsl
    void graded(const PostPass::Look& look, const Uint8 scene[3], float x, float y, float result[3]) {
        const float c[3] = { scene[0] / 255.0f, scene[1] / 255.0f, scene[2] / 255.0f };
        const float brightness = 0.299f * c[0] + 0.587f * c[1] + 0.114f * c[2];
        const float dx = 2.0f * (x + 0.5f) / SIZE - 1.0f;
        const float dy = 2.0f * (y + 0.5f) / SIZE - 1.0f;
        const float t = std::min(1.0f, std::max(0.0f, (std::sqrt(dx*dx + dy*dy) - 0.6f) / 0.9f));
        for(int i = 0; i < 3; i++) {
            const float v = std::min(1.0f, std::max(0.0f, (brightness + (c[i] - brightness) * look.saturation) * look.tint[i]));
            result[i] = 255.0f * (v + (v*v*(3.0f - 2.0f*v) - v) * look.contrast) * (1.0f - look.vignette * t*t*(3.0f - 2.0f*t));
        }
    }

    /// color grading of even scenes, then a bright square that has to glow evenly in all directions
    bool testPostPass(SDL_Renderer* renderer, const char* driver) {
        PostPass postPass;
        SDL_Texture* pScene = createTarget(renderer, SIZE, SIZE);
        const SDL_FRect view = { 0.0f, 0.0f, SIZE, SIZE };
        PostPass::MapView map;
        bool ok = true;
        int maxError = 0;
        const auto run = [&](Uint8 r, Uint8 g, Uint8 b, const SDL_FRect* pSquare) -> SDL_Surface* {
            SDL_SetRenderTarget(renderer, pScene);
            SDL_SetRenderScale(renderer, 1.0f, 1.0f);
            SDL_SetRenderDrawColor(renderer, r, g, b, SCENE_ALPHA);
            SDL_RenderClear(renderer);
            if(pSquare != nullptr) {
                SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
                SDL_SetRenderDrawColor(renderer, 255, 255, 255, SCENE_ALPHA);
                SDL_RenderFillRect(renderer, pSquare);
            }
            SDL_SetRenderScale(renderer, 2.0f, 2.0f);
            const bool changed = postPass.render(renderer, pScene, view, map);
            float scaleX = 0.0f;
            SDL_GetRenderScale(renderer, &scaleX, nullptr);
            ok = ok && changed && (SDL_GetRenderTarget(renderer) == pScene) && (scaleX == 2.0f);
            SDL_SetRenderScale(renderer, 1.0f, 1.0f);
            return changed ? SDL_RenderReadPixels(renderer, nullptr) : nullptr;
        };

        constexpr Uint8 black[3] = { 0, 0, 0 };
        constexpr Uint8 blue[3] = { 30, 60, 220 };
        for(const Uint8* color : { SCENE, black, blue }) {
            SDL_Surface* pPixels = run(color[0], color[1], color[2], nullptr);
            for(int y = 0; (pPixels != nullptr) && (y < SIZE); y++) {
                for(int x = 0; x < SIZE; x++) {
                    float want[3];
                    graded(postPass.look, color, static_cast<float>(x), static_cast<float>(y), want);
                    Uint8 c[4] = {};
                    SDL_ReadSurfacePixel(pPixels, x, y, &c[0], &c[1], &c[2], &c[3]);
                    for(int i = 0; i < 3; i++) {
                        maxError = std::max(maxError, std::abs(static_cast<int>(c[i]) - static_cast<int>(std::lround(want[i]))));
                    }
                    ok = ok && (c[3] == SCENE_ALPHA);
                }
            }
            SDL_DestroySurface(pPixels);
        }

        const SDL_FRect square = { 56.0f, 56.0f, 16.0f, 16.0f };
        SDL_Surface* pPixels = run(0, 0, 0, &square);
        int glow[4] = {};
        int far = 255;
        if(pPixels != nullptr) {
            const auto red = [&](int x, int y) {
                Uint8 r = 0, g = 0, b = 0, a = 0;
                SDL_ReadSurfacePixel(pPixels, x, y, &r, &g, &b, &a);
                return static_cast<int>(r);
            };
            glow[0] = red(52, 64);
            glow[1] = red(75, 64);
            glow[2] = red(64, 52);
            glow[3] = red(64, 75);
            far = red(8, 64);
            SDL_DestroySurface(pPixels);
        }
        // sand flies on the right half of a map of 2 x 1 tiles, nothing happens below the map
        postPass.setGround(2, 1, { SDL_Color{ 255, 0, 0, 255 }, SDL_Color{ 0, 255, 0, 255 } });
        postPass.look.veil = 1.0f;
        int brightest[3] = {};      // rock, sand, outside
        for(int i = 0; i < 20; i++) {
            map.seconds = i;
            pPixels = run(0, 0, 0, nullptr);
            for(int x = 0; (pPixels != nullptr) && (x < SIZE); x++) {
                for(const int y : { 32, 100 }) {
                    Uint8 r = 0, g = 0, b = 0, a = 0;
                    SDL_ReadSurfacePixel(pPixels, x, y, &r, &g, &b, &a);
                    int* pArea = (y > 64) ? &brightest[2] : (x < 32) ? &brightest[0] : (x >= 96) ? &brightest[1] : nullptr;
                    if(pArea != nullptr) {
                        *pArea = std::max(*pArea, static_cast<int>(r));
                    }
                }
            }
            SDL_DestroySurface(pPixels);
        }
        const bool veilOk = (brightest[0] == 0) && (brightest[1] > 60) && (brightest[2] == 0);
        SDL_Log("%s: veils of sand %s, brightest pixel on rock %d, on sand %d, outside the map %d", driver, veilOk ? "ok" : "FAILED",
                brightest[0], brightest[1], brightest[2]);
        ok = ok && veilOk;

        // in a sand storm the veils also cover rock, still nothing below the map
        postPass.setStorm(1.0f);
        int stormy[3] = {};
        for(int i = 0; i < 20; i++) {
            map.seconds = 20 + i;
            pPixels = run(0, 0, 0, nullptr);
            for(int x = 0; (pPixels != nullptr) && (x < SIZE); x++) {
                for(const int y : { 32, 100 }) {
                    Uint8 r = 0, g = 0, b = 0, a = 0;
                    SDL_ReadSurfacePixel(pPixels, x, y, &r, &g, &b, &a);
                    int* pArea = (y > 64) ? &stormy[2] : (x < 32) ? &stormy[0] : (x >= 96) ? &stormy[1] : nullptr;
                    if(pArea != nullptr) {
                        *pArea = std::max(*pArea, static_cast<int>(r));
                    }
                }
            }
            SDL_DestroySurface(pPixels);
        }
        postPass.setStorm(0.0f);
        postPass.look.veil = 0.0f;
        const bool stormOk = (stormy[0] > 60) && (stormy[1] > 60) && (stormy[2] == 0);
        SDL_Log("%s: sand storm %s, brightest pixel on rock %d, on sand %d, outside the map %d", driver, stormOk ? "ok" : "FAILED",
                stormy[0], stormy[1], stormy[2]);
        ok = ok && stormOk;

        // spice glitters only on the right tile
        postPass.setGround(2, 1, { SDL_Color{ 0, 0, 0, 255 }, SDL_Color{ 0, 0, 255, 255 } });
        int sparks[3] = {};         // no spice, spice, outside
        for(int i = 0; i < 40; i++) {
            map.seconds = 60 + i * 0.23;
            pPixels = run(0, 0, 0, nullptr);
            for(int y = 0; (pPixels != nullptr) && (y < SIZE); y++) {
                for(int x = 0; x < SIZE; x++) {
                    Uint8 r = 0, g = 0, b = 0, a = 0;
                    SDL_ReadSurfacePixel(pPixels, x, y, &r, &g, &b, &a);
                    int* pArea = (y >= 64) ? &sparks[2] : (x < 40) ? &sparks[0] : (x >= 72) ? &sparks[1] : nullptr;
                    if(pArea != nullptr) {
                        *pArea = std::max(*pArea, static_cast<int>(r));
                    }
                }
            }
            SDL_DestroySurface(pPixels);
        }
        const bool sparksOk = (sparks[0] == 0) && (sparks[1] > 100) && (sparks[2] == 0);
        SDL_Log("%s: glittering spice %s, brightest pixel without spice %d, on spice %d, outside the map %d", driver,
                sparksOk ? "ok" : "FAILED", sparks[0], sparks[1], sparks[2]);
        ok = ok && sparksOk;

        // a shock wave makes a bright ring that is the same in all directions; nothing happens far away from it
        postPass.look.glitter = 0.0f;
        postPass.setGround(2, 2, std::vector<SDL_Color>(4, SDL_Color{ 0, 0, 0, 255 }));
        postPass.setWaves({ PostPass::Wave{ 1.0f, 1.0f, 0.5f, 0.15f } });
        pPixels = run(0, 0, 0, nullptr);
        int ring[4] = {};
        int still = 255;
        if(pPixels != nullptr) {
            const auto red = [&](int x, int y) {
                Uint8 r = 0, g = 0, b = 0, a = 0;
                SDL_ReadSurfacePixel(pPixels, x, y, &r, &g, &b, &a);
                return static_cast<int>(r);
            };
            ring[0] = red(32, 64);
            ring[1] = red(95, 64);
            ring[2] = red(64, 32);
            ring[3] = red(64, 95);
            still = std::max(red(64, 64), red(4, 4));
            SDL_DestroySurface(pPixels);
        }
        postPass.setWaves({});

        // above a fire the picture trembles near the fire only; a dust devil is sand in its middle and nothing outside
        SDL_Surface* pCalm = run(0, 0, 0, &square);
        postPass.setHeatSpots({ PostPass::Wave{ 1.0f, 1.0f, 0.6f, 1.0f } });
        postPass.look.fireHeat = 0.3f;
        int trembling = 0;
        int trembleFar = 0;
        for(int i = 0; (i < 4) && (pCalm != nullptr); i++) {
            map.seconds = 120 + i * 0.5;
            SDL_Surface* pHot = run(0, 0, 0, &square);
            for(int y = 0; (pHot != nullptr) && (y < SIZE); y++) {
                for(int x = 0; x < SIZE; x++) {
                    Uint8 a1 = 0, a2 = 0, g = 0, b = 0, a = 0;
                    SDL_ReadSurfacePixel(pCalm, x, y, &a1, &g, &b, &a);
                    SDL_ReadSurfacePixel(pHot, x, y, &a2, &g, &b, &a);
                    if(std::abs(a1 - a2) > 8) {
                        const bool near = (std::abs(x - 64) < 48) && (std::abs(y - 64) < 64);
                        (near ? trembling : trembleFar)++;
                    }
                }
            }
            SDL_DestroySurface(pHot);
        }
        postPass.setHeatSpots({});
        // the wave of a sonic tank ripples the picture in its wake only, not far to its side
        postPass.setSonicWaves({ PostPass::Wave{ 1.6f, 1.0f, 1.0f, 0.0f } });
        int sonicNear = 0, sonicSide = 0;
        SDL_Surface* pSonic = (pCalm != nullptr) ? run(0, 0, 0, &square) : nullptr;
        for(int y = 0; (pSonic != nullptr) && (y < SIZE); y++) {
            for(int x = 0; x < SIZE; x++) {
                Uint8 a1 = 0, a2 = 0, g = 0, b = 0, a = 0;
                SDL_ReadSurfacePixel(pCalm, x, y, &a1, &g, &b, &a);
                SDL_ReadSurfacePixel(pSonic, x, y, &a2, &g, &b, &a);
                if(std::abs(a1 - a2) > 8) {
                    ((std::abs(y - 64) < 40) ? sonicNear : sonicSide)++;
                }
            }
        }
        SDL_DestroySurface(pSonic);
        postPass.setSonicWaves({});
        const bool sonicOk = (sonicNear > 20) && (sonicSide == 0);
        SDL_Log("%s: sonic wave %s, rippled pixels in the wake %d, to the side %d", driver, sonicOk ? "ok" : "FAILED", sonicNear, sonicSide);
        ok = ok && sonicOk;
        SDL_DestroySurface(pCalm);
        postPass.setDustDevils({ PostPass::Wave{ 1.0f, 1.0f, 0.8f, 1.0f } });
        pPixels = run(0, 0, 0, nullptr);
        int devilMiddle = 0;
        int devilOutside = 255;
        if(pPixels != nullptr) {
            Uint8 r = 0, g = 0, b = 0, a = 0;
            SDL_ReadSurfacePixel(pPixels, 64, 64, &r, &g, &b, &a);
            devilMiddle = r;
            SDL_ReadSurfacePixel(pPixels, 64, 4, &r, &g, &b, &a);
            devilOutside = r;
            SDL_ReadSurfacePixel(pPixels, 4, 64, &r, &g, &b, &a);
            devilOutside = std::max(devilOutside, static_cast<int>(r));
            SDL_DestroySurface(pPixels);
        }
        postPass.setDustDevils({});

        // embers glow orange near their center only; a spice bloom lights its tile and nothing far away
        postPass.setEmbers({ PostPass::Wave{ 1.0f, 1.0f, 0.5f, 1.0f } });
        int emberMiddle = 0, emberBlue = 255, emberFar = 255;
        pPixels = run(40, 40, 40, nullptr);
        if(pPixels != nullptr) {
            Uint8 r = 0, g = 0, b = 0, a = 0;
            int maxR = 0, minB = 255;
            for(int y = 56; y < 72; y++) {
                for(int x = 56; x < 72; x++) {
                    SDL_ReadSurfacePixel(pPixels, x, y, &r, &g, &b, &a);
                    if(r > maxR) { maxR = r; minB = b; }
                }
            }
            emberMiddle = maxR;
            emberBlue = minB;
            SDL_ReadSurfacePixel(pPixels, 64, 2, &r, &g, &b, &a);
            emberFar = r;
            SDL_DestroySurface(pPixels);
        }
        postPass.setEmbers({});
        float plain[3];
        constexpr Uint8 gray[3] = { 40, 40, 40 };
        graded(postPass.look, gray, 64.0f, 2.0f, plain);
        postPass.setGround(2, 2, { SDL_Color{ 0, 0, 0, 0 }, SDL_Color{ 0, 0, 0, 255 }, SDL_Color{ 0, 0, 0, 255 }, SDL_Color{ 0, 0, 0, 255 } });
        int bloomLit = 0, bloomFar = 255;
        pPixels = run(40, 40, 40, nullptr);
        if(pPixels != nullptr) {
            Uint8 r = 0, g = 0, b = 0, a = 0;
            SDL_ReadSurfacePixel(pPixels, 20, 20, &r, &g, &b, &a);
            bloomLit = r;
            SDL_ReadSurfacePixel(pPixels, 110, 110, &r, &g, &b, &a);
            bloomFar = r;
            SDL_DestroySurface(pPixels);
        }
        postPass.setGround(2, 2, std::vector<SDL_Color>(4, SDL_Color{ 0, 0, 0, 255 }));
        const int plainRed = static_cast<int>(std::lround(plain[0]));
        const bool glowOk = (emberMiddle > plainRed + 60) && (emberBlue < emberMiddle / 2) && (std::abs(emberFar - plainRed) <= 2)
                            && (bloomLit > plainRed + 8) && (std::abs(bloomFar - static_cast<int>(std::lround(plain[0]))) <= 3);
        SDL_Log("%s: embers and spice bloom %s, ember %d (blue %d), far %d, bloom %d, far %d, without %d", driver, glowOk ? "ok" : "FAILED",
                emberMiddle, emberBlue, emberFar, bloomLit, bloomFar, plainRed);
        ok = ok && glowOk;

        // a sandworm track is a ridge: bright towards the sun in the north-west, dark on the other side, nothing far away
        postPass.setWormTrack({ PostPass::Wave{ 1.0f, 1.0f, 0.5f, 1.0f } });
        int wormSunny = 0, wormShade = 255, wormFar = 255;
        pPixels = run(120, 120, 120, nullptr);
        if(pPixels != nullptr) {
            Uint8 r = 0, g = 0, b = 0, a = 0;
            SDL_ReadSurfacePixel(pPixels, 56, 53, &r, &g, &b, &a);
            wormSunny = r;
            SDL_ReadSurfacePixel(pPixels, 72, 75, &r, &g, &b, &a);      // steepest part of the ridge, away from the sun
            wormShade = r;
            SDL_ReadSurfacePixel(pPixels, 2, 2, &r, &g, &b, &a);
            wormFar = r;
            SDL_DestroySurface(pPixels);
        }
        postPass.setWormTrack({});
        float plainSand[3];
        constexpr Uint8 sandGray[3] = { 120, 120, 120 };
        graded(postPass.look, sandGray, 2.0f, 2.0f, plainSand);
        const int plainSandRed = static_cast<int>(std::lround(plainSand[0]));
        const bool wormOk = (wormSunny > plainSandRed + 12) && (wormShade < plainSandRed - 10) && (std::abs(wormFar - plainSandRed) <= 2);
        SDL_Log("%s: sandworm track %s, sunny side %d, shady side %d, far %d, without %d", driver, wormOk ? "ok" : "FAILED",
                wormSunny, wormShade, wormFar, plainSandRed);
        ok = ok && wormOk;
        const bool fireOk = (trembling > 20) && (trembleFar == 0) && (devilMiddle > 60) && (devilOutside == 0);
        SDL_Log("%s: hot air above fire and dust devil %s, trembling pixels near %d, far %d, devil middle %d, outside %d", driver,
                fireOk ? "ok" : "FAILED", trembling, trembleFar, devilMiddle, devilOutside);
        ok = ok && fireOk;
        const auto ringRange = std::minmax_element(std::begin(ring), std::end(ring));
        const bool waveOk = (*ringRange.first >= 15) && (*ringRange.second - *ringRange.first <= 3) && (still <= 2);
        SDL_Log("%s: shock wave %s, ring %d %d %d %d, middle and far away %d", driver, waveOk ? "ok" : "FAILED",
                ring[0], ring[1], ring[2], ring[3], still);
        ok = ok && waveOk;

        const auto range = std::minmax_element(std::begin(glow), std::end(glow));
        const bool gradeOk = (maxError <= 1) && (*range.first >= 15) && (*range.second - *range.first <= 3) && (far == 0);     // its own result, not that of the tests above
        ok = ok && gradeOk;
        SDL_Log("%s: glow and color grading %s, largest error %d, glow next to a bright square %d %d %d %d, far away %d", driver,
                gradeOk ? "ok" : "FAILED", maxError, glow[0], glow[1], glow[2], glow[3], far);
        SDL_SetRenderTarget(renderer, nullptr);
        SDL_DestroyTexture(pScene);
        return ok;
    }

    /// effects come and go with every new window size: each one has to get its own shader, not the one of an older effect
    bool testNewEffects(SDL_Renderer* renderer, const char* driver) {
        constexpr int ROUNDS = 300;
        int wrong = 0;
        SDL_Texture* pScene = createTarget(renderer, SIZE, SIZE);
        for(int i = 0; i < ROUNDS; i++) {
            SDL_SetRenderTarget(renderer, pScene);
            SDL_SetRenderDrawColor(renderer, SCENE[0], SCENE[1], SCENE[2], SCENE_ALPHA);
            SDL_RenderClear(renderer);
            float want = 0.0f;
            if(i % 2 == 0) {
                LightPass lightPass;
                lightPass.prepare(renderer, SIZE, SIZE, (i % 4 == 0) ? LightQuality::High : LightQuality::Medium);
                lightPass.render(pScene, SDL_FColor{ 0.5f, 0.5f, 0.5f, 1.0f });
                want = SCENE[0] * 0.5f;
            } else {
                PostPass postPass;
                postPass.render(renderer, pScene, SDL_FRect{ 0.0f, 0.0f, SIZE, SIZE }, PostPass::MapView());
                float color[3];
                graded(postPass.look, SCENE, SIZE / 2, SIZE / 2, color);
                want = color[0];
            }
            const SDL_Rect middle = { SIZE / 2, SIZE / 2, 1, 1 };
            SDL_Surface* pPixel = SDL_RenderReadPixels(renderer, &middle);
            Uint8 r = 0, g = 0, b = 0, a = 0;
            if((pPixel == nullptr) || !SDL_ReadSurfacePixel(pPixel, 0, 0, &r, &g, &b, &a) || (std::fabs(r - want) > 2.0f)) {
                wrong++;
            }
            SDL_DestroySurface(pPixel);
        }
        SDL_SetRenderTarget(renderer, nullptr);
        SDL_DestroyTexture(pScene);
        SDL_Log("%s: %d new effects in a row %s, %d wrong", driver, ROUNDS, (wrong == 0) ? "ok" : "FAILED", wrong);
        return (wrong == 0);
    }

    void benchPostPass(SDL_Renderer* renderer, const char* driver, int w, int h) {
        constexpr int FRAMES = 300;
        const SDL_Rect onePixel = { 0, 0, 1, 1 };
        SDL_Texture* pScene = createTarget(renderer, w, h);
        PostPass postPass;
        Uint64 start = 0;
        for(int i = -FRAMES; i < FRAMES; i++) {     // the first half only warms up
            if(i == 0) {
                SDL_DestroySurface(SDL_RenderReadPixels(renderer, &onePixel));
                start = SDL_GetTicksNS();
            }
            SDL_SetRenderTarget(renderer, pScene);
            postPass.render(renderer, pScene, SDL_FRect{ 0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h) }, PostPass::MapView());
            SDL_FlushRenderer(renderer);
        }
        SDL_DestroySurface(SDL_RenderReadPixels(renderer, &onePixel));
        SDL_Log("%s: %dx%d, glow and color grading: %.3f ms per frame", driver, w, h, static_cast<double>(SDL_GetTicksNS() - start) / 1e6 / FRAMES);
        SDL_SetRenderTarget(renderer, nullptr);
        SDL_DestroyTexture(pScene);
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
        ok = testPostPass(renderer, driver) && ok;
        ok = testNewEffects(renderer, driver) && ok;
        if(withBench && ok) {
            bench(renderer, driver);
            benchPostPass(renderer, driver, 2560, 1600);
            benchPostPass(renderer, driver, 3840, 2160);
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
