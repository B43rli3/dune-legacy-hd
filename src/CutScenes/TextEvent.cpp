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

#include <misc/SDL3Compat.h>
#include <CutScenes/TextEvent.h>
#include <FileClasses/FontManager.h>
#include <Colors.h>
#include <globals.h>

#include <algorithm>

TextEvent::TextEvent(const std::string& text, Uint32 color, int startFrame, int lengthInFrames, bool bFadeIn, bool bFadeOut, bool bCenterVertical)
 : text(text), startFrame(startFrame), lengthInFrames(lengthInFrames), bFadeIn(bFadeIn), bFadeOut(bFadeOut), bCenterVertical(bCenterVertical)
{
    sdl2::surface_ptr pSurface = pFontManager->createSurfaceWithMultilineText(text, color, 28, true);
    pTexture = sdl2::texture_ptr{ SDL_CreateTextureFromSurface(renderer, pSurface.get()) };

    SDL_SetTextureBlendMode(pTexture.get(), SDL_BLENDMODE_BLEND);

    // HD look: a brighter version of the color (dark house colors like Harkonnen red are hard to read over pictures)
    // and a black copy for a dark outline
    SDL_Color c = RGBA2SDL(color);
    const int maxChannel = std::max({ static_cast<int>(c.r), static_cast<int>(c.g), static_cast<int>(c.b) });
    if(maxChannel > 0 && maxChannel < HD_MIN_BRIGHTNESS) {
        c.r = static_cast<Uint8>(c.r * HD_MIN_BRIGHTNESS / maxChannel);
        c.g = static_cast<Uint8>(c.g * HD_MIN_BRIGHTNESS / maxChannel);
        c.b = static_cast<Uint8>(c.b * HD_MIN_BRIGHTNESS / maxChannel);
    }
    sdl2::surface_ptr pHDSurface = pFontManager->createSurfaceWithMultilineText(text, COLOR_RGB(c.r, c.g, c.b), 28, true);
    pHDTexture = sdl2::texture_ptr{ SDL_CreateTextureFromSurface(renderer, pHDSurface.get()) };
    SDL_SetTextureBlendMode(pHDTexture.get(), SDL_BLENDMODE_BLEND);
    sdl2::surface_ptr pOutlineSurface = pFontManager->createSurfaceWithMultilineText(text, COLOR_RGB(0, 0, 0), 28, true);
    pOutlineTexture = sdl2::texture_ptr{ SDL_CreateTextureFromSurface(renderer, pOutlineSurface.get()) };
    SDL_SetTextureBlendMode(pOutlineTexture.get(), SDL_BLENDMODE_BLEND);
}

TextEvent::~TextEvent() = default;

void TextEvent::draw(int currentFrameNumber) const
{
    if(currentFrameNumber < startFrame || currentFrameNumber > startFrame + lengthInFrames) {
        return;
    }

    int alpha = 255;
    if((bFadeIn == false) && (currentFrameNumber == startFrame)) {
        alpha = 255;
    } else if(bFadeIn && (currentFrameNumber - startFrame <= TEXT_FADE_TIME)) {
        alpha = ((currentFrameNumber - startFrame)*255)/TEXT_FADE_TIME;
    } else if (bFadeOut && ((startFrame + lengthInFrames) - currentFrameNumber <= TEXT_FADE_TIME)) {
        alpha = (((startFrame + lengthInFrames) - currentFrameNumber)*255)/TEXT_FADE_TIME;
    }

    if(settings.video.hdGraphics && pHDTexture != nullptr && pOutlineTexture != nullptr) {
        // HD look: subtitles inside the bottom of the 640x400 picture (also with two lines), with a dark outline
        SDL_Rect dest = calcAlignedDrawingRect(pHDTexture.get(), HAlign::Center, VAlign::Center);
        if(bCenterVertical == false) {
            dest.y = getRendererHeight()/2 + 400/2 - HD_BOTTOM_MARGIN - dest.h;
        }
        SDL_SetTextureAlphaMod(pOutlineTexture.get(), static_cast<Uint8>(alpha * 3 / 4));
        for(int dy = -2; dy <= 2; dy += 2) {
            for(int dx = -2; dx <= 2; dx += 2) {
                if(dx == 0 && dy == 0) {
                    continue;
                }
                SDL_Rect o = { dest.x + dx, dest.y + dy, dest.w, dest.h };
                sdl3::renderTexture(renderer, pOutlineTexture.get(), nullptr, &o);
            }
        }
        SDL_SetTextureAlphaMod(pHDTexture.get(), alpha);
        sdl3::renderTexture(renderer, pHDTexture.get(), nullptr, &dest);
        return;
    }

    SDL_Rect dest = calcAlignedDrawingRect(pTexture.get(), HAlign::Center, VAlign::Center);
    if(bCenterVertical == false) {
        dest.y = getRendererHeight()/2 + 480/2 - 5*pFontManager->getTextHeight(28)/2;
    }

    SDL_SetTextureAlphaMod(pTexture.get(), alpha);
    sdl3::renderTexture(renderer, pTexture.get(), nullptr, &dest);
}
