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

#ifndef TEXTBUTTON_H
#define TEXTBUTTON_H

#include "Button.h"
#include "GUIStyle.h"

#include <HDUI.h>

#include <algorithm>

#include <string>

#include <iostream>

/// A class for a text button
class TextButton : public Button {
public:
    /// Default contructor
    TextButton() {
        textcolor = COLOR_DEFAULT;
        textshadowcolor = COLOR_DEFAULT;

        enableResizing(true,true);
    }

    TextButton(const TextButton &) = default;
    TextButton(TextButton &&) = default;
    TextButton& operator=(const TextButton &) = default;
    TextButton& operator=(TextButton &&) = default;

    /// destructor
    virtual ~TextButton() = default;

    /**
        This method sets a new text for this button and resizes this button
        to fit this text.
        \param  text The new text for this button
    */
    virtual void setText(const std::string& text) {
        this->text = text;
        resizeAll();
    }

    /**
        Get the text of this button.
        \return the text of this button
    */
    const std::string& getText() const noexcept { return text; };

    /**
        Sets the text color for this button.
        \param  textcolor       the color of the text (COLOR_DEFAULT = default color)
        \param  textshadowcolor the color of the shadow of the text (COLOR_DEFAULT = default color)
    */
    virtual void setTextColor(Uint32 textcolor, Uint32 textshadowcolor = COLOR_DEFAULT) {
        this->textcolor = textcolor;
        this->textshadowcolor = textshadowcolor;
        invalidateTextures();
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
        This method resizes the button to width and height. This method should only
        called if the new size is a valid size for this button (See getMinumumSize).
        \param  width   the new width of this button
        \param  height  the new height of this button
    */
    void resize(Uint32 width, Uint32 height) override
    {
        invalidateTextures();
        Button::resize(width,height);
    }

    /**
        Returns the minimum size of this button. The button should not
        resized to a size smaller than this.
        \return the minimum size of this button
    */
    Point getMinimumSize() const override
    {
        return GUIStyle::getInstance().getMinimumButtonSize(text);
    }

    /**
        Draws this button. In the HD look (F8) it is drawn with the HD UI kit: metal button, glowing edge in the
        house color, Rajdhani text. The size and the layout stay as in the classic look.
        \param  position    Position to draw the button to
    */
    void draw(Point position) override
    {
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
        SDL_Color glow = pUI->getGlowColor();
        glow.a = (part == HDUI::ButtonDisabled) ? 0 : (part == HDUI::ButtonNormal) ? 150 : 255;
        pUI->drawPart(part, rect, glow);

        // hover keeps the normal text tone (style guide); disabled is dimmed
        const SDL_Color textColor = pUI->getColor(isEnabled() ? "text" : "text_dim");
        float fontSize = std::clamp(rect.h * 0.5f, 11.0f, 20.0f);
        // the HD font is wider than the classic one: shrink long texts to the width of the button
        const float maxTextWidth = rect.w - 10.0f;
        const float textWidth = pUI->getTextWidth(text, HDUI::Title, fontSize);
        if(textWidth > maxTextWidth && textWidth > 0.0f) {
            fontSize = std::max(8.0f, fontSize * maxTextWidth / textWidth);
        }
        SDL_FRect textRect = rect;
        if(bDown) {
            textRect.y += 1.0f;     // pressed: the label moves down with the button
        }
        pUI->drawText(text, HDUI::Title, fontSize, textColor, textRect, HDUI::Align::Center);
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

            setSurfaces(    GUIStyle::getInstance().createButtonSurface(getSize().x, getSize().y, text, false, false, textcolor, textshadowcolor),
                            GUIStyle::getInstance().createButtonSurface(getSize().x, getSize().y, text, true, true, textcolor, textshadowcolor),
                            GUIStyle::getInstance().createButtonSurface(getSize().x, getSize().y, text, false, true, textcolor, textshadowcolor));
        }
    }

private:
    Uint32 textcolor;
    Uint32 textshadowcolor;

    std::string text;       ///< Text of this button
};

#endif // TEXTBUTTON_H
