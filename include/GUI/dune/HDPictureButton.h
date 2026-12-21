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
#include <HDIcons.h>
#include <sand.h>

#include <algorithm>
#include <cstdlib>
#include <string>

/**
    A picture button of the classic interface (e.g. "Options" and "Mentat" in the top bar, the text is part of the
    picture) that is drawn as an HD text button in the HD look (F8). Size and position stay the same.
*/
class HDPictureButton : public PictureButton {
public:
    /// the text shown in the HD look
    void setHDLabel(const std::string& label) { hdLabel = label; }

    /// draw an arrow instead of a text in the HD look: -1 = up, 1 = down, -2 = left, 2 = right, 0 = none
    void setHDArrow(int direction) { hdArrow = direction; }

    /// draw an HD icon instead of a text in the HD look
    void setHDIcon(HDIcon icon) { hdIcon = icon; }

    /// draw a house card in the HD look: the painted crest (hud/crest_<house>) and the house name below it; -1 = off
    void setHDCrest(int house) { hdCrest = house; }

    void draw(Point position) override {
        HDUI* pUI = HDUI::get();
        if(pUI == nullptr || !isVisible()) {
            PictureButton::draw(position);
            return;
        }
        const bool bDown = bToggleState || bPressed;
        if(hdCrest >= 0 && drawHDCrest(*pUI, position, bDown)) {
            return;
        }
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
        const SDL_Color textColor = pUI->getColor(isEnabled() ? "text" : "text_dim");
        if(hdIcon != HDIcon::NUM) {
            const float side = std::min(textRect.w, textRect.h) * 0.8f;
            const SDL_FRect iconRect = { textRect.x + (textRect.w - side) / 2.0f, textRect.y + (textRect.h - side) / 2.0f, side, side };
            pUI->drawIcon(hdIcon, iconRect, !isEnabled());
        } else if(hdArrow != 0) {
            // a small triangle in the text color
            const float cx = textRect.x + textRect.w / 2.0f;
            const float cy = textRect.y + textRect.h / 2.0f;
            const float half = std::min(textRect.w, textRect.h) * 0.22f;
            const SDL_FColor c = { textColor.r / 255.0f, textColor.g / 255.0f, textColor.b / 255.0f, 1.0f };
            const float dir = (hdArrow > 0) ? 1.0f : -1.0f;
            const float tip = dir * half * 0.8f;
            SDL_Vertex v[3];
            if(std::abs(hdArrow) == 1) {
                v[0] = { { cx - half, cy - tip }, c, { 0, 0 } };
                v[1] = { { cx + half, cy - tip }, c, { 0, 0 } };
                v[2] = { { cx, cy + tip }, c, { 0, 0 } };
            } else {
                v[0] = { { cx - tip, cy - half }, c, { 0, 0 } };
                v[1] = { { cx - tip, cy + half }, c, { 0, 0 } };
                v[2] = { { cx + tip, cy }, c, { 0, 0 } };
            }
            SDL_RenderGeometry(renderer, nullptr, v, 3, nullptr, 0);
        } else {
            // long texts ("Verlassen") get a smaller font, so they stay inside the button
            float sizePx = std::clamp(rect.h * 0.55f, 11.0f, 20.0f);
            const float maxWidth = rect.w - 14.0f;
            while((sizePx > 9.0f) && (pUI->getTextWidth(hdLabel, HDUI::Title, sizePx) > maxWidth)) {
                sizePx -= 0.5f;
            }
            pUI->drawText(hdLabel, HDUI::Title, sizePx, textColor, textRect);
        }
    }

private:
    /// house card: card frame, crest, house name in the title font with the house glow; false if there is no crest art
    bool drawHDCrest(HDUI& ui, Point position, bool bDown) {
        const std::string crest = "crest_" + HDUI::getHudHouseName(hdCrest);
        if(ui.getHudArt(crest) == nullptr) {
            return false;
        }
        const SDL_FRect rect = { static_cast<float>(position.x), static_cast<float>(position.y),
                                 static_cast<float>(getSize().x), static_cast<float>(getSize().y) };
        const float lift = bDown ? 1.0f : 0.0f;
        // card: dark field, house glow on hover
        SDL_Color glow = ui.getGlowColor(hdCrest);
        glow.a = bHover ? 255 : 110;
        ui.drawPart(HDUI::Field, rect, glow);
        // crest: as large as the card allows above the name plate
        const float nameH = 30.0f;
        const float side = std::min(rect.w - 20.0f, rect.h - nameH - 18.0f);
        const SDL_FRect crestRect = { rect.x + (rect.w - side) / 2.0f, rect.y + 8.0f + lift, side, side };
        const Uint8 shade = bHover ? 255 : 225;
        ui.drawHud(crest, crestRect, SDL_Color{ shade, shade, shade, 255 });
        // name plate
        const SDL_FRect plate = { rect.x + 12.0f, rect.y + rect.h - nameH - 6.0f + lift, rect.w - 24.0f, nameH };
        ui.drawPart(HDUI::PlateSand, plate, SDL_Color{ 0, 0, 0, 0 });
        SDL_Color nameGlow = ui.getGlowColor(hdCrest);
        nameGlow.a = bHover ? 200 : 120;
        const std::string name = getHouseNameByNumber(static_cast<HOUSETYPE>(hdCrest));
        float sizePx = 20.0f;
        while((sizePx > 11.0f) && (ui.getTextWidth(name, HDUI::Title, sizePx) > plate.w - 12.0f)) {
            sizePx -= 0.5f;
        }
        ui.drawTitle(name, sizePx, plate, nameGlow);
        return true;
    }

    std::string hdLabel;
    int hdArrow = 0;
    HDIcon hdIcon = HDIcon::NUM;
    int hdCrest = -1;
};

/**
    A background picture of the classic interface (top bar, side bar) that is drawn as an HD metal panel in the HD look.
    It remembers where it was drawn, so overlays (credits, power) can be placed relative to it.
*/
class HDPanelLabel : public PictureLabel {
public:
    void setGlowAlpha(Uint8 alpha) { glowAlpha = alpha; }

    /// draw the HD panel this much taller than the widget (the classic top bar has a decorative edge below the widget)
    void setHDExtraHeight(int extra) { extraHeight = extra; }

    /// HUD art (data/hd/ui/hud/<name>.png) drawn instead of the metal panel if it exists; borderScale shrinks its 9-slice border
    void setHDHudArt(const std::string& name, float borderScale = 1.0f) { hudArt = name; hudBorderScale = borderScale; }

    void draw(Point position) override {
        lastPosition = position;
        HDUI* pUI = HDUI::get();
        if(pUI == nullptr || !isVisible()) {
            PictureLabel::draw(position);
            return;
        }
        const SDL_FRect rect = { static_cast<float>(position.x), static_cast<float>(position.y),
                                 static_cast<float>(getSize().x), static_cast<float>(getSize().y + extraHeight) };
        if(!hudArt.empty() && pUI->drawHud(hudArt, rect, SDL_Color{ 255, 255, 255, 255 }, hudBorderScale)) {
            return;
        }
        SDL_Color glow = pUI->getGlowColor();
        glow.a = glowAlpha;
        pUI->drawPart(HDUI::Panel, rect, glow);
    }

    /// where this label was drawn last
    const Point& getLastPosition() const { return lastPosition; }

private:
    Uint8 glowAlpha = 160;
    int extraHeight = 0;
    std::string hudArt;
    float hudBorderScale = 1.0f;
    Point lastPosition;
};

#endif // HDPICTUREBUTTON_H
