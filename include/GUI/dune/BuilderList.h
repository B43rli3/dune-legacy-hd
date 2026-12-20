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

#ifndef BUILDERLIST_H
#define BUILDERLIST_H

#include <algorithm>

#include <GUI/StaticContainer.h>
#include <GUI/PictureButton.h>
#include <GUI/dune/HDPictureButton.h>
#include <GUI/TextButton.h>
#include <misc/SDL2pp.h>

#include <map>

#define ARROWBTN_WIDTH 48
#define ARROWBTN_HEIGHT 16
#define BUILDERBTN_HEIGHT 55
#define BUILDERBTN_WIDTH 91
#define BUILDERBTN_SPACING 5
#define ORDERBTN_HEIGHT 16

#define WIDGET_WIDTH (BUILDERBTN_SPACING + BUILDERBTN_WIDTH + BUILDERBTN_SPACING)

// HD look: two columns of smaller slots (side bar variant A)
#define HD_BUILDERBTN_WIDTH 60
#define HD_BUILDERBTN_HEIGHT 40
#define HD_WIDGET_WIDTH (3*BUILDERBTN_SPACING + 2*HD_BUILDERBTN_WIDTH)

class BuilderList : public StaticContainer {
public:

    /**
        Handles a mouse movement.
        \param  x               x-coordinate (relative to the left top corner of the widget)
        \param  y               y-coordinate (relative to the left top corner of the widget)
        \param  insideOverlay   true, if (x,y) is inside an overlay and this widget may be behind it, false otherwise
    */
    void handleMouseMovement(Sint32 x, Sint32 y, bool insideOverlay) override;

    /**
        Handles a left mouse click.
        \param  x x-coordinate (relative to the left top corner of the widget)
        \param  y y-coordinate (relative to the left top corner of the widget)
        \param  pressed true = mouse button pressed, false = mouse button released
        \return true = click was processed by the widget, false = click was not processed by the widget
    */
    bool handleMouseLeft(Sint32 x, Sint32 y, bool pressed) override;

    /**
        Handles a right mouse click.
        \param  x x-coordinate (relative to the left top corner of the widget)
        \param  y y-coordinate (relative to the left top corner of the widget)
        \param  pressed true = mouse button pressed, false = mouse button released
        \return true = click was processed by the widget, false = click was not processed by the widget
    */
    bool handleMouseRight(Sint32 x, Sint32 y, bool pressed) override;

    /**
        Handles mouse wheel scrolling.
        \param  x x-coordinate (relative to the left top corner of the widget)
        \param  y y-coordinate (relative to the left top corner of the widget)
        \param  up  true = mouse wheel up, false = mouse wheel down
        \return true = the mouse wheel scrolling was processed by the widget, false = mouse wheel scrolling was not processed by the widget
    */
    bool handleMouseWheel(Sint32 x, Sint32 y, bool up) override;

    /**
        Handles a key stroke.
        \param  key the key that was pressed or released.
        \return true = key stroke was processed by the widget, false = key stroke was not processed by the widget
    */
    bool handleKeyPress(SDL_KeyboardEvent& key) override;

    /**
        Build grid hotkey (Q W E / A S D / Z X C by key position): acts like a left click on the visible slot
        in that column and row. Returns false if there is no such slot, so the key can do its normal job.
    */
    bool activateHotkeySlot(int column, int row);

    /**
        Draws this widget to screen. This method is called before drawOverlay().
        \param  Position    Position to draw the widget to
    */
    void draw(Point position) override;

    /**
        This method draws the parts of this window that must be drawn after all the other
        widgets are drawn (e.g. tooltips). This method is called after draw().
        \param  Position    Position to draw the window to. The position of the window is added to this.
    */
    void drawOverlay(Point position) override;

    /**
        This method resizes the builder list. This method should only
        called if the new size is a valid size for this builder list (See getMinumumSize).
        \param  newSize the new size of this progress bar
    */
    void resize(Point newSize) override
    {
        resize(newSize.x,newSize.y);
    }

    /**
        This method resizes the builder list to width and height. This method should only be
        called if the new size is a valid size for this builder list (See resizingXAllowed,
        resizingYAllowed, getMinumumSize).
        \param  width   the new width of this widget
        \param  height  the new height of this widget
    */
    void resize(Uint32 width, Uint32 height) override;


    /**
        Returns the minimum size of this widget. The widget should not
        resized to a size smaller than this. If the widget is not resizeable
        in a direction this method returns the size in that direction.
        \return the minimum size of this widget
    */
    Point getMinimumSize() const override
    {
        if(hdGrid) {
            return Point(   HD_WIDGET_WIDTH,
                            HD_BUILDERBTN_HEIGHT*2 + (ARROWBTN_HEIGHT+BUILDERBTN_SPACING)*2 + BUILDERBTN_SPACING*3 + ORDERBTN_HEIGHT + BUILDERBTN_SPACING);
        }
        return Point(   WIDGET_WIDTH,
                        BUILDERBTN_HEIGHT*3 + (ARROWBTN_HEIGHT+BUILDERBTN_SPACING)*2 + BUILDERBTN_SPACING*4 + ORDERBTN_HEIGHT + BUILDERBTN_SPACING);
    };


    static BuilderList* create(Uint32 builderObjectID) {
        BuilderList* tmp = new BuilderList(builderObjectID);
        tmp->pAllocated = true;
        return tmp;
    }

    BuilderList(const BuilderList &) = delete;
    BuilderList(BuilderList &&) = delete;
    BuilderList& operator=(const BuilderList &) = delete;
    BuilderList& operator=(BuilderList &&) = delete;
private:
    void activateButton(int index);
    std::string getHotkeyName(int slot) const;

    /// HD look (F8): the build list as metal slots (style package: slot_normal/hover/ready/disabled)
    void drawHD(Point position);
    void updateButtonStates();

    explicit BuilderList(Uint32 builderObjectID);
    virtual ~BuilderList();

    int getRealHeight(int height);
    int getNumButtons(int height);
    Point getButtonPosition(int BtnNumber);
    int getButton(int x, int y);
    int getItemIDFromIndex(int i) const;

    void onUp();
    void onDown();
    void onOrder();
    void onCancel();

    int currentListPos;
    HDPictureButton upButton;
    HDPictureButton downButton;
    Uint32          builderObjectID;

    TextButton  orderButton;

    int mouseLeftButton;
    int mouseRightButton;

    sdl2::texture_ptr    pSoldOutTextTexture;
    sdl2::texture_ptr    pAlreadyBuiltTextTexture;
    sdl2::texture_ptr    pPlaceItTextTexture;
    sdl2::texture_ptr    pOnHoldTextTexture;
    sdl2::texture_ptr    pUnitLimitReachedTextTexture;
    sdl2::texture_ptr    pHarvesterLimitReachedTextTexture;

    sdl2::texture_ptr    pLastTooltip;
    std::string     tooltipText;
    Uint32          lastMouseMovement;
    Point           lastMousePos;

    // HD look: animation state of the slots (by item id)
    std::map<int, float> hdHoverFade;   ///< 0..1, fades in and out with the mouse
    std::map<int, float> hdClickFlash;  ///< 1 after a click, fades to 0
    int             hdLastHoverItem = -1;
    Uint64          hdLastDrawTicks = 0;

    /// HD look: the slots sit in two columns; fixed when the list is made (the side bar makes a new list when F8 switches)
    bool            hdGrid = false;
    int getColumns() const { return hdGrid ? 2 : 1; }
    int getButtonWidth() const { return hdGrid ? std::max(HD_BUILDERBTN_WIDTH, (getSize().x - 3*BUILDERBTN_SPACING) / 2) : BUILDERBTN_WIDTH; }
    int getButtonHeight() const { return hdGrid ? HD_BUILDERBTN_HEIGHT : BUILDERBTN_HEIGHT; }
    int getListWidth(int width) const { return hdGrid ? width : WIDGET_WIDTH; }
    bool            hdWasReady = true;  ///< true at first: no sound for something that was ready before the list was opened
};

#endif //BUILDERLIST_H
