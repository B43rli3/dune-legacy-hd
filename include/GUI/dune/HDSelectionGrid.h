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

#ifndef HDSELECTIONGRID_H
#define HDSELECTIONGRID_H

#include <GUI/Widget.h>
#include <Game.h>
#include <House.h>
#include <ObjectBase.h>
#include <HDUI.h>
#include <HDItemPictures.h>
#include <globals.h>
#include <sand.h>

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

/**
    HD side bar (HUD variant A): the selection card of a multi selection. A small picture per selected unit with
    its health, grouped by type. Click = select only this unit, Shift + click = take it out of the selection.
    With more units than cells the last cell shows "+n".
*/
class HDSelectionGrid : public Widget {
public:
    static constexpr int COLUMNS = 5;
    static constexpr int ROWS = 3;
    static constexpr float GAP = 2.0f;
    static constexpr float CELL_H = 20.0f;

    explicit HDSelectionGrid(int width) : width(width) {
        enableResizing(false, false);
    }

    Point getMinimumSize() const override {
        return Point(width, static_cast<int>(ROWS * CELL_H + (ROWS - 1) * GAP));
    }

    void draw(Point position) override {
        lastDrawPosition = position;
        HDUI* pUI = HDUI::get();
        if(pUI == nullptr || !isVisible()) {
            return;
        }
        const std::vector<ObjectBase*> units = getSortedSelection();
        const int capacity = COLUMNS * ROWS;
        const bool bOverflow = static_cast<int>(units.size()) > capacity;
        const int shown = bOverflow ? capacity - 1 : static_cast<int>(units.size());
        const Point mouse = toLocal();
        const int hovered = getCellAt(mouse.x, mouse.y);

        // HUD variant A: the cards lie on a leather card in a brass frame (Grafik)
        pUI->drawHud("card_frame", SDL_FRect{ static_cast<float>(position.x) - 3.0f, static_cast<float>(position.y) - 3.0f,
                                              static_cast<float>(getSize().x) + 6.0f, static_cast<float>(getSize().y) + 6.0f }, SDL_Color{ 255, 255, 255, 255 }, 0.4f);

        for(int i = 0; i < shown; i++) {
            ObjectBase* pObject = units[i];
            const SDL_FRect cell = getCellRect(position, i);
            SDL_Color glow = pUI->getGlowColor();
            glow.a = (i == hovered) ? 255 : 90;
            if(!pUI->drawHud((i == hovered) ? "slot_frame_hover" : "slot_frame_normal", cell, SDL_Color{ 255, 255, 255, 255 }, 0.35f)) {
                pUI->drawPart((i == hovered) ? HDUI::SlotHover : HDUI::SlotNormal, cell, glow);
            }

            const SDL_FRect pic = { cell.x + 2.0f, cell.y + 2.0f, cell.w - 4.0f, cell.h - 7.0f };
            if(SDL_Texture* pTexture = HDItemPictures::get(pObject->getItemID(), pObject->getOwner()->getHouseID())) {
                SDL_RenderTexture(renderer, pTexture, nullptr, &pic);
            } else if(SDL_Texture* pClassic = resolveItemPicture(pObject->getItemID(), static_cast<HOUSETYPE>(pObject->getOriginalHouseID()))) {
                SDL_RenderTexture(renderer, pClassic, nullptr, &pic);
            }

            const float maxHealth = static_cast<float>(pObject->getMaxHealth());
            const float fraction = (maxHealth > 0.0f) ? std::clamp(pObject->getHealth().toFloat() / maxHealth, 0.0f, 1.0f) : 0.0f;
            pUI->drawStatusBar(SDL_FRect{ cell.x + 2.0f, cell.y + cell.h - 5.0f, cell.w - 4.0f, 3.0f }, fraction, pUI->getHealthColor(fraction));
        }

        if(bOverflow) {
            const SDL_FRect cell = getCellRect(position, capacity - 1);
            if(!pUI->drawHud("slot_frame_normal", cell, SDL_Color{ 255, 255, 255, 255 }, 0.35f)) {
                pUI->drawPart(HDUI::SlotNormal, cell, SDL_Color{ 0, 0, 0, 0 });
            }
            const std::string more = "+" + std::to_string(units.size() - shown);
            pUI->drawText(more, HDUI::Title, 10.0f, pUI->getColor("text"), cell, HDUI::Align::Center);
        }
    }

    void drawOverlay(Point position) override {
        HDUI* pUI = HDUI::get();
        if(pUI == nullptr || !isVisible()) {
            return;
        }
        const Point mouse = toLocal();
        const int cellIndex = getCellAt(mouse.x, mouse.y);
        const std::vector<ObjectBase*> units = getSortedSelection();
        const int capacity = COLUMNS * ROWS;
        const int shown = (static_cast<int>(units.size()) > capacity) ? capacity - 1 : static_cast<int>(units.size());
        if(cellIndex < 0 || cellIndex >= shown) {
            return;
        }
        ObjectBase* pObject = units[cellIndex];
        const int health = std::max(0, static_cast<int>(std::lround(pObject->getHealth().toFloat())));
        const int maxHealth = static_cast<int>(std::lround(static_cast<float>(pObject->getMaxHealth())));
        const std::string text = resolveItemName(pObject->getItemID()) + "  " + std::to_string(health) + "/" + std::to_string(maxHealth);
        const SDL_FRect cell = getCellRect(position, cellIndex);
        const SDL_FPoint screen = HDUI::getLogicalScreenSize();
        pUI->drawTooltip(text, static_cast<float>(position.x) - 6.0f, cell.y + cell.h / 2.0f, 1.0f, 0.5f, screen.x, screen.y);
    }

    bool handleMouseLeft(Sint32 x, Sint32 y, bool pressed) override {
        if(!pressed || !isVisible() || HDUI::get() == nullptr) {
            return false;
        }
        const Point local = toLocal();
        const int cellIndex = getCellAt(local.x, local.y);
        const std::vector<ObjectBase*> units = getSortedSelection();
        const int capacity = COLUMNS * ROWS;
        const int shown = (static_cast<int>(units.size()) > capacity) ? capacity - 1 : static_cast<int>(units.size());
        if(cellIndex < 0 || cellIndex >= shown) {
            return false;
        }
        ObjectBase* pObject = units[cellIndex];
        auto& selectedList = currentGame->getSelectedList();
        if(SDL_GetModState() & SDL_KMOD_SHIFT) {
            // take this unit out of the selection
            pObject->setSelected(false);
            selectedList.erase(pObject->getObjectID());
        } else {
            // select only this unit
            currentGame->unselectAll(selectedList);
            selectedList.clear();
            pObject->setSelected(true);
            selectedList.insert(pObject->getObjectID());
        }
        currentGame->selectionChanged();
        if(HDUI* pUI = HDUI::get()) {
            pUI->playSound(HDUI::UISound::Click);
        }
        return true;
    }

private:
    /**
        The mouse relative to where the grid was drawn last. The grid sits in a container that is moved around
        for the HD layout; the coordinates handed down by the containers did not always match the drawn place
        (QS on the Mac), so hover and clicks go by the drawn place, like the drawing does.
    */
    Point toLocal() const {
        if(lastDrawPosition.x < 0) {
            return Point(-1, -1);
        }
        return Point(drawnMouseX - lastDrawPosition.x, drawnMouseY - lastDrawPosition.y);
    }

    /// the selected objects that still exist, grouped by type (same order as the build lists), then by id
    std::vector<ObjectBase*> getSortedSelection() const {
        std::vector<ObjectBase*> units;
        for(Uint32 objectID : currentGame->getSelectedList()) {
            if(ObjectBase* pObject = currentGame->getObjectManager().getObject(objectID)) {
                units.push_back(pObject);
            }
        }
        std::sort(units.begin(), units.end(), [](const ObjectBase* a, const ObjectBase* b) {
            return std::make_pair(a->getItemID(), a->getObjectID()) < std::make_pair(b->getItemID(), b->getObjectID());
        });
        return units;
    }

    float getCellWidth() const { return (static_cast<float>(width) - (COLUMNS - 1) * GAP) / COLUMNS; }

    SDL_FRect getCellRect(Point position, int index) const {
        const float w = getCellWidth();
        return SDL_FRect{ position.x + (index % COLUMNS) * (w + GAP), position.y + (index / COLUMNS) * (CELL_H + GAP), w, CELL_H };
    }

    int getCellAt(int x, int y) const {
        if(x < 0 || y < 0) {
            return -1;
        }
        const float w = getCellWidth();
        const int column = static_cast<int>(x / (w + GAP));
        const int row = static_cast<int>(y / (CELL_H + GAP));
        if(column >= COLUMNS || row >= ROWS) {
            return -1;
        }
        return row * COLUMNS + column;
    }

    int width;
    Point lastDrawPosition = Point(-1, -1);
};

#endif // HDSELECTIONGRID_H
