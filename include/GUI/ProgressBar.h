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

#ifndef PROGRESSBAR_H
#define PROGRESSBAR_H

#include "Widget.h"
#include <HDUI.h>
#include <misc/draw_util.h>
#include <misc/SDL2pp.h>

#include <string>

#include <GUI/GUIStyle.h>

#include <cmath>
#include <algorithm>


/// A class for a progress bar widget
class ProgressBar : public Widget {
public:

    /// default constructor
    ProgressBar() {
        percent = 0.0;
        color = COLOR_DEFAULT;
        bDrawShadow = false;
        pBackground = nullptr;
        pForeground = nullptr;
        enableResizing(true,true);
    }

    /// destructor
    virtual ~ProgressBar() {
        invalidateTextures();
    }

    ProgressBar(const ProgressBar&) = delete;
    ProgressBar(ProgressBar &&) = delete;
    ProgressBar& operator=(const ProgressBar &) = delete;
    ProgressBar& operator=(ProgressBar &&) = delete;

    /**
        Sets the progress of this progress bar.
        \param newPercent  Should be between 0.0 and 100.0
    */
    void setProgress(double newPercent) {
        if(percent != newPercent) {
            percent = newPercent;
            if(percent < 0.0) {
                percent = 0.0;
            } else if(percent > 100.0) {
                percent = 100.0;
            }

            invalidateTextures();
        }
    }

    /**
        Return the current progress.
        \return the current progress in percent
    */
    double getProgress() const noexcept {
        return percent;
    }

    /**
        Sets the color of the progress bar overlay
        \param  color   the new color (COLOR_DEFAULT = default)
    */
    /// HD look (F8): draw as a groove with a fill in the bar color (opt-in); black (shadow) bars are hidden
    /// HD look (F8): draw this picture (not owned) scaled to the widget size instead of the background; nullptr = classic
    void setHDPicture(SDL_Texture* pPicture) { pHDPicture = pPicture; }

    void setHDBar(bool bHD) {
        bHDBar = bHD;
    }

    void setColor(Uint32 color = COLOR_DEFAULT) {
        this->color = color;
        invalidateTextures();
    }

    /**
        Specifies if a shadow is drawn or not.
        \param  bDrawShadow if true, a shadow is drawn
    */
    void setDrawShadow(bool bDrawShadow) {
        this->bDrawShadow = bDrawShadow;
    }

    /**
        This method resized the progress bar. This method should only
        called if the new size is a valid size for this progress bar (See getMinumumSize).
        \param  newSize the new size of this progress bar
    */
    void resize(Point newSize) override
    {
        resize(newSize.x,newSize.y);
    }

    /**
        This method resizes the progress bar to width and height. This method should only
        called if the new size is a valid size for this progress bar (See getMinumumSize).
        \param  width   the new width of this progress bar
        \param  height  the new height of this progress bar
    */
    void resize(Uint32 width, Uint32 height) override
    {
        Widget::resize(width,height);

        invalidateTextures();
    }

    /**
        Draws this progress bar to screen
        \param  position    Position to draw the progress bar to
    */
    void draw(Point position) override
    {
        if(isVisible() == false) {
            return;
        }

        if(bHDBar) {
            if(HDUI* pUI = HDUI::get()) {
                // HD look: dark groove with a fill in the color of the bar (default: house color);
                // black bars are the drop shadows of the classic look and are not drawn
                if(color == COLOR_BLACK) {
                    return;
                }
                const SDL_FRect track = { position.x - 1.0f, position.y - 2.0f, getSize().x + 2.0f, getSize().y + 4.0f };
                pUI->drawPart(HDUI::Field, track);
                const SDL_Color c = (color == COLOR_DEFAULT) ? pUI->getGlowColor() : RGBA2SDL(color);
                const SDL_FRect fill = { static_cast<float>(position.x) + 1.0f, static_cast<float>(position.y),
                                         std::max(0.0f, static_cast<float>(percent / 100.0 * (getSize().x - 2))), static_cast<float>(getSize().y) };
                SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
                SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, 220);
                SDL_RenderFillRect(renderer, &fill);
                const SDL_FRect shine = { fill.x, fill.y, fill.w, std::max(1.0f, fill.h * 0.35f) };
                SDL_SetRenderDrawColor(renderer, 255, 255, 255, 50);
                SDL_RenderFillRect(renderer, &shine);
                return;
            }
        }

        updateTextures();

        if(pHDPicture != nullptr && HDUI::get() != nullptr) {
            // HD look: an HD picture in a field frame, scaled into the widget instead of the classic background
            HDUI* pUI = HDUI::get();
            const SDL_FRect dest = { static_cast<float>(position.x), static_cast<float>(position.y),
                                     static_cast<float>(getSize().x), static_cast<float>(getSize().y) };
            const float inset = pUI->getContentInset(HDUI::Field);
            SDL_Color glow = pUI->getGlowColor();
            glow.a = 170;
            pUI->drawPart(HDUI::Field, SDL_FRect{ dest.x - inset, dest.y - inset, dest.w + 2 * inset, dest.h + 2 * inset }, glow);
            SDL_RenderTexture(renderer, pHDPicture, nullptr, &dest);
        } else if(pBackground) {
            auto dest = calcDrawingRect(pBackground.get(), position.x, position.y);
            sdl3::renderTexture(renderer, pBackground.get(), nullptr, &dest);
        }

        if(pHDPicture != nullptr && HDUI::get() != nullptr) {
            // HD look: the part still loading is darkened over the whole picture (the classic overlay has an inset)
            const float done = static_cast<float>(std::clamp(percent, 0.0, 100.0) / 100.0) * getSize().x;
            const SDL_FRect rest = { position.x + done, static_cast<float>(position.y), getSize().x - done, static_cast<float>(getSize().y) };
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, 150);
            SDL_RenderFillRect(renderer, &rest);
            return;
        }

        if(pForeground) {
            auto dest = calcDrawingRect(pForeground.get(), position.x, position.y);
            if(bDrawShadow) {
                SDL_Rect dest2 = { position.x + 2, position.y + 2, (int) lround(percent*(dest.w/100.0)), dest.h };
                renderFillRect(renderer, &dest2, COLOR_BLACK);
            }

            sdl3::renderTexture(renderer, pForeground.get(), nullptr, &dest);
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
        if(!pForeground) {
            pForeground = convertSurfaceToTexture(GUIStyle::getInstance().createProgressBarOverlay(getSize().x, getSize().y, percent, color));
        }
    }

    /**
        This method frees all textures that are used by this progress bar
    */
    void invalidateTextures() override
    {
        pForeground.reset();
    }

    sdl2::texture_unique_or_nonowning_ptr   pBackground;
    sdl2::texture_ptr                       pForeground;

    SDL_Texture* pHDPicture = nullptr;
    bool bHDBar = false;        ///< HD look as a groove
    double percent;             ///< Percent from 0.0 to 100.0
    Uint32 color;               ///< The color of the progress overlay
    bool bDrawShadow;           ///< Draw shadow under the foreground surface
};

class TextProgressBar : public ProgressBar {
public:
    TextProgressBar() = default;

    virtual ~TextProgressBar() = default;

    TextProgressBar(const TextProgressBar &) = delete;
    TextProgressBar(TextProgressBar &&) = delete;
    TextProgressBar& operator=(const TextProgressBar &) = delete;
    TextProgressBar& operator=(TextProgressBar &&) = delete;
    /**
        This method sets a new text for this progress bar and resizes it
        to fit this text.
        \param  text The new text for this progress bar
    */
    virtual void setText(const std::string& text) {
        if(this->text != text) {
            this->text = text;
            resizeAll();
        }
    }

    /**
        Get the text of this progress bar.
        \return the text of this button
    */
    const std::string& getText() const noexcept { return text; };

    /// HD look (F8): a metal plate with a fill in the house color and the text; classic: the classic button picture
    void draw(Point position) override {
        HDUI* pUI = HDUI::get();
        if(pUI == nullptr || !isVisible()) {
            ProgressBar::draw(position);
            return;
        }
        const SDL_FRect rect = { static_cast<float>(position.x), static_cast<float>(position.y),
                                 static_cast<float>(getSize().x), static_cast<float>(getSize().y) };
        SDL_Color glow = pUI->getGlowColor();
        glow.a = 150;
        pUI->drawPart(HDUI::ButtonPressed, rect, glow);
        const float inset = 3.0f;
        const float fillWidth = static_cast<float>(std::clamp(percent, 0.0, 100.0) / 100.0) * (rect.w - 2 * inset);
        const SDL_FRect fill = { rect.x + inset, rect.y + inset, fillWidth, rect.h - 2 * inset };
        const SDL_Color c = (color == COLOR_DEFAULT) ? pUI->getGlowColor() : RGBA2SDL(color);
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, 120);
        SDL_RenderFillRect(renderer, &fill);
        pUI->drawText(text, HDUI::Title, std::clamp(rect.h * 0.6f, 11.0f, 20.0f), pUI->getColor("text"), rect);
    }

    /**
        Sets the text color for this progress bar.
        \param  textcolor       the color of the text (COLOR_DEFAULT = default color)
        \param  textshadowcolor the color of the shadow of the text (COLOR_DEFAULT = default color)
    */
    virtual void setTextColor(Uint32 textcolor, Uint32 textshadowcolor = COLOR_DEFAULT) {
        this->textcolor = textcolor;
        this->textshadowcolor = textshadowcolor;
        invalidateTextures();
    }

    /**
        Returns the minimum size of this progress bar. The progress bar should not
        resized to a size smaller than this.
        \return the minimum size of this progress bar
    */
    Point getMinimumSize() const override
    {
        if(text.empty()) {
            return Point(4,4);
        } else {
            return GUIStyle::getInstance().getMinimumButtonSize(text);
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
        ProgressBar::updateTextures();

        if(!pBackground) {
            pBackground = convertSurfaceToTexture(GUIStyle::getInstance().createButtonSurface(getSize().x, getSize().y, text, true, false, textcolor, textshadowcolor));
        }
    }

    /**
        This method frees all textures that are used by this progress bar
    */
    void invalidateTextures() override
    {
        ProgressBar::invalidateTextures();

        pBackground.reset();
    }

    std::string text = "";           ///< Text of this progress bar

    Uint32 textcolor = COLOR_DEFAULT;
    Uint32 textshadowcolor = COLOR_DEFAULT;
};

class PictureProgressBar: public ProgressBar {
public:
    PictureProgressBar() {
        Widget::enableResizing(false,false);
    }

    virtual ~PictureProgressBar() = default;

    PictureProgressBar(const PictureProgressBar &) = delete;
    PictureProgressBar(PictureProgressBar &&) = delete;
    PictureProgressBar& operator=(const PictureProgressBar &) = delete;
    PictureProgressBar& operator=(PictureProgressBar &&) = delete;

    void setSurface(sdl2::surface_unique_or_nonowning_ptr pBackground) {
        setTexture(convertSurfaceToTexture(pBackground.get()));
    }

    void setTexture(sdl2::texture_unique_or_nonowning_ptr pBackground) {
        this->pBackground = std::move(pBackground);

        if(this->pBackground) {
            resize(getTextureSize(this->pBackground.get()));
        } else {
            resize(4,4);
        }

        resizeAll();
    }

    /**
        This method resized the progress bar. This method should only
        called if the new size is a valid size for this progress bar (See getMinumumSize).
        \param  newSize the new size of this progress bar
    */
    void resize(Point newSize) override
    {
        resize(newSize.x,newSize.y);
    }

    /**
        This method resized the progress bar to width and height. This method should only
        called if the new size is a valid size for this progress bar (See getMinumumSize).
        \param  width   the new width of this progress bar
        \param  height  the new height of this progress bar
    */
    void resize(Uint32 width, Uint32 height) override
    {
        Widget::resize(width,height);
    }

    /**
        Returns the minimum size of this progress bar. The progress bar should not
        resized to a size smaller than this.
        \return the minimum size of this progress bar
    */
    Point getMinimumSize() const override
    {
        if(!pBackground) {
            return Point(4,4);
        } else {
            return getTextureSize(pBackground.get());
        }
    }
};

#endif // PROGRESSBAR_H
