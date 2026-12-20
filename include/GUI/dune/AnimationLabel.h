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

#ifndef ANIMATIONLABEL_H
#define ANIMATIONLABEL_H

#include <misc/SDL3Compat.h>
#include <GUI/Widget.h>
#include <FileClasses/Animation.h>
#include <HDUI.h>

/// A widget for showning an animation
class AnimationLabel : public Widget
{
public:

    /// default constructor
    AnimationLabel() {
        enableResizing(false,false);
        pAnim = nullptr;
    }

    /// destructor
    virtual ~AnimationLabel() { ; };

    /**
        Set the current animation that should be shown in this widget.
        \param newAnimation the new animation to show
    */
    void setAnimation(Animation *newAnimation) {
        pAnim = newAnimation;
        hdStartTicks = 0;
    };

    /**
        This method returns the stored animation.
        \return the stored animation
    */
    Animation* getAnimation() const { return pAnim; };

    /**
        Draws this widget to screen. This method is called before drawOverlay().
        \param  position    Position to draw the widget to
    */
    inline void draw(Point position) override
    {
        if(pAnim == nullptr) {
            return;
        }

        SDL_Texture* tex = pAnim->getFrameTexture();

        if(isVisible() && !pAnim->getHDName().empty()) {
            if(HDUI* pUI = HDUI::get()) {
                // HD look: the painted version of the animation, in the size of the classic one
                if(hdStartTicks == 0) {
                    hdStartTicks = SDL_GetTicks();
                }
                const SDL_FRect rect = { static_cast<float>(position.x), static_cast<float>(position.y), static_cast<float>(getWidth(tex)), static_cast<float>(getHeight(tex)) };
                if(pUI->drawAnimation(pAnim->getHDName(), rect, SDL_GetTicks() - hdStartTicks)) {
                    return;
                }
            }
        }

        if(isVisible()) {
            SDL_Rect dest = calcDrawingRect(tex, position.x, position.y);
            sdl3::renderTexture(renderer, tex, nullptr, &dest);
        }
    };

    /**
        Returns the minimum size of this animation label. The widget should not
        be resized to a size smaller than this.
        \return the minimum size of this animation label
    */
    Point getMinimumSize() const override
    {
        SDL_Surface* surface = pAnim->getFrame();
        if(surface != nullptr) {
            return Point((Sint32) surface->w, (Sint32) surface->h);
        } else {
            return Point(0,0);
        }
    }

private:
    Animation* pAnim;
    Uint64 hdStartTicks = 0;    ///< when the HD animation started
};

#endif //ANIMATIONLABEL_H
