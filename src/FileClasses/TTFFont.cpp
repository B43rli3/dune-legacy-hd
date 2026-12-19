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

#include <FileClasses/TTFFont.h>
#include <misc/exceptions.h>

#include <Colors.h>

/// Constructor
/**
    The constructor reads the font from the ttf file given via rwop.
    \param  pRWOP        The file which contains the font
    \param  fontsize    The size of the font in pixels
*/
TTFFont::TTFFont(sdl2::RWops_ptr pRWOP, int fontsize)
{
    if(!pRWOP) {
        THROW(std::invalid_argument, "TTFFont::TTFFont(): pRWOP == nullptr!");
    }

    pTTFFont = font_ptr { TTF_OpenFontIO(pRWOP.release(), true, static_cast<float>(fontsize)) };
    if(!pTTFFont) {
        THROW(std::invalid_argument, "TTFFont::TTFFont(): TTF_OpenFontRW() failed: %s!", SDL_GetError());
    }

    TTF_SetFontHinting(pTTFFont.get(), TTF_HINTING_MONO);
    // SDL2_ttf's default: no kerning between letters changes the text widths the menus were laid out for
    TTF_SetFontKerning(pTTFFont.get(), false);

    characterHeight = TTF_GetFontHeight(pTTFFont.get());
}

/// Destructor
/**
    Frees all memory.
*/
TTFFont::~TTFFont() = default;


void TTFFont::drawTextOnSurface(SDL_Surface* pSurface, const std::string& text, Uint32 baseColor) {

    if(!text.empty()) {
        sdl2::surface_ptr pTextSurface { TTF_RenderText_Solid(pTTFFont.get(), text.c_str(), 0, RGBA2SDL(baseColor)) };
        if(!pTextSurface) {
            THROW(std::invalid_argument, "TTFFont::drawTextOnSurface(): TTF_RenderUTF8_Solid() failed: %s!", SDL_GetError());
        }

        SDL_Rect dest { 0, -2, pTextSurface->w, pTextSurface->h };
        SDL_BlitSurface(pTextSurface.get(), nullptr, pSurface, &dest);
    }
}

/// Returns the number of pixels a text needs
/**
        This methods returns the number of pixels this text would need if printed.
        \param  text    The text to be checked for it's length in pixel
        \return Number of pixels needed
*/
int TTFFont::getTextWidth(const std::string& text) const {

    int width = 0;
    if(!TTF_GetStringSize(pTTFFont.get(), text.c_str(), 0, &width, nullptr)) {
        THROW(std::invalid_argument, "TTFFont::getTextWidth(): TTF_SizeText() failed: %s!", SDL_GetError());
    }

    return width;
}

