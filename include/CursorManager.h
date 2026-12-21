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

#ifndef CURSORMANAGER_H
#define CURSORMANAGER_H

#include <SDL3/SDL.h>
#include <vector>

class CursorManager {
private:
    bool initialized;
    
public:
    CursorManager();
    ~CursorManager();
    
    void initialize();
    void cleanup();

    /// shows the normal cursor in the size that fits the window (also used by the menus)
    static void showNormalCursor();
    /// shows the current cursor again (and rebuilds the cursors if the window scale or look changed); used after window
    /// events, because macOS sometimes replaces the game cursor with its own arrow
    static void refreshCursor();
    /// re-applies the cursor on window, focus and full screen events (call once after SDL_Init)
    static void installEventWatch();
    /// frees all cursors; must be called before SDL_Quit()
    static void freeCursors();

    void setCursorMode(int mode);
    bool canSetCursorMode(int mode, const std::vector<Uint32>& selectedObjects);
    bool isInitialized() const { return initialized; }
};

#endif // CURSORMANAGER_H
