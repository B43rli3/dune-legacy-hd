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

#ifndef HDPICTUREBUTTON_H
#define HDPICTUREBUTTON_H

#include <GUI/PictureButton.h>
#include <GUI/PictureLabel.h>
#include <HDUI.h>

#include <algorithm>
#include <string>

/**
    A picture button of the classic interface (e.g. "Options" and "Mentat" in the top bar, the text is part of the
    picture) that is drawn as an HD text button in the HD look (F8). Size and position stay the same.
*/
class HDPictureButton : public PictureButton {
public:
    /// the text shown in the HD look
    void setHDLabel(const std::string& label) { hdLabel = label; }

    void draw(Point position) override {
        HDUI* pUI = HDUI::get();
        if(pUI == nullptr || !isVisible()) {
            PictureButton::draw(position);
            return;
        }
        const bool bDown = bToggleState || bPressed;
        const HDUI::Part part = !isEnabled() ? HDUI::ButtonDisabled : bDown ? HDUI::ButtonPressed : bHover ? HDUI::ButtonHover : HDUI::ButtonNormal;
        const SDL_FRect rect = { static_cast<float>(position.x), static_cast<float>(position.y),
                                 static_cast<float>(getSize().x), static_cast<float>(getSize().y) };
        SDL_Color glow = pUI->getGlowColor();
        glow.a = (part == HDUI::ButtonDisabled) ? 0 : (part == HDUI::ButtonNormal) ? 150 : 255;
        pUI->drawPart(part, rect, glow);
        SDL_FRect textRect = rect;
        if(bDown) {
            textRect.y += 1.0f;
        }
        pUI->drawText(hdLabel, HDUI::Title, std::clamp(rect.h * 0.55f, 11.0f, 20.0f), pUI->getColor(isEnabled() ? "text" : "text_dim"), textRect);
    }

private:
    std::string hdLabel;
};

/**
    A background picture of the classic interface (top bar, side bar) that is drawn as an HD metal panel in the HD look.
    It remembers where it was drawn, so overlays (credits, power) can be placed relative to it.
*/
class HDPanelLabel : public PictureLabel {
public:
    void setGlowAlpha(Uint8 alpha) { glowAlpha = alpha; }

    void draw(Point position) override {
        lastPosition = position;
        HDUI* pUI = HDUI::get();
        if(pUI == nullptr || !isVisible()) {
            PictureLabel::draw(position);
            return;
        }
        SDL_Color glow = pUI->getGlowColor();
        glow.a = glowAlpha;
        pUI->drawPart(HDUI::Panel, SDL_FRect{ static_cast<float>(position.x), static_cast<float>(position.y),
                                              static_cast<float>(getSize().x), static_cast<float>(getSize().y) }, glow);
    }

    /// where this label was drawn last
    const Point& getLastPosition() const { return lastPosition; }

private:
    Uint8 glowAlpha = 160;
    Point lastPosition;
};

#endif // HDPICTUREBUTTON_H
