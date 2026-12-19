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
#include <HDIcons.h>

#include <algorithm>
#include <cmath>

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

/// HD cursor of `points` window units; on high density displays (Retina) with a sharper alternate image in real pixels
SDL_Cursor* createHDCursor(HDIcon icon, float points) {
    float density = (window != nullptr) ? SDL_GetWindowPixelDensity(window) : 1.0f;
    if(density <= 0.0f) {
        density = 1.0f;
    }
    const int size = std::max(8, static_cast<int>(std::lround(points)));
    sdl2::surface_ptr surface = renderHDIcon(icon, size);
    if(!surface) {
        return nullptr;
    }
    if(density > 1.01f) {
        if(sdl2::surface_ptr sharp = renderHDIcon(icon, static_cast<int>(std::lround(size * density)))) {
            SDL_AddSurfaceAlternateImage(surface.get(), sharp.get());
        }
    }
    const SDL_FPoint hotspot = getHDIconHotspot(icon);
    return SDL_CreateColorCursor(surface.get(), static_cast<int>(hotspot.x * size), static_cast<int>(hotspot.y * size));
}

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
        // HD cursors: 26 points at scale 1 (the classic arrow is 16 pixels); sharp alternate image on Retina
        const float points = 26.0f * scale;
        newCache.normal = createHDCursor(HDIcon::Arrow, points);
        newCache.move = createHDCursor(HDIcon::Move, points);
        newCache.attack = createHDCursor(HDIcon::Attack, points);
        newCache.capture = createHDCursor(HDIcon::Capture, points);
        newCache.carryallDrop = createHDCursor(HDIcon::CarryallDrop, points);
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
