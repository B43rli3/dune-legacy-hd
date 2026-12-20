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

#ifndef SHADEREFFECT_H
#define SHADEREFFECT_H

#include <SDL3/SDL.h>

#include <cstddef>
#include <vector>

/// one fragment shader compiled for every graphics API, see tools/shaders/build_shaders.py
struct ShaderCode {
    const unsigned char* spirv;     ///< Vulkan
    size_t               spirvSize;
    const unsigned char* dxil;      ///< Direct3D 12
    size_t               dxilSize;
    const unsigned char* msl;       ///< Metal
    size_t               mslSize;
};

/// ShaderCode of a header in src/shaders/, e.g. SHADER_CODE(scene_light_frag)
#define SHADER_CODE(name) ShaderCode{ shaders::name##_spv,  sizeof(shaders::name##_spv),  \
                                      shaders::name##_dxil, sizeof(shaders::name##_dxil), \
                                      shaders::name##_msl,  sizeof(shaders::name##_msl) - 1 }

/**
    A fragment shader for everything that is drawn between begin() and end() with SDL's "gpu" renderer.
    Works the same on Metal, Direct3D 12 and Vulkan. With any other renderer create() returns false and the caller
    draws without the effect.
*/
class ShaderEffect {
public:
    ShaderEffect() = default;
    ~ShaderEffect() { destroy(); }

    ShaderEffect(const ShaderEffect&) = delete;
    ShaderEffect& operator=(const ShaderEffect&) = delete;

    /**
        \param renderer         the renderer, must outlive this object
        \param code             the compiled shader
        \param extraTextures    textures for t1, t2, ... (t0 is the texture that is drawn); they must outlive this object
        \param uniformBuffers   number of cbuffers in the shader
        \param patterns         more textures after extraTextures, these repeat outside 0..1
        \return false if the effect is not available, the reason is in the log
    */
    bool create(SDL_Renderer* renderer, const ShaderCode& code, const std::vector<SDL_Texture*>& extraTextures, int uniformBuffers,
                const std::vector<SDL_Texture*>& patterns = {});
    void destroy();

    bool isAvailable() const { return state != nullptr; }

    /// sets the content of cbuffer b<slot>; keeps its value until the next call
    bool setUniforms(Uint32 slot, const void* data, Uint32 size);

    bool begin();
    void end();

private:
    SDL_Renderer*       renderer = nullptr;
    SDL_GPUDevice*      device = nullptr;
    SDL_GPUSampler*     sampler = nullptr;
    SDL_GPUSampler*     patternSampler = nullptr;
    SDL_GPURenderState* state = nullptr;
};

#endif // SHADEREFFECT_H
