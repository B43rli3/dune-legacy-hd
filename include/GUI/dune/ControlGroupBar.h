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

#ifndef CONTROLGROUPBAR_H
#define CONTROLGROUPBAR_H

#include <GUI/Widget.h>

/**
    HD look (F8): the control groups 1-9 as a row of slots at the bottom of the map (like StarCraft 2).
    Each used group shows its number, the picture of its most common unit or structure and how many it holds.
    A click selects the group like its number key (shift adds it to the selection). Display and selection only:
    nothing here changes the simulation. Invisible and click-through in the classic look and for empty groups.
*/
class ControlGroupBar : public Widget {
public:
    static constexpr int SLOT_WIDTH = 50;
    static constexpr int SLOT_HEIGHT = 40;
    static constexpr int SLOT_GAP = 4;

    ControlGroupBar();

    /// true if (x, y) (relative to the bar) is on a slot of a used group in the HD look
    bool isOnSlot(int x, int y) const;

    void draw(Point position) override;

    bool handleMouseLeft(Sint32 x, Sint32 y, bool pressed) override;

    Point getMinimumSize() const override { return Point(9 * SLOT_WIDTH + 8 * SLOT_GAP, SLOT_HEIGHT); }

private:
    /// the slot under (x, y) (relative to the bar) or -1
    int slotAt(int x, int y) const;
};

#endif // CONTROLGROUPBAR_H
