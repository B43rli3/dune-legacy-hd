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

#ifndef LABEL_H
#define LABEL_H

#include "Widget.h"
#include "GUIStyle.h"
#include <misc/draw_util.h>
#include <misc/string_util.h>
#include <misc/SDL2pp.h>
#include <HDUI.h>

#include <string>
#include <list>
#include <algorithm>
#include <cmath>

/// a class for a text label
class Label : public Widget {
public:
    /// default constructor
    Label() {
        enableResizing(true,true);
    }

    /// destructor
    virtual ~Label() = default;

    /**
        Sets a font size for this label. Default font size of a label is 14
        \param  fontSize      the font size of the new font
    */
    virtual void setTextFontSize(int fontSize) {
        this->fontSize = fontSize;
        resizeAll();
    }

    /**
        Gets the font size of this label. Default font size of a label is 14
        \return the font size of this label
    */
    virtual int getTextFontSize() const {
       return fontSize;
    }

    /**
        Sets the text color for this label.
        \param  textcolor       the color of the text (COLOR_DEFAULT = default color)
        \param  textshadowcolor the color of the shadow of the text (COLOR_DEFAULT = default color)
        \param  backgroundcolor the color of the label background (COLOR_TRANSPARENT = transparent)
    */
    virtual void setTextColor(Uint32 textcolor, Uint32 textshadowcolor = COLOR_DEFAULT, Uint32 backgroundcolor = COLOR_TRANSPARENT) {
        this->textcolor = textcolor;
        this->textshadowcolor = textshadowcolor;
        this->backgroundcolor = backgroundcolor;
        invalidateTextures();
    }

    /**
        Sets the alignment of the text in this label.
        \param alignment Combination of (Alignment_HCenter, Alignment_Left or Alignment_Right) and (Alignment_VCenter, Alignment_Top or Alignment_Bottom)
    */
    virtual inline void setAlignment(Alignment_Enum alignment) {
        this->alignment = alignment;
        invalidateTextures();
    }

    /**
        Returns the alignment of the text in this label.
        \return Combination of (Alignment_HCenter, Alignment_Left or Alignment_Right) and (Alignment_VCenter, Alignment_Top or Alignment_Bottom)
    */
    virtual Alignment_Enum getAlignment() const {
        return alignment;
    }

    /**
        This method sets a new text for this label and resizes this label
        to fit this text.
        \param  Text The new text for this button
    */
    virtual void setText(const std::string& text) {
        if(text != this->text) {
            this->text = text;
            resizeAll();
        }
    }

    /**
        HD look (F8): the label is drawn with the HD font (Exo 2) in the text color of the style (default on).
        Size and layout stay as in the classic look. Off for labels that sit on classic art.
    */
    void setHDText(bool bHDText) {
        hdText = bHDText;
    }

    /**
        HD look: breaks a long text into lines of at most maxWidth pixels (in the HD body font of this size), so a
        dialog does not grow as wide as the screen. Lines that are already broken stay. Classic look: unchanged.
    */
    static std::string wrapForHD(const std::string& text, int fontSize, int maxWidth) {
        HDUI* pUI = HDUI::get();
        if(pUI == nullptr) {
            return text;
        }
        const float sizePx = static_cast<float>(fontSize) * 1.05f;
        std::vector<std::string> out;
        size_t start = 0;
        while(true) {
            const size_t end = text.find('\n', start);
            const std::string hardLine = text.substr(start, (end == std::string::npos) ? std::string::npos : end - start);
            const std::vector<std::string> lines = greedyWordWrap(hardLine, maxWidth, [pUI, sizePx](const std::string& tmp) {
                return static_cast<int>(std::ceil(pUI->getTextWidth(tmp, HDUI::Body, sizePx)));
            });
            if(lines.empty()) {
                out.emplace_back();
            }
            for(const std::string& line : lines) {
                const size_t first = line.find_first_not_of(' ');
                out.push_back((first == std::string::npos) ? std::string() : line.substr(first));
            }
            if(end == std::string::npos) {
                break;
            }
            start = end + 1;
        }
        std::string result;
        for(size_t k = 0; k < out.size(); k++) {
            result += (k > 0 ? "\n" : "") + out[k];
        }
        return result;
    }

    /// HD look: draw the text as a menu caption (title font with glow) instead of body text
    void setHDTitle(bool bHDTitle) {
        hdTitle = bHDTitle;
    }

    /**
        Get the text of this label.
        \return the text of this button
    */
    const std::string& getText() const { return text; };

    /**
        This method resizes the label. This method should only
        called if the new size is a valid size for this label (See getMinumumSize).
        \param  newSize the new size of this progress bar
    */
    void resize(Point newSize) override
    {
        resize(newSize.x,newSize.y);
    }

    /**
        This method resizes the label to width and height. This method should only
        called if the new size is a valid size for this label (See getMinumumSize).
        \param  width   the new width of this label
        \param  height  the new height of this label
    */
    void resize(Uint32 width, Uint32 height) override
    {
        invalidateTextures();
        Widget::resize(width,height);
    }

    /**
        Returns the minimum size of this label. The label should not
        resized to a size smaller than this.
        \return the minimum size of this label
    */
    Point getMinimumSize() const override
    {
        Point p(0,0);

        //split text into single lines at every '\n'
        size_t startpos = 0;
        size_t nextpos;
        std::vector<std::string> hardLines;
        do {
            nextpos = text.find('\n',startpos);
            if(nextpos == std::string::npos) {
                hardLines.emplace_back(text, startpos, text.length()-startpos);
            } else {
                hardLines.emplace_back(text, startpos, nextpos-startpos);
                startpos = nextpos+1;
            }
        } while(nextpos != std::string::npos);

        for(const std::string& hardLine : hardLines) {
            Point minLabelSize = GUIStyle::getInstance().getMinimumLabelSize(hardLine, fontSize);
            p.x = std::max(p.x, minLabelSize.x);
            p.y += minLabelSize.y;
        }

        if(hdText) {
            if(HDUI* pUI = HDUI::get()) {
                // the HD font is a little wider and taller: never smaller than what drawHD needs without extra wrapping
                const float sizePx = static_cast<float>(fontSize) * 1.05f;
                int hdWidth = 0;
                for(const std::string& hardLine : hardLines) {
                    hdWidth = std::max(hdWidth, static_cast<int>(std::ceil(pUI->getTextWidth(hardLine, HDUI::Body, sizePx))) + 2);
                }
                p.x = std::max(p.x, hdWidth);
                p.y = std::max(p.y, static_cast<int>(std::ceil(sizePx * 1.25f * hardLines.size())));
            }
        }
        return p;
    }

    /**
        Draws this label to screen.
        \param  position    Position to draw the label to
    */
    void draw(Point position) override
    {
        if((isEnabled() == false) || (isVisible() == false)) {
            return;
        }

        if(hdText) {
            if(HDUI* pUI = HDUI::get()) {
                drawHD(*pUI, position);
                return;
            }
        }

        updateTextures();

        if(pTexture == nullptr) {
            return;
        }

        SDL_Rect dest = calcDrawingRect(pTexture.get(), position.x + getSize().x/2, position.y + getSize().y/2, HAlign::Center, VAlign::Center);
        sdl3::renderTexture(renderer, pTexture.get(), nullptr, &dest);
    };

    /**
        This static method creates a dynamic label object with Text as the label text.
        The idea behind this method is to simply create a new text label on the fly and
        add it to a container. If the container gets destroyed also this label will be freed.
        \param  text    The label text
       \param   textcolor       the color of the text (COLOR_DEFAULT = default color)
       \param   textshadowcolor the color of the shadow of the text (COLOR_DEFAULT = default color)
       \param  backgroundcolor the color of the label background (COLOR_TRANSPARENT = transparent)
        \return The new created label (will be automatically destroyed when it's parent widget is destroyed)
    */
    static Label* create(const std::string& text, Uint32 textcolor = COLOR_DEFAULT, Uint32 textshadowcolor = COLOR_DEFAULT, Uint32 backgroundcolor = COLOR_TRANSPARENT) {
        Label* label = new Label();
        label->setText(text);
        label->setTextColor(textcolor, textshadowcolor, backgroundcolor);
        label->pAllocated = true;
        return label;
    }

protected:
    /**
        This method is called whenever the textures of this widget are needed, e.g. before drawing. This method
        should be overwritten by subclasses if they like to defer texture creation as long as possible.
        This method should first check whether a renewal of the textures is necessary.
    */
    void updateTextures() override
    {
        Widget::updateTextures();

        if(!pTexture) {
            std::vector<std::string> textLines = greedyWordWrap(text,
                                                                getSize().x,
                                                                [font = fontSize](const std::string& tmp) {
                                                                    return GUIStyle::getInstance().getMinimumLabelSize(tmp, font).x - 4;
                                                                });

            pTexture = convertSurfaceToTexture(GUIStyle::getInstance().createLabelSurface(getSize().x,getSize().y,textLines,fontSize,alignment,textcolor,textshadowcolor,backgroundcolor));
        }
    }

    /**
        This method frees all textures that are used by this label
    */
    void invalidateTextures() override
    {
        pTexture.reset();
    }

private:
    void drawHD(HDUI& ui, Point position) {
        if(hdTitle) {
            SDL_Color glow = ui.getGlowColor();
            glow.a = 150;
            const SDL_FRect rect = { static_cast<float>(position.x), static_cast<float>(position.y) - 4.0f,
                                     static_cast<float>(getSize().x), static_cast<float>(getSize().y) + 8.0f };
            ui.drawTitle(text, std::max(22.0f, fontSize * 1.9f), rect, glow);
            return;
        }
        const float sizePx = static_cast<float>(fontSize) * 1.05f;
        const float lineHeight = sizePx * 1.25f;
        std::vector<std::string> lines = greedyWordWrap(text, getSize().x, [&ui, sizePx](const std::string& tmp) {
            return static_cast<int>(std::ceil(ui.getTextWidth(tmp, HDUI::Body, sizePx)));
        });

        const float totalHeight = lineHeight * lines.size();
        float y = static_cast<float>(position.y);
        if(alignment & Alignment_VCenter) {
            y += (getSize().y - totalHeight) / 2.0f;
        } else if(alignment & Alignment_Bottom) {
            y += getSize().y - totalHeight;
        }
        const HDUI::Align align = (alignment & Alignment_HCenter) ? HDUI::Align::Center
                                  : (alignment & Alignment_Right) ? HDUI::Align::Right : HDUI::Align::Left;
        const SDL_Color color = ui.getColor("text");
        for(const std::string& line : lines) {
            // the classic labels pad with a leading space; the HD font does not need it
            const size_t first = line.find_first_not_of(' ');
            const std::string trimmed = (first == std::string::npos) ? std::string() : line.substr(first);
            const SDL_FRect rect = { static_cast<float>(position.x) + 2.0f, y, static_cast<float>(getSize().x) - 4.0f, lineHeight };
            ui.drawText(trimmed, HDUI::Body, sizePx, color, rect, align);
            y += lineHeight;
        }
    }

    bool hdText = true;                 ///< use the HD font in the HD look
    bool hdTitle = false;               ///< HD look: draw as a menu caption
    int fontSize = 14;                  ///< the size of the font to use
    Uint32 textcolor = COLOR_DEFAULT;           ///< the text color
    Uint32 textshadowcolor = COLOR_DEFAULT;     ///< the color of the shadow of the text
    Uint32 backgroundcolor = COLOR_TRANSPARENT; ///< the color of the label background
    std::string text;                           ///< the text of this label
    sdl2::texture_ptr pTexture = nullptr;       ///< the texture of this label
    Alignment_Enum alignment = static_cast<Alignment_Enum>(Alignment_Left | Alignment_VCenter);   ///< the alignment of this label
};

#endif // LABEL_H
