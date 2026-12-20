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

#ifndef OBJECTINTERFACE_H
#define OBJECTINTERFACE_H

#include <GUI/StaticContainer.h>
#include <HDUI.h>
#include <Definitions.h>
#include <misc/DrawingRectHelper.h>



class ObjectInterface : public StaticContainer {
public:
        ObjectInterface() : StaticContainer() { ; };

        virtual ~ObjectInterface() { ; };

        /**
            This method updates the object interface.
            If the object doesn't exists anymore then update returns false.
            \return true = everything ok, false = the object container should be removed
        */
        virtual bool update() = 0;

        /**
            Build grid hotkey (Q W E / A S D / Z X C by key position) for the slot in that column and row.
            \return true if the interface used the key
        */
        virtual bool handleBuildHotkey(int column, int row) { return false; }

        /// width of the interface: the HD side bar uses its full width (HUD variant A), the classic one leaves the indicator column free
        static int getInterfaceWidth() {
            return (HDUI::get() != nullptr) ? SIDEBARWIDTH - 8 : SIDEBARWIDTH - 25;
        }

        /// height of the part below the picture (80 pixels); the HD interface starts lower, below the credits and power rows
        static int getMainHeight() {
            return getRendererHeight() - 80 - ((HDUI::get() != nullptr) ? 178 : 148);
        }
};

#endif //OBJECTINTERFACE_H
