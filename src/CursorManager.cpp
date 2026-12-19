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
#include <CursorManager.h>
#include <FileClasses/GFXManager.h>
#include <globals.h>
#include <Game.h>
#include <ObjectManager.h>
#include <units/UnitBase.h>
#include <structures/StructureBase.h>
#include <structures/Palace.h>
#include <HDUI.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

namespace {
struct CursorCache {
    SDL_Cursor* normal = nullptr;
    SDL_Cursor* move = nullptr;
    SDL_Cursor* attack = nullptr;
    SDL_Cursor* capture = nullptr;
    SDL_Cursor* carryallDrop = nullptr;
    float scale = 0.0f;     ///< size of the cursors relative to the original graphics, 0 = not created yet
    bool hd = false;        ///< drawn HD cursors instead of the classic pictures
};

CursorCache cursorCache;

void freeCursorCache(CursorCache& cache) {
    for(SDL_Cursor* pCursor : { cache.normal, cache.move, cache.attack, cache.capture, cache.carryallDrop }) {
        if(pCursor != nullptr) {
            SDL_DestroyCursor(pCursor);
        }
    }
    cache = CursorCache();
}

/// The system draws the cursor, so the logical size of the renderer does not apply to it. Returns the size of a logical
/// pixel in window units (pixels on Windows and Linux, points on macOS, the same units a cursor is measured in).
float getCursorScale() {
    int windowW = 0;
    int windowH = 0;
    if(window != nullptr) {
        SDL_GetWindowSize(window, &windowW, &windowH);
    }
    if(windowW <= 0 || windowH <= 0 || settings.video.width <= 0 || settings.video.height <= 0) {
        return 1.0f;
    }

    const float scale = std::min(static_cast<float>(windowW) / settings.video.width, static_cast<float>(windowH) / settings.video.height);
    return std::max(1.0f, scale);
}

inline Uint32 getPixelValue(SDL_Surface* surface, int x, int y) {
    const Uint8* p = static_cast<const Uint8*>(surface->pixels) + y * surface->pitch + x * SDL_BYTESPERPIXEL(surface->format);
    switch(SDL_BYTESPERPIXEL(surface->format)) {
        case 1:
            return *p;
        case 2:
            return *reinterpret_cast<const Uint16*>(p);
        case 3:
            #if SDL_BYTEORDER == SDL_BIG_ENDIAN
                return p[0] << 16 | p[1] << 8 | p[2];
            #else
                return p[0] | (p[1] << 8) | (p[2] << 16);
            #endif
        case 4:
            return *reinterpret_cast<const Uint32*>(p);
        default:
            return 0;
    }
}

SDL_Point findTopLeftOpaquePixel(SDL_Surface* surface) {
    SDL_Point hotspot{surface->w / 2, surface->h / 2};

    Uint32 colorKey = 0;
    const bool hasColorKey = SDL_GetSurfaceColorKey(surface, &colorKey);

    const bool needsLock = SDL_MUSTLOCK(surface);
    if(needsLock) {
        if(!SDL_LockSurface(surface)) {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "CursorManager: Failed to lock cursor surface: %s", SDL_GetError());
            return hotspot;
        }
    }

    for(int y = 0; y < surface->h; ++y) {
        for(int x = 0; x < surface->w; ++x) {
            Uint32 pixel = getPixelValue(surface, x, y);
            if(!hasColorKey || pixel != colorKey) {
                hotspot.x = x;
                hotspot.y = y;
                if(needsLock) {
                    SDL_UnlockSurface(surface);
                }
                SDL_LogVerbose(SDL_LOG_CATEGORY_APPLICATION, "CursorManager: detected arrow hotspot at (%d,%d)", hotspot.x, hotspot.y);
                return hotspot;
            }
        }
    }

    if(needsLock) {
        SDL_UnlockSurface(surface);
    }

    return hotspot;
}
}

namespace {
/// creates a cursor from a color-keyed surface, enlarged by scale; hard pixel edges like the rest of the classic graphics
SDL_Cursor* createScaledCursor(SDL_Surface* surface, SDL_Point hotspot, float scale) {
    if(surface == nullptr) {
        return nullptr;
    }

    const int width = std::max(1, static_cast<int>(std::lround(surface->w * scale)));
    const int height = std::max(1, static_cast<int>(std::lround(surface->h * scale)));
    sdl2::surface_ptr scaled{ sdl3::createRGBSurfaceWithFormat(0, width, height, 32, SDL_PIXELFORMAT_ARGB8888) };
    if(scaled == nullptr || !SDL_LockSurface(surface)) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "CursorManager: Failed to scale cursor: %s", SDL_GetError());
        return SDL_CreateColorCursor(surface, hotspot.x, hotspot.y);
    }

    Uint32 colorKey = 0;
    const bool hasColorKey = SDL_GetSurfaceColorKey(surface, &colorKey);

    for(int y = 0; y < height; ++y) {
        Uint32* pRow = reinterpret_cast<Uint32*>(static_cast<Uint8*>(scaled->pixels) + y * scaled->pitch);
        for(int x = 0; x < width; ++x) {
            const Uint32 pixel = getPixelValue(surface, x * surface->w / width, y * surface->h / height);
            Uint8 r = 0;
            Uint8 g = 0;
            Uint8 b = 0;
            Uint8 a = 0;
            if(!hasColorKey || pixel != colorKey) {
                sdl3::getRGBA(pixel, surface, &r, &g, &b, &a);
            }
            pRow[x] = sdl3::mapRGBA(scaled, r, g, b, a);
        }
    }
    SDL_UnlockSurface(surface);

    return SDL_CreateColorCursor(scaled.get(), hotspot.x * width / surface->w, hotspot.y * height / surface->h);
}

SDL_Cursor* createCenteredCursor(unsigned int uiGraphicID, float scale) {
    SDL_Surface* surface = pGFXManager->getUIGraphicSurface(uiGraphicID);
    return (surface != nullptr) ? createScaledCursor(surface, SDL_Point{ surface->w / 2, surface->h / 2 }, scale) : nullptr;
}

/*
    HD cursors (only with the HD look): drawn here from distance fields, so they are smooth at every size and need no art.
    Style of the HD UI: sandstone arrow with a dark outline and a soft shadow, colored rings for the commands.
    Shapes are given in a 32 x 32 design box.
*/
namespace hdcursor {

struct V2 { float x, y; };

inline float length(float x, float y) { return std::sqrt(x * x + y * y); }

/// distance to a segment minus the radius (a capsule)
float capsule(V2 p, V2 a, V2 b, float r) {
    const float px = p.x - a.x;
    const float py = p.y - a.y;
    const float bx = b.x - a.x;
    const float by = b.y - a.y;
    const float h = std::clamp((px * bx + py * by) / std::max(bx * bx + by * by, 1e-6f), 0.0f, 1.0f);
    return length(px - bx * h, py - by * h) - r;
}

float ring(V2 p, V2 c, float radius, float width) {
    return std::abs(length(p.x - c.x, p.y - c.y) - radius) - width / 2.0f;
}

float disc(V2 p, V2 c, float radius) {
    return length(p.x - c.x, p.y - c.y) - radius;
}

/// signed distance to a closed polygon (negative inside)
float polygon(V2 p, const std::vector<V2>& v) {
    float d = 1e9f;
    bool inside = false;
    for(size_t i = 0, j = v.size() - 1; i < v.size(); j = i++) {
        d = std::min(d, capsule(p, v[j], v[i], 0.0f));
        if(((v[i].y > p.y) != (v[j].y > p.y)) && (p.x < (v[j].x - v[i].x) * (p.y - v[i].y) / (v[j].y - v[i].y) + v[i].x)) {
            inside = !inside;
        }
    }
    return inside ? -d : d;
}

struct Style {
    SDL_Color top;          ///< fill color at the top of the shape
    SDL_Color bottom;       ///< fill color at the bottom
    float outline;          ///< dark outline width in design units
};

using Shape = std::function<float(V2)>;

/// renders the shape into a surface of size x size pixels: soft shadow, dark outline, fill with a vertical gradient
sdl2::surface_ptr render(const Shape& shape, const Style& style, int size) {
    sdl2::surface_ptr surface{ sdl3::createRGBSurfaceWithFormat(0, size, size, 32, SDL_PIXELFORMAT_ARGB8888) };
    if(!surface || !SDL_LockSurface(surface.get())) {
        return nullptr;
    }
    const float unit = 32.0f / size;        // design units per pixel
    const SDL_Color outline = { 8, 9, 11, 255 };
    for(int y = 0; y < size; y++) {
        Uint32* pRow = reinterpret_cast<Uint32*>(static_cast<Uint8*>(surface->pixels) + y * surface->pitch);
        for(int x = 0; x < size; x++) {
            const V2 p = { (x + 0.5f) * unit, (y + 0.5f) * unit };
            const float d = shape(p);
            const float fill = std::clamp(0.5f - d / unit, 0.0f, 1.0f);
            const float line = std::clamp(0.5f - (d - style.outline) / unit, 0.0f, 1.0f);
            const float dShadow = shape(V2{ p.x - 0.8f, p.y - 1.2f }) - style.outline;
            const float shadow = 0.45f * std::clamp(1.0f - dShadow / 2.2f, 0.0f, 1.0f);

            // gradient over the design box; a little light on the upper edge of the fill
            const float t = std::clamp(p.y / 32.0f, 0.0f, 1.0f);
            float r = style.top.r + (style.bottom.r - style.top.r) * t;
            float g = style.top.g + (style.bottom.g - style.top.g) * t;
            float b = style.top.b + (style.bottom.b - style.top.b) * t;
            const float rim = std::clamp(1.0f + (d + 1.0f) * 0.8f, 0.0f, 1.0f) * (shape(V2{ p.x, p.y - 1.0f }) > d ? 0.0f : 0.25f);
            r += (255.0f - r) * rim;
            g += (255.0f - g) * rim;
            b += (255.0f - b) * rim;

            // composite: shadow, then outline over it, then fill over that (premultiplied)
            float outA = shadow;
            float outR = 0.0f, outG = 0.0f, outB = 0.0f;
            const auto over = [&](float cr, float cg, float cb, float a) {
                outR = cr * a + outR * (1.0f - a);
                outG = cg * a + outG * (1.0f - a);
                outB = cb * a + outB * (1.0f - a);
                outA = a + outA * (1.0f - a);
            };
            over(outline.r, outline.g, outline.b, line);
            over(r, g, b, fill);

            const float inv = outA > 0.0f ? 1.0f / outA : 0.0f;
            pRow[x] = sdl3::mapRGBA(surface.get(), static_cast<Uint8>(std::clamp(outR * inv, 0.0f, 255.0f)),
                                    static_cast<Uint8>(std::clamp(outG * inv, 0.0f, 255.0f)),
                                    static_cast<Uint8>(std::clamp(outB * inv, 0.0f, 255.0f)),
                                    static_cast<Uint8>(std::clamp(outA * 255.0f, 0.0f, 255.0f)));
        }
    }
    SDL_UnlockSurface(surface.get());
    return surface;
}

SDL_Color shade(SDL_Color c, float f) {
    return SDL_Color{ static_cast<Uint8>(std::clamp(c.r * f, 0.0f, 255.0f)), static_cast<Uint8>(std::clamp(c.g * f, 0.0f, 255.0f)),
                      static_cast<Uint8>(std::clamp(c.b * f, 0.0f, 255.0f)), 255 };
}

Style commandStyle(SDL_Color c) {
    return Style{ shade(c, 1.15f), shade(c, 0.8f), 1.3f };
}

/**
    Creates a cursor of `points` window units from the shape. On high density displays (Retina) the surface gets a
    sharper alternate image in real pixels.
*/
SDL_Cursor* create(const Shape& shape, const Style& style, V2 hotspot, float points) {
    float density = (window != nullptr) ? SDL_GetWindowPixelDensity(window) : 1.0f;
    if(density <= 0.0f) {
        density = 1.0f;
    }
    const int size = std::max(8, static_cast<int>(std::lround(points)));
    sdl2::surface_ptr surface = render(shape, style, size);
    if(!surface) {
        return nullptr;
    }
    if(density > 1.01f) {
        sdl2::surface_ptr sharp = render(shape, style, static_cast<int>(std::lround(size * density)));
        if(sharp) {
            SDL_AddSurfaceAlternateImage(surface.get(), sharp.get());
        }
    }
    return SDL_CreateColorCursor(surface.get(), static_cast<int>(hotspot.x * size / 32.0f), static_cast<int>(hotspot.y * size / 32.0f));
}

/// four chevrons pointing at the center
float moveShape(V2 p) {
    const V2 c = { 16.0f, 16.0f };
    float d = disc(p, c, 2.2f);
    for(int i = 0; i < 4; i++) {
        const float a = i * 1.5707963f;
        const float ca = std::cos(a);
        const float sa = std::sin(a);
        const auto at = [&](float along, float across) { return V2{ c.x + ca * along - sa * across, c.y + sa * along + ca * across }; };
        d = std::min(d, capsule(p, at(7.0f, 0.0f), at(12.0f, 5.0f), 1.5f));
        d = std::min(d, capsule(p, at(7.0f, 0.0f), at(12.0f, -5.0f), 1.5f));
    }
    return d;
}

/// ring with four ticks and a dot: attack
float attackShape(V2 p) {
    const V2 c = { 16.0f, 16.0f };
    float d = std::min(ring(p, c, 8.5f, 2.6f), disc(p, c, 1.8f));
    d = std::min(d, capsule(p, V2{ 16.0f, 2.5f }, V2{ 16.0f, 9.5f }, 1.3f));
    d = std::min(d, capsule(p, V2{ 16.0f, 22.5f }, V2{ 16.0f, 29.5f }, 1.3f));
    d = std::min(d, capsule(p, V2{ 2.5f, 16.0f }, V2{ 9.5f, 16.0f }, 1.3f));
    d = std::min(d, capsule(p, V2{ 22.5f, 16.0f }, V2{ 29.5f, 16.0f }, 1.3f));
    return d;
}

/// corner brackets around a dot: capture (engineers)
float captureShape(V2 p) {
    float d = disc(p, V2{ 16.0f, 16.0f }, 2.6f);
    for(const auto& [sx, sy] : { std::pair{ -1.0f, -1.0f }, { 1.0f, -1.0f }, { -1.0f, 1.0f }, { 1.0f, 1.0f } }) {
        const V2 corner = { 16.0f + sx * 11.0f, 16.0f + sy * 11.0f };
        d = std::min(d, capsule(p, corner, V2{ corner.x - sx * 6.0f, corner.y }, 1.4f));
        d = std::min(d, capsule(p, corner, V2{ corner.x, corner.y - sy * 6.0f }, 1.4f));
    }
    return d;
}

/// arrow down into a ring: carryall drop
float dropShape(V2 p) {
    float d = ring(p, V2{ 16.0f, 20.0f }, 8.0f, 2.2f);
    d = std::min(d, capsule(p, V2{ 16.0f, 3.0f }, V2{ 16.0f, 19.0f }, 1.5f));
    d = std::min(d, capsule(p, V2{ 16.0f, 20.5f }, V2{ 11.0f, 15.0f }, 1.5f));
    d = std::min(d, capsule(p, V2{ 16.0f, 20.5f }, V2{ 21.0f, 15.0f }, 1.5f));
    return d;
}

float arrowShape(V2 p) {
    static const std::vector<V2> arrow = { { 3.0f, 2.5f }, { 3.0f, 24.0f }, { 8.5f, 19.0f }, { 12.5f, 27.5f },
                                           { 16.5f, 25.8f }, { 12.6f, 17.6f }, { 19.8f, 17.6f } };
    return polygon(p, arrow) - 0.4f;
}

void createAll(CursorCache& cache, float scale, HDUI& ui) {
    const float points = 26.0f * scale;     // the classic arrow is 16 pixels at scale 1; the HD shapes are drawn in a 32 box with a margin
    const SDL_Color sandHi = ui.getColor("sand_hi");
    const SDL_Color sand = ui.getColor("sand");
    cache.normal = create(arrowShape, Style{ shade(sandHi, 1.12f), shade(sand, 0.92f), 1.4f }, V2{ 3.0f, 2.5f }, points);
    cache.move = create(moveShape, commandStyle(ui.getColor("ok")), V2{ 16.0f, 16.0f }, points);
    cache.attack = create(attackShape, commandStyle(ui.getColor("bad")), V2{ 16.0f, 16.0f }, points);
    cache.capture = create(captureShape, commandStyle(ui.getColor("warn")), V2{ 16.0f, 16.0f }, points);
    cache.carryallDrop = create(dropShape, commandStyle(SDL_Color{ 120, 200, 255, 255 }), V2{ 16.0f, 20.0f }, points);
}

} // namespace hdcursor

/// (re)creates the cursors if the window scale or the look (classic / HD) has changed
CursorCache& getCursorCache() {
    const float scale = getCursorScale();
    HDUI* pUI = HDUI::get();
    const bool hd = (pUI != nullptr);
    if((pGFXManager == nullptr) || ((cursorCache.scale == scale) && (cursorCache.hd == hd))) {
        return cursorCache;
    }

    CursorCache newCache;
    newCache.scale = scale;
    newCache.hd = hd;
    if(hd) {
        hdcursor::createAll(newCache, scale, *pUI);
    }
    // classic pictures (also for any HD cursor that could not be created)
    if(newCache.normal == nullptr) {
        if(SDL_Surface* normalSurface = pGFXManager->getUIGraphicSurface(UI_CursorNormal)) {
            newCache.normal = createScaledCursor(normalSurface, findTopLeftOpaquePixel(normalSurface), scale);
        }
    }
    if(newCache.move == nullptr) newCache.move = createCenteredCursor(UI_CursorMove_Zoomlevel0, scale);
    if(newCache.attack == nullptr) newCache.attack = createCenteredCursor(UI_CursorAttack_Zoomlevel0, scale);
    if(newCache.capture == nullptr) newCache.capture = createCenteredCursor(UI_CursorCapture_Zoomlevel0, scale);
    if(newCache.carryallDrop == nullptr) newCache.carryallDrop = createCenteredCursor(UI_CursorCarryallDrop_Zoomlevel0, scale);

    freeCursorCache(cursorCache);
    cursorCache = newCache;
    SDL_Log("Mouse cursor scale: %.2f (%s)", scale, hd ? "HD" : "classic");
    return cursorCache;
}
}

CursorManager::CursorManager() : initialized(false) {
}

CursorManager::~CursorManager() {
    cleanup();
}

void CursorManager::initialize() {
    if (initialized) {
        return;
    }

    showNormalCursor();
    initialized = true;
}

void CursorManager::showNormalCursor() {
    if(SDL_Cursor* pCursor = getCursorCache().normal) {
        SDL_SetCursor(pCursor);
        SDL_ShowCursor();
    }
}

void CursorManager::freeCursors() {
    freeCursorCache(cursorCache);
}

void CursorManager::cleanup() {
    initialized = false;
}

void CursorManager::setCursorMode(int mode) {
    if (!initialized) {
        return;
    }

    const CursorCache& cache = getCursorCache();
    SDL_Cursor* cursorToSet = nullptr;

    switch (mode) {
        case Game::CursorMode_Move:
            cursorToSet = cache.move;
            break;
        case Game::CursorMode_Attack:
            cursorToSet = cache.attack;
            break;
        case Game::CursorMode_Capture:
            cursorToSet = cache.capture;
            break;
        case Game::CursorMode_CarryallDrop:
            cursorToSet = cache.carryallDrop;
            break;
        default:
            break;
    }

    if (cursorToSet == nullptr) {
        cursorToSet = cache.normal;
    }

    if (cursorToSet) {
        SDL_SetCursor(cursorToSet);
    }
}

bool CursorManager::canSetCursorMode(int mode, const std::vector<Uint32>& selectedObjects) {
    if (selectedObjects.empty()) {
        return mode == Game::CursorMode_Normal || mode == Game::CursorMode_Placing;
    }

    for (Uint32 objectID : selectedObjects) {
        ObjectBase* pObject = currentGame->getObjectManager().getObject(objectID);
        if (!pObject) {
            continue;
        }

        switch (mode) {
            case Game::CursorMode_Move:
                if (pObject->isAUnit() && (pObject->getOwner() == pLocalHouse) && pObject->isRespondable()) {
                    return true;
                }
                break;
            case Game::CursorMode_Attack:
                if (pObject->isAUnit() && (pObject->getOwner() == pLocalHouse) && pObject->isRespondable() && pObject->canAttack()) {
                    return true;
                } else if ((pObject->getItemID() == Structure_Palace) && 
                          ((pObject->getOwner()->getHouseID() == HOUSE_HARKONNEN) || (pObject->getOwner()->getHouseID() == HOUSE_SARDAUKAR))) {
                    Palace* pPalace = static_cast<Palace*>(pObject);
                    if (pPalace->isSpecialWeaponReady()) {
                        return true;
                    }
                }
                break;
            case Game::CursorMode_Capture:
                if (pObject->isAUnit() && (pObject->getOwner() == pLocalHouse) && pObject->isRespondable() && pObject->canAttack() && pObject->isInfantry()) {
                    return true;
                }
                break;
            case Game::CursorMode_CarryallDrop:
                if (pObject->isAUnit() && (pObject->getOwner() == pLocalHouse) && pObject->isRespondable()) {
                    return true;
                }
                break;
            case Game::CursorMode_Normal:
            case Game::CursorMode_Placing:
                return true;
        }
    }

    return false;
}
