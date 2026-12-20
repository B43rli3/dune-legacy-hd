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

#ifndef PICTURELABEL_H
#define PICTURELABEL_H

#include "Widget.h"
#include <misc/draw_util.h>
#include <misc/SDL2pp.h>

#include <functional>

/// A class for showning a static picture
class PictureLabel : public Widget {
public:

    /// default constructor
    PictureLabel() {
    }

    /// destructor
    virtual ~PictureLabel() {
    }

    /**
        This method sets the surface for this picture label.
        \param  pSurface    This surface is shown
    */
    virtual void setSurface(sdl2::surface_unique_or_nonowning_ptr pSurface) {
        setTexture(convertSurfaceToTexture(pSurface.get()));
    }

    /**
        This method sets the texture for this picture label.
        \param  pTexture        This texture is shown
    */
    virtual void setTexture(sdl2::texture_unique_or_nonowning_ptr pTexture) {
        this->pTexture = std::move(pTexture);

        if(this->pTexture) {
            resize(getTextureSize(this->pTexture.get()));
        } else {
            resize(0,0);
        }
    }

    /**
        Returns the minimum size of this picture label. The picture label should not
        be resized to a size smaller than this.
        \return the minimum size of this picture label
    */
    Point getMinimumSize() const override
    {
        if(pTexture) {
            return getTextureSize(pTexture.get());
        } else {
            return Point(0,0);
        }
    }

    /**
        Draws this button to screen. This method is called before drawOverlay().
        \param  position    Position to draw the button to
    */
    void draw(Point position) override
    {
        if(isVisible() == false) {
            return;
        }

        if(hdDraw) {
            const SDL_FRect rect = { static_cast<float>(position.x), static_cast<float>(position.y),
                                     static_cast<float>(getSize().x), static_cast<float>(getSize().y) };
            if(hdDraw(rect)) {
                return;
            }
        }

        if(!pTexture) {
            return;
        }

        SDL_Rect dest = calcDrawingRect(pTexture.get(), position.x, position.y);
        sdl3::renderTexture(renderer, pTexture.get(), nullptr, &dest);
    }


    /**
        Replaces the picture in the HD look (F8): the function gets the rectangle of the label and returns true if it
        has drawn something instead of the picture (false = draw the classic picture).
    */
    void setHDDraw(std::function<bool(const SDL_FRect&)> hdDraw) {
        this->hdDraw = std::move(hdDraw);
    }

private:
    std::function<bool(const SDL_FRect&)> hdDraw;
    sdl2::texture_unique_or_nonowning_ptr pTexture;  ///< The texture that is shown
};

#endif // PICTURELABEL_H
