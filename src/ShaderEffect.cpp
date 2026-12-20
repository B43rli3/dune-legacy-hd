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

#include <ShaderEffect.h>

bool ShaderEffect::create(SDL_Renderer* newRenderer, const ShaderCode& code, const std::vector<SDL_Texture*>& extraTextures, int uniformBuffers,
                          const std::vector<SDL_Texture*>& patterns) {
    destroy();

    renderer = newRenderer;
    device = SDL_GetGPURendererDevice(renderer);
    if(device == nullptr) {
        SDL_Log("Shader effects are off: the renderer '%s' has no GPU device", SDL_GetRendererName(renderer));
        return false;
    }

    SDL_GPUShaderCreateInfo shaderInfo = {};
    const SDL_GPUShaderFormat formats = SDL_GetGPUShaderFormats(device);
    if(formats & SDL_GPU_SHADERFORMAT_MSL) {
        shaderInfo.format = SDL_GPU_SHADERFORMAT_MSL;
        shaderInfo.code = code.msl;
        shaderInfo.code_size = code.mslSize;
        shaderInfo.entrypoint = "main0";        // Metal does not allow main()
    } else if(formats & SDL_GPU_SHADERFORMAT_DXIL) {
        shaderInfo.format = SDL_GPU_SHADERFORMAT_DXIL;
        shaderInfo.code = code.dxil;
        shaderInfo.code_size = code.dxilSize;
        shaderInfo.entrypoint = "main";
    } else if(formats & SDL_GPU_SHADERFORMAT_SPIRV) {
        shaderInfo.format = SDL_GPU_SHADERFORMAT_SPIRV;
        shaderInfo.code = code.spirv;
        shaderInfo.code_size = code.spirvSize;
        shaderInfo.entrypoint = "main";
    } else {
        SDL_Log("Shader effects are off: '%s' supports none of our shader formats", SDL_GetGPUDeviceDriver(device));
        return false;
    }
    shaderInfo.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
    shaderInfo.num_samplers = static_cast<Uint32>(1 + extraTextures.size() + patterns.size());
    shaderInfo.num_uniform_buffers = static_cast<Uint32>(uniformBuffers);

    SDL_GPUSamplerCreateInfo samplerInfo = {};
    samplerInfo.min_filter = SDL_GPU_FILTER_LINEAR;
    samplerInfo.mag_filter = SDL_GPU_FILTER_LINEAR;
    samplerInfo.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    samplerInfo.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    samplerInfo.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;

    // SDL's renderer finds its pipelines by the address of the shader and keeps them as long as it lives. A new shader at
    // the address of a released one would be drawn with the old pipeline, so every shader is created once and never
    // released before the renderer ends.
    char name[64];
    SDL_snprintf(name, sizeof(name), "dunelegacy.shader.%p", static_cast<const void*>(code.spirv));
    const SDL_PropertiesID properties = SDL_GetRendererProperties(renderer);
    auto* shader = static_cast<SDL_GPUShader*>(SDL_GetPointerProperty(properties, name, nullptr));
    if(shader == nullptr) {
        shader = SDL_CreateGPUShader(device, &shaderInfo);
        if(shader != nullptr) {
            SDL_SetPointerProperty(properties, name, shader);
        }
    }
    sampler = SDL_CreateGPUSampler(device, &samplerInfo);
    samplerInfo.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
    samplerInfo.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
    patternSampler = SDL_CreateGPUSampler(device, &samplerInfo);

    std::vector<SDL_GPUTextureSamplerBinding> bindings;
    std::vector<SDL_Texture*> textures = extraTextures;
    textures.insert(textures.end(), patterns.begin(), patterns.end());
    for(SDL_Texture* pTexture : textures) {
        auto* pGPUTexture = static_cast<SDL_GPUTexture*>(SDL_GetPointerProperty(SDL_GetTextureProperties(pTexture),
                                                                                SDL_PROP_TEXTURE_GPU_TEXTURE_POINTER, nullptr));
        if(pGPUTexture == nullptr) {
            SDL_Log("Shader effects are off: a texture has no GPU texture");
            destroy();
            return false;
        }
        bindings.push_back({ pGPUTexture, (bindings.size() < extraTextures.size()) ? sampler : patternSampler });
    }

    if((shader != nullptr) && (sampler != nullptr) && (patternSampler != nullptr)) {
        SDL_GPURenderStateCreateInfo stateInfo = {};
        stateInfo.fragment_shader = shader;
        stateInfo.num_sampler_bindings = static_cast<Sint32>(bindings.size());
        stateInfo.sampler_bindings = bindings.data();
        state = SDL_CreateGPURenderState(renderer, &stateInfo);
    }
    if(state == nullptr) {
        SDL_Log("Shader effects are off: %s", SDL_GetError());
        destroy();
        return false;
    }
    return true;
}

void ShaderEffect::destroy() {
    if(state != nullptr) {
        SDL_DestroyGPURenderState(state);
    }
    if(sampler != nullptr) {
        SDL_ReleaseGPUSampler(device, sampler);
    }
    if(patternSampler != nullptr) {
        SDL_ReleaseGPUSampler(device, patternSampler);
    }
    state = nullptr;
    sampler = nullptr;
    patternSampler = nullptr;
    device = nullptr;
    renderer = nullptr;
}

bool ShaderEffect::setUniforms(Uint32 slot, const void* data, Uint32 size) {
    return (state != nullptr) && SDL_SetGPURenderStateFragmentUniforms(state, slot, data, size);
}

bool ShaderEffect::begin() {
    return (state != nullptr) && SDL_SetGPURenderState(renderer, state);
}

void ShaderEffect::end() {
    if(renderer != nullptr) {
        SDL_SetGPURenderState(renderer, nullptr);
    }
}
