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

/**
    The finishing touch for the picture of the world, before fog and user interface are drawn: fire, shots and lamps
    glow a little, the colors become warmer and the corners darker. Every pixel of the screen is drawn once more, so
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
    };

    PostPass() = default;
    ~PostPass() { destroy(); }

    PostPass(const PostPass&) = delete;
    PostPass& operator=(const PostPass&) = delete;

    void destroy();

    /**
        Changes the scene. Afterwards the scene is the render target, the render scale is the same as before.
        \param scene    a render target; may be exchanged for another texture of the same size and settings, the old
                        one then belongs to this object
        \param view     the visible part of the world in pixels of the scene
        \return false if the scene was not changed
    */
    bool render(SDL_Renderer* renderer, SDL_Texture*& scene, const SDL_FRect& view);

    Look look;

private:
    bool prepare(SDL_Renderer* newRenderer, const SDL_Texture* scene);
    bool drawWith(ShaderEffect& effect, SDL_Texture* source, SDL_Texture* target, const void* uniforms, Uint32 size);

    SDL_Renderer*   renderer = nullptr;
    int             width = 0;              ///< of the scene
    int             height = 0;
    bool            failed = false;         ///< do not try again in every frame
    SDL_Texture*    glow = nullptr;         ///< about 360 rows, independent of the screen
    SDL_Texture*    glowRows = nullptr;     ///< glow after the blur of the rows
    SDL_Texture*    spareScene = nullptr;   ///< target of the last step, changes places with the scene
    ShaderEffect    bright;
    ShaderEffect    blur;
    ShaderEffect    grade;
};

#endif // POSTPASS_H
