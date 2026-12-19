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

#ifndef LIGHTPASS_H
#define LIGHTPASS_H

#include <ShaderEffect.h>

#include <SDL3/SDL.h>

/// how much graphics power the light may use; the values are written to the config file
enum class LightQuality {
    Auto = -1,      ///< measured once on this computer
    Off = 0,
    Low = 1,        ///< light map with 1/8 of the resolution
    Medium = 2,     ///< 1/4
    High = 3        ///< 1/2
};

/**
    Lights the finished picture of the world: lights are drawn into a small light map, then a shader combines scene and
    light map. Needs SDL's "gpu" renderer (Metal, Direct3D 12, Vulkan); otherwise it stays off and the caller draws its
    lights in the classic way.

    One frame: prepare(), drawLights() any number of times, apply().
*/
class LightPass {
public:
    LightPass() = default;
    ~LightPass() { destroy(); }

    LightPass(const LightPass&) = delete;
    LightPass& operator=(const LightPass&) = delete;

    /**
        Creates everything for a scene of this size and starts with an empty light map. Cheap if nothing changed.
        With Auto the first call measures the light pass (a few ms).
        \return false if the light pass is off or not available
    */
    bool prepare(SDL_Renderer* renderer, int sceneWidth, int sceneHeight, LightQuality wanted);
    void destroy();

    bool isActive() const { return quality > LightQuality::Off; }

    /// the level in use, never Auto
    LightQuality getQuality() const { return quality; }

    /**
        Adds lights to the light map.
        \param texture      shape of the lights (color * alpha is added)
        \param scale        pixels of the scene per unit of the vertex coordinates
    */
    void drawLights(SDL_Texture* texture, const SDL_Vertex* vertices, int numVertices, const int* indices, int numIndices, float scale);

    /**
        Draws the lit scene into target (same size as the scene, must be another texture).
        \return false if nothing was drawn
    */
    bool apply(SDL_Texture* scene, SDL_Texture* target, const SDL_FColor& ambient);

    /// nothing to do this frame: no light was drawn and the ambient light changes nothing
    bool isNeeded(const SDL_FColor& ambient) const {
        return isActive() && (hasLights || (ambient.r != 1.0f) || (ambient.g != 1.0f) || (ambient.b != 1.0f));
    }

private:
    bool create(LightQuality newQuality);
    void clearLightMap();
    double measure();

    static constexpr float LIGHT_STRENGTH = 2.0f;

    SDL_Renderer*   renderer = nullptr;
    int             width = 0;
    int             height = 0;
    LightQuality    wantedQuality = LightQuality::Off;
    LightQuality    quality = LightQuality::Off;
    SDL_Texture*    lightMap = nullptr;
    ShaderEffect    effect;
    bool            hasLights = false;
    bool            isClear = false;
};

#endif // LIGHTPASS_H
