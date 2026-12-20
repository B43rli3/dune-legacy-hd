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
#include <CutScenes/FadeInVideoEvent.h>
#include <misc/Scaler.h>
#include <misc/draw_util.h>
#include <Colors.h>
#include <FileClasses/Wsafile.h>
#include <globals.h>

#include <algorithm>

FadeInVideoEvent::FadeInVideoEvent(SDL_Surface* pSurface, int numFrames2FadeIn, bool bCenterVertical, bool bFadeWhite)
{
    sdl2::surface_ptr pTmp = convertSurfaceToDisplayFormat(Scaler::defaultDoubleSurface(pSurface).get());
    pTexture = sdl2::texture_ptr{ SDL_CreateTextureFromSurface(renderer, pTmp.get()) };

    SDL_SetTextureBlendMode(pTexture.get(), SDL_BLENDMODE_BLEND);

    this->numFrames2FadeIn = numFrames2FadeIn;
    this->bCenterVertical = bCenterVertical;
    this->bFadeWhite = bFadeWhite;
    currentFrame = 0;
}

FadeInVideoEvent::FadeInVideoEvent(const Wsafile* pWsafile, int frame, int numFrames2FadeIn, bool bCenterVertical, bool bFadeWhite)
 : FadeInVideoEvent(pWsafile->getPicture(frame).get(), numFrames2FadeIn, bCenterVertical, bFadeWhite)
{
    setHD(HDCutscene::ref(pWsafile, frame));
}

FadeInVideoEvent::~FadeInVideoEvent() = default;

int FadeInVideoEvent::draw()
{
    SDL_Rect dest = calcAlignedDrawingRect(pTexture.get(), HAlign::Center, bCenterVertical ? VAlign::Center : VAlign::Top);

    int alpha = std::min(255, (255*currentFrame)/numFrames2FadeIn);
    if(HDCutscene::draw(hdPicture, dest, static_cast<Uint8>(alpha), bFadeWhite)) {
        currentFrame++;
        return 100;
    }

    if(bFadeWhite) {
        // fade from white
        SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
        sdl3::renderFillRect(renderer, &dest);
    }
    SDL_SetTextureAlphaMod(pTexture.get(), alpha);
    sdl3::renderTexture(renderer, pTexture.get(), nullptr, &dest);

    currentFrame++;

    return 100;
}

bool FadeInVideoEvent::isFinished()
{
    return (currentFrame >= numFrames2FadeIn);
}
