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

#ifndef SYMBOLBUTTON_H
#define SYMBOLBUTTON_H

#include "Button.h"
#include <misc/SDL2pp.h>
#include <HDUI.h>
#include <misc/MemoryLog.h>

#include <functional>
#include <string>

/// A class for a symbol button
class SymbolButton : public Button {
public:
    /// Default contructor
    SymbolButton() : Button() {
        enableResizing(true,true);
        pSymbolSurface = nullptr;
        pActiveSymbolSurface = nullptr;
    }

    /// icon for the HD look (F8); without one the button keeps its classic symbol, drawn on the HD plate
    void setHDIcon(HDIcon icon) {
        hdIcon = icon;
    }

    /// hotkey shown on a small sand plate in the top right corner (HD command grid); empty = none
    void setHDHotkey(const std::string& key) {
        hdHotkey = key;
    }

    /// own HD content instead of an icon (e.g. a terrain swatch or an HD picture); return false to show the classic symbol
    void setHDContent(std::function<bool(const SDL_FRect&)> content) {
        hdContent = std::move(content);
    }

    /**
        Draws this button. In the HD look it is a metal button with a house-color glow edge and the HD icon;
        a toggled button (current command) glows fully. Size and layout stay as in the classic look.
    */
    void draw(Point position) override {
        HDUI* pUI = HDUI::get();
        if(pUI == nullptr || !isVisible()) {
            Button::draw(position);
            return;
        }

        const bool bDown = bToggleState || bPressed;
        HDUI::Part part = HDUI::ButtonNormal;
        if(!isEnabled()) {
            part = HDUI::ButtonDisabled;
        } else if(bDown) {
            part = HDUI::ButtonPressed;
        } else if(bHover || isActive()) {
            part = HDUI::ButtonHover;
        }

        const SDL_FRect rect = { static_cast<float>(position.x), static_cast<float>(position.y),
                                 static_cast<float>(getSize().x), static_cast<float>(getSize().y) };
        // HUD variant A: the command grid (buttons with a hotkey) uses the brass slot frames; the current mode carries the house color
        std::string frameArt;
        if(!hdHotkey.empty()) {
            frameArt = !isEnabled() ? "slot_frame_disabled" : bToggleState ? "slot_frame_active_" + HDUI::getHudHouseName()
                       : bPressed ? "slot_frame_pressed" : (bHover || isActive()) ? "slot_frame_hover" : "slot_frame_normal";
        }
        if(frameArt.empty() || !pUI->drawHud(frameArt, rect, SDL_Color{ 255, 255, 255, 255 }, 0.5f)) {
            SDL_Color glow = pUI->getGlowColor();
            glow.a = (part == HDUI::ButtonDisabled) ? 0 : (part == HDUI::ButtonNormal) ? 110 : 255;
            pUI->drawPart(part, rect, glow);
        }

        const float inset = std::max(3.0f, std::min(rect.w, rect.h) * 0.12f);
        SDL_FRect iconRect = { rect.x + inset, rect.y + inset + (bDown ? 1.0f : 0.0f), rect.w - 2 * inset, rect.h - 2 * inset };
        if(hdContent && hdContent(iconRect)) {
            // drawn by the owner
        } else if(hdIcon != HDIcon::NUM) {
            pUI->drawIcon(hdIcon, iconRect, !isEnabled());
        } else if(pSymbolSurface) {
            // classic symbol on the HD plate
            if(!pHDSymbolTexture) {
                pHDSymbolTexture = sdl2::texture_ptr{ MemoryLog::track(MemoryLog::Category::UserInterface, SDL_CreateTextureFromSurface(renderer, pSymbolSurface.get())) };
            }
            if(pHDSymbolTexture) {
                const SDL_FRect dest = { rect.x + (rect.w - pSymbolSurface->w) / 2.0f, rect.y + (rect.h - pSymbolSurface->h) / 2.0f + (bDown ? 1.0f : 0.0f),
                                         static_cast<float>(pSymbolSurface->w), static_cast<float>(pSymbolSurface->h) };
                SDL_RenderTexture(renderer, pHDSymbolTexture.get(), nullptr, &dest);
            }
        }

        if(!hdHotkey.empty()) {
            const float textW = pUI->getTextWidth(hdHotkey, HDUI::Title, 7.0f);
            const SDL_FRect plate = { rect.x + rect.w - textW - 6.0f, rect.y + 1.0f, textW + 5.0f, 9.0f };
            if(!pUI->drawHud("hotkey_plate", plate, SDL_Color{ 255, 255, 255, 255 }, 0.5f)) pUI->drawPart(HDUI::PlateSand, plate);
            pUI->drawText(hdHotkey, HDUI::Title, 7.0f, pUI->getColor("text_sand"), plate, HDUI::Align::Center);
        }
    }

    /// destructor
    virtual ~SymbolButton() = default;

    /**
        This method is used for setting the symbol for this button.
        \param  pSymbolSurface          This is the symbol to show
        \param  pActiveSymbolSurface    This is the symbol to show on mouse over
    */
    virtual void setSymbol(sdl2::surface_unique_or_nonowning_ptr pSymbolSurface, sdl2::surface_unique_or_nonowning_ptr pActiveSymbolSurface = nullptr) {
        if(!pSymbolSurface) {
            return;
        }

        this->pSymbolSurface = std::move(pSymbolSurface);
        this->pActiveSymbolSurface = std::move(pActiveSymbolSurface);
        pHDSymbolTexture.reset();

        resizeAll();
    }

    /**
        This method resizes the button. This method should only
        called if the new size is a valid size for this button (See getMinumumSize).
        \param  newSize the new size of this progress bar
    */
    void resize(Point newSize) override
    {
        resize(newSize.x,newSize.y);
    }

    /**
        This method resized the button to width and height. This method should only
        called if the new size is a valid size for this button (See getMinumumSize).
        \param  width   the new width of this button
        \param  height  the new height of this button
    */
    void resize(Uint32 width, Uint32 height) override
    {
        invalidateTextures();
        Widget::resize(width,height);
    }

    /**
        Returns the minimum size of this button. The button should not
        resized to a size smaller than this.
        \return the minimum size of this button
    */
    Point getMinimumSize() const override
    {
        if(pSymbolSurface) {
            return Point((Sint32) pSymbolSurface->w + 5, (Sint32) pSymbolSurface->h + 5);
        } else {
            return Point(0,0);
        }
    }

protected:
    /**
        This method is called whenever the textures of this widget are needed, e.g. before drawing. This method
        should be overwritten by subclasses if they like to defer texture creation as long as possible.
        This method should first check whether a renewal of the textures is necessary.
    */
    void updateTextures() override
    {
        Button::updateTextures();

        if(!pUnpressedTexture) {
            invalidateTextures();

            sdl2::surface_ptr pUnpressed = GUIStyle::getInstance().createButtonSurface(getSize().x, getSize().y, "", false, true);
            sdl2::surface_ptr pPressed = GUIStyle::getInstance().createButtonSurface(getSize().x, getSize().y, "", true, true);
            sdl2::surface_ptr pActive;

            if(pSymbolSurface) {
                SDL_Rect dest = calcAlignedDrawingRect(pSymbolSurface.get(), pUnpressed.get());
                SDL_BlitSurface(pSymbolSurface.get(), nullptr, pUnpressed.get(), &dest);

                dest.x++;
                dest.y++;
                SDL_BlitSurface(pActiveSymbolSurface ? pActiveSymbolSurface.get() : pSymbolSurface.get(), nullptr, pPressed.get(), &dest);
            }

            if(pActiveSymbolSurface) {
                pActive = GUIStyle::getInstance().createButtonSurface(getSize().x, getSize().y, "", false, true);

                SDL_Rect dest = calcAlignedDrawingRect(pActiveSymbolSurface.get(), pActive.get());
                SDL_BlitSurface(pActiveSymbolSurface.get(), nullptr, pActive.get(), &dest);
            }

            Button::setSurfaces(std::move(pUnpressed), std::move(pPressed), std::move(pActive));
        }
    }

private:
    HDIcon hdIcon = HDIcon::NUM;            ///< NUM = no HD icon
    std::string hdHotkey;                   ///< hotkey plate in the HD look, empty = none
    std::function<bool(const SDL_FRect&)> hdContent;   ///< own HD content
    sdl2::texture_ptr pHDSymbolTexture;     ///< classic symbol as texture for the HD plate
    sdl2::surface_unique_or_nonowning_ptr pSymbolSurface;
    sdl2::surface_unique_or_nonowning_ptr pActiveSymbolSurface;

};

#endif //SYMBOLBUTTON_H
