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
#include <GUI/dune/NewsTicker.h>

#include <HDUI.h>

#include <algorithm>

#include <globals.h>

#include <FileClasses/GFXManager.h>
#include <FileClasses/FontManager.h>

#define MESSAGESCROLLSPEED  16
#define MESSAGESCROLLTIME   (16*MESSAGESCROLLSPEED)
#define MESSAGETIME         (16*MESSAGESCROLLSPEED)

NewsTicker::NewsTicker() : Widget() {
    enableResizing(false,false);

    timer = -MESSAGETIME;
    pBackground = pGFXManager->getUIGraphic(UI_MessageBox);
    pCurrentMessageTexture = nullptr;

    resize(getTextureSize(pBackground));
}

NewsTicker::~NewsTicker() = default;

void NewsTicker::addMessage(const std::string& msg)
{
    bool found = false;

    /*if message is already there, do nothing*/
    std::queue<std::string> msgcpy(messages);
    while(!msgcpy.empty()) {
        if(msgcpy.front() == msg) {
            found = true;
        }
        msgcpy.pop();
    }

    if(!found && messages.size() < 3) {
        messages.push(msg);
    }
}

void NewsTicker::addUrgentMessage(const std::string& msg)
{
    while(!messages.empty()) {
        messages.pop();
    }

    messages.push(msg);
}

void NewsTicker::draw(Point position) {
    if(isVisible() == false) {
        return;
    }

    //draw background
    if(pBackground == nullptr) {
        return;
    }

    SDL_Rect dest = calcDrawingRect(pBackground, position.x, position.y);

    if(HDUI* pUI = HDUI::get()) {
        // HD look: dark field with a faint glow, Exo 2 text that scrolls up like the classic one
        const SDL_FRect field = { static_cast<float>(dest.x), static_cast<float>(dest.y), static_cast<float>(dest.w), static_cast<float>(dest.h) };
        SDL_Color glow = pUI->getGlowColor();
        glow.a = 80;
        pUI->drawPart(HDUI::Field, field, glow);
        if(messages.empty()) {
            return;
        }
        if(timer++ == MESSAGESCROLLTIME) {
            timer = -MESSAGETIME;
            messages.pop();
            if(messages.empty()) {
                return;
            }
        }
        const float inset = pUI->getContentInset(HDUI::Field);
        const SDL_Rect clip = { dest.x + 2, dest.y + 2, dest.w - 4, dest.h - 4 };
        SDL_SetRenderClipRect(renderer, &clip);
        const float scroll = (timer > 0) ? static_cast<float>(timer / MESSAGESCROLLSPEED) : 0.0f;
        pUI->drawText(messages.front(), HDUI::Body, std::min(12.0f, field.h * 0.6f), pUI->getColor("text"),
                      SDL_FRect{ field.x + inset + 4.0f, field.y - scroll, field.w - 2.0f * inset, field.h }, HDUI::Align::Left);
        SDL_SetRenderClipRect(renderer, nullptr);
        return;
    }

    sdl3::renderTexture(renderer, pBackground, nullptr, &dest);

    // draw message
    if(!messages.empty()) {
        if(timer++ == MESSAGESCROLLTIME) {
            timer = -MESSAGETIME;
            // delete first message
            messages.pop();

            // if no more messages leave
            if(messages.empty()) {
                return;
            };
        };

        //draw text
        if(currentMessage != messages.front()) {
            currentMessage = messages.front();
            pCurrentMessageTexture = pFontManager->createTextureWithText(currentMessage, COLOR_BLACK, 12);
        }

        if(pCurrentMessageTexture != nullptr) {
            SDL_Rect textLocation = { position.x + 10, position.y + 6, 0, 0 };
            SDL_Rect cut = { 0, 0, 0, 0 };

            if(timer>0) {
                // start scrolling the text
                int newsTickerInnerEdgeY = position.y + 4;
                textLocation.y -= (timer / MESSAGESCROLLSPEED);
                if(textLocation.y < newsTickerInnerEdgeY) {
                    cut.y = newsTickerInnerEdgeY - textLocation.y;
                    textLocation.y = newsTickerInnerEdgeY;
                }
            }

            textLocation.w = cut.w = getWidth(pCurrentMessageTexture.get());
            textLocation.h = cut.h = getHeight(pCurrentMessageTexture.get()) - cut.y;
            sdl3::renderTexture(renderer, pCurrentMessageTexture.get(), &cut, &textLocation);
        }
    };
}
