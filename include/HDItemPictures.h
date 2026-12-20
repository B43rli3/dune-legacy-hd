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


#ifndef HDITEMPICTURES_H
#define HDITEMPICTURES_H

#include <SDL3/SDL.h>

/**
    HD pictures of units and structures for the build list and the object panel (HD look, F8).
    Packs in data/hd/icons/<Name>/ with color.png (364 x 220, 4x the classic 91 x 55) and optional mask.png
    (greyscale, white = house color). <Name> is the classic picture name (Barracks, WindTrap, Tank, ...).
    Missing packs fall back to the classic picture.
*/
namespace HDItemPictures {
    /// the HD picture of an item in the color of a house, or nullptr (HD look off or no pack)
    SDL_Texture* get(int itemID, int house);

    /// the same for a classic small detail picture id (Picture_DeathHand, ...)
    SDL_Texture* getByPicture(int picID, int house);

    /// frees all textures (call before the renderer is destroyed)
    void shutdown();
}

#endif // HDITEMPICTURES_H
