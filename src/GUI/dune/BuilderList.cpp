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

#include <misc/SDL3Compat.h>
#include <GUI/dune/BuilderList.h>
#include <HDItemPictures.h>

#include <HDUI.h>

#include <algorithm>

#include <globals.h>

#include <FileClasses/GFXManager.h>
#include <FileClasses/FontManager.h>
#include <FileClasses/TextManager.h>
#include <misc/draw_util.h>

#include <Game.h>
#include <House.h>
#include <SoundPlayer.h>
#include <sand.h>

#include <structures/BuilderBase.h>
#include <structures/StarPort.h>

#include <sstream>

BuilderList::BuilderList(Uint32 builderObjectID) {
    hdGrid = (HDUI::get() != nullptr);
    upButton.setHDArrow(-1);
    downButton.setHDArrow(1);

    enableResizing(false,true);
    this->builderObjectID = builderObjectID;

    upButton.setTextures(   pGFXManager->getUIGraphic(UI_ButtonUp,pLocalHouse->getHouseID()),
                            pGFXManager->getUIGraphic(UI_ButtonUp_Pressed,pLocalHouse->getHouseID()));

    downButton.setTextures( pGFXManager->getUIGraphic(UI_ButtonDown,pLocalHouse->getHouseID()),
                            pGFXManager->getUIGraphic(UI_ButtonDown_Pressed,pLocalHouse->getHouseID()));

    addWidget(&upButton,Point( (WIDGET_WIDTH - ARROWBTN_WIDTH)/2,0),upButton.getSize());
    upButton.setOnClick(std::bind(&BuilderList::onUp, this));

    addWidget(&downButton,
                Point( (WIDGET_WIDTH - ARROWBTN_WIDTH)/2,
                        (ARROWBTN_HEIGHT + BUILDERBTN_SPACING)),
                downButton.getSize());
    downButton.setOnClick(std::bind(&BuilderList::onDown, this));

    addWidget(&orderButton,
                Point(0,(ARROWBTN_HEIGHT + BUILDERBTN_SPACING) + BUILDERBTN_SPACING),
                Point(WIDGET_WIDTH,ORDERBTN_HEIGHT));
    orderButton.setOnClick(std::bind(&BuilderList::onOrder, this));
    orderButton.setText(_("Order"));

    currentListPos = 0;

    mouseLeftButton = -1;
    mouseRightButton = -1;

    pSoldOutTextTexture = pFontManager->createTextureWithMultilineText(_("SOLD OUT"), COLOR_WHITE, 12, true);
    pAlreadyBuiltTextTexture = pFontManager->createTextureWithMultilineText(_("ALREADY\nBUILT"), COLOR_WHITE, 12, true);
    pPlaceItTextTexture = pFontManager->createTextureWithMultilineText(_("PLACE IT"), COLOR_WHITE, 12, true);
    pOnHoldTextTexture = pFontManager->createTextureWithMultilineText(_("ON HOLD"), COLOR_WHITE, 12, true);
    pUnitLimitReachedTextTexture = pFontManager->createTextureWithMultilineText(_("UNIT LIMIT\nREACHED"), COLOR_WHITE, 12, true);
    pHarvesterLimitReachedTextTexture = pFontManager->createTextureWithMultilineText(_("HARVESTER LIMIT\nREACHED"), COLOR_WHITE, 12, true);

    pLastTooltip = nullptr;
    tooltipText = "";
    lastMouseMovement = (1u<<31);

    resize(BuilderList::getMinimumSize().x, BuilderList::getMinimumSize().y);
}

BuilderList::~BuilderList() = default;

void BuilderList::handleMouseMovement(Sint32 x, Sint32 y, bool insideOverlay) {
    StaticContainer::handleMouseMovement(x,y,insideOverlay);

    if((x >= 0) && (x < getSize().x) && (y >= 0) && (y < getSize().y) && !insideOverlay) {
        lastMouseMovement = SDL_GetTicks();
        lastMousePos.x = x;
        lastMousePos.y = y;
    } else {
        lastMousePos.x = INVALID_POS;
        lastMousePos.y = INVALID_POS;
    }
}

namespace {
    /// click sound of the build list: the HD click if the HD look has one, the classic button sound otherwise
    void playBuilderClick() {
        HDUI* pUI = HDUI::get();
        if(pUI == nullptr || !pUI->playSound(HDUI::UISound::Click)) {
            soundPlayer->playSound(Sound_ButtonClick);
        }
    }
}

bool BuilderList::handleMouseLeft(Sint32 x, Sint32 y, bool pressed) {
    StaticContainer::handleMouseLeft(x,y,pressed);

    BuilderBase* pBuilder = dynamic_cast<BuilderBase*>(currentGame->getObjectManager().getObject(builderObjectID));
    if(!pBuilder) {
        return false;
    }

    StarPort* pStarport = dynamic_cast<StarPort*>(pBuilder);
    if(pStarport && (pStarport->okToOrder() == false)) {
        return false;
    }

    if(pressed == true) {
        mouseLeftButton = getButton(x,y);
    } else {
        if(mouseLeftButton == getButton(x,y)) {
            // button released
            activateButton(mouseLeftButton);
        }

        mouseLeftButton = -1;
    }

    return true;
}

void BuilderList::activateButton(int index) {
    BuilderBase* pBuilder = dynamic_cast<BuilderBase*>(currentGame->getObjectManager().getObject(builderObjectID));
    if(pBuilder == nullptr || index < 0) {
        return;
    }
    if(getItemIDFromIndex(index) != ItemID_Invalid) hdClickFlash[getItemIDFromIndex(index)] = 1.0f;
    if((getItemIDFromIndex(index) == static_cast<int>(pBuilder->getCurrentProducedItem())) && (pBuilder->isWaitingToPlace() == true)) {
        playBuilderClick();
        if(currentGame->currentCursorMode == Game::CursorMode_Placing) {
            currentGame->setCursorMode(Game::CursorMode_Normal);
        } else {
            currentGame->setCursorMode(Game::CursorMode_Placing);
        }
    } else if((getItemIDFromIndex(index) == static_cast<int>(pBuilder->getCurrentProducedItem())) && (pBuilder->isOnHold() == true)) {
        playBuilderClick();
        pBuilder->handleSetOnHoldClick(false);
    } else {
        if(getItemIDFromIndex(index) != ItemID_Invalid) {
            playBuilderClick();
            pBuilder->handleProduceItemClick(getItemIDFromIndex(index), SDL_GetModState() & SDL_KMOD_SHIFT);
        }
    }
}

bool BuilderList::activateHotkeySlot(int column, int row) {
    BuilderBase* pBuilder = dynamic_cast<BuilderBase*>(currentGame->getObjectManager().getObject(builderObjectID));
    if(pBuilder == nullptr || column >= getColumns()) {
        return false;
    }
    StarPort* pStarport = dynamic_cast<StarPort*>(pBuilder);
    if(pStarport && (pStarport->okToOrder() == false)) {
        return true;    // the key belongs to the list, there is just nothing to order right now
    }
    const int slot = row * getColumns() + column;
    if(slot >= getNumButtons(getSize().y)) {
        return false;
    }
    const int index = currentListPos + slot;
    if(index >= static_cast<int>(pBuilder->getBuildList().size())) {
        return true;
    }
    activateButton(index);
    return true;
}

std::string BuilderList::getHotkeyName(int slot) const {
    // the build grid uses the left hand block of the keyboard by key position (Q W E / A S D / Z X C on a US keyboard);
    // the plate shows the letter printed on that key of the player's keyboard (QWERTZ: Y instead of Z, AZERTY: A Z E / Q S D / W X C)
    static constexpr SDL_Scancode keys[3][3] = { { SDL_SCANCODE_Q, SDL_SCANCODE_W, SDL_SCANCODE_E },
                                                 { SDL_SCANCODE_A, SDL_SCANCODE_S, SDL_SCANCODE_D },
                                                 { SDL_SCANCODE_Z, SDL_SCANCODE_X, SDL_SCANCODE_C } };
    const int column = slot % getColumns();
    const int row = slot / getColumns();
    if(row >= 3 || column >= 3) {
        return std::string();
    }
    const char* name = SDL_GetKeyName(SDL_GetKeyFromScancode(keys[row][column], SDL_KMOD_NONE, false));
    return (name != nullptr) ? std::string(name) : std::string();
}

bool BuilderList::handleMouseRight(Sint32 x, Sint32 y, bool pressed) {
    StaticContainer::handleMouseRight(x,y,pressed);

    BuilderBase* pBuilder = dynamic_cast<BuilderBase*>(currentGame->getObjectManager().getObject(builderObjectID));
    if(!pBuilder) {
        return false;
    }

    StarPort* pStarport = dynamic_cast<StarPort*>(pBuilder);
    if(pStarport && (pStarport->okToOrder() == false)) {
        return false;
    }

    if(pressed == true) {
        mouseRightButton = getButton(x,y);
    } else {
        if(mouseRightButton == getButton(x,y)) {
            // button released
            assert(pBuilder);
            if(getItemIDFromIndex(mouseRightButton) != ItemID_Invalid) hdClickFlash[getItemIDFromIndex(mouseRightButton)] = 1.0f;
            if((getItemIDFromIndex(mouseRightButton) == (int) pBuilder->getCurrentProducedItem()) && (pBuilder->isOnHold() == false)) {
                playBuilderClick();
                pBuilder->handleSetOnHoldClick(true);
            } else {
                if(getItemIDFromIndex(mouseRightButton) != ItemID_Invalid) {
                    playBuilderClick();
                    pBuilder->handleCancelItemClick(getItemIDFromIndex(mouseRightButton), SDL_GetModState() & SDL_KMOD_SHIFT);
                }
            }
        }

        mouseRightButton = -1;
    }

    return true;
}

bool BuilderList::handleMouseWheel(Sint32 x, Sint32 y, bool up) {
    if((x >= 0) && (x < getSize().x) && (y >= 0) && (y < getSize().y)) {
        if(up) {
            onUp();
        } else {
            onDown();
        }
        return true;
    } else {
        return false;
    }
}

bool BuilderList::handleKeyPress(SDL_KeyboardEvent& key) {
    return StaticContainer::handleKeyPress(key);
}

void BuilderList::updateButtonStates() {
    BuilderBase* pBuilder = dynamic_cast<BuilderBase*>(currentGame->getObjectManager().getObject(builderObjectID));
    if(pBuilder == nullptr) {
        return;
    }
    StarPort* pStarport = dynamic_cast<StarPort*>(pBuilder);
    orderButton.setVisible(pStarport != nullptr);
    if(pStarport != nullptr) {
        orderButton.setEnabled(pStarport->okToOrder());
    }
    const int numItems = static_cast<int>(pBuilder->getBuildList().size());
    const bool bScroll = getNumButtons(getSize().y) < numItems;
    upButton.setVisible(bScroll);
    downButton.setVisible(bScroll);
    upButton.setEnabled(currentListPos != 0);
    downButton.setEnabled(currentListPos + getNumButtons(getSize().y) < numItems);
}

void BuilderList::drawHD(Point position) {
    HDUI* pUI = HDUI::get();
    updateButtonStates();

    BuilderBase* pBuilder = dynamic_cast<BuilderBase*>(currentGame->getObjectManager().getObject(builderObjectID));
    if(pBuilder != nullptr) {
        StarPort* pStarport = dynamic_cast<StarPort*>(pBuilder);
        const int hoverButton = getButton(lastMousePos.x, lastMousePos.y);
        const SDL_Color glowColor = pUI->getGlowColor();
        const SDL_Color white = pUI->getColor("text");

        // animation clock: hover fades, click flashes, ready pulse
        const Uint64 now = SDL_GetTicks();
        const float dt = (hdLastDrawTicks == 0) ? 0.0f : std::clamp(static_cast<float>(now - hdLastDrawTicks) / 1000.0f, 0.0f, 0.1f);
        hdLastDrawTicks = now;
        const int hoverItem = (hoverButton >= 0) ? getItemIDFromIndex(hoverButton) : ItemID_Invalid;
        if(hoverItem != hdLastHoverItem) {
            if(hoverItem != ItemID_Invalid) pUI->playSound(HDUI::UISound::Hover);
            hdLastHoverItem = hoverItem;
        }
        for(auto& [id, flash] : hdClickFlash) flash = std::max(0.0f, flash - dt * 4.0f);
        const float readyPulse = HDUI::pulse(1.2f);
        bool bAnyReady = false;

        int i = 0;
        for(const BuildItem& buildItem : pBuilder->getBuildList()) {
            if((i >= currentListPos) && (i < currentListPos + getNumButtons(getSize().y))) {
                const Point buttonPos = getButtonPosition(i - currentListPos);
                const SDL_FRect slot = { static_cast<float>(position.x + buttonPos.x), static_cast<float>(position.y + buttonPos.y),
                                         static_cast<float>(getButtonWidth()), static_cast<float>(getButtonHeight()) };

                const bool bCurrent = (buildItem.itemID == pBuilder->getCurrentProducedItem());
                const bool bReady = bCurrent && pBuilder->isWaitingToPlace();
                bool bUnavailable = false;
                std::string status;
                if(pStarport != nullptr) {
                    const bool bSoldOut = (pStarport->getOwner()->getChoam().getNumAvailable(buildItem.itemID) == 0);
                    bUnavailable = !pStarport->okToOrder() || bSoldOut;
                    if(bSoldOut) status = _("SOLD OUT");
                } else if(currentGame->getGameInitSettings().getGameOptions().onlyOnePalace && buildItem.itemID == Structure_Palace && pBuilder->getOwner()->getNumItems(Structure_Palace) > 0) {
                    bUnavailable = true;
                    status = _("ALREADY\nBUILT");
                }

                // hover fades in quickly and out a little slower
                float& fade = hdHoverFade[buildItem.itemID];
                const bool bHovered = (hoverButton == i) && !bUnavailable;
                fade = bHovered ? std::min(1.0f, fade + dt * 10.0f) : std::max(0.0f, fade - dt * 5.0f);
                if(bReady) bAnyReady = true;

                HDUI::Part part = HDUI::SlotNormal;
                if(bUnavailable) part = HDUI::SlotDisabled;
                else if(bReady) part = HDUI::SlotReady;
                else if(bHovered) part = HDUI::SlotHover;
                SDL_Color glow = glowColor;
                if(bUnavailable) glow.a = 0;
                else if(bReady) glow.a = static_cast<Uint8>(150.0f + 105.0f * readyPulse);  // ready: the edge breathes
                else glow.a = static_cast<Uint8>(110.0f + 145.0f * fade);
                // HUD variant A: brass slot frames (Grafik); the ready frame carries the house color
                std::string frameArt = "slot_frame_normal";
                if(bUnavailable) frameArt = "slot_frame_disabled";
                else if(bReady) frameArt = "slot_frame_active_" + HDUI::getHudHouseName();
                else if(bHovered && mouseLeftButton == i) frameArt = "slot_frame_pressed";
                else if(bHovered) frameArt = "slot_frame_hover";
                if(!pUI->drawHud(frameArt, slot, SDL_Color{ 255, 255, 255, 255 }, 0.5f)) {
                    pUI->drawPart(part, slot, glow);
                }

                // the picture inside the slot, a little smaller so the metal edge stays visible
                SDL_Texture* pHDPicture = HDItemPictures::get(buildItem.itemID, pBuilder->getOwner()->getHouseID());
                if(SDL_Texture* pTexture = (pHDPicture != nullptr) ? pHDPicture : resolveItemPicture(buildItem.itemID)) {
                    const float inset = 3.0f;
                    const SDL_FRect pic = { slot.x + inset, slot.y + inset, slot.w - 2.0f * inset, slot.h - 2.0f * inset };
                    SDL_RenderTexture(renderer, pTexture, nullptr, &pic);
                }

                const SDL_FRect lit = { slot.x + 3.0f, slot.y + 3.0f, slot.w - 6.0f, slot.h - 6.0f };
                if(fade > 0.0f) {
                    // hover: the picture lights up a little, like the hover of the HD buttons
                    const Uint8 light = static_cast<Uint8>(36.0f * fade);
                    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_ADD);
                    SDL_SetRenderDrawColor(renderer, light, light, light, 255);
                    SDL_RenderFillRect(renderer, &lit);
                    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
                    // and a bright edge in the house color around the picture
                    SDL_SetRenderDrawColor(renderer, glowColor.r, glowColor.g, glowColor.b, static_cast<Uint8>(255.0f * fade));
                    SDL_RenderRect(renderer, &lit);
                }
                if(bReady) {
                    // ready to place: a soft green light breathes over the picture
                    const SDL_Color ok = pUI->getColor("ok");
                    const float a = 0.04f + 0.08f * readyPulse;
                    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_ADD);
                    SDL_SetRenderDrawColor(renderer, static_cast<Uint8>(ok.r * a), static_cast<Uint8>(ok.g * a), static_cast<Uint8>(ok.b * a), 255);
                    SDL_RenderFillRect(renderer, &lit);
                    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
                }
                if(auto it = hdClickFlash.find(buildItem.itemID); it != hdClickFlash.end() && it->second > 0.0f) {
                    // click: a short white flash
                    const Uint8 flash = static_cast<Uint8>(90.0f * it->second);
                    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_ADD);
                    SDL_SetRenderDrawColor(renderer, flash, flash, flash, 255);
                    SDL_RenderFillRect(renderer, &lit);
                    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
                }

                if(isStructure(buildItem.itemID)) {
                    // HD size grid: 3 x 3 cells on a dark plate, the cells the structure covers in sand
                    const Coord size = getStructureSize(buildItem.itemID);
                    const float CELL = hdGrid ? 4.0f : 6.0f;
                    constexpr float GAP = 1.0f;
                    const float gridX = slot.x + (hdGrid ? 5.0f : 6.0f);
                    const float gridY = slot.y + (hdGrid ? 5.0f : 6.0f);
                    const SDL_FRect plate = { gridX - 2.0f, gridY - 2.0f, 3 * CELL + 2 * GAP + 4.0f, 3 * CELL + 2 * GAP + 4.0f };
                    const SDL_Color field = pUI->getColor("field");
                    const SDL_Color sandHi = pUI->getColor("sand_hi");
                    const SDL_Color steel = pUI->getColor("steel");
                    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
                    SDL_SetRenderDrawColor(renderer, field.r, field.g, field.b, 190);
                    SDL_RenderFillRect(renderer, &plate);
                    for(int cy = 0; cy < 3; cy++) {
                        for(int cx = 0; cx < 3; cx++) {
                            const SDL_FRect cell = { gridX + cx * (CELL + GAP), gridY + cy * (CELL + GAP), CELL, CELL };
                            if(cx < size.x && cy < size.y) {
                                SDL_SetRenderDrawColor(renderer, sandHi.r, sandHi.g, sandHi.b, 235);
                                SDL_RenderFillRect(renderer, &cell);
                            } else {
                                SDL_SetRenderDrawColor(renderer, steel.r, steel.g, steel.b, 150);
                                SDL_RenderRect(renderer, &cell);
                            }
                        }
                    }
                }

                // dark strip at the bottom with the price (Rajdhani), like the style sample
                const SDL_FRect strip = { slot.x + 3.0f, slot.y + slot.h - 15.0f, slot.w - 6.0f, 12.0f };
                SDL_SetRenderDrawColor(renderer, 0, 0, 0, 150);
                SDL_RenderFillRect(renderer, &strip);
                pUI->drawText(std::to_string(buildItem.price), HDUI::Title, 12.0f, white, strip, HDUI::Align::Center);

                // hotkey plate at the left end of the price strip (Q W E / A S D / Z X C)
                if(const std::string hotkey = getHotkeyName(i - currentListPos); !hotkey.empty()) {
                    const SDL_FRect keyPlate = { strip.x + 1.0f, strip.y + 1.5f, 9.0f, 9.0f };
                    if(!pUI->drawHud("hotkey_plate", keyPlate, SDL_Color{ 255, 255, 255, 255 }, 0.5f)) pUI->drawPart(HDUI::PlateSand, keyPlate);
                    pUI->drawText(hotkey, HDUI::Title, 7.0f, pUI->getColor("text_sand"), keyPlate, HDUI::Align::Center);
                }

                if(bUnavailable) {
                    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 128);
                    SDL_RenderFillRect(renderer, &slot);
                } else if(bCurrent) {
                    const float progress = (pBuilder->getProductionProgress() / FixPoint(buildItem.price)).toFloat();
                    if(bReady) {
                        status = _("PLACE IT");
                    } else {
                        // unfinished part darkened from the right, percentage in the middle
                        const float done = std::clamp(progress, 0.0f, 1.0f);
                        const SDL_FRect rest = { slot.x + slot.w * done, slot.y, slot.w * (1.0f - done), slot.h };
                        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 128);
                        SDL_RenderFillRect(renderer, &rest);
                        if(done > 0.0f && done < 1.0f && !pBuilder->isOnHold()) {
                            // bright leading edge in the house color, with a soft halo, moving with the progress
                            const float edgeX = slot.x + slot.w * done;
                            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_ADD);
                            SDL_SetRenderDrawColor(renderer, glowColor.r / 3, glowColor.g / 3, glowColor.b / 3, 255);
                            const SDL_FRect halo = { std::max(slot.x + 3.0f, edgeX - 4.0f), slot.y + 3.0f, std::min(8.0f, slot.x + slot.w - 3.0f - std::max(slot.x + 3.0f, edgeX - 4.0f)), slot.h - 6.0f };
                            if(halo.w > 0.0f) SDL_RenderFillRect(renderer, &halo);
                            SDL_SetRenderDrawColor(renderer, glowColor.r, glowColor.g, glowColor.b, 255);
                            const SDL_FRect edge = { edgeX - 1.0f, slot.y + 3.0f, 2.0f, slot.h - 6.0f };
                            SDL_RenderFillRect(renderer, &edge);
                            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
                        }
                        if(pBuilder->isOnHold()) status = _("ON HOLD");
                        else if(pBuilder->isUnitLimitReached(buildItem.itemID)) status = _("UNIT LIMIT\nREACHED");
                        else status = std::to_string(static_cast<int>(done * 100.0f)) + " %";
                    }
                }

                std::replace(status.begin(), status.end(), '\n', ' ');
                if(!status.empty()) {
                    const SDL_Color statusColor = bReady ? pUI->getColor("ok") : white;
                    const float size = (status.size() > 6) ? 11.0f : 16.0f;
                    // dark band behind the status, so it stays readable on bright pictures and over the ready light
                    const float bandH = size + 4.0f;
                    const SDL_FRect band = { slot.x + 3.0f, slot.y + (slot.h - 12.0f - bandH) / 2.0f, slot.w - 6.0f, bandH };
                    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
                    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 120);
                    SDL_RenderFillRect(renderer, &band);
                    pUI->drawText(status, HDUI::Title, size, statusColor, SDL_FRect{ slot.x, slot.y, slot.w, slot.h - 12.0f }, HDUI::Align::Center);
                }

                if(buildItem.num > 0) {
                    // queue count in a small sand plate at the top right
                    const SDL_FRect plate = { slot.x + slot.w - 16.0f, slot.y + 3.0f, 13.0f, 12.0f };
                    if(!pUI->drawHud("hotkey_plate", plate, SDL_Color{ 255, 255, 255, 255 }, 0.5f)) pUI->drawPart(HDUI::PlateSand, plate);
                    pUI->drawText(std::to_string(buildItem.num), HDUI::Title, 11.0f, pUI->getColor("text_sand"), plate, HDUI::Align::Center);
                }
            }
            i++;
        }

        if(bAnyReady && !hdWasReady) pUI->playSound(HDUI::UISound::Ready);
        hdWasReady = bAnyReady;
    }

    StaticContainer::draw(position);
}

void BuilderList::draw(Point position) {
    if(HDUI::get() != nullptr) {
        drawHD(position);
        return;
    }

    SDL_Rect blackRectDest = {  position.x, position.y + ARROWBTN_HEIGHT + BUILDERBTN_SPACING,
                                getSize().x, getRealHeight(getSize().y) - 2*(ARROWBTN_HEIGHT + BUILDERBTN_SPACING) - BUILDERBTN_SPACING - ORDERBTN_HEIGHT };
    renderFillRect(renderer, &blackRectDest, COLOR_BLACK);

    BuilderBase* pBuilder = dynamic_cast<BuilderBase*>(currentGame->getObjectManager().getObject(builderObjectID));
    if(pBuilder != nullptr) {
        StarPort* pStarport = dynamic_cast<StarPort*>(pBuilder);

        if(pStarport != nullptr) {
            orderButton.setVisible(true);
            orderButton.setEnabled(pStarport->okToOrder());
        } else {
            orderButton.setVisible(false);
        }

        if(getNumButtons(getSize().y) < static_cast<int>(pBuilder->getBuildList().size())) {
            upButton.setVisible(true);
            downButton.setVisible(true);

            if(currentListPos == 0) {
                upButton.setEnabled(false);
            } else {
                upButton.setEnabled(true);
            }

            if(currentListPos + getNumButtons(getSize().y) < static_cast<int>(pBuilder->getBuildList().size()) ) {
                downButton.setEnabled(true);
            } else {
                downButton.setEnabled(false);
            }
        } else {
            upButton.setVisible(false);
            downButton.setVisible(false);
        }

        int i = 0;
        for(const BuildItem& buildItem : pBuilder->getBuildList()) {

            if((i >= currentListPos) && (i < currentListPos+getNumButtons(getSize().y) )) {
                SDL_Texture* pTexture = resolveItemPicture(buildItem.itemID);

                const SDL_Rect dest = calcDrawingRect(pTexture, position.x + getButtonPosition(i - currentListPos).x, position.y + getButtonPosition(i - currentListPos).y);

                if(pTexture != nullptr) {
                    SDL_Rect tmpDest = dest;
                    sdl3::renderTexture(renderer, pTexture, nullptr, &tmpDest);
                }

                if(isStructure(buildItem.itemID)) {
                    SDL_Texture* pLattice = pGFXManager->getUIGraphic(UI_StructureSizeLattice);
                    SDL_Rect destLattice = calcDrawingRect(pLattice, dest.x + 2, dest.y + 2);
                    sdl3::renderTexture(renderer, pLattice, nullptr, &destLattice);

                    SDL_Texture* pConcrete = pGFXManager->getUIGraphic(UI_StructureSizeConcrete);
                    SDL_Rect srcConcrete = { 0, 0, 1 + getStructureSize(buildItem.itemID).x*6, 1 + getStructureSize(buildItem.itemID).y*6 };
                    SDL_Rect destConcrete = { dest.x + 2, dest.y + 2, srcConcrete.w, srcConcrete.h };
                    sdl3::renderTexture(renderer, pConcrete, &srcConcrete, &destConcrete);
                }

                // draw price
                sdl2::texture_ptr pPriceTexture = pFontManager->createTextureWithText(fmt::sprintf("%d", buildItem.price), COLOR_WHITE, 12);
                SDL_Rect drawLocation = calcDrawingRect(pPriceTexture.get(), dest.x + 2, dest.y + BUILDERBTN_HEIGHT - getHeight(pPriceTexture.get()) + 3);
                sdl3::renderTexture(renderer, pPriceTexture.get(), nullptr, &drawLocation);

                if(pStarport != nullptr) {
                    bool bSoldOut = (pStarport->getOwner()->getChoam().getNumAvailable(buildItem.itemID) == 0);

                    if(!pStarport->okToOrder() || bSoldOut) {
                        SDL_Rect progressBar = { dest.x, dest.y, BUILDERBTN_WIDTH, BUILDERBTN_HEIGHT };
                        renderFillRect(renderer, &progressBar, COLOR_HALF_TRANSPARENT);
                    }

                    if(bSoldOut) {
                        SDL_Rect drawLocationSoldOut = calcDrawingRect(pSoldOutTextTexture.get(), dest.x + BUILDERBTN_WIDTH/2, dest.y + BUILDERBTN_HEIGHT/2, HAlign::Center, VAlign::Center);
                        sdl3::renderTexture(renderer, pSoldOutTextTexture.get(), nullptr, &drawLocationSoldOut);
                    }

                } else if(currentGame->getGameInitSettings().getGameOptions().onlyOnePalace && buildItem.itemID == Structure_Palace && pBuilder->getOwner()->getNumItems(Structure_Palace) > 0) {

                    SDL_Rect progressBar = { dest.x, dest.y, BUILDERBTN_WIDTH, BUILDERBTN_HEIGHT };
                    renderFillRect(renderer, &progressBar, COLOR_HALF_TRANSPARENT);

                    SDL_Rect drawLocationAlreadyBuilt = calcDrawingRect(pAlreadyBuiltTextTexture.get(), dest.x + BUILDERBTN_WIDTH/2, dest.y + BUILDERBTN_HEIGHT/2, HAlign::Center, VAlign::Center);
                    sdl3::renderTexture(renderer, pAlreadyBuiltTextTexture.get(), nullptr, &drawLocationAlreadyBuilt);
                } else if(buildItem.itemID == pBuilder->getCurrentProducedItem()) {
                    FixPoint progress = pBuilder->getProductionProgress();
                    FixPoint price = buildItem.price;
                    int max_x = lround((progress/price)*BUILDERBTN_WIDTH);

                    SDL_Rect progressBar = { dest.x, dest.y, max_x, BUILDERBTN_HEIGHT };
                    renderFillRect(renderer, &progressBar, COLOR_HALF_TRANSPARENT);

                    if(pBuilder->isWaitingToPlace()) {
                        SDL_Rect drawLocationWaitingToPlace = calcDrawingRect(pPlaceItTextTexture.get(), dest.x + BUILDERBTN_WIDTH/2, dest.y + BUILDERBTN_HEIGHT/2, HAlign::Center, VAlign::Center);
                        sdl3::renderTexture(renderer, pPlaceItTextTexture.get(), nullptr, &drawLocationWaitingToPlace);
                    } else if(pBuilder->isOnHold()) {
                        SDL_Rect drawLocationOnHold = calcDrawingRect(pOnHoldTextTexture.get(), dest.x + BUILDERBTN_WIDTH/2, dest.y + BUILDERBTN_HEIGHT/2, HAlign::Center, VAlign::Center);
                        sdl3::renderTexture(renderer, pOnHoldTextTexture.get(), nullptr, &drawLocationOnHold);
                    } else if(pBuilder->isUnitLimitReached(buildItem.itemID)) {
                        SDL_Rect drawLocationUnitLimitReached = calcDrawingRect(pUnitLimitReachedTextTexture.get(), dest.x + BUILDERBTN_WIDTH/2, dest.y + BUILDERBTN_HEIGHT/2, HAlign::Center, VAlign::Center);
                        sdl3::renderTexture(renderer, pUnitLimitReachedTextTexture.get(), nullptr, &drawLocationUnitLimitReached);
                    }
                }

                if(buildItem.num > 0) {
                    // draw number of this in build list
                    sdl2::texture_ptr pNumberTexture = pFontManager->createTextureWithText(fmt::sprintf("%d", buildItem.num), COLOR_RED, 12);
                    SDL_Rect drawLocationNumber = calcDrawingRect(pNumberTexture.get(), dest.x + BUILDERBTN_WIDTH - 3, dest.y + BUILDERBTN_HEIGHT + 2, HAlign::Right, VAlign::Bottom);
                    sdl3::renderTexture(renderer, pNumberTexture.get(), nullptr, &drawLocationNumber);
                }
            }

            i++;
        }
    }

    SDL_Texture* pBuilderListUpperCap = pGFXManager->getUIGraphic(UI_BuilderListUpperCap);
    SDL_Rect builderListUpperCapDest = calcDrawingRect(pBuilderListUpperCap, blackRectDest.x - 3, blackRectDest.y - 13 + 4);
    sdl3::renderTexture(renderer, pBuilderListUpperCap, nullptr, &builderListUpperCapDest);

    SDL_Texture* pBuilderListLowerCap = pGFXManager->getUIGraphic(UI_BuilderListLowerCap);
    SDL_Rect builderListLowerCapDest = calcDrawingRect(pBuilderListLowerCap, blackRectDest.x - 3, blackRectDest.y + blackRectDest.h - 3 - 4);
    sdl3::renderTexture(renderer, pBuilderListLowerCap, nullptr, &builderListLowerCapDest);

    renderDrawVLine(renderer, builderListUpperCapDest.x + builderListUpperCapDest.w - 8, builderListUpperCapDest.y + builderListUpperCapDest.h, builderListLowerCapDest.y, COLOR_RGB(125,80,0));

    StaticContainer::draw(position);
}

void BuilderList::drawOverlay(Point position) {
    if(SDL_GetTicks() - lastMouseMovement <= 800) return;

    // Draw tooltip
    int btn = getButton(lastMousePos.x,lastMousePos.y);
    if(btn != -1) {
        BuilderBase* pBuilder = dynamic_cast<BuilderBase*>(currentGame->getObjectManager().getObject(builderObjectID));
        if(!pBuilder) {
            return;
        }

        const auto buildItemIter = std::next(pBuilder->getBuildList().begin(), btn);

        std::string text = resolveItemName(buildItemIter->itemID);

        if(buildItemIter->itemID == pBuilder->getCurrentProducedItem() && pBuilder->isWaitingToPlace()) {
            text += " (Hotkey: P)";
        }

        if(HDUI* pUI = HDUI::get()) {
            const SDL_FPoint screen = HDUI::getLogicalScreenSize();
            pUI->drawTooltip(text, static_cast<float>(position.x + BUILDERBTN_SPACING - 6), static_cast<float>(position.y + lastMousePos.y),
                             1.0f, 0.5f, screen.x, screen.y);
            return;
        }

        if(text != tooltipText) {
            pLastTooltip.reset();
        }

        if(pLastTooltip == nullptr) {
            pLastTooltip = convertSurfaceToTexture(GUIStyle::getInstance().createToolTip(text));
            tooltipText = text;
        }

        SDL_Rect dest = calcDrawingRect(pLastTooltip.get(), position.x + getButtonPosition(btn).x - 6, position.y + lastMousePos.y, HAlign::Right, VAlign::Center);
        sdl3::renderTexture(renderer, pLastTooltip.get(), nullptr, &dest);
    }
}


void BuilderList::resize(Uint32 width, Uint32 height) {
    const int listWidth = getListWidth(width);
    setWidgetGeometry(  &upButton,Point( (listWidth - ARROWBTN_WIDTH)/2,-2),upButton.getSize());
    setWidgetGeometry(  &downButton,
                        Point( (listWidth - ARROWBTN_WIDTH)/2, getRealHeight(height) - ARROWBTN_HEIGHT - ORDERBTN_HEIGHT - BUILDERBTN_SPACING + 2),
                        downButton.getSize());

    setWidgetGeometry(  &orderButton,
                        Point( 0, getRealHeight(height) - ORDERBTN_HEIGHT + 2),
                        Point(listWidth,ORDERBTN_HEIGHT));

    StaticContainer::resize(width,height);


    // move list to show currently produced item
    BuilderBase* pBuilder = dynamic_cast<BuilderBase*>(currentGame->getObjectManager().getObject(builderObjectID));
    if(pBuilder != nullptr) {
        auto& buildList = pBuilder->getBuildList();
        auto currentProducedItemIter = std::find_if(buildList.begin(),
                                                    buildList.end(),
                                                    [pBuilder](const BuildItem& buildItem) {
                                                        return (buildItem.itemID == pBuilder->getCurrentProducedItem());
                                                    });

        if(currentProducedItemIter != buildList.end()) {
            const int shiftFromTopPos = 1;
            int biggestLegalPosition = ((int)buildList.size()) - getNumButtons(getSize().y);
            // the grid scrolls by whole rows: round up, so the last item can still be reached with an odd number of items
            biggestLegalPosition = ((std::max(0, biggestLegalPosition) + getColumns() - 1) / getColumns()) * getColumns();
            int currentProducedItemPos = std::distance(buildList.begin(), currentProducedItemIter);
            currentListPos = std::max(0, std::min(currentProducedItemPos-shiftFromTopPos*getColumns(),biggestLegalPosition));
            currentListPos -= currentListPos % getColumns();    // the grid scrolls by whole rows
        }
    }
}

int BuilderList::getRealHeight(int height) {
    int tmp = height;
    tmp -= (ARROWBTN_HEIGHT + BUILDERBTN_SPACING)*2;
    tmp -= BUILDERBTN_SPACING;
    tmp -= ORDERBTN_HEIGHT;
    tmp -= BUILDERBTN_SPACING;
    int numRows = tmp / (getButtonHeight() + BUILDERBTN_SPACING);

    return numRows * (getButtonHeight() + BUILDERBTN_SPACING) + 3*BUILDERBTN_SPACING + 2*ARROWBTN_HEIGHT + ORDERBTN_HEIGHT + BUILDERBTN_SPACING;
}

void BuilderList::onUp() {
    if(currentListPos > 0) {
        currentListPos = std::max(0, currentListPos - getColumns());
    }
}

void BuilderList::onDown() {
    BuilderBase* pBuilder = dynamic_cast<BuilderBase*>(currentGame->getObjectManager().getObject(builderObjectID));

    if(pBuilder && (currentListPos < ((int)pBuilder->getBuildList().size()) - getNumButtons(getSize().y))) {
        currentListPos += getColumns();
    }
}

void BuilderList::onOrder() {
    StarPort* pStarport = dynamic_cast<StarPort*>(currentGame->getObjectManager().getObject(builderObjectID));
    if(pStarport) {
        pStarport->handlePlaceOrderClick();
    }
}

int BuilderList::getNumButtons(int height) {
    int tmp = height;
    tmp -= (ARROWBTN_HEIGHT + BUILDERBTN_SPACING)*2;
    tmp -= BUILDERBTN_SPACING;
    tmp -= ORDERBTN_HEIGHT;
    tmp -= BUILDERBTN_SPACING;
    return (tmp / (getButtonHeight() + BUILDERBTN_SPACING)) * getColumns();
}

Point BuilderList::getButtonPosition(int BtnNumber) {
    const int column = BtnNumber % getColumns();
    const int row = BtnNumber / getColumns();
    return Point(BUILDERBTN_SPACING + column*(getButtonWidth()+BUILDERBTN_SPACING),
                    ARROWBTN_HEIGHT+2*BUILDERBTN_SPACING
                    + row*(getButtonHeight()+BUILDERBTN_SPACING));

}

int BuilderList::getButton(int x, int y) {
    BuilderBase* pBuilder = dynamic_cast<BuilderBase*>(currentGame->getObjectManager().getObject(builderObjectID));

    if(pBuilder) {
        for(int i = 0; i < (int) pBuilder->getBuildList().size(); i++) {
            if((i >= currentListPos) && (i < currentListPos+getNumButtons(getSize().y) )) {
                if(     (x >= getButtonPosition(i - currentListPos).x)
                    &&  (x < getButtonPosition(i - currentListPos).x + getButtonWidth())
                    &&  (y >= getButtonPosition(i - currentListPos).y)
                    &&  (y < getButtonPosition(i - currentListPos).y + getButtonHeight())) {

                    return i;
                }
            }
        }
    }

    return -1;
}

int BuilderList::getItemIDFromIndex(int i) const {

    if (i >= 0) {
        const auto pBuilder = dynamic_cast<BuilderBase*>(currentGame->getObjectManager().getObject(builderObjectID));

        if (pBuilder != nullptr) {
            const auto buildItemIter = std::next(pBuilder->getBuildList().begin(), i);
            if (buildItemIter != pBuilder->getBuildList().end()) {
                return buildItemIter->itemID;
            }
        }
    }

    return ItemID_Invalid;
}
