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


#ifndef HDICONS_H
#define HDICONS_H

#include <misc/SDL2pp.h>

/**
    Icons of the HD look (cursors and command buttons). They are drawn in code from distance fields, so they are
    smooth at every size and need no art: colored symbol, dark outline, soft shadow.
*/
enum class HDIcon {
    Arrow,          ///< normal mouse cursor (sandstone)
    Move,           ///< green chevrons
    Attack,         ///< red crosshair
    Capture,        ///< amber corner brackets
    CarryallDrop,   ///< blue arrow into a ring
    Return,         ///< harvester back to the refinery (sand)
    Deploy,         ///< MCV: build a construction yard (sand)
    Destruct,       ///< devastator self-destruct (red)
    Repair,         ///< send to repair (green wrench)
    Check,          ///< checkbox tick (sand)
    Chevron,        ///< small arrow down (drop down boxes)
    ChevronUp,      ///< small arrow up (scroll bars)
    Exit,           ///< map editor: leave (arrow out of a door frame)
    NewMap,         ///< map editor: new map (sheet of paper)
    Load,           ///< map editor: load (folder)
    Save,           ///< map editor: save (disk)
    Undo,           ///< map editor: undo (curved arrow to the left)
    Redo,           ///< map editor: redo (curved arrow to the right)
    Players,        ///< map editor: player settings (two persons)
    Settings,       ///< map editor: map settings (gear)
    Choam,          ///< map editor: CHOAM / starport (crate)
    Teams,          ///< map editor: AI teams (flag)
    MirrorNone,     ///< map editor mirror modes: frame without, with vertical, horizontal, both lines, point mirror
    MirrorHorizontal,
    MirrorVertical,
    MirrorBoth,
    MirrorPoint,
    Guard,          ///< unit modes (HD command grid): shield
    AreaGuard,      ///< shield in a ring
    Stop,           ///< octagon with a bar
    Ambush,         ///< half closed eye
    Hunt,           ///< three chevrons forward
    Retreat,        ///< arrow back to a base line
    NUM
};

/// renders the icon into a new ARGB surface of size x size pixels; nullptr on failure
sdl2::surface_ptr renderHDIcon(HDIcon icon, int size, bool withShadow = true);

/// the click point of the icon as a fraction of its size (cursor hotspot)
SDL_FPoint getHDIconHotspot(HDIcon icon);

#endif // HDICONS_H
