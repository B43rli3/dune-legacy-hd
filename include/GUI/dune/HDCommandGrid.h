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

#ifndef HDCOMMANDGRID_H
#define HDCOMMANDGRID_H

#include <GUI/StaticContainer.h>
#include <GUI/SymbolButton.h>
#include <FileClasses/TextManager.h>
#include <DataTypes.h>
#include <HDIcons.h>

#include <array>
#include <functional>
#include <string>
#include <vector>

/**
    HD side bar (HUD variant A): the unit commands as a grid of square slots with a hotkey plate each.
    The first rows hold the commands of the selection (move, attack, ...; hidden ones close up), the last two rows
    the six unit modes at fixed places. Used only in the HD look; the classic look keeps its button column.
*/
class HDCommandGrid : public StaticContainer {
public:
    static constexpr int COLUMNS = 4;
    static constexpr int GAP = 3;
    static constexpr int MODE_GAP = 6;     ///< extra space between the commands and the modes
    static constexpr int TOP = 6;          ///< space above the first row (below the picture)

    explicit HDCommandGrid(int width) : width(width) {
        enableResizing(false, false);
    }

    /// a command button of the owner (shown while it is visible); the grid only places it and adds the hotkey plate
    void addCommand(SymbolButton* pButton, const std::string& hotkey) {
        if(Widget* pParent = pButton->getParent()) {
            pParent->removeChildWidget(pButton);     // taken out of the classic button rows
        }
        pButton->setHDHotkey(hotkey);
        commands.push_back(pButton);
        addWidget(pButton, Point(0, 0), Point(getSlotSize(), getSlotSize()));
    }

    /// the six unit modes; onMode is called with the clicked mode
    void addModes(std::function<void(ATTACKMODE)> onMode) {
        struct ModeInfo { ATTACKMODE mode; HDIcon icon; const char* name; const char* description; const char* hotkey; };
        const std::array<ModeInfo, 6> infos = {{
            { GUARD,     HDIcon::Guard,     "Guard",      "Unit will not move from location",                    "W" },
            { AREAGUARD, HDIcon::AreaGuard, "Area Guard", "Unit will engage any unit within guard range",        "E" },
            { STOP,      HDIcon::Stop,      "Stop",       "Unit will not move, nor attack",                      "S" },
            { AMBUSH,    HDIcon::Ambush,    "Ambush",     "Unit will not move until enemy unit spotted",         "B" },
            { HUNT,      HDIcon::Hunt,      "Hunt",       "Unit will immediately start to engage an enemy unit", "J" },
            { RETREAT,   HDIcon::Retreat,   "Retreat",    "Unit will retreat back to base",                      "V" },
        }};
        for(size_t i = 0; i < infos.size(); i++) {
            const ModeInfo& info = infos[i];
            SymbolButton& button = modeButtons[i];
            modes[i] = info.mode;
            button.setHDIcon(info.icon);
            button.setHDHotkey(info.hotkey);
            button.setToggleButton(true);
            button.setTooltipText(std::string(_(info.name)) + ": " + _(info.description) + "  [" + info.hotkey + "]");
            button.setOnClick([onMode, mode = info.mode]() { onMode(mode); });
            addWidget(&button, Point(0, 0), Point(getSlotSize(), getSlotSize()));
        }
        bHasModes = true;
    }

    /// marks the current mode of the selection; -1 = none (mixed selection)
    void setCurrentMode(int mode) {
        for(size_t i = 0; i < modeButtons.size(); i++) {
            modeButtons[i].setToggleState(static_cast<int>(modes[i]) == mode);
        }
    }

    /// places the visible commands row by row, then the modes; call after the visibility of a command changed
    void relayout() {
        const int slot = getSlotSize();
        int index = 0;
        for(SymbolButton* pButton : commands) {
            if(pButton->isVisible()) {
                setWidgetGeometry(pButton, getSlotPosition(index, 0), Point(slot, slot));
                index++;
            }
        }
        const int modeTop = getModeTop();
        for(size_t i = 0; i < modeButtons.size(); i++) {
            setWidgetGeometry(&modeButtons[i], getSlotPosition(static_cast<int>(i), modeTop), Point(slot, slot));
        }
    }

    Point getMinimumSize() const override {
        return Point(width, TOP + getModeTop() + (bHasModes ? 2 * getSlotSize() + GAP : 0));
    }

private:
    int getSlotSize() const { return (width - (COLUMNS - 1) * GAP) / COLUMNS; }

    Point getSlotPosition(int index, int top) const {
        const int slot = getSlotSize();
        return Point((index % COLUMNS) * (slot + GAP), TOP + top + (index / COLUMNS) * (slot + GAP));
    }

    /// the modes start below the rows that all commands could need, so they do not jump when a command shows up
    int getModeTop() const {
        const int rows = (static_cast<int>(commands.size()) + COLUMNS - 1) / COLUMNS;
        return rows * (getSlotSize() + GAP) + MODE_GAP;
    }

    int width;
    std::vector<SymbolButton*> commands;
    std::array<SymbolButton, 6> modeButtons;
    std::array<ATTACKMODE, 6> modes = {};
    bool bHasModes = false;
};

#endif // HDCOMMANDGRID_H
