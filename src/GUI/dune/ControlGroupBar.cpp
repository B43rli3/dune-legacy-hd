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

#include <GUI/dune/ControlGroupBar.h>

#include <globals.h>
#include <Game.h>
#include <House.h>
#include <ObjectBase.h>
#include <HDUI.h>
#include <HDItemPictures.h>
#include <players/HumanPlayer.h>

#include <Definitions.h>

#include <algorithm>
#include <map>
#include <string>

namespace {
    struct GroupInfo {
        int count = 0;
        int mainItemID = -1;
        bool bAllSelected = false;
    };

    GroupInfo getGroupInfo(int index) {
        GroupInfo info;
        if(currentGame == nullptr || pLocalPlayer == nullptr || pLocalHouse == nullptr) {
            return info;
        }
        std::map<int, int> perType;
        bool bAllSelected = true;
        for(Uint32 objectID : pLocalPlayer->getGroupList(index)) {
            ObjectBase* pObject = currentGame->getObjectManager().getObject(objectID);
            if(pObject == nullptr || pObject->getOwner() != pLocalHouse) {
                continue;
            }
            info.count++;
            perType[pObject->getItemID()]++;
            bAllSelected = bAllSelected && pObject->isSelected();
        }
        int best = 0;
        for(const auto& [itemID, n] : perType) {
            if(n > best) {
                best = n;
                info.mainItemID = itemID;
            }
        }
        info.bAllSelected = (info.count > 0) && bAllSelected;
        return info;
    }

    SDL_FRect slotRect(Point position, int index) {
        return SDL_FRect{ static_cast<float>(position.x + index * (ControlGroupBar::SLOT_WIDTH + ControlGroupBar::SLOT_GAP)),
                          static_cast<float>(position.y),
                          static_cast<float>(ControlGroupBar::SLOT_WIDTH), static_cast<float>(ControlGroupBar::SLOT_HEIGHT) };
    }
}

ControlGroupBar::ControlGroupBar() : Widget() {
    enableResizing(false, false);
    resize(getMinimumSize());
}

int ControlGroupBar::slotAt(int x, int y) const {
    if(y < 0 || y >= SLOT_HEIGHT || x < 0) {
        return -1;
    }
    const int index = x / (SLOT_WIDTH + SLOT_GAP);
    if(index >= NUMSELECTEDLISTS || (x % (SLOT_WIDTH + SLOT_GAP)) >= SLOT_WIDTH) {
        return -1;
    }
    return index;
}

bool ControlGroupBar::isOnSlot(int x, int y) const {
    if(HDUI::get() == nullptr || !isVisible()) {
        return false;
    }
    const int index = slotAt(x, y);
    return (index >= 0) && (getGroupInfo(index).count > 0);
}

bool ControlGroupBar::handleMouseLeft(Sint32 x, Sint32 y, bool pressed) {
    if(!pressed || !isOnSlot(x, y)) {
        return false;
    }
    currentGame->selectGroup(slotAt(x, y), (SDL_GetModState() & SDL_KMOD_SHIFT) != 0);
    currentGame->setCursorMode(Game::CursorMode_Normal);
    return true;
}

void ControlGroupBar::draw(Point position) {
    HDUI* pUI = HDUI::get();
    if(pUI == nullptr || !isVisible()) {
        return;
    }

    const float mouseX = static_cast<float>(drawnMouseX);
    const float mouseY = static_cast<float>(drawnMouseY);

    for(int i = 0; i < NUMSELECTEDLISTS; i++) {
        const GroupInfo info = getGroupInfo(i);
        if(info.count == 0) {
            continue;
        }
        const SDL_FRect rect = slotRect(position, i);
        const bool bHover = (mouseX >= rect.x) && (mouseX < rect.x + rect.w) && (mouseY >= rect.y) && (mouseY < rect.y + rect.h);

        SDL_Color glow = pUI->getGlowColor();
        glow.a = info.bAllSelected ? 255 : (bHover ? 200 : 110);
        pUI->drawPart(info.bAllSelected ? HDUI::SlotReady : (bHover ? HDUI::SlotHover : HDUI::SlotNormal), rect, glow);

        // the picture of the most common unit, cut to the slot
        if(SDL_Texture* pPicture = HDItemPictures::get(info.mainItemID, pLocalHouse->getHouseID())) {
            float texW = 0.0f;
            float texH = 0.0f;
            SDL_GetTextureSize(pPicture, &texW, &texH);
            const float inset = 3.0f;
            const SDL_FRect dest = { rect.x + inset, rect.y + inset, rect.w - 2 * inset, rect.h - 2 * inset };
            const float aspect = dest.w / dest.h;
            SDL_FRect src = { 0.0f, 0.0f, texW, texH };
            if(texW / texH > aspect) {
                src.w = texH * aspect;
                src.x = (texW - src.w) / 2.0f;
            } else {
                src.h = texW / aspect;
                src.y = (texH - src.h) / 2.0f;
            }
            SDL_RenderTexture(renderer, pPicture, &src, &dest);

            // darker corners under the number and the count, so both stay readable
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, 150);
            const SDL_FRect numberBack = { dest.x, dest.y, 13.0f, 14.0f };
            SDL_RenderFillRect(renderer, &numberBack);
            const SDL_FRect countBack = { dest.x + dest.w - 20.0f, dest.y + dest.h - 14.0f, 20.0f, 14.0f };
            SDL_RenderFillRect(renderer, &countBack);
        }

        pUI->drawText(std::to_string(i + 1), HDUI::Title, 13.0f, pUI->getColor("sand_hi"),
                      SDL_FRect{ rect.x + 4.0f, rect.y + 2.0f, 12.0f, 15.0f }, HDUI::Align::Center);
        pUI->drawText(std::to_string(info.count), HDUI::Title, 13.0f, pUI->getColor("text"),
                      SDL_FRect{ rect.x, rect.y + rect.h - 17.0f, rect.w - 5.0f, 15.0f }, HDUI::Align::Right);
    }
}
