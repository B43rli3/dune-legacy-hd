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

#ifndef GAMEINTERFACE_H
#define GAMEINTERFACE_H

#include <GUI/Window.h>
#include <GUI/HBox.h>
#include <GUI/StaticContainer.h>
#include <GUI/Spacer.h>
#include <GUI/TextButton.h>
#include <GUI/PictureButton.h>
#include <GUI/PictureLabel.h>
#include <GUI/dune/HDPictureButton.h>
#include <GUI/dune/ControlGroupBar.h>
#include <GUI/dune/ChatManager.h>
#include <GUI/dune/NewsTicker.h>

#include <RadarView.h>

class ObjectInterface;

/// This class represents the in-game interface.
class GameInterface : public Window {
public:
    /// default constructor
    GameInterface();

    /// destructor
    virtual ~GameInterface();

    /**
        Draws this window to screen. This method should be called every frame.
        \param  position    Position to draw the window to. The position of the window is added to this.
    */
    void draw(Point position) override;

    /// HD build tabs: a click on a tab selects a builder of that kind (the next one on repeated clicks)
    bool handleMouseLeft(Sint32 x, Sint32 y, bool pressed) override;

    /// true if (x, y) is on an HD overlay inside the map area (control group bar); such clicks do not reach the map
    bool isOnHDOverlay(int x, int y) const {
        return controlGroupBar.isOnSlot(x - controlGroupBarPosition.x, y - controlGroupBarPosition.y);
    }

    /**
        Checks whether the newticker currently shows a message
        \return true if a message is shown, false otherwise
    */
    virtual bool newsTickerHasMessage() {
        return newsticker.hasMessage();
    }

    /**
        This method adds a message to the news ticker
        \param  text    the message to add
    */
    virtual void addToNewsTicker(const std::string& text) {
        newsticker.addMessage(text);
    }

    /**
        This method adds a urgent message to the news ticker
        \param  text    the urgent message to add
    */
    virtual void addUrgentMessageToNewsTicker(const std::string& text) {
        newsticker.addUrgentMessage(text);
    }

    /**
        Returns the radar view
        \return the radar view
    */
    RadarView& getRadarView() { return radarView; };

    /**
        Build grid hotkeys (HUD variant A, HD look only): with one builder selected, the keys Q W E / A S D / Z X C
        (by key position, so they sit the same on QWERTZ and AZERTY) act like a click on the visible build slot.
        \return true if the key was used
    */
    bool handleBuildHotkey(SDL_Scancode scancode);

    /**
        Returns the chat manager
        \return the chat manager
    */
    ChatManager& getChatManager() { return chatManager; };


    /**
        This method updates the object interface
    */
    virtual void updateObjectInterface();

private:
    void removeOldContainer();

    /// where the object interface (build list, unit commands) sits: in the HD look it uses the whole side bar width
    /// below the credits and power rows, in the classic look the original place beside the two indicator bars
    SDL_Rect getObjectContainerRect() const;

    /// places the widgets that move between the classic and the HD layout; called whenever F8 switched the look
    void applyLayout();


    ObjectInterface*    pObjectContainer;       ///< The container holding information about the currently selected unit/structure
    Uint32              objectID;               ///< The id of the currently selected object

    StaticContainer     windowWidget;           ///< The main widget of this interface

    HBox                topBarHBox;             ///< The container for the top bar containing newsticker, options button and mentat button
    NewsTicker          newsticker;             ///< The newsticker showing news on the game (e.g. new starport prices, harvester fill level, etc.)
    HDPictureButton     optionsButton;          ///< Button for accessing the ingame menu
    HDPictureButton     mentatButton;           ///< Button for accessing the mentat menu
    ControlGroupBar     controlGroupBar;        ///< HD look: control groups 1-9 at the bottom of the map
    Point               controlGroupBarPosition;
    HDPanelLabel        topBar;                 ///< The background of the top bar

    HDPanelLabel        sideBar;                ///< The background of the side bar

    RadarView           radarView;              ///< This is the minimap/radar in the side bar

    ChatManager         chatManager;            ///< Manages chat manages shown overlayed with the main map
    TextButton          ornithopterSelectButton;///< Button that selects all owned ornithopters

    /// HD look (F8): metal panels instead of the classic bars; credits, power and spice in the HD style
    void drawHDIndicators();

    /// HD build tabs (HUD variant A): one tab per kind of own builder below the power row
    struct BuildTab { int itemID; std::vector<Uint32> builders; SDL_FRect rect; };
    std::vector<BuildTab> getHDBuildTabs() const;
    void drawHDBuildTabs();
    float               hdShownCredits = -1.0f; ///< HD look: the credits counter rolls toward the real value
    float               hdCreditsFlash = 0.0f;  ///< HD look: > 0 after a gain (green), < 0 after a payment (warn), fades to 0
    Uint64              hdLastDrawTicks = 0;
    int                 layoutHD = -1;              ///< look the layout was made for: -1 none yet, 0 classic, 1 HD
};
    #endif // GAMEINTERFACE_H
