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
#include <FileClasses/FileManager.h>
#include <FileClasses/HDSprite.h>
#include <FileClasses/INIFile.h>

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

/// file name of the Grafik cursor art for an HD cursor icon (data/hd/ui/hud/cursors/<name>.png)
const char* getCursorArtName(HDIcon icon) {
    switch(icon) {
        case HDIcon::Arrow:         return "arrow";
        case HDIcon::Move:          return "move";
        case HDIcon::Attack:        return "attack";
        case HDIcon::Capture:       return "capture";
        case HDIcon::CarryallDrop:  return "carryalldrop";
        default:                    return nullptr;
    }
}

/// Grafik cursor art: the decoded picture and its click point as a fraction of the picture size
struct CursorArt {
    HDImage image;
    SDL_FPoint hotspot = { 0.0f, 0.0f };
};

/// loads hd/ui/hud/cursors/<name>.png; the click point comes from cursors.ini [<name>] HotX/HotY in pixels of the picture
/// (default: the fallback icon's click point). Returns false if there is no art.
bool loadCursorArt(HDIcon icon, CursorArt& art) {
    const char* name = getCursorArtName(icon);
    const std::string file = std::string("hd/ui/hud/cursors/") + (name != nullptr ? name : "") + ".png";
    if((name == nullptr) || !pFileManager->exists(file)) {
        return false;
    }
    try {
        sdl2::RWops_ptr rw = pFileManager->openFile(file);
        ByteBuffer data;
        const Sint64 size = SDL_GetIOSize(rw.get());
        if(size > 0) {
            data.resize(static_cast<size_t>(size));
            if(sdl3::readIO(rw.get(), data.data(), data.size(), 1) != 1) {
                data.clear();
            }
        }
        art.image = HDSpriteUtil::decodePNG(data);
        if(art.image.empty()) {
            return false;
        }
        art.hotspot = getHDIconHotspot(icon);
        if(pFileManager->exists("hd/ui/hud/cursors/cursors.ini")) {
            INIFile ini(pFileManager->openFile("hd/ui/hud/cursors/cursors.ini").get());
            art.hotspot.x = static_cast<float>(ini.getDoubleValue(name, "HotX", art.hotspot.x * art.image.width)) / art.image.width;
            art.hotspot.y = static_cast<float>(ini.getDoubleValue(name, "HotY", art.hotspot.y * art.image.height)) / art.image.height;
        }
        art.hotspot.x = std::clamp(art.hotspot.x, 0.0f, 1.0f);
        art.hotspot.y = std::clamp(art.hotspot.y, 0.0f, 1.0f);
        return true;
    } catch(std::exception& e) {
        SDL_Log("Warning: cursor art %s could not be loaded: %s", file.c_str(), e.what());
        return false;
    }
}

/// the cursor art smoothly scaled to `size` pixels wide (height keeps the aspect ratio)
sdl2::surface_ptr scaleCursorArt(const CursorArt& art, int size) {
    sdl2::surface_ptr source{ SDL_CreateSurfaceFrom(art.image.width, art.image.height, SDL_PIXELFORMAT_RGBA32, const_cast<Uint8*>(art.image.pixels.data()), art.image.width * 4) };
    if(!source) {
        return nullptr;
    }
    const int height = std::max(1, size * art.image.height / art.image.width);
    return sdl2::surface_ptr{ SDL_ScaleSurface(source.get(), size, height, SDL_SCALEMODE_LINEAR) };
}

/// HD cursor of `points` window units; on high density displays (Retina) with a sharper alternate image in real pixels.
/// Uses the Grafik art from hd/ui/hud/cursors if present, otherwise the drawn icon.
SDL_Cursor* createHDCursor(HDIcon icon, float points) {
    float density = (window != nullptr) ? SDL_GetWindowPixelDensity(window) : 1.0f;
    if(density <= 0.0f) {
        density = 1.0f;
    }
    const int size = std::max(8, static_cast<int>(std::lround(points)));
    const int sharpSize = static_cast<int>(std::lround(size * density));
    CursorArt art;
    const bool hasArt = loadCursorArt(icon, art);
    sdl2::surface_ptr surface = hasArt ? scaleCursorArt(art, size) : renderHDIcon(icon, size);
    if(!surface) {
        return nullptr;
    }
    if(density > 1.01f) {
        if(sdl2::surface_ptr sharp = hasArt ? scaleCursorArt(art, sharpSize) : renderHDIcon(icon, sharpSize)) {
            SDL_AddSurfaceAlternateImage(surface.get(), sharp.get());
        }
    }
    const SDL_FPoint hotspot = hasArt ? art.hotspot : getHDIconHotspot(icon);
    return SDL_CreateColorCursor(surface.get(), static_cast<int>(hotspot.x * surface->w), static_cast<int>(hotspot.y * surface->h));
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

    // switch to the matching new cursor before the old ones are destroyed: SDL falls back to the system arrow when the
    // current cursor is destroyed, and nobody sets it again in the menus
    if(SDL_Cursor* pCurrent = SDL_GetCursor()) {
        SDL_Cursor* pReplacement = nullptr;
        if(pCurrent == cursorCache.normal) pReplacement = newCache.normal;
        else if(pCurrent == cursorCache.move) pReplacement = newCache.move;
        else if(pCurrent == cursorCache.attack) pReplacement = newCache.attack;
        else if(pCurrent == cursorCache.capture) pReplacement = newCache.capture;
        else if(pCurrent == cursorCache.carryallDrop) pReplacement = newCache.carryallDrop;
        if(pReplacement != nullptr) {
            SDL_SetCursor(pReplacement);
        }
    }

    freeCursorCache(cursorCache);
    cursorCache = newCache;
    SDL_Log("Mouse cursor scale: %.2f (%s)", scale, hd ? "HD" : "classic");
    return cursorCache;
}
}

namespace {
/// Re-applies the game cursor after the window system may have replaced it with its own arrow (macOS does that after
/// full screen switches, focus changes, Mission Control or the menu bar / Dock showing up in full screen)
bool SDLCALL cursorEventWatch(void* /*userdata*/, SDL_Event* event) {
    switch(event->type) {
        case SDL_EVENT_WINDOW_SHOWN:
        case SDL_EVENT_WINDOW_EXPOSED:
        case SDL_EVENT_WINDOW_RESIZED:
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
        case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
        case SDL_EVENT_WINDOW_RESTORED:
        case SDL_EVENT_WINDOW_MAXIMIZED:
        case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
        case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
        case SDL_EVENT_WINDOW_FOCUS_GAINED:
        case SDL_EVENT_WINDOW_MOUSE_ENTER:
            CursorManager::refreshCursor();
            break;
#ifdef __APPLE__
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
            CursorManager::refreshCursor();
            break;
        case SDL_EVENT_MOUSE_MOTION: {
            // macOS does not always honour the cursor of the window (e.g. after the menu bar slid in, or while a
            // button is held): renew it now and then while the mouse moves
            static Uint64 lastRefresh = 0;
            const Uint64 now = SDL_GetTicks();
            if(now - lastRefresh >= 250) {
                lastRefresh = now;
                CursorManager::refreshCursor();
            }
        } break;
#endif
        default:
            break;
    }
    return true;
}
}

void CursorManager::refreshCursor() {
    // rebuild the cursors if the window moved to a display with another scale; the current one is swapped over
    getCursorCache();
    // SDL_SetCursor() with the current cursor does nothing; nullptr makes SDL show the current cursor again
    // (on macOS this renews the cursor area of the window)
    SDL_SetCursor(nullptr);
}

void CursorManager::installEventWatch() {
    static bool added = false;
    if(!added) {
        added = SDL_AddEventWatch(cursorEventWatch, nullptr);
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
        SDL_SetCursor(nullptr);     // shows it again even if it was already the current cursor (e.g. on a new window)
    }
}

void CursorManager::freeCursors() {
    freeCursorCache(cursorCache);
}

void CursorManager::cleanup() {
    if(initialized) {
        // back to the menus: no attack or move cursor left over from the game
        showNormalCursor();
    }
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
