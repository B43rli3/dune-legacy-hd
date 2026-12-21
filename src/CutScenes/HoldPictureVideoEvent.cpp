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
#include <CutScenes/HoldPictureVideoEvent.h>
#include <misc/Scaler.h>
#include <misc/draw_util.h>
#include <FileClasses/Wsafile.h>
#include <globals.h>

HoldPictureVideoEvent::HoldPictureVideoEvent(SDL_Surface* pSurface, int numFrames2Hold, bool bCenterVertical)
{
    if(pSurface == nullptr) {
        pTexture = nullptr;
    } else {
        sdl2::surface_ptr pTmp = convertSurfaceToDisplayFormat(Scaler::defaultDoubleSurface(pSurface).get());
        pTexture = sdl2::texture_ptr{ SDL_CreateTextureFromSurface(renderer, pTmp.get()) };
    }
    this->numFrames2Hold = numFrames2Hold;
    this->bCenterVertical = bCenterVertical;
    currentFrame = 0;
}

HoldPictureVideoEvent::HoldPictureVideoEvent(const Wsafile* pWsafile, int frame, int numFrames2Hold, bool bCenterVertical)
 : HoldPictureVideoEvent(pWsafile->getPicture(frame).get(), numFrames2Hold, bCenterVertical)
{
    setHD(HDCutscene::ref(pWsafile, frame));
}

HoldPictureVideoEvent::~HoldPictureVideoEvent() = default;

int HoldPictureVideoEvent::draw()
{
    // an HD still (not a frame of a WSA animation) may animate over the time it is held: frame = frame of this hold
    HDCutsceneRef hd = hdPicture;
    if(!hd.empty() && hd.numFrames <= 1) {
        hd.frame = currentFrame;
        hd.numFrames = numFrames2Hold;
    }
    if(HDCutscene::draw(hd)) {
        // HD picture drawn
    } else if(pTexture != nullptr) {
        SDL_Rect dest = calcAlignedDrawingRect(pTexture.get(), HAlign::Center, bCenterVertical ? VAlign::Center : VAlign::Top);
        sdl3::renderTexture(renderer, pTexture.get(), nullptr, &dest);
    }

    currentFrame++;

    return 100;
}

bool HoldPictureVideoEvent::isFinished()
{
    return (currentFrame >= numFrames2Hold);
}
