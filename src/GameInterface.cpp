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

#include <GameInterface.h>

#include <HDUI.h>

#include <algorithm>

#include <globals.h>

#include <FileClasses/GFXManager.h>
#include <House.h>
#include <Game.h>

#include <ObjectBase.h>
#include <GUI/ObjectInterfaces/ObjectInterface.h>
#include <GUI/ObjectInterfaces/MultiUnitInterface.h>

#include <misc/draw_util.h>
#include <misc/SDL2pp.h>

#include <algorithm>

namespace {
    /// "OPTIONEN" -> "Optionen" (the translations only have the classic upper case words)
    std::string titleCase(std::string s) {
        for(size_t i = 1; i < s.size(); i++) {
            if(s[i] >= 'A' && s[i] <= 'Z' && s[i-1] != ' ') {
                s[i] = static_cast<char>(s[i] - 'A' + 'a');
            }
        }
        return s;
    }
}

GameInterface::GameInterface() : Window(0,0,0,0) {
    pObjectContainer = nullptr;
    objectID = NONE_ID;

    setTransparentBackground(true);

    setCurrentPosition(0,0,getRendererWidth(),getRendererHeight());

    setWindowWidget(&windowWidget);

    // top bar
    SDL_Texture* pTopBarTex = pGFXManager->getUIGraphic(UI_TopBar, pLocalHouse->getHouseID());
    topBar.setTexture(pTopBarTex);
    windowWidget.addWidget(&topBar,Point(0,0),Point(getWidth(pTopBarTex),getHeight(pTopBarTex) - 12));
    topBar.setHDExtraHeight(12);    // the map starts below the classic decorative edge: no black gap in the HD look

    // side bar
    SDL_Texture* pSideBarTex = pGFXManager->getUIGraphic(UI_SideBar, pLocalHouse->getHouseID());
    sideBar.setTexture(pSideBarTex);
    SDL_Rect dest = calcAlignedDrawingRect(pSideBarTex, HAlign::Right, VAlign::Top);
    windowWidget.addWidget(&sideBar, dest);

    // add buttons
    windowWidget.addWidget(&topBarHBox,Point(5,5),
                            Point(getRendererWidth() - sideBar.getSize().x, topBar.getSize().y - 10));

    topBarHBox.addWidget(&newsticker);

    topBarHBox.addWidget(Spacer::create());

    optionsButton.setTextures(  pGFXManager->getUIGraphic(UI_Options, pLocalHouse->getHouseID()),
                                pGFXManager->getUIGraphic(UI_Options_Pressed, pLocalHouse->getHouseID()));
    optionsButton.setOnClick(std::bind(&Game::onOptions, currentGame));
    optionsButton.setHDLabel(titleCase(_("OPTIONS")));
    topBarHBox.addWidget(&optionsButton);

    topBarHBox.addWidget(Spacer::create());

    mentatButton.setTextures(   pGFXManager->getUIGraphic(UI_Mentat, pLocalHouse->getHouseID()),
                                pGFXManager->getUIGraphic(UI_Mentat_Pressed, pLocalHouse->getHouseID()));
    mentatButton.setOnClick(std::bind(&Game::onMentat, currentGame));
    mentatButton.setHDLabel(titleCase(_("MENTAT")));
    topBarHBox.addWidget(&mentatButton);

    topBarHBox.addWidget(Spacer::create());

    // add radar
    const Point radarOrigin(getRendererWidth() - sideBar.getSize().x + SIDEBAR_COLUMN_WIDTH, 0);
    const Point radarSize = radarView.getMinimumSize();
    windowWidget.addWidget(&radarView, radarOrigin, radarSize);
    radarView.setOnRadarClick(std::bind(&Game::onRadarClick, currentGame, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3));

    // add ornithopter selection shortcut button just below the radar
    ornithopterSelectButton.setText(_("Ornithopter"));
    ornithopterSelectButton.setTooltipText(_("Select all ornithopters (Hotkey: O)"));
    ornithopterSelectButton.setOnClick(std::bind(&Game::selectAllOrnithopters, currentGame));

    const int ornithopterButtonWidth = sideBar.getSize().x - 25;
    const int ornithopterButtonHeight = std::max(ornithopterSelectButton.getMinimumSize().y, 36);
    const Point ornithopterButtonSize(ornithopterButtonWidth, ornithopterButtonHeight);
    const Point ornithopterButtonPos(
        getRendererWidth() - sideBar.getSize().x + 24,
        146
    );
    ornithopterSelectButton.resize(ornithopterButtonSize.x, ornithopterButtonSize.y);
    windowWidget.addWidget(&ornithopterSelectButton, ornithopterButtonPos, ornithopterButtonSize);

    // add chat manager
    windowWidget.addWidget(&chatManager, Point(20, 60), Point(getRendererWidth() - sideBar.getSize().x, 360));

    // HD look: control group bar at the bottom left of the map
    controlGroupBarPosition = Point(12, getRendererHeight() - ControlGroupBar::SLOT_HEIGHT - 12);
    windowWidget.addWidget(&controlGroupBar, controlGroupBarPosition, controlGroupBar.getMinimumSize());
}

GameInterface::~GameInterface() {
    removeOldContainer();
}

void GameInterface::draw(Point position) {
    HDUI* pUI = HDUI::get();
    if(pUI != nullptr) {
        // top bar and side bar draw themselves as HD panels (HDPanelLabel)
        Window::draw(position);
        drawHDIndicators();
        return;
    }

    Window::draw(position);

    // draw Power Indicator and Spice indicator

    SDL_Rect powerIndicatorPos = {  getRendererWidth() - sideBar.getSize().x + 14, 146, 4, getRendererHeight() - 146 - 2 };
    renderFillRect(renderer, &powerIndicatorPos, COLOR_BLACK);

    SDL_Rect spiceIndicatorPos = {  getRendererWidth() - sideBar.getSize().x + 20, 146, 4, getRendererHeight() - 146 - 2 };
    renderFillRect(renderer, &spiceIndicatorPos, COLOR_BLACK);

    int xCount = 0, yCount = 0;
    int yCount2 = 0;

    //draw power level indicator
    if (pLocalHouse->getPowerRequirement() == 0)    {
        if (pLocalHouse->getProducedPower() > 0) {
            yCount2 = powerIndicatorPos.h + 1;
        } else {
            yCount2 = powerIndicatorPos.h/2;
        }
    } else {
        yCount2 = lround((double)pLocalHouse->getProducedPower()/(double)pLocalHouse->getPowerRequirement()*(double)(powerIndicatorPos.h/2));
    }

    if (yCount2 > powerIndicatorPos.h + 1) {
        yCount2 = powerIndicatorPos.h + 1;
    }

    setRenderDrawColor(renderer, COLOR_GREEN);
    for (yCount = 0; yCount < yCount2; yCount++) {
        for (xCount = 1; xCount < powerIndicatorPos.w - 1; xCount++) {
            if(((yCount/2) % 3) != 0) {
                SDL_RenderPoint(renderer, xCount + powerIndicatorPos.x, powerIndicatorPos.y + powerIndicatorPos.h - yCount);
            }
        }
    }

    //draw spice level indicator
    if (pLocalHouse->getCapacity() == 0) {
        yCount2 = 0;
    } else {
        yCount2 = lround((pLocalHouse->getStoredCredits()/pLocalHouse->getCapacity())*spiceIndicatorPos.h);
    }

    if (yCount2 > spiceIndicatorPos.h + 1) {
        yCount2 = spiceIndicatorPos.h + 1;
    }

    setRenderDrawColor(renderer, COLOR_ORANGE);
    for (yCount = 0; yCount < yCount2; yCount++) {
        for (xCount = 1; xCount < spiceIndicatorPos.w - 1; xCount++) {
            if(((yCount/2) % 3) != 0) {
                SDL_RenderPoint(renderer, xCount + spiceIndicatorPos.x, spiceIndicatorPos.y + spiceIndicatorPos.h - yCount);
            }
        }
    }

    //draw credits
    const auto credits = pLocalHouse->getCredits();
    const auto CreditsBuffer = std::to_string((credits < 0) ? 0 : credits);
    const auto NumDigits = CreditsBuffer.length();
    SDL_Texture* digitsTex = pGFXManager->getUIGraphic(UI_CreditsDigits);

    for(int i=NumDigits-1; i>=0; i--) {
        SDL_Rect source = calcSpriteSourceRect(digitsTex, CreditsBuffer[i] - '0', 10);
        SDL_Rect dest = calcSpriteDrawingRect(digitsTex, getRendererWidth() - sideBar.getSize().x + 49 + (6 - NumDigits + i)*10, 135, 10);
        sdl3::renderTexture(renderer, digitsTex, &source, &dest);
    }
}

void GameInterface::drawHDIndicators() {
    HDUI* pUI = HDUI::get();
    // relative to where the side bar was drawn (same coordinates as the widgets)
    const float sideX = static_cast<float>(sideBar.getLastPosition().x);
    const float screenH = static_cast<float>(sideBar.getLastPosition().y + sideBar.getSize().y);

    // power (left) and spice storage (right) as two slim vertical bars beside the build list
    const auto drawVerticalBar = [&](float x, float fill, SDL_Color color) {
        const SDL_FRect track = { x, 146.0f, 5.0f, screenH - 146.0f - 4.0f };
        const SDL_Color dark = pUI->getColor("field");
        SDL_SetRenderDrawColor(renderer, dark.r, dark.g, dark.b, 255);
        SDL_RenderFillRect(renderer, &track);
        const float h = (track.h - 2.0f) * std::clamp(fill, 0.0f, 1.0f);
        const SDL_FRect bar = { x + 1.0f, track.y + track.h - 1.0f - h, 3.0f, h };
        SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, 255);
        SDL_RenderFillRect(renderer, &bar);
    };

    // power: half full = exactly enough, like the classic bar; red below, green from there on
    float power = 0.5f;
    if(pLocalHouse->getPowerRequirement() == 0) {
        power = (pLocalHouse->getProducedPower() > 0) ? 1.0f : 0.5f;
    } else {
        power = 0.5f * static_cast<float>(pLocalHouse->getProducedPower()) / static_cast<float>(pLocalHouse->getPowerRequirement());
    }
    drawVerticalBar(sideX + 13.0f, power, pUI->getColor((power >= 0.5f) ? "ok" : "bad"));

    float spice = 0.0f;
    if(pLocalHouse->getCapacity() > 0) {
        spice = (pLocalHouse->getStoredCredits() / pLocalHouse->getCapacity()).toFloat();
    }
    drawVerticalBar(sideX + 19.5f, spice, pUI->getColor("sand_hi"));

    // credits: dark field, "Credits" label and Rajdhani digits in fixed cells (0.55 em), so the counter does not wobble
    const SDL_FRect field = { sideX + 24.0f, 129.0f, static_cast<float>(sideBar.getSize().x) - 29.0f, 16.0f };
    SDL_Color glow = pUI->getGlowColor();
    glow.a = 70;
    pUI->drawPart(HDUI::Field, field, glow);
    pUI->drawText(_("Credits"), HDUI::Body, 9.0f, pUI->getColor("text_dim"), SDL_FRect{ field.x + 5.0f, field.y, field.w, field.h }, HDUI::Align::Left);

    const auto credits = pLocalHouse->getCredits();
    const std::string digits = std::to_string((credits < 0) ? 0 : credits);
    constexpr float digitSize = 13.0f;
    const float cell = 0.55f * digitSize;
    float x = field.x + field.w - 5.0f - cell * static_cast<float>(digits.size());
    for(char c : digits) {
        pUI->drawText(std::string(1, c), HDUI::Title, digitSize, pUI->getColor("text"), SDL_FRect{ x, field.y, cell, field.h }, HDUI::Align::Center);
        x += cell;
    }
}

void GameInterface::updateObjectInterface() {
    const auto& selection = currentGame->getSelectedList();

    if(selection.empty()) {
        ornithopterSelectButton.setVisible(true);
        removeOldContainer();
        return;
    }

    ornithopterSelectButton.setVisible(false);

    if(selection.size() == 1) {
        ObjectBase* pObject = currentGame->getObjectManager().getObject(*selection.begin());
        Uint32 newObjectID = pObject->getObjectID();

        if(newObjectID != objectID) {
            removeOldContainer();

            pObjectContainer = pObject->getInterfaceContainer();

            if(pObjectContainer != nullptr) {
                objectID = newObjectID;

                windowWidget.addWidget(pObjectContainer,
                                        Point(getRendererWidth() - sideBar.getSize().x + 24, 146),
                                        Point(sideBar.getSize().x - 25,getRendererHeight() - 148));

            }

        } else {
            if(pObjectContainer->update() == false) {
                removeOldContainer();
            }
        }
    } else {

        if((pObjectContainer == nullptr) || (objectID != NONE_ID)) {
            // either there was nothing selected before or exactly one unit

            if(pObjectContainer != nullptr) {
                removeOldContainer();
            }

            pObjectContainer = MultiUnitInterface::create();

            windowWidget.addWidget(pObjectContainer,
                                    Point(getRendererWidth() - sideBar.getSize().x + 24, 146),
                                    Point(sideBar.getSize().x - 25,getRendererHeight() - 148));
        } else {
            if(pObjectContainer->update() == false) {
                removeOldContainer();
            }
        }
    }
}

void GameInterface::removeOldContainer() {
    if(pObjectContainer != nullptr) {
        delete pObjectContainer;
        pObjectContainer = nullptr;
        objectID = NONE_ID;
    }
}
