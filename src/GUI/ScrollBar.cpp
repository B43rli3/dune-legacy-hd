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
#include <GUI/ScrollBar.h>
#include <HDUI.h>

#include <tuple>

ScrollBar::ScrollBar() : Widget() {
    color = COLOR_DEFAULT;
    minValue = 1;
    maxValue = 1;
    currentValue = 1;
    bigStepSize = 10;
    bDragSlider = false;

    enableResizing(false,true);

    updateArrowButtonSurface();

    arrow1.setOnClick(std::bind(&ScrollBar::onArrow1, this));
    arrow2.setOnClick(std::bind(&ScrollBar::onArrow2, this));

    pBackground = nullptr;

    resize(ScrollBar::getMinimumSize());
}

ScrollBar::~ScrollBar() = default;

void ScrollBar::handleMouseMovement(Sint32 x, Sint32 y, bool insideOverlay) {
    arrow1.handleMouseMovement(x,y,insideOverlay);
    arrow2.handleMouseMovement(x,y - getSize().y + arrow2.getSize().y,insideOverlay);

    if(bDragSlider) {
        int SliderAreaHeight = getSize().y - arrow1.getSize().y - arrow2.getSize().y;
        int Range = (maxValue - minValue + 1);

        double OneTickHeight = static_cast<double>(SliderAreaHeight - sliderButton.getSize().y) / static_cast<double>(Range - 1);

        setCurrentValue(static_cast<int>((y - dragPositionFromSliderTop - arrow1.getSize().y) / OneTickHeight));
    }
}

bool ScrollBar::handleMouseLeft(Sint32 x, Sint32 y, bool pressed) {
    if(pressed == false) {
        bDragSlider = false;
    }

    if(x >= 0 && x < getSize().x && y >= 0 && y < getSize().y) {
        if(arrow1.handleMouseLeft(x, y, pressed) || arrow2.handleMouseLeft(x, y - getSize().y + arrow2.getSize().y, pressed)) {
            // one of the arrow buttons clicked
            return true;
        } else {
            if(pressed) {
                if(y < sliderPosition.y) {
                    // between up arrow and slider
                    setCurrentValue(currentValue-bigStepSize);
                } else if(y > sliderPosition.y + sliderButton.getSize().y) {
                    // between slider and down button
                    setCurrentValue(currentValue+bigStepSize);
                } else {
                    // slider button
                    bDragSlider = true;
                    dragPositionFromSliderTop = y - sliderPosition.y;
                }
            }
            return true;
        }
    } else {
        return false;
    }
}

bool ScrollBar::handleMouseWheel(Sint32 x, Sint32 y, bool up)  {
    if((x >= 0) && (x < getSize().x) && (y >= 0) && (y < getSize().y)) {
        if(up == true) {
            setCurrentValue(currentValue-1);
        } else {
            setCurrentValue(currentValue+1);
        }
        return true;
    } else {
        return false;
    }
}

bool ScrollBar::handleKeyPress(SDL_KeyboardEvent& key) {
    return true;
}

void ScrollBar::draw(Point position) {
    if(isVisible() == false) {
        return;
    }

    if(HDUI* pUI = HDUI::get()) {
        // HD look: dark track, metal arrow buttons with chevrons, metal slider (the classic buttons still take the clicks)
        const SDL_FRect track = { static_cast<float>(position.x), static_cast<float>(position.y),
                                  static_cast<float>(getSize().x), static_cast<float>(getSize().y) };
        pUI->drawPart(HDUI::Field, track);
        const float bw = static_cast<float>(arrow1.getSize().x);
        const float bh = static_cast<float>(arrow1.getSize().y);
        const SDL_FRect up = { track.x, track.y, bw, bh };
        const SDL_FRect down = { track.x, track.y + track.h - static_cast<float>(arrow2.getSize().y), bw, static_cast<float>(arrow2.getSize().y) };
        for(const auto& [r, pButton, icon] : { std::tuple{ up, &arrow1, HDIcon::ChevronUp }, { down, &arrow2, HDIcon::Chevron } }) {
            pUI->drawPart(pButton->getToggleState() ? HDUI::ButtonPressed : HDUI::ButtonNormal, r);
            const float side = std::min(r.w, r.h) - 4.0f;
            pUI->drawIcon(icon, SDL_FRect{ r.x + (r.w - side) / 2.0f, r.y + (r.h - side) / 2.0f, side, side });
        }
        const SDL_FRect slider = { track.x + sliderPosition.x, track.y + sliderPosition.y,
                                   static_cast<float>(sliderButton.getSize().x), static_cast<float>(sliderButton.getSize().y) };
        SDL_Color glow = pUI->getGlowColor();
        glow.a = 120;
        pUI->drawPart(HDUI::ButtonHover, slider, glow);
        return;
    }

    updateTextures();

    if(pBackground != nullptr) {
        SDL_Rect dest = calcDrawingRect(pBackground.get(), position.x, position.y);
        sdl3::renderTexture(renderer, pBackground.get(), nullptr, &dest);
    }

    arrow1.draw(position);
    Point p = position;
    p.y = p.y + getSize().y - arrow2.getSize().y;
    arrow2.draw(p);
    sliderButton.draw(position+sliderPosition);
}

void ScrollBar::resize(Uint32 width, Uint32 height) {
    Widget::resize(width,height);

    invalidateTextures();

    updateSliderButton();
}

void ScrollBar::updateSliderButton() {
    double Range = static_cast<double>(maxValue - minValue + 1);
    int ArrowHeight = GUIStyle::getInstance().getMinimumScrollBarArrowButtonSize().y;
    double SliderAreaHeight = static_cast<double>(getSize().y - 2 * ArrowHeight);

    if(SliderAreaHeight < 0.0) {
        SliderAreaHeight = GUIStyle::getInstance().getMinimumScrollBarArrowButtonSize().y;
    }

    double SliderButtonHeight;
    double OneTickHeight;

    if(Range <= 1) {
        SliderButtonHeight = SliderAreaHeight;
        OneTickHeight = 0;
    } else {
        SliderButtonHeight = (SliderAreaHeight*bigStepSize) / (Range+bigStepSize);
        if(SliderButtonHeight <= 7) {
            SliderButtonHeight = 7;
        }
        OneTickHeight = (SliderAreaHeight - SliderButtonHeight)/(Range-1);
    }

    sliderButton.resize(getSize().x, lround(SliderButtonHeight));
    sliderPosition.x = 0;
    sliderPosition.y = ArrowHeight +  lround((currentValue - minValue)*OneTickHeight);
}

void ScrollBar::updateArrowButtonSurface() {
    arrow1.setSurfaces( GUIStyle::getInstance().createScrollBarArrowButton(false,false,false,color),
                        GUIStyle::getInstance().createScrollBarArrowButton(false,true,true,color),
                        GUIStyle::getInstance().createScrollBarArrowButton(false,false,true,color));

    arrow2.setSurfaces( GUIStyle::getInstance().createScrollBarArrowButton(true,false,false,color),
                        GUIStyle::getInstance().createScrollBarArrowButton(true,true,true,color),
                        GUIStyle::getInstance().createScrollBarArrowButton(true,false,true,color));
}


