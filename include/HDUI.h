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

#ifndef HDUI_H
#define HDUI_H

#include <misc/SDL2pp.h>
#include <misc/LargeMemory.h>
#include <HDIcons.h>

#include <SDL3/SDL.h>
#include <SDL3_ttf/SDL_ttf.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <list>
#include <memory>
#include <string>
#include <unordered_map>

class House;

/**
    HD user interface kit (UI concept package U2): dark metal, sandstone plates and a glowing edge in the house color.

    The parts come from data/hd/ui (style package DuneHD_ui_stil_v2, see ui.ini): every part is a 9-slice image in
    three sizes (x1, x2, x4) plus an optional white glow edge that is tinted and drawn additively. Everything is drawn
    straight to the renderer every frame (no cached surfaces), in logical coordinates, with the image size picked for the
    physical resolution, so the UI is sharp on 4K and Retina screens and follows the Classic/HD switch (F8) at once.

    Text uses Rajdhani Bold (titles, buttons, numbers) and Exo 2 SemiBold (text), both under the SIL Open Font License
    (the license texts are in data/hd/ui/fonts and ship with the game).
*/
class HDUI {
public:
    enum Part {
        Panel, Field, Tooltip, PlateSand, BarTrack, BarFill, Divider,
        ButtonNormal, ButtonHover, ButtonPressed, ButtonDisabled,
        SlotNormal, SlotHover, SlotReady, SlotDisabled,
        NUM_PARTS
    };

    enum Font { Title, Body };

    enum class Align { Left, Center, Right };

    /// the kit if the HD look is on and the kit could be loaded, otherwise nullptr (draw the classic look then)
    static HDUI* get();

    /// frees all textures and fonts (call before the renderer is destroyed)
    static void shutdown();

    /**
        Draws a part as 9-slice into rect (logical coordinates), with its grain and its glow edge.
        \param glow     glow color; alpha 0 = no glow
    */
    void drawPart(Part part, const SDL_FRect& rect, SDL_Color glow = SDL_Color{0, 0, 0, 0});

    /**
        Draws one line of text, vertically centered in rect.
        \param sizePx   font size in logical pixels
        \return the width of the text in logical pixels
    */
    float drawText(const std::string& text, Font font, float sizePx, SDL_Color color, const SDL_FRect& rect, Align align = Align::Center);

    /**
        Draws a tooltip (dark plate, faint glow, Exo 2 text) with its anchor point at (x, y), kept inside the screen.
        \param anchorX     0 = the tooltip starts at x, 1 = it ends at x
        \param anchorY     0 = it starts at y, 0.5 = centered on y, 1 = it ends at y
    */
    void drawTooltip(const std::string& text, float x, float y, float anchorX, float anchorY, float screenW, float screenH);

    /// selection ring on the ground (StarCraft-like ellipse with soft edges) around (cx, cy)
    static void drawSelectionRing(float cx, float cy, float rx, float ry, SDL_Color color);

    /// selection brackets at the corners of a rectangle (structures)
    static void drawSelectionBrackets(const SDL_FRect& rect, SDL_Color color);

    /// segmented status bar (health, spice) with a dark backing; fraction 0..1
    void drawStatusBar(const SDL_FRect& rect, float fraction, SDL_Color color, float trail = -1.0f);

    /**
        Health of an object as the HD bars show it: a light "damage trail" follows recent damage and shrinks
        after a short moment (StarCraft-like). Returns the trail fraction (>= health) for drawStatusBar.
    */
    float getHealthTrail(Uint32 objectID, float health);

    /// scale of the selection ring of an object: starts a little larger when it gets selected and settles at 1
    float getSelectionPop(Uint32 objectID);

    /// object under the mouse in a game (HD hover highlight), 0 = none; set by the game every frame
    static Uint32 hoveredObjectID;

    /// health color of the style: ok, warn, bad
    SDL_Color getHealthColor(float fraction) const;

    /// size of the screen in the coordinates the GUI draws with (also while drawing into the game's screen texture)
    static SDL_FPoint getLogicalScreenSize();

    /**
        Backdrop of the full screen menus: dark metal with a warm glow of the desert horizon at the bottom,
        a vignette and a thin frame line. Replaces the golden classic menu background.
    */
    void drawMenuBackdrop(const SDL_FRect& rect, bool bDimmed = false, const std::string& name = "");

    /// loads a PNG from the data files as a texture (linear filtering, alpha blending); throws if it cannot be loaded
    static sdl2::texture_ptr loadImageTexture(const std::string& filename);

    /**
        Draws a frame of an HD animation (briefing pictures, mentat help, house planets) into rect.
        File format: data/hd/ui/briefing/<name>.png or <name>.jpg = frames left to right, row by row; optional <name>.ini with
        [Animation] Frames=N (default 1), Columns=C (frames per row, default all in one row), FPS=f (default 8),
        Loop=1|0 (0 = stops on the last frame).
        \param elapsedMs   time since the animation started
        \return false if there is no HD version (draw the classic animation then)
    */
    bool drawAnimation(const std::string& name, const SDL_FRect& rect, Uint64 elapsedMs);

    /**
        House of the mentat screen that is open (HOUSETYPE), -1 = none. drawAnimation then first looks for
        <name>_<house> (harkonnen, atreides, ordos, fremen, sardaukar, mercenary) and falls back to <name>.
    */
    static int animationHouse;

    /**
        HUD art of HUD variant A (Grafik package DuneHD_hud_v1): data/hd/ui/hud/<name>.png, painted at Scale times the
        logical size, with an optional <name>.ini: [NineSlice] Scale=4, Border=b (logical pixels), Content=c, Tile=0|1
        (1 = edges and middle are repeated instead of stretched); [Animation] Scale, Frames, Columns, FPS, Loop.
        Everything is optional: without the file the callers draw their own HD look.
    */
    struct HudArt {
        sdl2::texture_ptr tex;
        float w = 0, h = 0;             ///< logical size (texture size / scale)
        float scale = 4.0f;
        float border = 0.0f;
        float content = 0.0f;
        bool tile = false;
        int frames = 1, columns = 1;
        float fps = 8.0f;
        bool loop = true;
    };

    /// the HUD art with this name (e.g. "slot_frame_normal", "icons/move"), loaded on first use; nullptr if missing
    const HudArt* getHudArt(const std::string& name);

    /**
        Draws HUD art into rect: as 9-slice if its ini gives a border (borderScale shrinks the border, 1 = as painted),
        otherwise stretched. color tints it (color and alpha modulation).
        \return false if the art is missing (draw the own HD look then)
    */
    bool drawHud(const std::string& name, const SDL_FRect& rect, SDL_Color color = SDL_Color{ 255, 255, 255, 255 }, float borderScale = 1.0f);

    /// draws the current frame of an animated HUD art (radar noise) into rect; false if missing
    bool drawHudAnimation(const std::string& name, const SDL_FRect& rect, SDL_Color color = SDL_Color{ 255, 255, 255, 255 });

    /// HUD art name of a command icon ("icons/move", ...), nullptr if the icon has none
    static const char* getHudIconName(HDIcon icon);

    /// file name part of a house for HUD art (crest_<house>, slot_frame_active_<house>); house < 0 = the local player's house
    static std::string getHudHouseName(int house = -1);

    /// optional HD menu pictures (data/hd/ui/menu/planet.png, background.png), loaded on first use; nullptr if missing
    SDL_Texture* getMenuPlanet();
    /// the painted menu background: hd/ui/menu/bg_<name>.jpg|png if present, otherwise hd/ui/menu/background.png;
    /// names with a house (e.g. "house_atreides") fall back to "campaign" first. nullptr if there is none.
    SDL_Texture* getMenuBackground(const std::string& name = "");

    /// big title text with a soft glow (menus); returns its width
    float drawTitle(const std::string& text, float sizePx, const SDL_FRect& rect, SDL_Color glow);

    /// draws an HD icon centered in rect, as large as fits; dimmed = disabled look
    void drawIcon(HDIcon icon, const SDL_FRect& rect, bool dimmed = false);

    /// width of a line of text in logical pixels
    float getTextWidth(const std::string& text, Font font, float sizePx);

    /// font size at which text fits into maxWidth: sizePx if it fits, otherwise smaller (but not below minSizePx)
    float fitTextSize(const std::string& text, Font font, float sizePx, float maxWidth, float minSizePx = 8.0f) {
        const float w = getTextWidth(text, font, sizePx);
        return (w > maxWidth && w > 0.0f) ? std::max(minSizePx, sizePx * maxWidth / w) : sizePx;
    }

    /// minimum distance of the content to the edge of a part in logical pixels
    float getContentInset(Part part) const { return parts[part].content; }

    /// a color of the style ("text", "text_dim", "sand_hi", "ok", "warn", "bad", ...); white if unknown
    SDL_Color getColor(const std::string& name) const;

    /// selection/hover color for an object owned by owner: own = ok (green), allied team = ally (yellow), enemy = bad (red)
    SDL_Color getRelationColor(const House* owner) const;

    /// glow color of a house (HOUSETYPE); house < 0 = the local player's house in a game, a neutral sand glow elsewhere
    SDL_Color getGlowColor(int house = -1) const;

    /// sounds of the HD interface (hooks for the sound designers)
    enum class UISound { Hover, Click, Ready, NUM };

    /**
        Plays data/hd/ui/sfx/hover.wav, click.wav or ready.wav at the sfx volume, if the file exists.

        \return false if there is no such file (the caller then plays its classic sound, or nothing)
    */
    bool playSound(UISound sound);

    /// seconds since the start of the program, the clock of the UI animations (pulses, fades)
    static float getAnimTime() { return static_cast<float>(SDL_GetTicks()) / 1000.0f; }

    /// pulse between 0 and 1 with the given period in seconds (sine, starts at 0.5)
    static float pulse(float periodSeconds) { return 0.5f + 0.5f * std::sin(getAnimTime() * 6.2831853f / periodSeconds); }

private:
    HDUI() = default;
    bool load();
    bool drawDucalPart(Part part, const SDL_FRect& rect);
    bool drawAnimationFile(const std::string& name, const SDL_FRect& rect, Uint64 elapsedMs);
    int pickLevel() const;
    float physicalScale() const;

    struct PartInfo {
        std::string name;
        float w = 0, h = 0;                 ///< size at UI scale 1
        float borderX = 0, borderY = 0;     ///< 9-slice border at UI scale 1
        float content = 0;
        std::array<sdl2::texture_ptr, 3> base;      ///< x1, x2, x4
        std::array<sdl2::texture_ptr, 3> glow;
    };
    std::array<PartInfo, NUM_PARTS> parts;
    std::array<sdl2::texture_ptr, 3> grainMetal;
    std::array<sdl2::texture_ptr, 3> grainSand;
    sdl2::texture_ptr menuPlanet;
    sdl2::texture_ptr menuBackground;
    bool bMenuPlanetLoaded = false;
    bool bMenuBackgroundLoaded = false;
    /// the last used bg_<name> pictures, most recent first (a few only: 3840x2160 each); nullptr if the name has no file
    std::vector<std::pair<std::string, sdl2::texture_ptr>> namedBackgrounds;
    SDL_Texture* loadOptional(sdl2::texture_ptr& tex, bool& bLoaded, const std::string& filename);
    std::unordered_map<std::string, SDL_Color> colors;
    std::array<SDL_Color, 6> houseGlow{};

    struct FontDeleter { void operator()(TTF_Font* p) const { if(p) TTF_CloseFont(p); } };
    std::array<ByteBuffer, 2> fontData;                                       ///< TTF files in memory
    std::unordered_map<int, std::unique_ptr<TTF_Font, FontDeleter>> fonts;              ///< key: font * 1000 + pixel size

    struct CachedText { sdl2::texture_ptr tex; float w = 0, h = 0; };
    std::unordered_map<std::string, CachedText> textCache;
    std::list<std::string> textCacheOrder;
    TTF_Font* getFont(Font font, int pixelSize);

    std::unordered_map<int, sdl2::texture_ptr> iconCache;   ///< key: icon * 10000 + size in physical pixels

    struct ObjectState { float trail = -1.0f; Uint64 trailHold = 0; Uint64 trailUpdate = 0; float lastHealth = 1.0f; Uint64 lastSeen = 0; Uint64 selectStart = 0; Uint64 selectSeen = 0; };
    std::unordered_map<Uint32, ObjectState> objectStates;
    ObjectState& getObjectState(Uint32 objectID);

    struct HDAnimation { sdl2::texture_ptr tex; int frames = 1; int columns = 1; float fps = 8.0f; bool loop = true; };
    std::unordered_map<std::string, std::unique_ptr<HDAnimation>> animations;  ///< nullptr = no HD version
    std::unordered_map<std::string, std::unique_ptr<HudArt>> hudArt;          ///< nullptr = missing

    std::array<sdl2::mix_chunk_ptr, static_cast<int>(UISound::NUM)> sounds;
    std::array<bool, static_cast<int>(UISound::NUM)> soundLoaded{};
};

#endif // HDUI_H
