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

#ifndef HDSPRITE_H
#define HDSPRITE_H

#include <FileClasses/HDShadow.h>
#include <misc/LargeMemory.h>
#include <misc/SDL2pp.h>
#include <LightPass.h>

#include <SDL3/SDL.h>

#include <array>
#include <map>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

/**
    HD true-color sprites with a separate house-color mask.

    An HD pack lives in data/hd/units/<ObjPicName>/ and contains
      sprite.ini  - [Sprite] Directions, Frames, FrameSize, Columns, AnchorX, AnchorY, WorldScale, Mask
                    (Directions=1 for things that do not rotate, e.g. structures)
      color.png   - RGBA atlas, frames in a grid, direction 0 = east, counter-clockwise
      mask.png    - optional greyscale atlas, white = painted in the house color
      emissive.png - optional RGBA atlas of glowing parts (lights, engines, screens), added on top
                    with additive blending, so it also shines on dark parts (sprite.ini Emissive=)

      normal.png   - optional RGB atlas: direction of the surface on the map, R = east, G = north, B = up,
                    value / 127.5 - 1; used by the light pass (sprite.ini Normal=)

    House color is applied at draw time without shaders: the color atlas is drawn first,
    then a "paint" atlas (RGB = luminance * PaintGain, A = mask * alpha) is drawn on top
    with SDL_SetTextureColorMod(house color). This matches colorize() in the design
    pipeline's compose.py and needs no per-house copies.

    The game simulation keeps its 8 directions. The drawn direction is derived from the
    continuous FixPoint angle (8 = 360 degrees), so turning looks smooth with 16 or more
    directions while multiplayer, savegames and replays stay compatible.
*/

/// RGBA8 image in CPU memory
struct HDImage {
    int width = 0;
    int height = 0;
    ByteBuffer pixels;    ///< RGBA, row-major, width*height*4

    bool empty() const { return pixels.empty(); }
};

struct HDSpriteInfo {
    int   directions = 16;
    int   frameSize = 256;
    int   columns = 4;
    float anchorX = 0.5f;           ///< pivot of the unit inside a frame, 0..1
    float anchorY = 0.5f;
    float worldScale = 1.6f;        ///< frame width in map tiles
    int   frames = 1;               ///< animation frames per direction; cell = frame * directions + direction
    float muzzleForward = 0.0f;     ///< distance pivot - end of the barrel in map tiles, 0 = no weapon
    float muzzleHeight = 0.0f;      ///< how far the barrel is drawn above the pivot in map tiles
    float muzzleSpread = 0.0f;      ///< twin barrels: distance of each barrel from the middle in map tiles
    float cannonForward = 0.0f;     ///< rocket turret: the cannon between the rockets, like muzzleForward; 0 = none
    float cannonHeight = 0.0f;
    std::vector<int> classicFrames; ///< structures: HD frame for classic frame 2, 3, ...; empty = the same order
    std::string mask;               ///< mask file name, empty = no house color
    std::string accent;             ///< accent mask file name (markings in the second house color), empty = none
    std::string emissive;           ///< glow atlas file name (RGB = light color, A = strength), empty = none
    std::string normal;             ///< normal atlas file name, empty = none
    bool  softEmissive = false;     ///< explosions: the glow is soft and weak, half the resolution is enough
};

namespace HDSpriteUtil {
    /// gain applied to the luminance of house-painted parts (compose.py uses 1.65)
    constexpr float PaintGain = 1.65f;

    /// house colors, indexed by HOUSETYPE (same values as compose.py in the design pipeline)
    extern const std::array<SDL_Color, 6> houseColors;

    /// second house color for accent markings (accent.png); the house color itself except for the Fremen
    extern const std::array<SDL_Color, 6> accentColors;

    HDImage decodePNG(const ByteBuffer& fileData);

    /// decodes a JPEG (no alpha; the result is opaque RGBA)
    HDImage decodeJPEG(const ByteBuffer& fileData);

    /// builds the paint layer: RGB = clamp(luminance * PaintGain), A = mask * alpha
    HDImage buildPaintImage(const HDImage& color, const HDImage& mask);

    /// halves an atlas whose frames are frameSize wide (alpha-weighted 2x2 box filter)
    HDImage downscaleHalf(const HDImage& src);

    /// makes every frame of an atlas smaller, at most to a quarter (alpha-weighted area filter that does not mix neighboring frames)
    HDImage resizeFrames(const HDImage& src, int columns, int rows, int frameSize, int newSize);

    /// drawn direction (0..directions-1) for an angle where 8 = 360 degrees
    int directionForAngle(float angle8, int directions);

    /// reads the list "0,0,1,1" of sprite.ini; throws if an entry is not one of the frames
    std::vector<int> parseClassicFrames(const std::string& list, int frames);

    /// HD frame of a structure for a classic frame (2 = first frame after the construction site)
    int structureFrame(const HDSpriteInfo& info, int classicFrame);

    /// HD frame (0..11) of a wall for a classic frame: the order of Wall::Wall_Standalone to Wall_Full. The classic
    /// frames with broken ends (from 14) show the same shape without the damage
    int wallFrame(int classicFrame);

    /**
        End of the barrel relative to the pivot, for the direction that is drawn for this angle.
        \param barrel  -1 = left barrel, 1 = right barrel, 0 = middle
        \return offset in map tiles, y points down
    */
    SDL_FPoint muzzleOffset(const HDSpriteInfo& info, float angle8, int barrel);

    /// the same for the cannon of the rocket turret
    SDL_FPoint cannonOffset(const HDSpriteInfo& info, float angle8);

    /// largest frame size worth keeping for this sprite: the same pixel density for every unit
    /// (battle tank: WorldScale 1.6 -> 92 px, a 2.0 tile unit -> 112 px)
    int maxFrameForScreen(const HDSpriteInfo& info, float displayScale = 1.0f);
}

class HDSprite {
public:
    static constexpr int NUM_LODS = 3;

    /**
        Creates the sprite from decoded images.
        \param info       contents of sprite.ini
        \param color      color atlas
        \param mask       mask atlas (may be empty)
        \param maxFrame   largest frame size kept on the GPU (larger frames are made smaller)
        \param accent     accent mask atlas (may be empty): drawn like the mask, in the house's accent color
        \param emissive   glow atlas (may be empty): drawn additively on top
        \param normal     normal atlas (may be empty), see recordSurfaces()
        \param shadowKind where the shadow comes from, see HDShadow.h
    */
    HDSprite(const HDSpriteInfo& info, HDImage color, HDImage mask, int maxFrame = 128, HDImage accent = HDImage{}, HDImage emissive = HDImage{},
             HDImage normal = HDImage{}, HDShadowKind shadowKind = HDShadowKind::Painted);

    /// uploads the textures (done automatically on the first draw); must run on the render thread
    void createTextures(SDL_Renderer* renderer) const;

    /**
        Draws one frame centered on (screenX, screenY). A shadow of the kind Cast is drawn before it, unless
        setShadowsSeparate() says that this has already been done.
        \param renderer   the renderer
        \param angle8     angle of the object (8 = 360 degrees)
        \param screenX    pivot on screen
        \param screenY    pivot on screen
        \param tilePixels size of one map tile on screen in pixels
        \param house      HOUSETYPE of the owner, -1 = no house color
        \param frame      animation frame (wraps around Frames)
        \param alpha      opacity, 0..1
        \param emissiveStrength   how much of the glow atlas is added, 0..1
    */
    void draw(SDL_Renderer* renderer, float angle8, int screenX, int screenY, int tilePixels, int house, int frame = 0,
              float alpha = 1.0f, float emissiveStrength = 1.0f) const;

    /// draws only the shadow of a frame; with Silhouette it has no offset. Parameters as in draw()
    void drawShadow(SDL_Renderer* renderer, float angle8, int screenX, int screenY, int tilePixels, int frame, float alpha) const;

    /// true: the shadows on the ground are already there, draw() leaves them out
    static void setShadowsSeparate(bool bSeparate) { bShadowsSeparate = bSeparate; }

    /// while the shadows are drawn into the picture of ShadowPass: the darkest one wins instead of adding up
    static void setShadowBlendMode(SDL_BlendMode blendMode) { shadowBlendMode = blendMode; }

    /// adds the shadow of a structure to the scene, so that it falls on the units beside it. Parameters as in draw()
    void addToShadowScene(HDShadowScene& scene, int screenX, int screenY, int tilePixels, int frame) const;

    /**
        From now on draw() darkens the parts of a sprite that stand in the shadow of a structure.
        \param pScene   nullptr = stop
        \param height   how high the drawn objects are on average, in map tiles: the higher, the less shadow reaches them
    */
    static void setShadowScene(const HDShadowScene* pScene, float height = 0.0f) { pShadowScene = pScene; shadedHeight = height; }

    /// width of everything that is drawn, in map tiles
    float getDrawnSize() const { return info.worldScale * (shadow.used ? shadowFrameScale : 1.0f); }

    /// from now on every draw() is also added to this list, in pixels of the render target; nullptr = stop
    static void recordSurfaces(std::vector<LitSurface>* pSurfaces) { pRecordedSurfaces = pSurfaces; }

    const HDSpriteInfo& getInfo() const { return info; }
    bool hasMask() const { return paint.used; }
    bool hasEmissive() const { return emissive.used; }

private:
    /// part of a frame that is not transparent
    struct Cell {
        SDL_Rect src = { 0, 0, 0, 0 };  ///< in the texture; w = 0: nothing to draw
        int x = 0;                      ///< position inside the frame
        int y = 0;
        int frameSize = 1;              ///< size of the whole frame at this level
    };

    /// one picture of the pack (color, house color, glow, ...) in all levels, without the transparent parts
    struct Layer {
        bool used = false;
        mutable HDImage image;              ///< all levels in one picture, freed once the texture exists
        mutable sdl2::texture_ptr texture;
        int rowX = 0;                       ///< where pack() goes on
        int rowY = 0;
        int rowHeight = 0;
        std::array<std::vector<Cell>, NUM_LODS> cells;
    };

    /// texture level, number of the frame and place of the whole frame on the screen
    struct Placement {
        int lod;
        size_t cell;
        SDL_FRect dest;
        float scaleX;
        float scaleY;
    };
    /// darkness of the surrounding shadows on a net over a sprite
    struct Shade {
        static constexpr int MAX_STEPS = 16;
        bool used = false;
        SDL_FRect area = { 0.0f, 0.0f, 0.0f, 0.0f };
        int columns = 1;
        int rows = 1;
        std::array<SDL_FColor, (MAX_STEPS + 1) * (MAX_STEPS + 1)> colors;
    };
    Shade getShade(const Placement& placement, int screenX, int tilePixels) const;
    Placement place(SDL_Renderer* renderer, float angle8, int screenX, int screenY, int tilePixels, int frame) const;

    void buildShadow(HDImage& colorAtlas, int objectFrame);
    void pack(Layer& layer, int lod, const HDImage& atlas, int frameSize, bool bAdditive) const;
    static SDL_FRect cellDest(const Cell& cell, const SDL_FRect& frameDest);
    static void drawLayer(SDL_Renderer* renderer, const Layer& layer, const Placement& placement);
    static void drawLayerShaded(SDL_Renderer* renderer, const Layer& layer, const Placement& placement, const Shade& shade, const SDL_Color& tint, float alpha);
    Placement shadowPlacement(const Placement& placement) const;

    HDSpriteInfo info;
    static std::vector<LitSurface>* pRecordedSurfaces;
    static bool bShadowsSeparate;
    static SDL_BlendMode shadowBlendMode;
    static const HDShadowScene* pShadowScene;
    static float shadedHeight;
    int numLods = 0;
    std::array<int, NUM_LODS> lodFrameSize{};
    Layer color;
    Layer paint;
    Layer accent;
    Layer emissive;
    Layer normal;       ///< half the resolution of the others
    Layer shadow;       ///< the same; its frames are larger by shadowFrameScale
    HDShadowKind shadowKind = HDShadowKind::Painted;
    float shadowFrameScale = 1.0f;
    std::vector<HDShadowGrid> shadowGrids;      ///< structures only, one per frame
    mutable bool texturesCreated = false;
};

/// Loads HD packs on demand from data/hd/units/<ObjPicName>/ through the FileManager
class HDSpriteManager {
public:
    /// returns nullptr if there is no HD pack for this ObjPic or HD units are disabled
    const HDSprite* getSprite(unsigned int objPicID);

    /// HD-only graphics that have no classic ObjPic (e.g. "Deviator_Gun"); nullptr if there is no pack
    const HDSprite* getSprite(const std::string& name);

    /// animation of an explosion from data/hd/fx/<ObjPicName>/; nullptr if there is no pack or HD effects are disabled
    const HDSprite* getEffect(unsigned int objPicID);

    /// loads several effects at once; the pictures are decoded on all processor cores
    void preloadEffects(const std::vector<unsigned int>& objPicIDs);

    /// loads all unit and structure packs once, otherwise the game would stutter when a unit appears for the first time
    void preloadUnits();

    /// sends the new textures to the graphics card now, so that SDL frees its copies of the pixels
    static void finishUploads();

private:
    struct PackFiles;
    /// reads the files of a pack; nullptr if there is none. Not thread-safe
    static std::unique_ptr<PackFiles> readPack(const std::string& name);
    /// decodes the pictures, may run on any thread; nullptr after an error
    static std::unique_ptr<HDSprite> decodePack(PackFiles& files);
    /// \param name   folder below data/hd/
    std::unique_ptr<HDSprite> load(const std::string& name);
    const HDSprite* getNamed(const std::string& name);
    void preload(const std::vector<std::string>& names);
    std::map<std::string, std::unique_ptr<HDSprite>> namedSprites;
    std::vector<const HDSprite*> sprites;               ///< by ObjPic, owned by namedSprites
    std::vector<bool> tried;
    bool unitsPreloaded = false;
};

#endif // HDSPRITE_H
