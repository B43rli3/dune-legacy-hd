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
#include <misc/MemoryLog.h>
#include <shaders/scene_light_relief.frag.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace {
    struct SceneLightUniforms {         // same layout as cbuffer SceneLight
        float ambient[3];
        float lightStrength;
    };
    static_assert(sizeof(SceneLightUniforms) == 16, "must match the shader");

    /// scene = scene * (1 + light), keeps the alpha channel of the scene
    SDL_BlendMode brightenMode() {
        return SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_DST_COLOR, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD,
                                          SDL_BLENDFACTOR_ZERO, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD);
    }

    /// scene = scene * color, keeps the alpha channel of the scene
    SDL_BlendMode multiplyMode() {
        return SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_DST_COLOR, SDL_BLENDFACTOR_ZERO, SDL_BLENDOPERATION_ADD,
                                          SDL_BLENDFACTOR_ZERO, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD);
    }

    /// target = target + texture in all four channels
    SDL_BlendMode sumMode() {
        return SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD,
                                          SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD);
    }

    /// target = target * (1 - opacity) in all four channels
    SDL_BlendMode eraseMode() {
        return SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_ZERO, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD,
                                          SDL_BLENDFACTOR_ZERO, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD);
    }

    bool isNeutral(const SDL_FColor& ambient) {
        return (ambient.r == 1.0f) && (ambient.g == 1.0f) && (ambient.b == 1.0f);
    }
}

LightQuality LightPass::qualityFromName(const std::string& name) {
    static constexpr struct { const char* name; LightQuality quality; } names[] = {
        { "off", LightQuality::Off }, { "low", LightQuality::Low }, { "medium", LightQuality::Medium }, { "high", LightQuality::High }
    };
    for(const auto& entry : names) {
        if(SDL_strcasecmp(name.c_str(), entry.name) == 0) {
            return entry.quality;
        }
    }
    return LightQuality::Auto;
}

bool LightPass::prepare(SDL_Renderer* newRenderer, int sceneWidth, int sceneHeight, LightQuality wanted) {
    vertices.clear();
    surfaces.clear();
    if((renderer == newRenderer) && (width == sceneWidth) && (height == sceneHeight) && (wantedQuality == wanted)) {
        return isActive();
    }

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
    } else if(create(LightQuality::High) && (quality == LightQuality::High)) {
        const double ms = measure();
        const LightQuality best = (ms < 0.0) ? LightQuality::Low : (ms < 1.5) ? LightQuality::High : (ms < 3.0) ? LightQuality::Medium : LightQuality::Low;
        SDL_Log("Light: %.2f ms in %dx%d, quality level %d", ms, width, height, static_cast<int>(best));
        if(best != quality) {
            create(best);
        }
    }
    return isActive();
}

bool LightPass::create(LightQuality newQuality) {
    releaseTextures();
    quality = LightQuality::Off;
    if((newQuality <= LightQuality::Off) || (width <= 0) || (height <= 0) || !createShape()) {
        return false;
    }

    if(newQuality > LightQuality::Low) {
        const int divisor = (newQuality == LightQuality::High) ? 2 : 4;
        const int mapWidth = std::max(1, width / divisor);
        const int mapHeight = std::max(1, height / divisor);
        lightMap = MemoryLog::track(MemoryLog::Category::Screen, SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, mapWidth, mapHeight));
        if((newQuality == LightQuality::High) && (lightMap != nullptr) && createRelief(mapWidth, mapHeight)) {
            quality = newQuality;
            return true;
        }
        if((lightMap != nullptr) && effect.create(renderer, SHADER_CODE(scene_light_frag), { lightMap }, 1)) {
            quality = newQuality;
            return true;
        }
        SDL_Log("Light: the shader is not available, quality level %d", static_cast<int>(LightQuality::Low));
    }

    // the software renderer cannot multiply
    if(!SDL_SetTextureBlendMode(shape, brightenMode())) {
        SDL_Log("Light: not available with the renderer '%s'", SDL_GetRendererName(renderer));
        return false;
    }
    quality = LightQuality::Low;
    return true;
}

void LightPass::releaseTextures() {
    effect.destroy();
    for(SDL_Texture** ppTexture : { &shape, &lightMap, &directionShape, &directionMap, &normalMap, &spareScene }) {
        if(*ppTexture != nullptr) {
            SDL_DestroyTexture(*ppTexture);
            *ppTexture = nullptr;
        }
    }
}

void LightPass::destroy() {
    releaseTextures();
    vertices.clear();
    surfaces.clear();
    quality = LightQuality::Off;
    wantedQuality = LightQuality::Off;
    renderer = nullptr;
    width = 0;
    height = 0;
}

bool LightPass::createRelief(int mapWidth, int mapHeight) {
    constexpr int SIZE = 64;
    constexpr float HEIGHT = 0.35f;     // of the light above the ground, 1 = its radius
    std::vector<Uint8> pixels(static_cast<size_t>(SIZE) * SIZE * 4, 0);
    for(int y = 0; y < SIZE; y++) {
        for(int x = 0; x < SIZE; x++) {
            const float nx = (x + 0.5f) / (SIZE/2) - 1.0f;
            const float ny = (y + 0.5f) / (SIZE/2) - 1.0f;
            const float falloff = std::max(0.0f, 1.0f - std::sqrt(nx*nx + ny*ny) * 1.04f);
            const float brightness = std::min(1.0f, falloff * falloff);
            // direction from this point to the light; the y axis of the picture points south
            const float length = std::sqrt(nx*nx + ny*ny + HEIGHT*HEIGHT);
            const float east = -nx / length;
            const float north = ny / length;
            const float parts[4] = { 1.0f + east, 1.0f - east, 1.0f + north, 1.0f - north };
            for(int i = 0; i < 4; i++) {
                pixels[(static_cast<size_t>(y) * SIZE + x) * 4 + i] = static_cast<Uint8>(std::lround(255.0f * brightness * parts[i] * 0.5f));
            }
        }
    }
    directionShape = MemoryLog::track(MemoryLog::Category::Screen, SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, SIZE, SIZE));
    // 16 bits per channel: 8 are too coarse to calculate a direction, and many strong lights may overlap
    const SDL_PropertiesID properties = SDL_CreateProperties();
    SDL_SetNumberProperty(properties, SDL_PROP_TEXTURE_CREATE_FORMAT_NUMBER, SDL_PIXELFORMAT_RGBA64_FLOAT);
    SDL_SetNumberProperty(properties, SDL_PROP_TEXTURE_CREATE_ACCESS_NUMBER, SDL_TEXTUREACCESS_TARGET);
    SDL_SetNumberProperty(properties, SDL_PROP_TEXTURE_CREATE_WIDTH_NUMBER, mapWidth);
    SDL_SetNumberProperty(properties, SDL_PROP_TEXTURE_CREATE_HEIGHT_NUMBER, mapHeight);
    SDL_SetNumberProperty(properties, SDL_PROP_TEXTURE_CREATE_COLORSPACE_NUMBER, SDL_COLORSPACE_SRGB);   // no conversion of the numbers
    directionMap = MemoryLog::track(MemoryLog::Category::Screen, SDL_CreateTextureWithProperties(renderer, properties));
    SDL_DestroyProperties(properties);
    normalMap = MemoryLog::track(MemoryLog::Category::Screen, SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, width, height));
    if((directionShape != nullptr) && (directionMap != nullptr) && (normalMap != nullptr)
       && SDL_UpdateTexture(directionShape, nullptr, pixels.data(), SIZE * 4)
       && effect.create(renderer, SHADER_CODE(scene_light_relief_frag), { lightMap, directionMap, normalMap }, 1)) {
        SDL_SetTextureScaleMode(directionShape, SDL_SCALEMODE_LINEAR);
        return true;
    }
    SDL_Log("Light: walls are lit from all sides: %s", SDL_GetError());
    for(SDL_Texture** ppTexture : { &directionShape, &directionMap, &normalMap }) {
        if(*ppTexture != nullptr) {
            SDL_DestroyTexture(*ppTexture);
            *ppTexture = nullptr;
        }
    }
    return false;
}

bool LightPass::createShape() {
    constexpr int SIZE = 64;
    std::vector<Uint8> pixels(static_cast<size_t>(SIZE) * SIZE * 4, 255);
    for(int y = 0; y < SIZE; y++) {
        for(int x = 0; x < SIZE; x++) {
            const float nx = (x + 0.5f) / (SIZE/2) - 1.0f;
            const float ny = (y + 0.5f) / (SIZE/2) - 1.0f;
            const float falloff = std::max(0.0f, 1.0f - std::sqrt(nx*nx + ny*ny) * 1.04f);
            const auto value = static_cast<Uint8>(std::lround(255.0f * std::min(1.0f, falloff * falloff)));
            std::fill_n(&pixels[(static_cast<size_t>(y) * SIZE + x) * 4], 3, value);
        }
    }
    shape = MemoryLog::track(MemoryLog::Category::Screen, SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, SIZE, SIZE));
    if((shape == nullptr) || !SDL_UpdateTexture(shape, nullptr, pixels.data(), SIZE * 4)) {
        return false;
    }
    SDL_SetTextureScaleMode(shape, SDL_SCALEMODE_LINEAR);
    return true;
}

void LightPass::addLight(float x, float y, float radius, float r, float g, float b) {
    if(!isActive() || (x + radius <= 0.0f) || (y + radius <= 0.0f) || (x - radius >= width) || (y - radius >= height)) {
        return;
    }
    const SDL_FColor color = { r, g, b, 1.0f };
    vertices.push_back({ { x - radius, y - radius }, color, { 0.0f, 0.0f } });
    vertices.push_back({ { x + radius, y - radius }, color, { 1.0f, 0.0f } });
    vertices.push_back({ { x + radius, y + radius }, color, { 1.0f, 1.0f } });
    vertices.push_back({ { x - radius, y + radius }, color, { 0.0f, 1.0f } });
}

void LightPass::addSurfaces(const std::vector<LitSurface>& newSurfaces) {
    if(wantsSurfaces()) {
        surfaces.insert(surfaces.end(), newSurfaces.begin(), newSurfaces.end());
    }
}

void LightPass::renderDirections() {
    std::vector<SDL_Vertex> quads = vertices;
    for(SDL_Vertex& vertex : quads) {
        const float brightness = std::max({ vertex.color.r, vertex.color.g, vertex.color.b });
        vertex.color = { brightness, brightness, brightness, brightness };
    }
    SDL_SetRenderTarget(renderer, directionMap);
    SDL_SetRenderScale(renderer, 1.0f, 1.0f);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 0);
    SDL_RenderClear(renderer);
    SDL_SetRenderScale(renderer, static_cast<float>(directionMap->w) / width, static_cast<float>(directionMap->h) / height);
    drawQuads(directionShape, quads, sumMode());
}

void LightPass::renderNormals() {
    SDL_SetRenderTarget(renderer, normalMap);
    SDL_SetRenderScale(renderer, 1.0f, 1.0f);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 0);
    SDL_RenderClear(renderer);
    if(std::none_of(surfaces.begin(), surfaces.end(), [](const LitSurface& s) { return s.hasNormals; })) {
        return;
    }
    for(const LitSurface& surface : surfaces) {
        SDL_BlendMode oldMode = SDL_BLENDMODE_BLEND;
        float oldAlpha = 1.0f;
        SDL_GetTextureBlendMode(surface.texture, &oldMode);
        SDL_GetTextureAlphaModFloat(surface.texture, &oldAlpha);
        SDL_SetTextureBlendMode(surface.texture, surface.hasNormals ? SDL_BLENDMODE_BLEND : eraseMode());
        SDL_SetTextureAlphaModFloat(surface.texture, surface.alpha);
        SDL_RenderTexture(renderer, surface.texture, &surface.source, &surface.dest);
        SDL_SetTextureAlphaModFloat(surface.texture, oldAlpha);
        SDL_SetTextureBlendMode(surface.texture, oldMode);
    }
}

bool LightPass::drawQuads(SDL_Texture* texture, const std::vector<SDL_Vertex>& quads, SDL_BlendMode blendMode) {
    const size_t numIndices = quads.size() / 4 * 6;
    while(indices.size() < numIndices) {
        const int first = static_cast<int>(indices.size() / 6 * 4);
        for(const int offset : { 0, 1, 2, 0, 2, 3 }) {
            indices.push_back(first + offset);
        }
    }
    return SDL_SetTextureBlendMode(texture, blendMode)
           && SDL_RenderGeometry(renderer, texture, quads.data(), static_cast<int>(quads.size()), indices.data(), static_cast<int>(numIndices));
}

bool LightPass::render(SDL_Texture*& scene, const SDL_FColor& ambient) {
    if(!isActive() || (vertices.empty() && isNeutral(ambient))) {
        return false;
    }
    float scaleX = 1.0f;
    float scaleY = 1.0f;
    SDL_GetRenderScale(renderer, &scaleX, &scaleY);
    Uint8 r, g, b, a;
    SDL_GetRenderDrawColor(renderer, &r, &g, &b, &a);
    SDL_BlendMode drawBlendMode = SDL_BLENDMODE_NONE;
    SDL_GetRenderDrawBlendMode(renderer, &drawBlendMode);

    const bool changed = (quality == LightQuality::Low) ? renderDirect(scene, ambient) : renderWithShader(scene, ambient);

    SDL_SetRenderDrawBlendMode(renderer, drawBlendMode);
    SDL_SetRenderDrawColor(renderer, r, g, b, a);
    SDL_SetRenderTarget(renderer, scene);
    SDL_SetRenderScale(renderer, scaleX, scaleY);
    return changed;
}

bool LightPass::renderDirect(SDL_Texture* scene, const SDL_FColor& ambient) {
    if(!SDL_SetRenderTarget(renderer, scene)) {
        return false;
    }
    SDL_SetRenderScale(renderer, 1.0f, 1.0f);
    bool changed = false;
    if(!isNeutral(ambient)) {
        SDL_SetRenderDrawBlendMode(renderer, multiplyMode());
        SDL_SetRenderDrawColorFloat(renderer, ambient.r, ambient.g, ambient.b, 1.0f);
        changed = SDL_RenderFillRect(renderer, nullptr);
    }
    if(!vertices.empty()) {
        // the output of a pixel is cut off at 1, so one light can at most double the brightness here
        for(SDL_Vertex& vertex : vertices) {
            vertex.color.r *= LIGHT_STRENGTH;
            vertex.color.g *= LIGHT_STRENGTH;
            vertex.color.b *= LIGHT_STRENGTH;
        }
        changed = drawQuads(shape, vertices, brightenMode()) || changed;
        vertices.clear();
    }
    return changed;
}

bool LightPass::renderWithShader(SDL_Texture*& scene, const SDL_FColor& ambient) {
    if(spareScene == nullptr) {
        spareScene = MemoryLog::track(MemoryLog::Category::Screen, SDL_CreateTexture(renderer, scene->format, SDL_TEXTUREACCESS_TARGET, width, height));
        if(spareScene == nullptr) {
            return false;
        }
    }

    if(!SDL_SetRenderTarget(renderer, lightMap)) {
        return false;
    }
    SDL_SetRenderScale(renderer, 1.0f, 1.0f);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
    if(!vertices.empty()) {
        SDL_SetRenderScale(renderer, static_cast<float>(lightMap->w) / width, static_cast<float>(lightMap->h) / height);
        drawQuads(shape, vertices, SDL_BLENDMODE_ADD);
        SDL_SetRenderScale(renderer, 1.0f, 1.0f);
        if(normalMap != nullptr) {
            renderDirections();
            renderNormals();
        }
    }

    const SceneLightUniforms uniforms = { { ambient.r, ambient.g, ambient.b }, static_cast<float>(LIGHT_STRENGTH) };
    if(!SDL_SetRenderTarget(renderer, spareScene) || !effect.setUniforms(0, &uniforms, sizeof(uniforms)) || !effect.begin()) {
        return false;
    }
    SDL_SetRenderScale(renderer, 1.0f, 1.0f);
    SDL_BlendMode blendMode = SDL_BLENDMODE_NONE;
    SDL_ScaleMode scaleMode = SDL_SCALEMODE_LINEAR;
    SDL_GetTextureBlendMode(scene, &blendMode);
    SDL_GetTextureScaleMode(scene, &scaleMode);
    SDL_SetTextureBlendMode(scene, SDL_BLENDMODE_NONE);
    const bool drawn = SDL_RenderTexture(renderer, scene, nullptr, nullptr);
    effect.end();
    SDL_SetTextureBlendMode(scene, blendMode);
    if(drawn) {
        SDL_SetTextureBlendMode(spareScene, blendMode);
        SDL_SetTextureScaleMode(spareScene, scaleMode);
        std::swap(scene, spareScene);
    }
    return drawn;
}

double LightPass::measure() {
    SDL_Texture* oldTarget = SDL_GetRenderTarget(renderer);
    SDL_Texture* scene = MemoryLog::track(MemoryLog::Category::Screen, SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, width, height));
    if(scene == nullptr) {
        return -1.0;
    }
    const auto run = [&](int passes) {
        const Uint64 start = SDL_GetTicksNS();
        for(int i = 0; i < passes; i++) {
            if(!render(scene, SDL_FColor{ 0.9f, 0.9f, 0.9f, 1.0f })) {
                return -1.0;
            }
        }
        // reading a pixel back waits until the graphics card has finished
        const SDL_Rect onePixel = { 0, 0, 1, 1 };
        SDL_Surface* pPixel = SDL_RenderReadPixels(renderer, &onePixel);
        const bool ok = (pPixel != nullptr);
        SDL_DestroySurface(pPixel);
        return ok ? static_cast<double>(SDL_GetTicksNS() - start) / 1e6 / passes : -1.0;
    };
    // the first passes also build the pipeline
    run(2);
    double ms = run(2);
    // an idle graphics card needs a moment to speed up: the fastest of several runs counts
    for(int i = 0; (i < 6) && (ms >= 1.0) && (ms < 20.0); i++) {
        ms = std::min(ms, run(8));
    }
    SDL_SetRenderTarget(renderer, oldTarget);
    SDL_DestroyTexture(scene);
    if(spareScene != nullptr) {     // may have another pixel format than the real scene
        SDL_DestroyTexture(spareScene);
        spareScene = nullptr;
    }
    return ms;
}
