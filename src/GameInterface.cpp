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
#include <sand.h>
#include <HDItemPictures.h>
#include <structures/StructureBase.h>
#include <structures/BuilderBase.h>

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
    // HD side bar layout (logical pixels): margin to the side bar edges, top of the object interface
    constexpr int HD_SIDE_MARGIN = 4;
    constexpr int HD_CONTAINER_Y = 194;
    constexpr float HD_TABS_Y = 175.0f;     ///< build tabs (Construction Yard, Barracks, factories, ...) between power row and object interface
    constexpr float HD_TABS_H = 16.0f;
    constexpr int HD_FOOTER = 26;           ///< at the foot of the side bar (below the build list): the house crest on a sandstone plate (HUD art)
    constexpr int HD_RADAR_Y = 5;           ///< the radar sits a little lower and centered, so its brass bezel fits in the side bar
    constexpr float HD_CREDITS_Y = 144.0f;
    constexpr float HD_POWER_Y = 163.0f;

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
    topBar.setHDHudArt("sidebar_frame", 0.5f);  // HUD variant A: tooled leather in a sandstone and brass frame

    // side bar
    SDL_Texture* pSideBarTex = pGFXManager->getUIGraphic(UI_SideBar, pLocalHouse->getHouseID());
    sideBar.setTexture(pSideBarTex);
    SDL_Rect dest = calcAlignedDrawingRect(pSideBarTex, HAlign::Right, VAlign::Top);
    windowWidget.addWidget(&sideBar, dest);
    sideBar.setHDHudArt("sidebar_frame", 0.5f);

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

    windowWidget.addWidget(&ornithopterSelectButton, Point(0, 0), ornithopterSelectButton.getMinimumSize());
    applyLayout();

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
        drawHDBuildTabs();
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

    // power: half full = exactly enough, like the classic bar; red below, green from there on
    float power = 0.5f;
    if(pLocalHouse->getPowerRequirement() == 0) {
        power = (pLocalHouse->getProducedPower() > 0) ? 1.0f : 0.5f;
    } else {
        power = 0.5f * static_cast<float>(pLocalHouse->getProducedPower()) / static_cast<float>(pLocalHouse->getPowerRequirement());
    }
    // low power: the red bar pulses, like a warning light
    SDL_Color powerColor = pUI->getColor((power >= 0.5f) ? "ok" : "bad");
    if(power < 0.5f) {
        const float p = 0.55f + 0.45f * HDUI::pulse(0.9f);
        powerColor = SDL_Color{ static_cast<Uint8>(powerColor.r * p), static_cast<Uint8>(powerColor.g * p), static_cast<Uint8>(powerColor.b * p), 255 };
    }

    float spice = 0.0f;
    if(pLocalHouse->getCapacity() > 0) {
        spice = (pLocalHouse->getStoredCredits() / pLocalHouse->getCapacity()).toFloat();
    }
    // storage almost full: the spice bar pulses toward white (build silos)
    SDL_Color spiceColor = pUI->getColor("sand_hi");
    if(spice >= 0.9f) {
        const float p = 0.35f * HDUI::pulse(1.1f);
        spiceColor = SDL_Color{ static_cast<Uint8>(spiceColor.r + (255 - spiceColor.r) * p), static_cast<Uint8>(spiceColor.g + (255 - spiceColor.g) * p),
                                static_cast<Uint8>(spiceColor.b + (255 - spiceColor.b) * p), 255 };
    }

    // a horizontal bar in a dark track: power below the credits, spice storage along the lower edge of the credits field
    const auto drawBar = [&](const SDL_FRect& track, float fill, SDL_Color color) {
        const SDL_Color dark = pUI->getColor("field");
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
        SDL_SetRenderDrawColor(renderer, dark.r, dark.g, dark.b, 255);
        SDL_RenderFillRect(renderer, &track);
        const SDL_FRect bar = { track.x + 1.0f, track.y + 1.0f, (track.w - 2.0f) * std::clamp(fill, 0.0f, 1.0f), track.h - 2.0f };
        SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, 255);
        SDL_RenderFillRect(renderer, &bar);
    };

    const float rowX = sideX + static_cast<float>(HD_SIDE_MARGIN);
    const float rowW = static_cast<float>(sideBar.getSize().x - 2 * HD_SIDE_MARGIN);

    // power row: label on the left, bar with a mark at "exactly enough" (half) on the right
    const SDL_FRect powerRow = { rowX, HD_POWER_Y, rowW, 9.0f };
    pUI->drawText(_("Power"), HDUI::Body, 8.0f, pUI->getColor("text_dim"), SDL_FRect{ powerRow.x + 5.0f, powerRow.y - 1.0f, 40.0f, powerRow.h + 2.0f }, HDUI::Align::Left);
    const SDL_FRect powerTrack = { powerRow.x + 42.0f, powerRow.y + 2.0f, powerRow.w - 47.0f, 5.0f };
    drawBar(powerTrack, power, powerColor);
    {
        const SDL_Color mark = pUI->getColor("text_dim");
        SDL_SetRenderDrawColor(renderer, mark.r, mark.g, mark.b, 255);
        const SDL_FRect half = { std::round(powerTrack.x + powerTrack.w * 0.5f), powerTrack.y - 1.0f, 1.0f, powerTrack.h + 2.0f };
        SDL_RenderFillRect(renderer, &half);
    }
    if(power < 0.5f) {
        // the frame of the track pulses too, so the warning is visible even with no power at all (empty bar)
        const SDL_Color bad = pUI->getColor("bad");
        const SDL_FRect frame = { powerTrack.x - 1.0f, powerTrack.y - 1.0f, powerTrack.w + 2.0f, powerTrack.h + 2.0f };
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer, bad.r, bad.g, bad.b, static_cast<Uint8>(60.0f + 160.0f * HDUI::pulse(0.9f)));
        SDL_RenderRect(renderer, &frame);
    }

    // credits: the counter rolls toward the real value (fast for big jumps), flashes green on income and warm on payments
    const auto credits = pLocalHouse->getCredits();
    const float target = static_cast<float>((credits < 0) ? 0 : credits);
    const Uint64 now = SDL_GetTicks();
    const float dt = (hdLastDrawTicks == 0) ? 0.0f : std::clamp(static_cast<float>(now - hdLastDrawTicks) / 1000.0f, 0.0f, 0.1f);
    hdLastDrawTicks = now;
    if(hdShownCredits < 0.0f || dt == 0.0f) {
        hdShownCredits = target;
    } else if(hdShownCredits != target) {
        const float diff = target - hdShownCredits;
        const float step = std::max(std::abs(diff) * 8.0f, 60.0f) * dt;
        hdShownCredits = (std::abs(diff) <= step) ? target : hdShownCredits + std::copysign(step, diff);
        // strength by the size of the change: a harvester's trickle tints a little, a big payment flashes fully
        const float strength = std::max((diff > 0.0f) == (hdCreditsFlash > 0.0f) ? std::abs(hdCreditsFlash) : 0.0f, std::min(1.0f, 0.3f + std::abs(diff) / 200.0f));
        hdCreditsFlash = (diff > 0.0f) ? strength : -strength;
    }
    if(hdShownCredits == target) {
        hdCreditsFlash = (hdCreditsFlash > 0.0f) ? std::max(0.0f, hdCreditsFlash - dt * 2.5f) : std::min(0.0f, hdCreditsFlash + dt * 2.5f);
    }

    // dark field, "Credits" label and Rajdhani digits in fixed cells (0.55 em), so the counter does not wobble
    const SDL_FRect field = { rowX, HD_CREDITS_Y, rowW, 16.0f };
    SDL_Color glow = pUI->getGlowColor();
    glow.a = static_cast<Uint8>(70.0f + 150.0f * std::abs(hdCreditsFlash));
    if(!pUI->drawHud("field_frame", field, SDL_Color{ 255, 255, 255, 255 }, 0.5f)) {
        pUI->drawPart(HDUI::Field, field, glow);
    }
    pUI->drawText(_("Credits"), HDUI::Body, 9.0f, pUI->getColor("text_dim"), SDL_FRect{ field.x + 5.0f, field.y, field.w, field.h }, HDUI::Align::Left);

    SDL_Color digitColor = pUI->getColor("text");
    if(hdCreditsFlash != 0.0f) {
        const SDL_Color tint = pUI->getColor((hdCreditsFlash > 0.0f) ? "ok" : "warn");
        const float t = std::abs(hdCreditsFlash);
        digitColor = SDL_Color{ static_cast<Uint8>(digitColor.r + (tint.r - digitColor.r) * t), static_cast<Uint8>(digitColor.g + (tint.g - digitColor.g) * t),
                                static_cast<Uint8>(digitColor.b + (tint.b - digitColor.b) * t), 255 };
    }
    const std::string digits = std::to_string(static_cast<int>(std::lround(hdShownCredits)));
    constexpr float digitSize = 13.0f;
    const float cell = 0.55f * digitSize;
    float x = field.x + field.w - 5.0f - cell * static_cast<float>(digits.size());
    for(char c : digits) {
        pUI->drawText(std::string(1, c), HDUI::Title, digitSize, digitColor, SDL_FRect{ x, field.y, cell, field.h }, HDUI::Align::Center);
        x += cell;
    }

    // spice storage: a thin bar along the lower edge of the credits field
    drawBar(SDL_FRect{ field.x + 3.0f, field.y + field.h - 4.0f, field.w - 6.0f, 3.0f }, spice, spiceColor);

    // footer: sandstone plate with the crest of the house in the middle, like a seal at the foot of the war table
    const float footerY = static_cast<float>(sideBar.getLastPosition().y + sideBar.getSize().y - HD_FOOTER - 1);
    const SDL_FRect header = { rowX + 4.0f, footerY + 4.0f, rowW - 8.0f, static_cast<float>(HD_FOOTER) - 6.0f };
    pUI->drawHud("header", header);
    constexpr float CREST = 25.0f;
    pUI->drawHud("crest_" + HDUI::getHudHouseName(), SDL_FRect{ header.x + (header.w - CREST) / 2.0f, footerY + 0.5f, CREST, CREST });
}

SDL_Rect GameInterface::getObjectContainerRect() const {
    const int sideX = getRendererWidth() - sideBar.getSize().x;
    if(HDUI::get() != nullptr) {
        return SDL_Rect{ sideX + HD_SIDE_MARGIN, HD_CONTAINER_Y, sideBar.getSize().x - 2 * HD_SIDE_MARGIN, getRendererHeight() - HD_CONTAINER_Y - 2 };
    }
    return SDL_Rect{ sideX + 24, 146, sideBar.getSize().x - 25, getRendererHeight() - 148 };
}

void GameInterface::applyLayout() {
    layoutHD = (HDUI::get() != nullptr) ? 1 : 0;

    const SDL_Rect rect = getObjectContainerRect();
    const int buttonHeight = std::max(ornithopterSelectButton.getMinimumSize().y, (layoutHD == 1) ? 24 : 36);
    const Point buttonSize((layoutHD == 1) ? rect.w : sideBar.getSize().x - 25, buttonHeight);
    windowWidget.setWidgetGeometry(&ornithopterSelectButton, Point(rect.x, (layoutHD == 1) ? rect.y : 146), buttonSize);

    const int sideX = getRendererWidth() - sideBar.getSize().x;
    const Point radarSize = radarView.getMinimumSize();
    const Point radarPos = (layoutHD == 1) ? Point(sideX + (sideBar.getSize().x - radarSize.x) / 2, HD_RADAR_Y) : Point(sideX + SIDEBAR_COLUMN_WIDTH, 0);
    windowWidget.setWidgetGeometry(&radarView, radarPos, radarSize);

    // the object interface is built for one layout: make it again at the new place
    removeOldContainer();
}

void GameInterface::updateObjectInterface() {
    if(layoutHD != ((HDUI::get() != nullptr) ? 1 : 0)) {
        applyLayout();
    }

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

                windowWidget.addWidget(pObjectContainer, getObjectContainerRect());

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

            windowWidget.addWidget(pObjectContainer, getObjectContainerRect());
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

bool GameInterface::handleBuildHotkey(SDL_Scancode scancode) {
    // only in the HD look (the keys are shown on the build slots there); the classic controls stay as they were
    if(pObjectContainer == nullptr || HDUI::get() == nullptr) {
        return false;
    }

    static constexpr SDL_Scancode keys[3][3] = { { SDL_SCANCODE_Q, SDL_SCANCODE_W, SDL_SCANCODE_E },
                                                 { SDL_SCANCODE_A, SDL_SCANCODE_S, SDL_SCANCODE_D },
                                                 { SDL_SCANCODE_Z, SDL_SCANCODE_X, SDL_SCANCODE_C } };
    for(int row = 0; row < 3; row++) {
        for(int column = 0; column < 3; column++) {
            if(keys[row][column] == scancode) {
                return pObjectContainer->handleBuildHotkey(column, row);
            }
        }
    }
    return false;
}

std::vector<GameInterface::BuildTab> GameInterface::getHDBuildTabs() const {
    // the kinds of builders in the order of the tech tree; one tab per kind the local player owns
    static constexpr int ORDER[] = { Structure_ConstructionYard, Structure_Barracks, Structure_WOR, Structure_LightFactory,
                                     Structure_HeavyFactory, Structure_HighTechFactory, Structure_StarPort };
    std::vector<BuildTab> tabs;
    for(int itemID : ORDER) {
        BuildTab tab{ itemID, {}, SDL_FRect{} };
        for(const StructureBase* pStructure : structureList) {
            if(pStructure->getOwner() == pLocalHouse && pStructure->getItemID() == itemID && pStructure->isABuilder()) {
                tab.builders.push_back(pStructure->getObjectID());
            }
        }
        if(!tab.builders.empty()) {
            tabs.push_back(std::move(tab));
        }
    }
    if(tabs.empty()) {
        return tabs;
    }
    const float sideX = static_cast<float>(sideBar.getLastPosition().x);
    // inside the brass edge of the side bar frame (QS: with 7 tabs the last one reached into the frame)
    constexpr float FRAME_INSET = 3.0f;
    const float rowX = sideX + static_cast<float>(HD_SIDE_MARGIN) + FRAME_INSET;
    const float rowW = static_cast<float>(sideBar.getSize().x - 2 * HD_SIDE_MARGIN) - 2.0f * FRAME_INSET;
    constexpr float GAP = 2.0f;
    const float count = static_cast<float>(tabs.size());
    const float tabW = std::floor(std::min(30.0f, (rowW - GAP * (count - 1.0f)) / count));
    for(size_t i = 0; i < tabs.size(); i++) {
        tabs[i].rect = SDL_FRect{ rowX + static_cast<float>(i) * (tabW + GAP), HD_TABS_Y, tabW, HD_TABS_H };
    }
    return tabs;
}

void GameInterface::drawHDBuildTabs() {
    HDUI* pUI = HDUI::get();
    const std::vector<BuildTab> tabs = getHDBuildTabs();
    const auto& selected = currentGame->getSelectedList();
    const Uint32 selectedID = (selected.size() == 1) ? *selected.begin() : 0;
    const float mx = static_cast<float>(drawnMouseX);
    const float my = static_cast<float>(drawnMouseY);
    const BuildTab* pHovered = nullptr;

    for(const BuildTab& tab : tabs) {
        const bool bActive = std::find(tab.builders.begin(), tab.builders.end(), selectedID) != tab.builders.end();
        const bool bHover = mx >= tab.rect.x && mx < tab.rect.x + tab.rect.w && my >= tab.rect.y && my < tab.rect.y + tab.rect.h;
        if(bHover) pHovered = &tab;
        if(!pUI->drawHud(bActive ? "tab_active" : "tab_inactive", tab.rect, SDL_Color{ 255, 255, 255, 255 }, 0.4f)) {
            SDL_Color glow = pUI->getGlowColor();
            glow.a = bActive ? 255 : (bHover ? 180 : 60);
            pUI->drawPart(bActive ? HDUI::SlotReady : (bHover ? HDUI::SlotHover : HDUI::SlotNormal), tab.rect, glow);
        }
        // picture of the building, a little inset
        const SDL_FRect pic = { tab.rect.x + 2.0f, tab.rect.y + 2.0f, tab.rect.w - 4.0f, tab.rect.h - 4.0f };
        SDL_Texture* pTexture = HDItemPictures::get(tab.itemID, pLocalHouse->getHouseID());
        if(pTexture == nullptr) pTexture = resolveItemPicture(tab.itemID);
        if(pTexture != nullptr) {
            const Uint8 shade = (bActive || bHover) ? 255 : 190;
            SDL_SetTextureColorMod(pTexture, shade, shade, shade);
            SDL_RenderTexture(renderer, pTexture, nullptr, &pic);
            SDL_SetTextureColorMod(pTexture, 255, 255, 255);
        }

        // production state of the builders of this kind: a thin progress line, a breathing green edge when something is ready to place
        float progress = -1.0f;
        bool bReady = false;
        for(Uint32 id : tab.builders) {
            const BuilderBase* pBuilder = dynamic_cast<const BuilderBase*>(currentGame->getObjectManager().getObject(id));
            if(pBuilder == nullptr || pBuilder->getCurrentProducedItem() == ItemID_Invalid) continue;
            if(pBuilder->isWaitingToPlace()) { bReady = true; continue; }
            for(const BuildItem& item : pBuilder->getBuildList()) {
                if(item.itemID == pBuilder->getCurrentProducedItem() && item.price > 0) {
                    progress = std::max(progress, (pBuilder->getProductionProgress() / FixPoint(item.price)).toFloat());
                }
            }
        }
        if(progress >= 0.0f) {
            const SDL_Color ok = pUI->getColor("sand_hi");
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, 170);
            const SDL_FRect track = { pic.x, pic.y + pic.h - 2.0f, pic.w, 2.0f };
            SDL_RenderFillRect(renderer, &track);
            SDL_SetRenderDrawColor(renderer, ok.r, ok.g, ok.b, 255);
            const SDL_FRect bar = { track.x, track.y, track.w * std::clamp(progress, 0.0f, 1.0f), track.h };
            SDL_RenderFillRect(renderer, &bar);
        }
        if(bReady) {
            const SDL_Color ok = pUI->getColor("ok");
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(renderer, ok.r, ok.g, ok.b, static_cast<Uint8>(120.0f + 135.0f * HDUI::pulse(1.2f)));
            SDL_RenderRect(renderer, &pic);
        }
    }

    if(pHovered != nullptr) {
        const SDL_FPoint screen = HDUI::getLogicalScreenSize();
        std::string text = resolveItemName(pHovered->itemID);
        if(pHovered->builders.size() > 1) text += " (" + std::to_string(pHovered->builders.size()) + ")";
        pUI->drawTooltip(text, static_cast<float>(sideBar.getLastPosition().x) - 6.0f, pHovered->rect.y + pHovered->rect.h / 2.0f, 1.0f, 0.5f, screen.x, screen.y);
    }
}

bool GameInterface::handleMouseLeft(Sint32 x, Sint32 y, bool pressed) {
    if(pressed && HDUI::get() != nullptr) {
        for(const BuildTab& tab : getHDBuildTabs()) {
            if(x >= tab.rect.x && x < tab.rect.x + tab.rect.w && y >= tab.rect.y && y < tab.rect.y + tab.rect.h) {
                // select a builder of this kind; if one is selected already, the next one (cycles through all of them)
                auto& selectedList = currentGame->getSelectedList();
                const Uint32 selectedID = (selectedList.size() == 1) ? *selectedList.begin() : 0;
                auto iter = std::find(tab.builders.begin(), tab.builders.end(), selectedID);
                const Uint32 nextID = (iter == tab.builders.end() || std::next(iter) == tab.builders.end()) ? tab.builders.front() : *std::next(iter);
                if(ObjectBase* pObject = currentGame->getObjectManager().getObject(nextID)) {
                    currentGame->unselectAll(selectedList);
                    selectedList.clear();
                    pObject->setSelected(true);
                    selectedList.insert(nextID);
                    currentGame->selectionChanged();
                    HDUI::get()->playSound(HDUI::UISound::Click);
                }
                return true;
            }
        }
    }
    return Window::handleMouseLeft(x, y, pressed);
}
