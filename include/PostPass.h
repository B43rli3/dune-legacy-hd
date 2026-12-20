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

#ifndef POSTPASS_H
#define POSTPASS_H

#include <ShaderEffect.h>

#include <SDL3/SDL.h>

#include <array>
#include <string>
#include <vector>

/**
    The finishing touch for the picture of the world, before fog and user interface are drawn: thin veils of sand drift
    over the map, hot air trembles over rock, fire, shots and lamps glow a little, the colors become warmer and the
    corners darker. Every pixel of the screen is drawn once more, so
    it is meant for fast graphics cards only. Needs SDL's "gpu" renderer (Metal, Direct3D 12, Vulkan).
*/
class PostPass {
public:
    /// all values are explained in shaders/post_grade.frag.hlsl
    struct Look {
        float tint[3] = { 1.03f, 1.0f, 0.96f };
        float glowStrength = 0.7f;
        float glowThreshold = 0.82f;        ///< sand in the sun has up to 0.80
        float saturation = 1.04f;
        float contrast = 0.2f;
        float vignette = 0.22f;
        float veil = 0.24f;
        float heat = 0.07f;
        float glitter = 0.9f;               ///< sparks on spice
        float storm = 1.0f;                 ///< how strong the strongest sand storm is
        float fireHeat = 0.05f;             ///< way of the trembling pixels above fire, in tiles
        float emberGlow = 1.0f;             ///< brightness of glowing embers after explosions
        float bloomGlow = 1.0f;             ///< brightness of the pulsing light of spice blooms
        float wormSand = 1.0f;              ///< how much the ground moves where a sandworm burrows
        float sonic = 1.0f;                 ///< how much the waves of sonic tanks bend the picture
    };

    /// light of the day on a map; only colors, the game is the same
    enum class Mood { Auto = -1, Noon, Morning, Evening, Haze };

    /// Noon is the default look, the others change tint, saturation, contrast, darker corners and veils
    static Look lookFor(Mood mood);

    /// "noon", "morning", "evening", "haze"; anything else is Auto
    static Mood moodFromName(const std::string& name);

    /// the same map always gets the same mood: key is e.g. the map file or house and mission
    static Mood moodForMap(const std::string& key);

    /// a ring that runs away from a big explosion and bends the picture
    struct Wave {
        float x = 0.0f, y = 0.0f;           ///< center, map position in tiles
        float radius = 0.0f;                ///< in tiles
        float strength = 0.0f;              ///< how far the pixels move, in tiles
    };
    static constexpr int MAX_WAVES = 8;     ///< same as in the shader
    static constexpr int MAX_HEAT = 8;      ///< same as in the shader
    static constexpr int MAX_DEVILS = 4;    ///< same as in the shader
    static constexpr int MAX_EMBERS = 12;   ///< same as in the shader
    static constexpr int MAX_WORM = 16;     ///< same as in the shader
    static constexpr int MAX_SONIC = 4;     ///< same as in the shader

    /// where the picture lies on the map
    struct MapView {
        float  left = 0.0f, top = 0.0f;     ///< map position of the left upper corner of the scene, in tiles
        float  tilePixels = 64.0f;          ///< size of a tile in pixels of the scene
        double seconds = 0.0;               ///< moves veils and hot air
    };

    PostPass() = default;
    ~PostPass() { destroy(); }

    PostPass(const PostPass&) = delete;
    PostPass& operator=(const PostPass&) = delete;

    void destroy();

    /**
        Where hot air, veils and glittering spice are, one pixel per map tile: R = hot rock, G = amount of flying sand,
        B = amount of spice, A = 255 minus spice bloom. Without it there are none. Cheap if nothing changed.
    */
    void setGround(int mapWidth, int mapHeight, const std::vector<SDL_Color>& newGround);

    /**
        Changes the scene. Afterwards the scene is the render target, the render scale is the same as before.
        \param scene    a render target; may be exchanged for another texture of the same size and settings, the old
                        one then belongs to this object
        \param view     the visible part of the world in pixels of the scene
        \param map      position of the scene on the map
        \return false if the scene was not changed
    */
    bool render(SDL_Renderer* renderer, SDL_Texture*& scene, const SDL_FRect& view, const MapView& map);

    /// shock waves for the next frames, the first MAX_WAVES count
    void setWaves(const std::vector<Wave>& newWaves);

    /// air that trembles above fires and explosions (strength 0..1), the first MAX_HEAT count
    void setHeatSpots(const std::vector<Wave>& spots);

    /// glowing embers where something was destroyed (strength 0..1), the first MAX_EMBERS count
    void setEmbers(const std::vector<Wave>& newEmbers);

    /// tracks of burrowing sandworms (strength 0..1, 1 = the worm is here now), the first MAX_WORM count
    void setWormTrack(const std::vector<Wave>& newTrack);

    /// waves of sonic tanks: x, y = front in tiles, radius, strength = direction (length = strength), the first MAX_SONIC count
    void setSonicWaves(const std::vector<Wave>& newWaves);

    /// small whirls of sand that wander over the desert (strength 0..1), the first MAX_DEVILS count
    void setDustDevils(const std::vector<Wave>& newDevils);

    /// sand storm for the next frames: 0 = none, 1 = strongest; thick dust over the whole map, the sand flies faster
    void setStorm(float newStorm) { storm = newStorm; }

    Look look;

private:
    bool prepare(SDL_Renderer* newRenderer, const SDL_Texture* scene);
    bool createPatterns();
    bool drawWith(ShaderEffect& effect, SDL_Texture* source, SDL_Texture* target, const void* uniforms, Uint32 size);

    SDL_Renderer*   renderer = nullptr;
    int             width = 0;              ///< of the scene
    int             height = 0;
    bool            failed = false;         ///< do not try again in every frame
    SDL_Texture*    glow = nullptr;         ///< about 360 rows, independent of the screen
    SDL_Texture*    glowRows = nullptr;     ///< glow after the blur of the rows
    SDL_Texture*    spareScene = nullptr;   ///< target of the last step, changes places with the scene
    SDL_Texture*    noise = nullptr;
    SDL_Texture*    groundTexture = nullptr;
    bool            groundChanged = false;
    int             groundWidth = 1;
    int             groundHeight = 1;
    std::vector<SDL_Color> ground = { SDL_Color{ 0, 0, 0, 255 } };
    std::vector<Wave> waves;
    std::vector<Wave> heatSpots;
    std::vector<Wave> devils;
    std::vector<Wave> embers;
    std::vector<Wave> wormTrack;
    std::vector<Wave> sonicWaves;
    float           storm = 0.0f;
    double          lastSeconds = 0.0;
    std::array<double, 4> drift = {};       ///< how far the patterns have moved, see shaders/post_grade.frag.hlsl
    ShaderEffect    bright;
    ShaderEffect    blur;
    ShaderEffect    grade;
};

#endif // POSTPASS_H
