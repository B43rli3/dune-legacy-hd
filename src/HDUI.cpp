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

#include <HDUI.h>

#include <globals.h>
#include <misc/MemoryLog.h>
#include <Game.h>
#include <House.h>

#include <FileClasses/FileManager.h>
#include <FileClasses/HDSprite.h>
#include <FileClasses/INIFile.h>
#include <SoundPlayer.h>
#include <misc/DrawingRectHelper.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace {
    std::unique_ptr<HDUI> instance;
    bool loadFailed = false;

    constexpr int LEVEL_FACTOR[3] = { 1, 2, 4 };
    constexpr const char* LEVEL_DIR[3] = { "x1", "x2", "x4" };
    constexpr size_t TEXT_CACHE_SIZE = 256;

    ByteBuffer readWholeFile(const std::string& filename) {
        sdl2::RWops_ptr rw = pFileManager->openFile(filename);
        ByteBuffer data;
        const Sint64 size = SDL_GetIOSize(rw.get());
        if(size > 0) {
            data.resize(static_cast<size_t>(size));
            if(sdl3::readIO(rw.get(), data.data(), data.size(), 1) != 1) {
                data.clear();
            }
        }
        return data;
    }

    sdl2::texture_ptr loadTexture(const std::string& filename) {
        const bool bJPEG = (filename.size() > 4) && (filename.compare(filename.size() - 4, 4, ".jpg") == 0);
        const HDImage img = bJPEG ? HDSpriteUtil::decodeJPEG(readWholeFile(filename)) : HDSpriteUtil::decodePNG(readWholeFile(filename));
        if(img.empty()) {
            throw std::runtime_error("cannot decode " + filename);
        }
        sdl2::texture_ptr tex{ MemoryLog::track(MemoryLog::Category::UserInterface, SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, img.width, img.height)) };
        if(!tex || !SDL_UpdateTexture(tex.get(), nullptr, img.pixels.data(), img.width * 4)) {
            throw std::runtime_error(std::string("cannot create a texture for ") + filename + ": " + SDL_GetError());
        }
        SDL_SetTextureBlendMode(tex.get(), SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(tex.get(), SDL_SCALEMODE_LINEAR);
        return tex;
    }

    SDL_Color parseColor(const std::string& hex) {
        SDL_Color c{ 255, 255, 255, 255 };
        // ui.ini writes colors without '#' (the INI reader treats '#' as a comment)
        const std::string digits = (!hex.empty() && hex[0] == '#') ? hex.substr(1) : hex;
        if(digits.size() == 6) {
            const unsigned long v = std::stoul(digits, nullptr, 16);
            c.r = static_cast<Uint8>((v >> 16) & 0xFF);
            c.g = static_cast<Uint8>((v >> 8) & 0xFF);
            c.b = static_cast<Uint8>(v & 0xFF);
        }
        return c;
    }

    void parsePair(const std::string& s, float& a, float& b) {
        const size_t comma = s.find(',');
        a = std::stof(s.substr(0, comma));
        b = (comma == std::string::npos) ? a : std::stof(s.substr(comma + 1));
    }
}

HDUI* HDUI::get() {
    if(!settings.video.hdGraphics || loadFailed || renderer == nullptr) {
        return nullptr;
    }
    if(!instance) {
        std::unique_ptr<HDUI> pKit(new HDUI());
        if(!pKit->load()) {
            loadFailed = true;
            return nullptr;
        }
        instance = std::move(pKit);
    }
    return instance.get();
}

void HDUI::shutdown() {
    instance.reset();
}

bool HDUI::load() {
    static constexpr const char* NAMES[NUM_PARTS] = {
        "panel", "field", "tooltip", "plate_sand", "bar_track", "bar_fill", "divider",
        "button_normal", "button_hover", "button_pressed", "button_disabled",
        "slot_normal", "slot_hover", "slot_ready", "slot_disabled"
    };

    try {
        if(!pFileManager->exists("hd/ui/ui.ini")) {
            return false;
        }
        INIFile ini(pFileManager->openFile("hd/ui/ui.ini").get());

        for(int i = 0; i < NUM_PARTS; i++) {
            PartInfo& p = parts[i];
            p.name = NAMES[i];
            parsePair(ini.getStringValue(p.name, "Size", "48,48"), p.w, p.h);
            parsePair(ini.getStringValue(p.name, "Border", "12"), p.borderX, p.borderY);
            p.content = static_cast<float>(ini.getIntValue(p.name, "Content", 4));
            for(int level = 0; level < 3; level++) {
                const std::string dir = std::string("hd/ui/") + LEVEL_DIR[level] + "/";
                p.base[level] = loadTexture(dir + p.name + ".png");
                if(pFileManager->exists(dir + p.name + "_glow.png")) {
                    p.glow[level] = loadTexture(dir + p.name + "_glow.png");
                    SDL_SetTextureBlendMode(p.glow[level].get(), SDL_BLENDMODE_ADD);
                }
            }
        }
        for(int level = 0; level < 3; level++) {
            const std::string dir = std::string("hd/ui/") + LEVEL_DIR[level] + "/";
            grainMetal[level] = loadTexture(dir + "grain_metal.png");
            grainSand[level] = loadTexture(dir + "grain_sand.png");
        }

        for(const char* name : { "outline", "steel_hi", "steel", "steel_lo", "groove", "panel", "panel_lo", "field",
                                 "sand_hi", "sand", "sand_lo", "text", "text_dim", "text_sand", "ok", "warn", "bad" }) {
            colors[name] = parseColor(ini.getStringValue("Colors", name, "ffffff"));
        }
        static constexpr const char* HOUSE_KEYS[6] = { "harkonnen", "atreides", "ordos", "fremen", "sardaukar", "mercenary" };
        for(int h = 0; h < 6; h++) {
            houseGlow[h] = parseColor(ini.getStringValue("Glow", HOUSE_KEYS[h], "ffffff"));
        }

        fontData[Title] = readWholeFile("hd/ui/fonts/Rajdhani-Bold.ttf");
        fontData[Body] = readWholeFile("hd/ui/fonts/Exo2-SemiBold.ttf");
        if(fontData[Title].empty() || fontData[Body].empty()) {
            throw std::runtime_error("the UI fonts are missing");
        }
    } catch(std::exception& e) {
        SDL_Log("Warning: HD user interface is off, using the classic look: %s", e.what());
        return false;
    }
    SDL_Log("HD user interface loaded");
    return true;
}

float HDUI::physicalScale() const {
    // physical pixels per logical pixel: the render scale (screen texture) times the logical presentation
    float sx = 1.0f;
    float sy = 1.0f;
    SDL_GetRenderScale(renderer, &sx, &sy);
    float scale = std::max(sx, sy);
    int lw = 0;
    int lh = 0;
    SDL_RendererLogicalPresentation mode = SDL_LOGICAL_PRESENTATION_DISABLED;
    if(SDL_GetRenderLogicalPresentation(renderer, &lw, &lh, &mode) && mode != SDL_LOGICAL_PRESENTATION_DISABLED && lw > 0 && lh > 0
       && SDL_GetRenderTarget(renderer) == nullptr) {
        int ow = 0;
        int oh = 0;
        if(SDL_GetCurrentRenderOutputSize(renderer, &ow, &oh) && ow > 0 && oh > 0) {
            scale *= std::min(static_cast<float>(ow) / lw, static_cast<float>(oh) / lh);
        }
    }
    return std::max(1.0f, scale);
}

int HDUI::pickLevel() const {
    const float s = physicalScale();
    return (s <= 1.0f) ? 0 : (s <= 2.0f) ? 1 : 2;
}

void HDUI::drawPart(Part part, const SDL_FRect& rect, SDL_Color glow) {
    if(part < 0 || part >= NUM_PARTS || rect.w <= 0.0f || rect.h <= 0.0f) {
        return;
    }
    // ducal style (HUD art from Grafik): leather, sandstone and brass replace the dark metal parts wherever they are used
    // (menus, dialogs, tooltips, buttons), so the menus match the side bar; without the art the metal parts are drawn
    if(drawDucalPart(part, rect)) {
        return;
    }

    PartInfo& p = parts[part];
    const int level = pickLevel();
    const float f = static_cast<float>(LEVEL_FACTOR[level]);

    // small widgets (classic buttons are often only 16-24 px high) get thinner borders
    float fit = 1.0f;
    if(p.borderX > 0.0f) fit = std::min(fit, rect.w / (2.0f * p.borderX));
    if(p.borderY > 0.0f) fit = std::min(fit, rect.h / (2.0f * p.borderY));
    fit = std::max(fit, 0.25f);

    const float bx = p.borderX * f;
    const float by = p.borderY * f;
    if(part == Panel) {
        // the panel image is slightly transparent (alpha 229): bars must hide what is under them (QS)
        const float inset = 6.0f * fit;
        const SDL_FRect inner = { rect.x + inset, rect.y + inset, rect.w - 2.0f * inset, rect.h - 2.0f * inset };
        const SDL_Color c = getColor("panel_lo");
        SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, 255);
        SDL_RenderFillRect(renderer, &inner);
    }
    SDL_RenderTexture9Grid(renderer, p.base[level].get(), nullptr, bx, bx, by, by, fit / f, &rect);

    // grain: tiled, never stretched
    SDL_Texture* pGrain = nullptr;
    float inset = 0.0f;
    if(part == Panel) { pGrain = grainMetal[level].get(); inset = 9.0f; }
    else if(part == PlateSand) { pGrain = grainSand[level].get(); inset = 2.0f; }
    if(pGrain != nullptr) {
        inset *= fit;
        const SDL_FRect inner = { rect.x + inset, rect.y + inset, rect.w - 2.0f * inset, rect.h - 2.0f * inset };
        if(inner.w > 0.0f && inner.h > 0.0f) {
            SDL_RenderTextureTiled(renderer, pGrain, nullptr, 1.0f / f, &inner);
        }
    }

    if(glow.a > 0 && p.glow[level]) {
        SDL_Texture* pGlow = p.glow[level].get();
        SDL_SetTextureColorMod(pGlow, glow.r, glow.g, glow.b);
        SDL_SetTextureAlphaMod(pGlow, glow.a);
        SDL_RenderTexture9Grid(renderer, pGlow, nullptr, bx, bx, by, by, fit / f, &rect);
    }
}

TTF_Font* HDUI::getFont(Font font, int pixelSize) {
    pixelSize = std::clamp(pixelSize, 6, 400);
    const int key = static_cast<int>(font) * 1000 + pixelSize;
    auto iter = fonts.find(key);
    if(iter != fonts.end()) {
        return iter->second.get();
    }
    const ByteBuffer& data = fontData[font];
    TTF_Font* pFont = TTF_OpenFontIO(SDL_IOFromConstMem(data.data(), data.size()), true, static_cast<float>(pixelSize));
    if(pFont == nullptr) {
        SDL_Log("Warning: HD UI font cannot be opened: %s", SDL_GetError());
        return nullptr;
    }
    fonts[key].reset(pFont);
    return pFont;
}

float HDUI::getTextWidth(const std::string& text, Font font, float sizePx) {
    const float s = physicalScale();
    TTF_Font* pFont = getFont(font, static_cast<int>(std::lround(sizePx * s)));
    int w = 0;
    int h = 0;
    if(pFont == nullptr || text.empty() || !TTF_GetStringSize(pFont, text.c_str(), 0, &w, &h)) {
        return 0.0f;
    }
    return static_cast<float>(w) / s;
}

float HDUI::drawText(const std::string& text, Font font, float sizePx, SDL_Color color, const SDL_FRect& rect, Align align) {
    if(text.empty()) {
        return 0.0f;
    }
    const float s = physicalScale();
    const int pixelSize = static_cast<int>(std::lround(sizePx * s));
    const std::string key = std::to_string(static_cast<int>(font)) + "|" + std::to_string(pixelSize) + "|" + text;

    auto iter = textCache.find(key);
    if(iter == textCache.end()) {
        TTF_Font* pFont = getFont(font, pixelSize);
        if(pFont == nullptr) {
            return 0.0f;
        }
        // rendered in white, the color comes from the color mod: one texture for every color
        sdl2::surface_ptr pSurface{ TTF_RenderText_Blended(pFont, text.c_str(), 0, SDL_Color{ 255, 255, 255, 255 }) };
        if(!pSurface) {
            return 0.0f;
        }
        CachedText cached;
        cached.tex.reset(MemoryLog::track(MemoryLog::Category::UserInterface, SDL_CreateTextureFromSurface(renderer, pSurface.get())));
        if(!cached.tex) {
            return 0.0f;
        }
        SDL_SetTextureScaleMode(cached.tex.get(), SDL_SCALEMODE_LINEAR);
        cached.w = static_cast<float>(pSurface->w);
        cached.h = static_cast<float>(pSurface->h);
        if(textCache.size() >= TEXT_CACHE_SIZE) {
            textCache.erase(textCacheOrder.front());
            textCacheOrder.pop_front();
        }
        textCacheOrder.push_back(key);
        iter = textCache.emplace(key, std::move(cached)).first;
    }

    const CachedText& t = iter->second;
    const float w = t.w / s;
    const float h = t.h / s;
    float x = rect.x;
    if(align == Align::Center) {
        x = rect.x + (rect.w - w) / 2.0f;
    } else if(align == Align::Right) {
        x = rect.x + rect.w - w;
    }
    // whole physical pixels keep the glyphs sharp
    const SDL_FRect dest = { std::round(x * s) / s, std::round((rect.y + (rect.h - h) / 2.0f) * s) / s, w, h };
    SDL_SetTextureColorMod(t.tex.get(), color.r, color.g, color.b);
    SDL_SetTextureAlphaMod(t.tex.get(), color.a);
    SDL_RenderTexture(renderer, t.tex.get(), nullptr, &dest);
    return w;
}

namespace {
    /// one soft ring band: transparent - solid - transparent across the given thickness
    void drawRingBand(float cx, float cy, float rx, float ry, float thickness, SDL_FColor solid) {
        constexpr int SEGMENTS = 56;
        const SDL_FColor clear = { solid.r, solid.g, solid.b, 0.0f };
        const float half = thickness / 2.0f;
        std::vector<SDL_Vertex> vertices;
        std::vector<int> indices;
        vertices.reserve(SEGMENTS * 4);
        for(int i = 0; i < SEGMENTS; i++) {
            const float a = 6.2831853f * static_cast<float>(i) / SEGMENTS;
            const float c = std::cos(a);
            const float s = std::sin(a);
            const float yScale = ry / std::max(rx, 1.0f);
            // outer edge (clear), solid band outside and inside, inner edge (clear): a solid core with soft edges
            for(const auto& [offset, col] : { std::pair<float, SDL_FColor>{ half + 1.0f, clear }, { half * 0.5f, solid },
                                              { -half * 0.5f, solid }, { -half - 1.0f, clear } }) {
                vertices.push_back({ { cx + (rx + offset) * c, cy + (ry + offset * yScale) * s }, col, { 0.0f, 0.0f } });
            }
        }
        for(int i = 0; i < SEGMENTS; i++) {
            const int a = i * 4;
            const int b = ((i + 1) % SEGMENTS) * 4;
            for(int band = 0; band < 3; band++) {
                indices.insert(indices.end(), { a + band, b + band, a + band + 1, a + band + 1, b + band, b + band + 1 });
            }
        }
        SDL_RenderGeometry(renderer, nullptr, vertices.data(), static_cast<int>(vertices.size()), indices.data(), static_cast<int>(indices.size()));
    }
}

void HDUI::drawSelectionRing(float cx, float cy, float rx, float ry, SDL_Color color) {
    // a dark outline under a bright band: readable on light sand and on dark rock (QS)
    const float thickness = std::clamp(rx * 0.09f, 1.8f, 4.0f);
    drawRingBand(cx, cy, rx, ry, thickness + 2.5f, SDL_FColor{ 0.03f, 0.035f, 0.045f, 0.75f });
    drawRingBand(cx, cy, rx, ry, thickness, SDL_FColor{ color.r / 255.0f, color.g / 255.0f, color.b / 255.0f, color.a / 255.0f });
}

void HDUI::drawSelectionBrackets(const SDL_FRect& rect, SDL_Color color) {
    const float len = std::max(4.0f, std::min(rect.w, rect.h) * 0.18f);
    const float t = 1.5f;
    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
    const SDL_FRect bars[8] = {
        { rect.x, rect.y, len, t }, { rect.x, rect.y, t, len },
        { rect.x + rect.w - len, rect.y, len, t }, { rect.x + rect.w - t, rect.y, t, len },
        { rect.x, rect.y + rect.h - t, len, t }, { rect.x, rect.y + rect.h - len, t, len },
        { rect.x + rect.w - len, rect.y + rect.h - t, len, t }, { rect.x + rect.w - t, rect.y + rect.h - len, t, len },
    };
    SDL_RenderFillRects(renderer, bars, 8);
}

Uint32 HDUI::hoveredObjectID = 0;

HDUI::ObjectState& HDUI::getObjectState(Uint32 objectID) {
    const Uint64 now = SDL_GetTicks();
    if(objectStates.size() > 1500) {
        // forget objects that were not drawn for a while (destroyed, out of view)
        for(auto it = objectStates.begin(); it != objectStates.end(); ) {
            it = (now - it->second.lastSeen > 3000) ? objectStates.erase(it) : std::next(it);
        }
    }
    ObjectState& state = objectStates[objectID];
    if(now - state.lastSeen > 1000) {
        state.trail = -1.0f;    // not seen for a while: start fresh
    }
    state.lastSeen = now;
    return state;
}

float HDUI::getHealthTrail(Uint32 objectID, float health) {
    ObjectState& state = getObjectState(objectID);
    const Uint64 now = SDL_GetTicks();
    if(state.trail < 0.0f || health >= state.trail) {
        state.trail = health;
        state.lastHealth = health;
        state.trailHold = now;
        state.trailUpdate = now;
        return health;
    }
    if(health < state.lastHealth) {
        state.trailHold = now;      // another hit: hold the trail again
    }
    state.lastHealth = health;
    // hold the trail for 0.4 s after the last hit, then let it run down to the health
    const float dt = std::clamp(static_cast<float>(now - state.trailUpdate) / 1000.0f, 0.0f, 0.1f);
    state.trailUpdate = now;
    if(now - state.trailHold > 400) {
        state.trail = std::max(health, state.trail - dt * 0.6f);
    }
    return state.trail;
}

float HDUI::getSelectionPop(Uint32 objectID) {
    ObjectState& state = getObjectState(objectID);
    const Uint64 now = SDL_GetTicks();
    if(now - state.selectSeen > 150) {
        state.selectStart = now;     // newly selected
    }
    state.selectSeen = now;
    const float t = std::clamp(static_cast<float>(now - state.selectStart) / 220.0f, 0.0f, 1.0f);
    const float ease = 1.0f - (1.0f - t) * (1.0f - t);
    return 1.25f - 0.25f * ease;
}

void HDUI::drawStatusBar(const SDL_FRect& rect, float fraction, SDL_Color color, float trail) {
    fraction = std::clamp(fraction, 0.0f, 1.0f);
    const SDL_Color dark = getColor("outline");
    SDL_SetRenderDrawColor(renderer, dark.r, dark.g, dark.b, 210);
    const SDL_FRect back = { rect.x - 1.0f, rect.y - 1.0f, rect.w + 2.0f, rect.h + 2.0f };
    SDL_RenderFillRect(renderer, &back);
    if(trail > fraction) {
        // recent damage: a light part that runs down after a moment
        SDL_SetRenderDrawColor(renderer, 255, 236, 190, 220);
        const SDL_FRect lost = { rect.x + rect.w * fraction, rect.y, rect.w * (std::min(trail, 1.0f) - fraction), rect.h };
        SDL_RenderFillRect(renderer, &lost);
    }
    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, 255);
    const SDL_FRect fill = { rect.x, rect.y, rect.w * fraction, rect.h };
    SDL_RenderFillRect(renderer, &fill);
    // segments every 5 logical pixels, like StarCraft's health chunks
    SDL_SetRenderDrawColor(renderer, dark.r, dark.g, dark.b, 160);
    for(float x = rect.x + 5.0f; x < rect.x + rect.w * fraction - 0.5f; x += 5.0f) {
        const SDL_FRect gap = { x, rect.y, 0.6f, rect.h };
        SDL_RenderFillRect(renderer, &gap);
    }
}

SDL_Color HDUI::getHealthColor(float fraction) const {
    // same thresholds as the classic colors (BADLYDAMAGEDRATIO 0.5, HEAVILYDAMAGEDRATIO 0.25)
    return getColor((fraction >= 0.5f) ? "ok" : (fraction >= 0.25f) ? "warn" : "bad");
}

SDL_FPoint HDUI::getLogicalScreenSize() {
    // in a game the GUI draws into screenTexture with a render scale, the renderer then reports the texture size
    const SDL_Rect r = getRendererSize();
    const float s = (screenTexture != nullptr && SDL_GetRenderTarget(renderer) == screenTexture) ? screenTextureScale : 1.0f;
    return { r.w / s, r.h / s };
}

void HDUI::drawTooltip(const std::string& text, float x, float y, float anchorX, float anchorY, float screenW, float screenH) {
    constexpr float fontSize = 13.0f;
    const float inset = getContentInset(Tooltip);
    const float w = getTextWidth(text, Body, fontSize) + 2.0f * inset + 4.0f;
    const float h = fontSize * 1.4f + 2.0f * inset;
    SDL_FRect rect = { x - anchorX * w, y - anchorY * h, w, h };
    rect.x = std::clamp(rect.x, 0.0f, std::max(0.0f, screenW - w));
    rect.y = std::clamp(rect.y, 0.0f, std::max(0.0f, screenH - h));
    SDL_Color glow = getGlowColor();
    glow.a = 90;
    drawPart(Tooltip, rect, glow);
    drawText(text, Body, fontSize, getColor("text"), rect, Align::Center);
}

SDL_Color HDUI::getColor(const std::string& name) const {
    auto iter = colors.find(name);
    return (iter != colors.end()) ? iter->second : SDL_Color{ 255, 255, 255, 255 };
}

SDL_Color HDUI::getRelationColor(const House* owner) const {
    if(owner == nullptr || pLocalHouse == nullptr || owner == pLocalHouse) {
        return getColor("ok");
    }
    if(owner->getTeamID() == pLocalHouse->getTeamID()) {
        auto iter = colors.find("ally");
        return (iter != colors.end()) ? iter->second : SDL_Color{ 242, 210, 74, 255 };
    }
    return getColor("bad");
}

SDL_Color HDUI::getGlowColor(int house) const {
    if(house < 0 && currentGame != nullptr && pLocalHouse != nullptr) {
        house = pLocalHouse->getHouseID();
    }
    if(house >= 0 && house < static_cast<int>(houseGlow.size())) {
        return houseGlow[house];
    }
    return getColor("sand_hi");
}

const char* HDUI::getHudIconName(HDIcon icon) {
    switch(icon) {
        case HDIcon::Move:          return "icons/move";
        case HDIcon::Attack:        return "icons/attack";
        case HDIcon::Capture:       return "icons/capture";
        case HDIcon::CarryallDrop:  return "icons/carryalldrop";
        case HDIcon::Return:        return "icons/return";
        case HDIcon::Deploy:        return "icons/deploy";
        case HDIcon::Destruct:      return "icons/destruct";
        case HDIcon::Repair:        return "icons/repair";
        case HDIcon::Guard:         return "icons/guard";
        case HDIcon::AreaGuard:     return "icons/areaguard";
        case HDIcon::Stop:          return "icons/stop";
        case HDIcon::Ambush:        return "icons/ambush";
        case HDIcon::Hunt:          return "icons/hunt";
        case HDIcon::Retreat:       return "icons/retreat";
        case HDIcon::Check:         return "icons/check";
        case HDIcon::Chevron:       return "icons/chevron_down";
        case HDIcon::ChevronUp:     return "icons/chevron_up";
        case HDIcon::Exit:          return "icons/exit";
        case HDIcon::NewMap:        return "icons/newmap";
        case HDIcon::Load:          return "icons/load";
        case HDIcon::Save:          return "icons/save";
        case HDIcon::Undo:          return "icons/undo";
        case HDIcon::Redo:          return "icons/redo";
        case HDIcon::Players:       return "icons/players";
        case HDIcon::Settings:      return "icons/settings";
        case HDIcon::Choam:         return "icons/choam";
        case HDIcon::Teams:         return "icons/teams";
        case HDIcon::MirrorNone:        return "icons/mirror_none";
        case HDIcon::MirrorHorizontal:  return "icons/mirror_horizontal";
        case HDIcon::MirrorVertical:    return "icons/mirror_vertical";
        case HDIcon::MirrorBoth:        return "icons/mirror_both";
        case HDIcon::MirrorPoint:       return "icons/mirror_point";
        default:                    return nullptr;
    }
}

void HDUI::drawIcon(HDIcon icon, const SDL_FRect& rect, bool dimmed) {
    if(const char* hudName = getHudIconName(icon)) {
        // HUD variant A: engraved brass command symbols (Grafik), square and centered
        if(const HudArt* pArt = getHudArt(hudName)) {
            const float side = std::min(rect.w, rect.h);
            const SDL_FRect dest = { rect.x + (rect.w - side) / 2.0f, rect.y + (rect.h - side) / 2.0f, side, side };
            drawHud(hudName, dest, dimmed ? SDL_Color{ 120, 120, 120, 150 } : SDL_Color{ 255, 255, 255, 255 });
            return;
        }
    }
    const float side = std::min(rect.w, rect.h);
    const int pixelSize = std::max(8, static_cast<int>(std::lround(side * physicalScale())));
    const int key = static_cast<int>(icon) * 10000 + pixelSize;
    auto iter = iconCache.find(key);
    if(iter == iconCache.end()) {
        sdl2::surface_ptr surface = renderHDIcon(icon, pixelSize);
        sdl2::texture_ptr tex{ surface ? MemoryLog::track(MemoryLog::Category::UserInterface, SDL_CreateTextureFromSurface(renderer, surface.get())) : nullptr };
        if(tex) {
            SDL_SetTextureBlendMode(tex.get(), SDL_BLENDMODE_BLEND);
            SDL_SetTextureScaleMode(tex.get(), SDL_SCALEMODE_LINEAR);
        }
        iter = iconCache.emplace(key, std::move(tex)).first;
    }
    if(!iter->second) {
        return;
    }
    const SDL_FRect dest = { rect.x + (rect.w - side) / 2.0f, rect.y + (rect.h - side) / 2.0f, side, side };
    if(dimmed) {
        SDL_SetTextureColorModFloat(iter->second.get(), 0.45f, 0.45f, 0.45f);
        SDL_SetTextureAlphaModFloat(iter->second.get(), 0.6f);
    }
    SDL_RenderTexture(renderer, iter->second.get(), nullptr, &dest);
    if(dimmed) {
        SDL_SetTextureColorModFloat(iter->second.get(), 1.0f, 1.0f, 1.0f);
        SDL_SetTextureAlphaModFloat(iter->second.get(), 1.0f);
    }
}

namespace {
    /// vertical gradient quad (top color to bottom color)
    void fillGradient(const SDL_FRect& r, SDL_FColor top, SDL_FColor bottom) {
        const SDL_Vertex v[4] = { { { r.x, r.y }, top, { 0, 0 } }, { { r.x + r.w, r.y }, top, { 0, 0 } },
                                  { { r.x + r.w, r.y + r.h }, bottom, { 0, 0 } }, { { r.x, r.y + r.h }, bottom, { 0, 0 } } };
        const int idx[6] = { 0, 1, 2, 0, 2, 3 };
        SDL_RenderGeometry(renderer, nullptr, v, 4, idx, 6);
    }

    /// radial glow: center color fading to transparent at the ellipse edge
    void fillEllipseGlow(float cx, float cy, float rx, float ry, SDL_FColor center) {
        constexpr int SEGMENTS = 64;
        std::vector<SDL_Vertex> v;
        std::vector<int> idx;
        v.push_back({ { cx, cy }, center, { 0, 0 } });
        const SDL_FColor edge = { center.r, center.g, center.b, 0.0f };
        for(int i = 0; i < SEGMENTS; i++) {
            const float a = 6.2831853f * i / SEGMENTS;
            v.push_back({ { cx + std::cos(a) * rx, cy + std::sin(a) * ry }, edge, { 0, 0 } });
            idx.insert(idx.end(), { 0, 1 + i, 1 + (i + 1) % SEGMENTS });
        }
        SDL_RenderGeometry(renderer, nullptr, v.data(), static_cast<int>(v.size()), idx.data(), static_cast<int>(idx.size()));
    }

    SDL_FColor toF(SDL_Color c, float a = 1.0f) {
        return SDL_FColor{ c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, a };
    }
}

void HDUI::drawMenuBackdrop(const SDL_FRect& rect, bool bDimmed, const std::string& name) {
    SDL_BlendMode oldMode = SDL_BLENDMODE_NONE;
    SDL_GetRenderDrawBlendMode(renderer, &oldMode);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);

    if(SDL_Texture* pBackground = getMenuBackground(name)) {
        // painted background (Grafik): scaled to cover the screen, the overflow is cut off evenly on both sides
        float texW = 0.0f;
        float texH = 0.0f;
        SDL_GetTextureSize(pBackground, &texW, &texH);
        const float scale = std::max(rect.w / texW, rect.h / texH);
        const float srcW = rect.w / scale;
        const float srcH = rect.h / scale;
        const SDL_FRect src = { (texW - srcW) / 2.0f, (texH - srcH) / 2.0f, srcW, srcH };
        SDL_RenderTexture(renderer, pBackground, &src, &rect);
        if(bDimmed) {
            // menus full of texts and lists: the bright sandstone pillars would make light text hard to read
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, 150);
            SDL_RenderFillRect(renderer, &rect);
        }
    } else {
        // dark metal, a little lighter in the middle of the screen
        fillGradient(rect, toF(getColor("panel")), toF(getColor("field")));
        const int level = pickLevel();
        if(grainMetal[level]) {
            SDL_RenderTextureTiled(renderer, grainMetal[level].get(), nullptr, 1.0f / LEVEL_FACTOR[level], &rect);
        }

        // warm desert horizon at the bottom and a cool sky glow at the top
        const SDL_Color sand = getColor("sand");
        fillEllipseGlow(rect.x + rect.w * 0.5f, rect.y + rect.h * 1.02f, rect.w * 0.75f, rect.h * 0.45f, toF(sand, 0.30f));
        fillEllipseGlow(rect.x + rect.w * 0.5f, rect.y - rect.h * 0.05f, rect.w * 0.6f, rect.h * 0.35f, SDL_FColor{ 0.35f, 0.45f, 0.6f, 0.10f });
    }

    // vignette: dark edges left and right
    const float edge = rect.w * 0.18f;
    const SDL_FColor dark = { 0.0f, 0.0f, 0.0f, 0.55f };
    const SDL_FColor clear = { 0.0f, 0.0f, 0.0f, 0.0f };
    const SDL_Vertex vl[4] = { { { rect.x, rect.y }, dark, { 0, 0 } }, { { rect.x + edge, rect.y }, clear, { 0, 0 } },
                               { { rect.x + edge, rect.y + rect.h }, clear, { 0, 0 } }, { { rect.x, rect.y + rect.h }, dark, { 0, 0 } } };
    const SDL_Vertex vr[4] = { { { rect.x + rect.w - edge, rect.y }, clear, { 0, 0 } }, { { rect.x + rect.w, rect.y }, dark, { 0, 0 } },
                               { { rect.x + rect.w, rect.y + rect.h }, dark, { 0, 0 } }, { { rect.x + rect.w - edge, rect.y + rect.h }, clear, { 0, 0 } } };
    const int idx[6] = { 0, 1, 2, 0, 2, 3 };
    SDL_RenderGeometry(renderer, nullptr, vl, 4, idx, 6);
    SDL_RenderGeometry(renderer, nullptr, vr, 4, idx, 6);

    // thin steel frame line with a dark groove inside
    const float inset = 6.0f;
    const SDL_FRect outer = { rect.x + inset, rect.y + inset, rect.w - 2 * inset, rect.h - 2 * inset };
    const SDL_Color steel = getColor("steel");
    SDL_SetRenderDrawColor(renderer, steel.r, steel.g, steel.b, 160);
    SDL_RenderRect(renderer, &outer);
    const SDL_FRect inner = { outer.x + 1, outer.y + 1, outer.w - 2, outer.h - 2 };
    const SDL_Color groove = getColor("groove");
    SDL_SetRenderDrawColor(renderer, groove.r, groove.g, groove.b, 200);
    SDL_RenderRect(renderer, &inner);

    SDL_SetRenderDrawBlendMode(renderer, oldMode);
}

sdl2::texture_ptr HDUI::loadImageTexture(const std::string& filename) {
    return loadTexture(filename);
}

SDL_Texture* HDUI::loadOptional(sdl2::texture_ptr& tex, bool& bLoaded, const std::string& filename) {
    if(!bLoaded) {
        bLoaded = true;
        try {
            if(pFileManager->exists(filename)) {
                tex = loadTexture(filename);
                SDL_SetTextureBlendMode(tex.get(), SDL_BLENDMODE_NONE);
            }
        } catch(std::exception& e) {
            SDL_Log("Warning: %s could not be loaded: %s", filename.c_str(), e.what());
            tex.reset();
        }
    }
    return tex.get();
}

SDL_Texture* HDUI::getMenuPlanet() {
    return loadOptional(menuPlanet, bMenuPlanetLoaded, "hd/ui/menu/planet.png");
}

SDL_Texture* HDUI::getMenuBackground(const std::string& name) {
    // Menüs 2.0 (Grafik): one picture per menu; the house pictures fall back to the campaign picture, all to background.png
    // a few pictures stay loaded, so going back and forth between two menus does not decode the pictures again
    constexpr size_t KEEP_BACKGROUNDS = 3;
    for(std::string candidate = name; !candidate.empty(); candidate = (candidate.rfind("house_", 0) == 0) ? "campaign" : "") {
        auto iter = std::find_if(namedBackgrounds.begin(), namedBackgrounds.end(), [&](const auto& entry) { return entry.first == candidate; });
        if(iter == namedBackgrounds.end()) {
            sdl2::texture_ptr tex;
            for(const char* extension : { ".jpg", ".png" }) {
                const std::string filename = "hd/ui/menu/bg_" + candidate + extension;
                try {
                    if(pFileManager->exists(filename)) {
                        tex = loadTexture(filename);
                        SDL_SetTextureBlendMode(tex.get(), SDL_BLENDMODE_NONE);
                        break;
                    }
                } catch(std::exception& e) {
                    SDL_Log("Warning: %s could not be loaded: %s", filename.c_str(), e.what());
                }
            }
            namedBackgrounds.emplace(namedBackgrounds.begin(), candidate, std::move(tex));
            // names without a file cost nothing: only pictures count towards the limit
            size_t pictures = 0;
            namedBackgrounds.erase(std::remove_if(namedBackgrounds.begin(), namedBackgrounds.end(),
                                                  [&](const auto& entry) { return entry.second && (++pictures > KEEP_BACKGROUNDS); }),
                                   namedBackgrounds.end());
            iter = namedBackgrounds.begin();
        } else if(iter != namedBackgrounds.begin()) {
            std::rotate(namedBackgrounds.begin(), iter, iter + 1);
            iter = namedBackgrounds.begin();
        }
        if(iter->second) {
            return iter->second.get();
        }
    }
    return loadOptional(menuBackground, bMenuBackgroundLoaded, "hd/ui/menu/background.png");
}

float HDUI::drawTitle(const std::string& text, float sizePx, const SDL_FRect& rect, SDL_Color glow) {
    // glow: the text drawn a few times slightly offset in the glow color with low alpha, then the text itself
    SDL_Color g = glow;
    g.a = 46;
    for(const auto& [dx, dy] : { std::pair{ -2.0f, 0.0f }, { 2.0f, 0.0f }, { 0.0f, -2.0f }, { 0.0f, 2.0f },
                                 { -1.5f, -1.5f }, { 1.5f, 1.5f }, { -1.5f, 1.5f }, { 1.5f, -1.5f } }) {
        const SDL_FRect r = { rect.x + dx, rect.y + dy, rect.w, rect.h };
        drawText(text, Title, sizePx, g, r, Align::Center);
    }
    const SDL_FRect shadow = { rect.x + 1.0f, rect.y + 2.0f, rect.w, rect.h };
    drawText(text, Title, sizePx, SDL_Color{ 0, 0, 0, 180 }, shadow, Align::Center);
    return drawText(text, Title, sizePx, getColor("sand_hi"), rect, Align::Center);
}

bool HDUI::playSound(UISound sound) {
    const int index = static_cast<int>(sound);
    if(index < 0 || index >= static_cast<int>(UISound::NUM)) {
        return false;
    }

    if(!soundLoaded[index]) {
        soundLoaded[index] = true;
        static const char* NAMES[] = { "hover", "click", "ready" };
        const std::string filename = std::string("hd/ui/sfx/") + NAMES[index] + ".wav";
        int frequency = 0;
        SDL_AudioFormat format = SDL_AUDIO_UNKNOWN;
        int channels = 0;
        if(pFileManager->exists(filename) && Mix_QuerySpec(&frequency, &format, &channels) != 0) {
            try {
                sdl2::RWops_ptr rw = pFileManager->openFile(filename);
                SDL_AudioSpec srcSpec;
                Uint8* srcBuf = nullptr;
                Uint32 srcLen = 0;
                if(SDL_LoadWAV_IO(rw.get(), false, &srcSpec, &srcBuf, &srcLen)) {
                    const SDL_AudioSpec dstSpec = { format, channels, frequency };
                    Uint8* dstBuf = nullptr;
                    int dstLen = 0;
                    if(SDL_ConvertAudioSamples(&srcSpec, srcBuf, static_cast<int>(srcLen), &dstSpec, &dstBuf, &dstLen)) {
                        sdl2::mix_chunk_ptr chunk{ static_cast<Mix_Chunk*>(SDL_calloc(sizeof(Mix_Chunk), 1)) };
                        chunk->allocated = 1;
                        chunk->abuf = dstBuf;
                        chunk->alen = static_cast<Uint32>(dstLen);
                        chunk->volume = MIX_MAX_VOLUME;
                        sounds[index] = std::move(chunk);
                    } else {
                        SDL_Log("HDUI: cannot convert %s: %s", filename.c_str(), SDL_GetError());
                    }
                    SDL_free(srcBuf);
                } else {
                    SDL_Log("HDUI: cannot read %s: %s", filename.c_str(), SDL_GetError());
                }
            } catch(std::exception& e) {
                SDL_Log("HDUI: cannot load %s: %s", filename.c_str(), e.what());
            }
        }
    }

    if(!sounds[index]) {
        return false;
    }
    if(soundPlayer) {
        soundPlayer->playSound(sounds[index].get());
    }
    return true;
}

int HDUI::animationHouse = -1;

bool HDUI::drawAnimation(const std::string& name, const SDL_FRect& rect, Uint64 elapsedMs) {
    if(name.empty()) {
        return false;
    }
    // a picture of the house of the mentat (<name>_<house>, e.g. harvester_atreides) wins over the neutral one
    if(animationHouse >= 0 && animationHouse < NUM_HOUSES && drawAnimationFile(name + "_" + getHudHouseName(animationHouse), rect, elapsedMs)) {
        return true;
    }
    return drawAnimationFile(name, rect, elapsedMs);
}

bool HDUI::drawAnimationFile(const std::string& name, const SDL_FRect& rect, Uint64 elapsedMs) {
    auto iter = animations.find(name);
    if(iter == animations.end()) {
        std::unique_ptr<HDAnimation> anim;
        const std::string base = "hd/ui/briefing/" + name;
        try {
            const std::string file = pFileManager->exists(base + ".png") ? base + ".png" : pFileManager->exists(base + ".jpg") ? base + ".jpg" : std::string();
            if(!file.empty()) {
                anim = std::make_unique<HDAnimation>();
                anim->tex = loadTexture(file);
                if(pFileManager->exists(base + ".ini")) {
                    INIFile ini(pFileManager->openFile(base + ".ini").get());
                    anim->frames = std::max(1, ini.getIntValue("Animation", "Frames", 1));
                    anim->columns = std::clamp(ini.getIntValue("Animation", "Columns", anim->frames), 1, anim->frames);
                    anim->fps = std::max(0.1f, static_cast<float>(ini.getDoubleValue("Animation", "FPS", 8.0)));
                    anim->loop = ini.getBoolValue("Animation", "Loop", true);
                }
            }
        } catch(std::exception& e) {
            SDL_Log("Warning: HD animation %s could not be loaded: %s", name.c_str(), e.what());
            anim.reset();
        }
        iter = animations.emplace(name, std::move(anim)).first;
    }
    const HDAnimation* pAnim = iter->second.get();
    if(pAnim == nullptr) {
        return false;
    }

    int frame = static_cast<int>(static_cast<float>(elapsedMs) * pAnim->fps / 1000.0f);
    frame = pAnim->loop ? (frame % pAnim->frames) : std::min(frame, pAnim->frames - 1);
    // frames left to right, row by row (Columns per row)
    float tw = 0.0f, th = 0.0f;
    SDL_GetTextureSize(pAnim->tex.get(), &tw, &th);
    const int rows = (pAnim->frames + pAnim->columns - 1) / pAnim->columns;
    const float fw = tw / static_cast<float>(pAnim->columns);
    const float fh = th / static_cast<float>(rows);
    const SDL_FRect src = { fw * static_cast<float>(frame % pAnim->columns), fh * static_cast<float>(frame / pAnim->columns), fw, fh };
    SDL_RenderTexture(renderer, pAnim->tex.get(), &src, &rect);
    return true;
}

const HDUI::HudArt* HDUI::getHudArt(const std::string& name) {
    auto iter = hudArt.find(name);
    if(iter == hudArt.end()) {
        std::unique_ptr<HudArt> art;
        const std::string base = "hd/ui/hud/" + name;
        try {
            if(pFileManager->exists(base + ".png")) {
                art = std::make_unique<HudArt>();
                art->tex = loadTexture(base + ".png");
                if(pFileManager->exists(base + ".ini")) {
                    INIFile ini(pFileManager->openFile(base + ".ini").get());
                    const std::string section = ini.hasSection("NineSlice") ? "NineSlice" : "Animation";
                    art->scale = std::max(0.25f, static_cast<float>(ini.getDoubleValue(section, "Scale", 4.0)));
                    art->border = std::max(0.0f, static_cast<float>(ini.getDoubleValue("NineSlice", "Border", 0.0)));
                    art->content = std::max(0.0f, static_cast<float>(ini.getDoubleValue("NineSlice", "Content", 0.0)));
                    art->tile = ini.getBoolValue("NineSlice", "Tile", false);
                    art->frames = std::max(1, ini.getIntValue("Animation", "Frames", 1));
                    art->columns = std::clamp(ini.getIntValue("Animation", "Columns", art->frames), 1, art->frames);
                    art->fps = std::max(0.1f, static_cast<float>(ini.getDoubleValue("Animation", "FPS", 8.0)));
                    art->loop = ini.getBoolValue("Animation", "Loop", true);
                }
                float tw = 0.0f, th = 0.0f;
                SDL_GetTextureSize(art->tex.get(), &tw, &th);
                art->w = tw / art->scale;
                art->h = th / art->scale;
            }
        } catch(std::exception& e) {
            SDL_Log("Warning: HUD art %s could not be loaded: %s", name.c_str(), e.what());
            art.reset();
        }
        iter = hudArt.emplace(name, std::move(art)).first;
    }
    return iter->second.get();
}

bool HDUI::drawHud(const std::string& name, const SDL_FRect& rect, SDL_Color color, float borderScale) {
    const HudArt* pArt = getHudArt(name);
    if(pArt == nullptr) {
        return false;
    }
    SDL_Texture* pTex = pArt->tex.get();
    SDL_SetTextureColorMod(pTex, color.r, color.g, color.b);
    SDL_SetTextureAlphaMod(pTex, color.a);
    if(pArt->border > 0.0f) {
        // the border in texture pixels; the drawn border is border * borderScale logical pixels, never more than half the rect
        const float srcBorder = pArt->border * pArt->scale;
        const float drawScale = std::min({ borderScale / pArt->scale, rect.w / (2.0f * srcBorder), rect.h / (2.0f * srcBorder) });
        if(pArt->tile) {
            SDL_RenderTexture9GridTiled(renderer, pTex, nullptr, srcBorder, srcBorder, srcBorder, srcBorder, drawScale, &rect, drawScale);
        } else {
            SDL_RenderTexture9Grid(renderer, pTex, nullptr, srcBorder, srcBorder, srcBorder, srcBorder, drawScale, &rect);
        }
    } else {
        SDL_RenderTexture(renderer, pTex, nullptr, &rect);
    }
    SDL_SetTextureColorMod(pTex, 255, 255, 255);
    SDL_SetTextureAlphaMod(pTex, 255);
    return true;
}

bool HDUI::drawHudAnimation(const std::string& name, const SDL_FRect& rect, SDL_Color color) {
    const HudArt* pArt = getHudArt(name);
    if(pArt == nullptr) {
        return false;
    }
    int frame = static_cast<int>(static_cast<float>(SDL_GetTicks()) * pArt->fps / 1000.0f);
    frame = pArt->loop ? (frame % pArt->frames) : std::min(frame, pArt->frames - 1);
    float tw = 0.0f, th = 0.0f;
    SDL_GetTextureSize(pArt->tex.get(), &tw, &th);
    const int rows = (pArt->frames + pArt->columns - 1) / pArt->columns;
    const float fw = tw / static_cast<float>(pArt->columns);
    const float fh = th / static_cast<float>(rows);
    const SDL_FRect src = { fw * static_cast<float>(frame % pArt->columns), fh * static_cast<float>(frame / pArt->columns), fw, fh };
    SDL_SetTextureColorMod(pArt->tex.get(), color.r, color.g, color.b);
    SDL_SetTextureAlphaMod(pArt->tex.get(), color.a);
    SDL_RenderTexture(renderer, pArt->tex.get(), &src, &rect);
    SDL_SetTextureColorMod(pArt->tex.get(), 255, 255, 255);
    SDL_SetTextureAlphaMod(pArt->tex.get(), 255);
    return true;
}

std::string HDUI::getHudHouseName(int house) {
    if(house < 0) {
        house = (pLocalHouse != nullptr) ? pLocalHouse->getHouseID() : HOUSE_HARKONNEN;
    }
    switch(house) {
        case HOUSE_ATREIDES:    return "atreides";
        case HOUSE_ORDOS:       return "ordos";
        case HOUSE_FREMEN:      return "fremen";
        case HOUSE_SARDAUKAR:   return "sardaukar";
        case HOUSE_MERCENARY:   return "mercenary";
        case HOUSE_HARKONNEN:
        default:                return "harkonnen";
    }
}

bool HDUI::drawDucalPart(Part part, const SDL_FRect& rect) {
    const char* name = nullptr;
    float borderScale = 0.5f;
    SDL_Color tint = { 255, 255, 255, 255 };    // big list fields: darker leather, so light text stays readable
    switch(part) {
        case Panel:             name = "sidebar_frame"; break;
        case Field:
            // small fields (text boxes, counters) in the field frame; big ones (lists, previews) on the leather card, whose middle stretches better
            if(rect.h > 60.0f) { name = "card_frame"; borderScale = 0.4f; tint = SDL_Color{ 120, 105, 92, 255 }; } else { name = "field_frame"; }
            break;
        case Tooltip:           name = "card_frame"; borderScale = 0.4f; break;
        case PlateSand:         name = "hotkey_plate"; break;
        case ButtonNormal:      name = "slot_frame_normal"; break;
        case ButtonHover:       name = "slot_frame_hover"; break;
        case ButtonPressed:     name = "slot_frame_pressed"; break;
        case ButtonDisabled:    name = "slot_frame_disabled"; break;
        case SlotNormal:        name = "slot_frame_normal"; break;
        case SlotHover:         name = "slot_frame_hover"; break;
        case SlotDisabled:      name = "slot_frame_disabled"; break;
        case SlotReady: {
            static std::string active;
            active = "slot_frame_active_" + getHudHouseName((pLocalHouse != nullptr) ? -1 : HOUSE_HARKONNEN);
            name = active.c_str();
        } break;
        default:                return false;
    }
    if(!drawHud(name, rect, tint, borderScale)) {
        return false;
    }
    if(part == Panel && rect.w >= 160.0f && rect.h >= 100.0f) {
        // big panels (menus, dialogs) get the brass corner ornaments
        if(const HudArt* pCorner = getHudArt("ornament_corner")) {
            const float size = std::min(22.0f, std::min(rect.w, rect.h) / 6.0f);
            const float in = 2.0f;
            const SDL_FRect corners[4] = { { rect.x + in, rect.y + in, size, size }, { rect.x + rect.w - in - size, rect.y + in, size, size },
                                           { rect.x + in, rect.y + rect.h - in - size, size, size }, { rect.x + rect.w - in - size, rect.y + rect.h - in - size, size, size } };
            const SDL_FlipMode flips[4] = { SDL_FLIP_NONE, SDL_FLIP_HORIZONTAL, SDL_FLIP_VERTICAL, static_cast<SDL_FlipMode>(SDL_FLIP_HORIZONTAL | SDL_FLIP_VERTICAL) };
            for(int i = 0; i < 4; i++) {
                SDL_RenderTextureRotated(renderer, pCorner->tex.get(), nullptr, &corners[i], 0.0, nullptr, flips[i]);
            }
        }
    }
    return true;
}
