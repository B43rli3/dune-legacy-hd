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
#include <GUI/dune/MessageTicker.h>
#include <HDUI.h>

#include <algorithm>

#include <globals.h>

#include <FileClasses/FontManager.h>

#define MESSAGESCROLLSPEED  5
#define MESSAGESCROLLTIME   (20*MESSAGESCROLLSPEED)
#define MESSAGETIME         (15*MESSAGESCROLLSPEED)

MessageTicker::MessageTicker() {
    enableResizing(false,false);

    timer = -MESSAGETIME;

    resize(0,0);
}

MessageTicker::~MessageTicker() = default;

void MessageTicker::addMessage(const std::string& msg)
{
    messageTextures.emplace(pFontManager->createTextureWithText(msg, COLOR_BLACK, 14));
    messageTexts.push(msg);
}

void MessageTicker::draw(Point position) {
    if(isVisible() == false)
        return;

    // draw message
    if(messageTextures.empty()) return;

    if(timer++ == MESSAGESCROLLTIME) {
        timer = -MESSAGETIME;
        // delete first message
        messageTextures.pop();
        if(!messageTexts.empty()) messageTexts.pop();

        // if no more messages leave
        if(messageTextures.empty()) {
            return;
        }
    }

    if(HDUI* pUI = HDUI::get(); bHDText && pUI != nullptr && !messageTexts.empty()) {
        // HD look: the same scrolling, in the HD body font, clipped to the inner edge of the ticker
        const int scroll = (timer > 0) ? (timer / MESSAGESCROLLSPEED) : 0;
        SDL_Rect oldClip;
        const bool bHadClip = SDL_GetRenderClipRect(renderer, &oldClip) && !SDL_RectEmpty(&oldClip);
        SDL_Rect clip = { position.x + 10, position.y + 10, std::min(400, std::max(0, getSize().x - 20)), 26 };     // the ticker field is 420 wide
        if(bHadClip) {
            SDL_GetRectIntersection(&clip, &oldClip, &clip);
        }
        SDL_SetRenderClipRect(renderer, &clip);
        const SDL_FRect textRect = { static_cast<float>(position.x + 21), static_cast<float>(position.y + 13 - scroll), 380.0f, 20.0f };
        pUI->drawText(messageTexts.front(), HDUI::Body, 13.0f, pUI->getColor("text"), textRect, HDUI::Align::Left);
        SDL_SetRenderClipRect(renderer, bHadClip ? &oldClip : nullptr);
        return;
    }

    SDL_Texture *tex = messageTextures.front().get();

    //draw text
    SDL_Rect textLocation = { position.x + 21, position.y + 17, 0, 0 };
    SDL_Rect cut = { 0, 0, 0, 0 };

    if(timer>0) {
        // start scrolling the text
        int newsTickerInnerEdgeY = position.y + 10;
        textLocation.y -= (timer / MESSAGESCROLLSPEED);
        if(textLocation.y < newsTickerInnerEdgeY) {
            cut.y = newsTickerInnerEdgeY - textLocation.y;
            textLocation.y = newsTickerInnerEdgeY;
        }
    }

    textLocation.w = cut.w = getWidth(tex);
    textLocation.h = cut.h = getHeight(tex) - cut.y;
    sdl3::renderTexture(renderer, tex, &cut, &textLocation);
}
