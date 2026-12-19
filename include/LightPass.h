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

#include <string>
#include <vector>

/// how much graphics power the light may use; the values are written to the config file
enum class LightQuality {
    Auto = -1,      ///< measured once on this computer
    Off = 0,
    Low = 1,        ///< lights are drawn straight onto the scene: costs only the lit pixels, needs no shader
    Medium = 2,     ///< shader with a light map of 1/4 of the resolution: overlapping lights never clip
    High = 3        ///< shader with a light map of 1/2 of the resolution, walls are lit only from the side of the light
};

/// a picture of the scene that the light has to know: its normals, or only that it covers what is below
struct LitSurface {
    SDL_Texture* texture;       ///< normals (RGB, see docs/HD_SPRITES.md) with the opacity in A, or any picture with the right opacity
    bool         hasNormals;
    SDL_FRect    source;
    SDL_FRect    dest;          ///< in pixels of the scene
    float        alpha;
};

/**
    Lights the finished picture of the world. Medium and High draw the lights into a small light map, then a shader
    combines scene and light map; this passes over every pixel and needs SDL's "gpu" renderer (Metal, Direct3D 12,
    Vulkan). Low works with every renderer that can multiply.

    One frame: prepare(), addLight() and addSurface() any number of times, render() once.
*/
class LightPass {
public:
    LightPass() = default;
    ~LightPass() { destroy(); }

    LightPass(const LightPass&) = delete;
    LightPass& operator=(const LightPass&) = delete;

    /**
        Creates everything for a scene of this size and forgets the lights of the last frame. Cheap if nothing changed.
        With Auto the first call measures the light pass (a few ms).
        \return false if the light pass is off or not available
    */
    bool prepare(SDL_Renderer* renderer, int sceneWidth, int sceneHeight, LightQuality wanted);
    void destroy();

    /// "off", "low", "medium" or "high"; everything else is Auto
    static LightQuality qualityFromName(const std::string& name);

    bool isActive() const { return quality > LightQuality::Off; }

    /// the level in use, never Auto
    LightQuality getQuality() const { return quality; }

    /**
        Adds a round light.
        \param x, y         center in pixels of the scene
        \param radius       in pixels, the light fades out towards the edge
        \param r, g, b      color, 1 = a surface in the center becomes about three times as bright (Low: twice)
    */
    void addLight(float x, float y, float radius, float r, float g, float b);

    /// true if addSurface() has an effect
    bool wantsSurfaces() const { return (normalMap != nullptr); }

    /// the surfaces of the scene in drawing order; everything else is flat ground
    void addSurfaces(const std::vector<LitSurface>& newSurfaces);

    /**
        Lights the scene. Afterwards the scene is the render target, the render scale is the same as before.
        \param scene        a render target of the size given to prepare(); may be exchanged for another texture of the
                            same size and settings, the old one then belongs to this object
        \param ambient      color of the daylight, 1 = unchanged
        \return false if the scene was not changed
    */
    bool render(SDL_Texture*& scene, const SDL_FColor& ambient);

private:
    bool create(LightQuality newQuality);
    void releaseTextures();
    bool createShape();
    bool renderDirect(SDL_Texture* scene, const SDL_FColor& ambient);
    bool renderWithShader(SDL_Texture*& scene, const SDL_FColor& ambient);
    bool drawQuads(SDL_Texture* texture, const std::vector<SDL_Vertex>& quads, SDL_BlendMode blendMode);
    bool createRelief(int mapWidth, int mapHeight);
    void renderDirections();
    void renderNormals();
    double measure();

    static constexpr int LIGHT_STRENGTH = 2;        ///< brightness of a white light

    SDL_Renderer*           renderer = nullptr;
    int                     width = 0;
    int                     height = 0;
    LightQuality            wantedQuality = LightQuality::Off;
    LightQuality            quality = LightQuality::Off;
    SDL_Texture*            shape = nullptr;        ///< soft round light, brightness in the color channels
    SDL_Texture*            lightMap = nullptr;
    SDL_Texture*            directionShape = nullptr;   ///< High: where the light of a lamp comes from
    SDL_Texture*            directionMap = nullptr;     ///< High: same size as the light map
    SDL_Texture*            normalMap = nullptr;        ///< High: normals of the whole scene
    SDL_Texture*            spareScene = nullptr;   ///< target of the shader, changes places with the scene
    ShaderEffect            effect;
    std::vector<SDL_Vertex> vertices;
    std::vector<LitSurface> surfaces;
    std::vector<int>        indices;
};

#endif // LIGHTPASS_H
