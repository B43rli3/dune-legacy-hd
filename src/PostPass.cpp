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

#include <PostPass.h>

#include <shaders/post_blur.frag.h>
#include <shaders/post_bright.frag.h>
#include <shaders/post_grade.frag.h>

#include <algorithm>
#include <utility>

namespace {
    // same layouts as the cbuffers
    struct BrightUniforms {
        float tap[2];
        float threshold;
        float unused;
    };
    struct BlurUniforms {
        float pixelStep[2];
        float unused[2];
    };
    struct GradeUniforms {
        float tint[3];
        float glowStrength;
        float center[2];
        float perHalfSize[2];
        float saturation;
        float contrast;
        float vignette;
        float unused;
    };
    static_assert((sizeof(BrightUniforms) == 16) && (sizeof(BlurUniforms) == 16) && (sizeof(GradeUniforms) == 48), "must match the shaders");

    constexpr int GLOW_ROWS = 360;

    SDL_Texture* createTarget(SDL_Renderer* renderer, SDL_PixelFormat format, int w, int h) {
        SDL_Texture* texture = SDL_CreateTexture(renderer, format, SDL_TEXTUREACCESS_TARGET, w, h);
        if(texture != nullptr) {
            SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_NONE);
            SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
        }
        return texture;
    }
}

void PostPass::destroy() {
    // the effects use the textures
    bright.destroy();
    blur.destroy();
    grade.destroy();
    for(SDL_Texture** pTexture : { &glow, &glowRows, &spareScene }) {
        if(*pTexture != nullptr) {
            SDL_DestroyTexture(*pTexture);
            *pTexture = nullptr;
        }
    }
    renderer = nullptr;
    failed = false;
}

bool PostPass::prepare(SDL_Renderer* newRenderer, const SDL_Texture* scene) {
    if((renderer == newRenderer) && (width == scene->w) && (height == scene->h)) {
        return !failed;
    }
    destroy();
    renderer = newRenderer;
    width = scene->w;
    height = scene->h;

    const float shrink = std::max(1.0f, static_cast<float>(height) / GLOW_ROWS);
    const int glowWidth = std::max(1, static_cast<int>(width / shrink));
    const int glowHeight = std::max(1, static_cast<int>(height / shrink));
    glow = createTarget(renderer, SDL_PIXELFORMAT_RGBA32, glowWidth, glowHeight);
    glowRows = createTarget(renderer, SDL_PIXELFORMAT_RGBA32, glowWidth, glowHeight);
    spareScene = createTarget(renderer, scene->format, width, height);
    failed = (glow == nullptr) || (glowRows == nullptr) || (spareScene == nullptr)
             || !bright.create(renderer, SHADER_CODE(post_bright_frag), {}, 1)
             || !blur.create(renderer, SHADER_CODE(post_blur_frag), {}, 1)
             || !grade.create(renderer, SHADER_CODE(post_grade_frag), { glow }, 1);
    if(failed) {
        SDL_Log("Glow and color grading are off");
    }
    return !failed;
}

bool PostPass::drawWith(ShaderEffect& effect, SDL_Texture* source, SDL_Texture* target, const void* uniforms, Uint32 size) {
    // changing the target sends everything drawn so far, so the uniforms only count for this picture
    if(!SDL_SetRenderTarget(renderer, target) || !effect.setUniforms(0, uniforms, size) || !effect.begin()) {
        return false;
    }
    SDL_SetRenderScale(renderer, 1.0f, 1.0f);
    const bool drawn = SDL_RenderTexture(renderer, source, nullptr, nullptr);
    effect.end();
    return drawn;
}

bool PostPass::render(SDL_Renderer* newRenderer, SDL_Texture*& scene, const SDL_FRect& view) {
    if((scene == nullptr) || (view.w <= 0.0f) || (view.h <= 0.0f) || !prepare(newRenderer, scene)) {
        return false;
    }

    float scaleX = 1.0f;
    float scaleY = 1.0f;
    SDL_GetRenderScale(renderer, &scaleX, &scaleY);
    SDL_BlendMode blendMode = SDL_BLENDMODE_NONE;
    SDL_ScaleMode scaleMode = SDL_SCALEMODE_LINEAR;
    SDL_GetTextureBlendMode(scene, &blendMode);
    SDL_GetTextureScaleMode(scene, &scaleMode);
    SDL_SetTextureBlendMode(scene, SDL_BLENDMODE_NONE);
    SDL_SetTextureScaleMode(scene, SDL_SCALEMODE_LINEAR);

    const BrightUniforms brightUniforms = { { 0.25f / glow->w, 0.25f / glow->h }, look.glowThreshold, 0.0f };
    bool ok = drawWith(bright, scene, glow, &brightUniforms, sizeof(brightUniforms));
    for(const float distance : { 1.0f, 2.5f }) {        // the second round makes the glow wide and soft
        const BlurUniforms rows = { { distance / glow->w, 0.0f }, {} };
        const BlurUniforms columns = { { 0.0f, distance / glow->h }, {} };
        ok = ok && drawWith(blur, glow, glowRows, &rows, sizeof(rows)) && drawWith(blur, glowRows, glow, &columns, sizeof(columns));
    }

    const GradeUniforms gradeUniforms = {
        { look.tint[0], look.tint[1], look.tint[2] }, look.glowStrength,
        { (view.x + view.w * 0.5f) / width, (view.y + view.h * 0.5f) / height }, { 2.0f * width / view.w, 2.0f * height / view.h },
        look.saturation, look.contrast, look.vignette, 0.0f
    };
    ok = ok && drawWith(grade, scene, spareScene, &gradeUniforms, sizeof(gradeUniforms));

    SDL_SetTextureBlendMode(scene, blendMode);
    SDL_SetTextureScaleMode(scene, scaleMode);
    if(ok) {
        SDL_SetTextureBlendMode(spareScene, blendMode);
        SDL_SetTextureScaleMode(spareScene, scaleMode);
        std::swap(scene, spareScene);
    }
    SDL_SetRenderTarget(renderer, scene);
    SDL_SetRenderScale(renderer, scaleX, scaleY);
    return ok;
}
