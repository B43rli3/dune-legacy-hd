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


#ifndef HDMENUDECOR_H
#define HDMENUDECOR_H

#include <GUI/PictureLabel.h>
#include <HDUI.h>
#include <globals.h>

/**
    HD replacements (F8) for the classic decorations of the menus: the planet picture gets an HD field instead of
    its golden frame, the "Dune Legacy" logo becomes a glowing title and the golden button border a metal panel.
*/
namespace HDMenuDecor {

/// planet picture with a golden frame of frameWidth logical pixels; uses the painted HD planet if there is one
inline void framedPicture(PictureLabel& label, SDL_Texture* pTexture, float frameWidth = 6.0f) {
    label.setHDDraw([pTexture, frameWidth](const SDL_FRect& rect) {
        HDUI* pUI = HDUI::get();
        if(pUI == nullptr || pTexture == nullptr) {
            return false;
        }
        const SDL_FRect dest = { rect.x + frameWidth, rect.y + frameWidth, rect.w - 2.0f * frameWidth, rect.h - 2.0f * frameWidth };
        SDL_Color glow = pUI->getGlowColor();
        glow.a = 150;
        pUI->drawPart(HDUI::Field, rect, glow);
        if(SDL_Texture* pHDPlanet = pUI->getMenuPlanet()) {
            // painted HD planet (Grafik), without a frame of its own: about 2% of each edge is under the field frame
            float texW = 0.0f;
            float texH = 0.0f;
            SDL_GetTextureSize(pHDPlanet, &texW, &texH);
            const SDL_FRect src = { texW * 0.02f, texH * 0.02f, texW * 0.96f, texH * 0.96f };
            SDL_RenderTexture(renderer, pHDPlanet, &src, &dest);
            return true;
        }
        float texW = 0.0f;
        float texH = 0.0f;
        SDL_GetTextureSize(pTexture, &texW, &texH);
        const float fx = frameWidth * texW / rect.w;
        const float fy = frameWidth * texH / rect.h;
        const SDL_FRect src = { fx, fy, texW - 2.0f * fx, texH - 2.0f * fy };
        SDL_RenderTexture(renderer, pTexture, &src, &dest);
        return true;
    });
}

/// "DUNE LEGACY" title instead of the logo picture
inline void title(PictureLabel& label) {
    label.setHDDraw([](const SDL_FRect& rect) {
        HDUI* pUI = HDUI::get();
        if(pUI == nullptr) {
            return false;
        }
        const SDL_FRect titleRect = { rect.x - 80.0f, rect.y - 6.0f, rect.w + 160.0f, rect.h + 12.0f };
        pUI->drawTitle("DUNE LEGACY", 30.0f, titleRect, pUI->getGlowColor());
        return true;
    });
}

/// metal panel instead of the golden border around the menu buttons; extraBottom grows it downwards (the classic
/// border is a fixed picture, some menus have more buttons than fit into it)
inline void panel(PictureLabel& label, float extraBottom = 0.0f) {
    label.setHDDraw([extraBottom](const SDL_FRect& border) {
        const SDL_FRect rect = { border.x, border.y, border.w, border.h + extraBottom };
        HDUI* pUI = HDUI::get();
        if(pUI == nullptr) {
            return false;
        }
        SDL_Color glow = pUI->getGlowColor();
        glow.a = 150;
        pUI->drawPart(HDUI::Panel, rect, glow);
        return true;
    });
}

} // namespace HDMenuDecor

#endif // HDMENUDECOR_H
