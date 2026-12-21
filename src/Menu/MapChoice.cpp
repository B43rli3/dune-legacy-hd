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
#include <Menu/MapChoice.h>
#include <misc/MemoryLog.h>

#include <globals.h>

#include <FileClasses/FileManager.h>
#include <FileClasses/GFXManager.h>
#include <FileClasses/TextManager.h>
#include <FileClasses/INIFile.h>
#include <FileClasses/music/MusicPlayer.h>

#include <misc/string_util.h>
#include <misc/exceptions.h>
#include <misc/format.h>

#include <sand.h>
#include <HDUI.h>
#include <FileClasses/HDSprite.h>

#include <algorithm>

/// the HD campaign map (data/hd/ui/map, see map.ini); all coordinates in the virtual 640x400 screen
struct MapChoice::HDMap {
    sdl2::texture_ptr map;
    std::array<sdl2::texture_ptr, 28> region;   ///< neutral gray with alpha, tinted per house
    std::array<sdl2::texture_ptr, 28> rand;     ///< white border strip of each region
    std::array<SDL_FRect, 28> rect{};
    std::array<SDL_FPoint, 28> center{};
    SDL_FRect field{ 16.0f, 48.0f, 608.0f, 240.0f };
    sdl2::texture_ptr arrows;                   ///< optional: rows = arrow number (none, left-up, ..., left), columns = animation frames
    int arrowColumns = 4;
    int arrowRows = 9;
    SDL_FRect arrowCell{ 0.0f, 0.0f, 64.0f, 64.0f };   ///< x, y = tip of the arrow inside the cell; w, h = cell size (virtual)
    std::vector<Uint8> click;                   ///< region number per pixel of regions.png (0 = none)
    int clickW = 0;
    int clickH = 0;
};

namespace {
    constexpr SDL_Color FREMEN_ACCENT = { 25, 105, 255, 255 };
}

MapChoice::MapChoice(int newHouse, unsigned int lastMission, Uint32 oldAlreadyPlayedRegions) : MenuBase() {
    disableQuiting(true);
    hdOwner.fill(-1);
    selectedRegion = -1;
    selectionTime = 0;
    stateSwitchTime = 0;

    bFastBlending = false;
    curHouse2Blit = 0;
    curRegion2Blit = 0;
    curBlendBlitter = nullptr;
    lastScenario = (lastMission + 1)/3 + 1;
    alreadyPlayedRegions = oldAlreadyPlayedRegions;
    house = newHouse;

    // set up window
    SDL_Texture *pBackground = pGFXManager->getUIGraphic(UI_MapChoiceScreen, house);
    setBackground(pBackground);
    resize(getTextureSize(pBackground));

    centerAreaRect.x = getRendererWidth()/2 - 320;
    centerAreaRect.y = getRendererHeight()/2 - 200;
    centerAreaRect.w = 640;
    centerAreaRect.h = 400;

    msgticker.resize(640,30);

    // load all data from ini
    loadINI();

    int numSelectableRegions = 0;
    int numRegions = 0;
    for(int i = 0; i < 4; i++) {
        const int regionNum = group[lastScenario].attackRegion[i].regionNum;
        if(regionNum > 0) {
            numRegions++;
            if((alreadyPlayedRegions & (1 << regionNum)) == 0) {
                numSelectableRegions++;
            }
        }
    }

    if(numSelectableRegions < numRegions) {
        // we already were on this screen
        mapSurface = nullptr;
        mapTexture = nullptr;
        mapChoiceState = MAPCHOICESTATE_ARROWS;
        createMapSurfaceWithPieces(lastScenario+1);
    } else {

        if(lastScenario == 1) {
            // first time we're on the map choice screen

            // create black rectangle
            mapSurface = convertSurfaceToDisplayFormat(pGFXManager->getUIGraphicSurface(UI_MapChoicePlanet));
            SDL_Rect dest = { 16, 48, 608, 240 };
            SDL_FillSurfaceRect(mapSurface.get(), &dest, COLOR_BLACK);
            mapTexture = sdl2::texture_ptr{ MemoryLog::track(MemoryLog::Category::Other, SDL_CreateTexture(renderer, SCREEN_FORMAT, SDL_TEXTUREACCESS_STREAMING, mapSurface->w, mapSurface->h)) };
            SDL_SetTextureBlendMode(mapTexture.get(), SDL_BLENDMODE_BLEND);

            mapChoiceState = MAPCHOICESTATE_FADEINPLANET;

            msgticker.addMessage(_("@DUNE.ENG|283#Three Houses have come to Dune..."));
            msgticker.addMessage(_("@DUNE.ENG|284#...to take control of the land..."));
            msgticker.addMessage(_("@DUNE.ENG|285#...that has become divided."));
        } else {
            mapSurface = nullptr;
            mapTexture = nullptr;
            mapChoiceState = MAPCHOICESTATE_BLENDING;
            createMapSurfaceWithPieces(lastScenario);
        }
    }

    if(numSelectableRegions == 0) {
        // reset all selectable regions
        for(int i = 0; i < 4; i++) {
            const int regionNum = group[lastScenario].attackRegion[i].regionNum;
            if(regionNum > 0) {
                alreadyPlayedRegions &= ~(1 << regionNum);
            }
        }
    }
}

MapChoice::~MapChoice() = default;

int MapChoice::showMenu()
{
    musicPlayer->changeMusic(MUSIC_MAPCHOICE);

    return MenuBase::showMenu();
}

void MapChoice::draw() {
    if(getHDMap() != nullptr) {
        // HD look: the dark menu backdrop also fills the bars around the 640x400 screen
        HDUI::get()->drawMenuBackdrop(SDL_FRect{ 0.0f, 0.0f, static_cast<float>(getRendererWidth()), static_cast<float>(getRendererHeight()) }, true, "house_" + HDUI::getHudHouseName(house));
    }
    MenuBase::draw();
}

void MapChoice::drawSpecificStuff() {
    if(mapChoiceState != hdLastState) {
        hdLastState = mapChoiceState;
        hdStateStart = SDL_GetTicks();
    }
    HDMap* pHD = getHDMap();
    if(pHD != nullptr) {
        // HD look: backdrop instead of the golden pixel frame, title in the title font, framed map, ticker field
        HDUI* pUI = HDUI::get();
        const SDL_FRect screen = { static_cast<float>(centerAreaRect.x), static_cast<float>(centerAreaRect.y), static_cast<float>(centerAreaRect.w), static_cast<float>(centerAreaRect.h) };
        pUI->drawMenuBackdrop(SDL_FRect{ 0.0f, 0.0f, static_cast<float>(getRendererWidth()), static_cast<float>(getRendererHeight()) }, true, "house_" + HDUI::getHudHouseName(house));
        SDL_Color glow = pUI->getGlowColor(house);
        glow.a = 150;
        pUI->drawTitle(_("Select your next conquest"), 30.0f, SDL_FRect{ screen.x, screen.y + 4.0f, screen.w, 40.0f }, glow);
        const SDL_FRect frame = { screen.x + pHD->field.x - 7.0f, screen.y + pHD->field.y - 7.0f, pHD->field.w + 14.0f, pHD->field.h + 14.0f };
        pUI->drawPart(HDUI::Field, frame, glow);
        drawHDMap(*pHD);
        glow.a = 90;
        pUI->drawPart(HDUI::Field, SDL_FRect{ screen.x + 110.0f, screen.y + 322.0f, 420.0f, 40.0f }, glow);
    } else {
        SDL_UpdateTexture(mapTexture.get(), nullptr, mapSurface->pixels, mapSurface->pitch);
        sdl3::renderTexture(renderer, mapTexture.get(), nullptr, &centerAreaRect);
    }

    switch(mapChoiceState) {

        case MAPCHOICESTATE_FADEINPLANET: {
            if(curBlendBlitter == nullptr) {
                sdl2::surface_ptr pSurface = convertSurfaceToDisplayFormat(pGFXManager->getUIGraphicSurface(UI_MapChoicePlanet));
                SDL_Rect dest = { 0, 0, getWidth(pSurface.get()), getHeight(pSurface.get()) };
                curBlendBlitter = std::make_unique<BlendBlitter>(std::move(pSurface), mapSurface.get(), dest);
            }

            if(curBlendBlitter != nullptr) {
                const int numSteps = bFastBlending ? 8 : 1;

                for(int i = 0; i < numSteps; i++) {
                    if(curBlendBlitter->nextStep() == 0) {
                        curBlendBlitter.reset();

                        stateSwitchTime = SDL_GetTicks();
                        mapChoiceState = MAPCHOICESTATE_SHOWPLANET;
                        break;
                    }
                }
            }
        } break;

        case MAPCHOICESTATE_SHOWPLANET: {
            if(SDL_GetTicks() - stateSwitchTime > (bFastBlending ? 500U : 4000U)) {
                mapChoiceState = MAPCHOICESTATE_BLENDPLANET;
            }
        } break;

        case MAPCHOICESTATE_BLENDPLANET: {
            if(curBlendBlitter == nullptr) {
                sdl2::surface_ptr pSurface = convertSurfaceToDisplayFormat(pGFXManager->getUIGraphicSurface(UI_MapChoiceMapOnly));
                SDL_Rect dest = { 0, 0, getWidth(pSurface.get()), getHeight(pSurface.get()) };
                curBlendBlitter = std::make_unique< BlendBlitter>(std::move(pSurface), mapSurface.get(), dest);
            }

            if(curBlendBlitter != nullptr) {
                const int numSteps = bFastBlending ? 8 : 1;

                for(int i = 0; i < numSteps; i++) {
                    if(curBlendBlitter->nextStep() == 0) {
                        curBlendBlitter.reset();

                        stateSwitchTime = SDL_GetTicks();
                        mapChoiceState = MAPCHOICESTATE_SHOWMAPONLY;
                        break;
                    }
                }
            }
        } break;

        case MAPCHOICESTATE_SHOWMAPONLY: {
            if(SDL_GetTicks() - stateSwitchTime > (bFastBlending ? 500U : 4000U)) {
                mapChoiceState = MAPCHOICESTATE_BLENDMAP;
            }
        } break;

        case MAPCHOICESTATE_BLENDMAP: {
            if(curBlendBlitter == nullptr) {
                sdl2::surface_ptr pSurface = convertSurfaceToDisplayFormat(pGFXManager->getUIGraphicSurface(UI_MapChoiceMap));
                SDL_Rect dest = { 0, 0, getWidth(pSurface.get()), getHeight(pSurface.get()) };
                curBlendBlitter = std::make_unique<BlendBlitter>(std::move(pSurface), mapSurface.get(), dest);
            }

            if(curBlendBlitter != nullptr) {
                const int numSteps = bFastBlending ? 8 : 1;

                for(int i = 0; i < numSteps; i++) {
                    if(curBlendBlitter->nextStep() == 0) {
                        curBlendBlitter.reset();

                        createMapSurfaceWithPieces(lastScenario);
                        mapChoiceState = MAPCHOICESTATE_BLENDING;
                        break;
                    }
                }
            }
        } break;

        case MAPCHOICESTATE_BLENDING: {
            if(curBlendBlitter == nullptr) {
                while(  (curHouse2Blit < NUM_HOUSES) &&
                        (curRegion2Blit >= group[lastScenario].newRegion[(curHouse2Blit + house) % NUM_HOUSES].size())) {
                        curRegion2Blit = 0;
                        curHouse2Blit++;
                }

                if((curHouse2Blit < NUM_HOUSES)&&(curRegion2Blit < group[lastScenario].newRegion[(curHouse2Blit + house) % NUM_HOUSES].size())) {
                    // there is still some region to blend in
                    const int pieceNum = (group[lastScenario].newRegion[(curHouse2Blit + house) % NUM_HOUSES])[curRegion2Blit];
                    sdl2::surface_ptr pPieceSurface = convertSurfaceToDisplayFormat(pGFXManager->getMapChoicePieceSurface(pieceNum,(curHouse2Blit + house) % NUM_HOUSES));
                    SDL_Rect dest = calcDrawingRect(pPieceSurface.get(), piecePosition[pieceNum].x, piecePosition[pieceNum].y);
                    curBlendBlitter = std::make_unique<BlendBlitter>(std::move(pPieceSurface), mapSurface.get(), dest);
                    curRegion2Blit++;
                    hdFades.push_back(HDFade{ pieceNum, static_cast<int>((curHouse2Blit + house) % NUM_HOUSES), SDL_GetTicks() });

                    // have to show some text?
                    for(const TGroup::TText& ttext : group[lastScenario].text) {
                        if(ttext.region == pieceNum) {
                            msgticker.addMessage(ttext.message);
                        }
                    }

                } else {
                    msgticker.addMessage(_("@DUNE.ENG|286#Select next region"));
                    mapChoiceState = MAPCHOICESTATE_ARROWS;
                }
            }

            if(curBlendBlitter != nullptr) {
                const int numSteps = bFastBlending ? 8 : 1;

                for(int i = 0; i < numSteps; i++) {
                    if(curBlendBlitter->nextStep() == 0) {
                        curBlendBlitter.reset();
                        break;
                    }
                }
            }
        } break;

        case MAPCHOICESTATE_ARROWS:
        {
            // Draw arrows
            for(int i = 0; i < 4; i++) {
                const int regionNum = group[lastScenario].attackRegion[i].regionNum;
                if(regionNum == 0) {
                    continue;
                }

                if(alreadyPlayedRegions & (1 << regionNum)) {
                    continue;
                }

                if(pHD != nullptr && mapChoiceState == MAPCHOICESTATE_ARROWS) {
                    // HD: the regions that can be attacked breathe in the player's color
                    drawHDRegion(*pHD, regionNum, house, 0.15f + 0.25f * HDUI::pulse(1.4f), true);
                }
                drawArrow(i, pHD);
            }
        } break;

        case MAPCHOICESTATE_BLINKING:
        {
            if(pHD != nullptr) {
                // HD: the chosen region blinks brightly in the player's color
                if(((SDL_GetTicks() - selectionTime) % 900) < 450) {
                    drawHDRegion(*pHD, selectedRegion, house, 1.0f, true);
                }
            } else if(((SDL_GetTicks() - selectionTime) % 900) < 450) {
                SDL_Texture* pieceTexture = pGFXManager->getMapChoicePiece(selectedRegion,house);
                SDL_Rect dest = calcDrawingRect(pieceTexture, piecePosition[selectedRegion].x + centerAreaRect.x, piecePosition[selectedRegion].y + centerAreaRect.y);
                sdl3::renderTexture(renderer, pieceTexture, nullptr, &dest);
            }

            for(int i = 0; i < 4; i++) {
                if(group[lastScenario].attackRegion[i].regionNum != selectedRegion) {
                    continue;
                }

                drawArrow(i, pHD);
            }

            if((SDL_GetTicks() - selectionTime) > 2000) {
                quit();
            }
        } break;

    }

    msgticker.setHDText(pHD != nullptr);
    msgticker.draw(Point(centerAreaRect.x + 110, centerAreaRect.y + 320));
}

bool MapChoice::doInput(SDL_Event &event) {
    if((event.type == SDL_EVENT_MOUSE_BUTTON_UP) && (event.button.button == SDL_BUTTON_LEFT)) {
        if(mapChoiceState == MAPCHOICESTATE_ARROWS) {
            int x = event.button.x-centerAreaRect.x;
            int y = event.button.y-centerAreaRect.y;

            if((x > 0) && (x < centerAreaRect.w) && (y > 0) && (y < centerAreaRect.h)) {
                const int regionNum = getRegionAt(x, y, getHDMap());

                if((regionNum != 0) && ((alreadyPlayedRegions & (1 << regionNum)) == 0)) {
                    for(int i = 0; i < 4; i++) {
                        if(group[lastScenario].attackRegion[i].regionNum == regionNum) {
                            mapChoiceState = MAPCHOICESTATE_BLINKING;
                            selectedRegion = regionNum;
                            alreadyPlayedRegions |= (1 << selectedRegion);
                            selectionTime = SDL_GetTicks();
                            break;
                        }
                    }
                }
            }
        } else {
            bFastBlending = true;
        }
    }
    return MenuBase::doInput(event);
}

void MapChoice::createMapSurfaceWithPieces(unsigned int scenario) {
    // Load map surface
    mapSurface = convertSurfaceToDisplayFormat(pGFXManager->getUIGraphicSurface(UI_MapChoiceMap));
    mapTexture = sdl2::texture_ptr{ MemoryLog::track(MemoryLog::Category::Other, SDL_CreateTexture(renderer, SCREEN_FORMAT, SDL_TEXTUREACCESS_STREAMING, mapSurface->w, mapSurface->h)) };
    SDL_SetTextureBlendMode(mapTexture.get(), SDL_BLENDMODE_BLEND);

    hdOwner.fill(-1);
    hdFades.clear();

    if (group.size() < 2)
        return;

    for(unsigned int s = 1; s < scenario; s++) {
        auto g = group[s];
        for(unsigned int h = 0; h < g.newRegion.size(); h++) {
            for (int pieceNum : g.newRegion[h]) {
                if(pieceNum > 0 && pieceNum < 28) hdOwner[pieceNum] = static_cast<int>(h);
                SDL_Surface* pieceSurface = pGFXManager->getMapChoicePieceSurface(pieceNum, h);
                SDL_Rect dest = calcDrawingRect(pieceSurface, piecePosition[pieceNum].x, piecePosition[pieceNum].y);
                SDL_BlitSurface(pieceSurface,nullptr,mapSurface.get(),&dest);
            }
        }
    }
}

void MapChoice::loadINI() {
    const std::string filename = fmt::sprintf("REGION%c.INI", houseChar[house]);

    INIFile RegionINI(pFileManager->openFile(filename).get());

    piecePosition[0].x = 0;
    piecePosition[0].y = 0;

    // read [PIECES]
    for(int i=1; i < 28; i++) {
        std::string entry = RegionINI.getStringValue("PIECES",std::to_string(i));

        std::string strXPos;
        std::string strYPos;

        if(splitString(entry, strXPos, strYPos) == false) {
            THROW(std::runtime_error, "File '%s' contains invalid value for key '%d'", filename, i);
        }

        piecePosition[i].x = atol(strXPos.c_str());
        piecePosition[i].y = atol(strYPos.c_str());
        piecePosition[i].x += 8;
        piecePosition[i].y += 24;
        piecePosition[i].x *= 2;
        piecePosition[i].y *= 2;
    }

    for(int i=1; i<=8; i++) {
        std::string strSection = "GROUP" + std::to_string(i);

        // read new regions
        for(int h = 0; h < NUM_HOUSES; h++) {
            std::string key;
            switch(h) {
                case HOUSE_HARKONNEN:   key = "HAR"; break;
                case HOUSE_ATREIDES:    key = "ATR"; break;
                case HOUSE_ORDOS:       key = "ORD"; break;
                case HOUSE_FREMEN:      key = "FRE"; break;
                case HOUSE_SARDAUKAR:   key = "SAR"; break;
                case HOUSE_MERCENARY:   key = "MER"; break;
            }

            std::string strValue = RegionINI.getStringValue(strSection,key);
            if(strValue != "") {
                std::vector<std::string> strRegions = splitStringToStringVector(strValue);

                for(unsigned int r = 0; r < strRegions.size(); r++) {
                    group[i].newRegion[h].push_back(atol(strRegions[r].c_str()));
                }
            }
        }

        // read attackRegion (REG1, REG2, REG3)
        for(int a = 0; a < 4; a++) {
            std::string strKey = "REG" + std::to_string(a+1);

            std::string tmp = RegionINI.getStringValue(strSection,strKey);
            if(tmp == "") {
                group[i].attackRegion[a].regionNum = 0;
                group[i].attackRegion[a].arrowNum = 0;
                group[i].attackRegion[a].arrowPosition.x = 0;
                group[i].attackRegion[a].arrowPosition.y = 0;
            } else {
                std::vector<std::string> strAttackRegion = splitStringToStringVector(tmp);

                if(strAttackRegion.size() < 4) {
                    THROW(std::runtime_error, "File '%s' contains invalid value for key [%s]/%s; it has to consist of 4 numbers!", filename, strSection, strKey);
                }

                group[i].attackRegion[a].regionNum = atol(strAttackRegion[0].c_str());
                group[i].attackRegion[a].arrowNum = atol(strAttackRegion[1].c_str());
                group[i].attackRegion[a].arrowPosition.x = atol(strAttackRegion[2].c_str());
                group[i].attackRegion[a].arrowPosition.y = atol(strAttackRegion[3].c_str());
                group[i].attackRegion[a].arrowPosition.x *= 2;
                group[i].attackRegion[a].arrowPosition.y *= 2;
            }
        }

        // read text
        for(int j = 1; j < 28; j++) {
            std::string key = _("LanguageFileExtension") + "TXT" + std::to_string(j);

            if(!RegionINI.hasKey(strSection, key)) {
                // Workaround for bug in REGIONO.INI / GROUP1 / GERTXT 6: Add space after TXT
                key = _("LanguageFileExtension") + "TXT " + std::to_string(j);
            }

            std::string str = convertCP850ToUTF8(RegionINI.getStringValue(strSection,key));
            if(!str.empty()) {
                TGroup::TText tmp;
                tmp.message = str;
                tmp.region = j;
                group[i].text.push_back(tmp);
            } else {
                // try TXT? without leading language
                std::string key = std::string("TXT") + std::to_string(j);

                std::string str = convertCP850ToUTF8(RegionINI.getStringValue(strSection,key));
                if(!str.empty()) {
                    TGroup::TText tmp;
                    tmp.message = str;
                    tmp.region = j;
                    group[i].text.push_back(tmp);
                }
            }
        }
    }
}

MapChoice::HDMap* MapChoice::getHDMap() {
    if(HDUI::get() == nullptr) {
        return nullptr;
    }
    if(!bHDMapLoaded) {
        bHDMapLoaded = true;
        try {
            if(pFileManager->exists("hd/ui/map/map.ini") && pFileManager->exists("hd/ui/map/regions.png")) {
                auto hd = std::make_unique<HDMap>();
                INIFile ini(pFileManager->openFile("hd/ui/map/map.ini").get());
                hd->field = SDL_FRect{ static_cast<float>(ini.getIntValue("Map", "X", 16)), static_cast<float>(ini.getIntValue("Map", "Y", 48)),
                                       static_cast<float>(ini.getIntValue("Map", "W", 608)), static_cast<float>(ini.getIntValue("Map", "H", 240)) };
                hd->map = HDUI::loadImageTexture("hd/ui/map/map.png");
                for(int r = 1; r < 28; r++) {
                    const std::string section = "Region" + std::to_string(r);
                    hd->rect[r] = SDL_FRect{ static_cast<float>(ini.getIntValue(section, "X")), static_cast<float>(ini.getIntValue(section, "Y")),
                                             static_cast<float>(ini.getIntValue(section, "W")), static_cast<float>(ini.getIntValue(section, "H")) };
                    hd->center[r] = SDL_FPoint{ static_cast<float>(ini.getIntValue(section, "CenterX")), static_cast<float>(ini.getIntValue(section, "CenterY")) };
                    const std::string num = fmt::sprintf("%02d", r);
                    hd->region[r] = HDUI::loadImageTexture("hd/ui/map/region_" + num + ".png");
                    if(pFileManager->exists("hd/ui/map/rand_" + num + ".png")) {
                        hd->rand[r] = HDUI::loadImageTexture("hd/ui/map/rand_" + num + ".png");
                    }
                }

                // HD arrows (optional, otherwise the classic arrows are used)
                if(pFileManager->exists("hd/ui/map/arrows.png") && pFileManager->exists("hd/ui/map/arrows.ini")) {
                    INIFile arrowIni(pFileManager->openFile("hd/ui/map/arrows.ini").get());
                    hd->arrowColumns = std::max(1, arrowIni.getIntValue("Arrows", "Columns", 4));
                    hd->arrowRows = std::max(1, arrowIni.getIntValue("Arrows", "Rows", 9));
                    hd->arrowCell = SDL_FRect{ static_cast<float>(arrowIni.getIntValue("Arrows", "TipX", 32)), static_cast<float>(arrowIni.getIntValue("Arrows", "TipY", 32)),
                                               static_cast<float>(arrowIni.getIntValue("Arrows", "W", 64)), static_cast<float>(arrowIni.getIntValue("Arrows", "H", 64)) };
                    hd->arrows = HDUI::loadImageTexture("hd/ui/map/arrows.png");
                }

                // click map: gray value = region number
                sdl2::RWops_ptr rw = pFileManager->openFile("hd/ui/map/regions.png");
                ByteBuffer data(static_cast<size_t>(std::max<Sint64>(0, SDL_GetIOSize(rw.get()))));
                if(data.empty() || sdl3::readIO(rw.get(), data.data(), data.size(), 1) != 1) {
                    throw std::runtime_error("cannot read regions.png");
                }
                const HDImage img = HDSpriteUtil::decodePNG(data);
                hd->clickW = img.width;
                hd->clickH = img.height;
                hd->click.resize(static_cast<size_t>(img.width) * img.height);
                for(size_t i = 0; i < hd->click.size(); i++) {
                    hd->click[i] = img.pixels[i * 4];
                }
                pHDMap = std::move(hd);
            }
        } catch(std::exception& e) {
            SDL_Log("Warning: the HD campaign map could not be loaded: %s", e.what());
            pHDMap.reset();
        }
    }
    return pHDMap.get();
}

int MapChoice::getRegionAt(int x, int y, HDMap* pHD) {
    if(pHD != nullptr) {
        // HD regions have their own shapes: use the HD click map
        const float u = (static_cast<float>(x) - pHD->field.x) / pHD->field.w;
        const float v = (static_cast<float>(y) - pHD->field.y) / pHD->field.h;
        if(u < 0.0f || u >= 1.0f || v < 0.0f || v >= 1.0f || pHD->clickW <= 0) {
            return 0;
        }
        const int cx = std::min(pHD->clickW - 1, static_cast<int>(u * pHD->clickW));
        const int cy = std::min(pHD->clickH - 1, static_cast<int>(v * pHD->clickH));
        const int region = pHD->click[static_cast<size_t>(cy) * pHD->clickW + cx];
        return (region < 28) ? region : 0;
    }

    SDL_Surface* clickmap = pGFXManager->getUIGraphicSurface(UI_MapChoiceClickMap);
    sdl2::surface_lock lock{ clickmap };
    return static_cast<Uint8*>(clickmap->pixels)[y * clickmap->pitch + x];
}

void MapChoice::drawHDRegion(HDMap& hd, int region, int houseID, float alpha, bool bBright) {
    if(region <= 0 || region >= 28 || !hd.region[region]) {
        return;
    }
    HDUI* pUI = HDUI::get();
    const SDL_Color color = pUI->getGlowColor(houseID);
    const SDL_FRect dest = { centerAreaRect.x + hd.rect[region].x, centerAreaRect.y + hd.rect[region].y, hd.rect[region].w, hd.rect[region].h };
    const Uint8 a = static_cast<Uint8>(255.0f * std::clamp(alpha, 0.0f, 1.0f));

    SDL_Texture* pRegion = hd.region[region].get();
    SDL_SetTextureColorMod(pRegion, color.r, color.g, color.b);
    SDL_SetTextureAlphaMod(pRegion, a);
    SDL_SetTextureBlendMode(pRegion, SDL_BLENDMODE_BLEND);
    SDL_RenderTexture(renderer, pRegion, nullptr, &dest);

    if(SDL_Texture* pRand = hd.rand[region].get()) {
        // the border in the house color; Fremen regions get their blue accent
        const SDL_Color edge = (houseID == HOUSE_FREMEN) ? FREMEN_ACCENT : color;
        SDL_SetTextureColorMod(pRand, edge.r, edge.g, edge.b);
        SDL_SetTextureAlphaMod(pRand, a);
        SDL_SetTextureBlendMode(pRand, bBright ? SDL_BLENDMODE_ADD : SDL_BLENDMODE_BLEND);
        SDL_RenderTexture(renderer, pRand, nullptr, &dest);
    }
}

void MapChoice::drawHDMap(HDMap& hd) {
    const Uint64 now = SDL_GetTicks();
    const float stateTime = static_cast<float>(now - hdStateStart) / 1000.0f;
    const float blendTime = bFastBlending ? 0.3f : 1.8f;
    const SDL_FRect field = { centerAreaRect.x + hd.field.x, centerAreaRect.y + hd.field.y, hd.field.w, hd.field.h };

    // the planet (approach) and the map, cross-faded like the classic dissolve
    float planetAlpha = 0.0f;
    float mapAlpha = 1.0f;
    switch(mapChoiceState) {
        case MAPCHOICESTATE_FADEINPLANET:   planetAlpha = std::min(1.0f, stateTime / blendTime); mapAlpha = 0.0f; break;
        case MAPCHOICESTATE_SHOWPLANET:     planetAlpha = 1.0f; mapAlpha = 0.0f; break;
        case MAPCHOICESTATE_BLENDPLANET:    planetAlpha = 1.0f; mapAlpha = std::min(1.0f, stateTime / blendTime); break;
        default: break;
    }

    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderFillRect(renderer, &field);

    if(planetAlpha > 0.0f) {
        if(SDL_Texture* pPlanet = HDUI::get()->getMenuPlanet()) {
            // cut the middle of the planet picture to the shape of the field
            float tw = 0.0f, th = 0.0f;
            SDL_GetTextureSize(pPlanet, &tw, &th);
            const float srcH = std::min(th, tw * field.h / field.w);
            const SDL_FRect src = { 0.0f, (th - srcH) / 2.0f, tw, srcH };
            SDL_SetTextureAlphaMod(pPlanet, static_cast<Uint8>(255.0f * planetAlpha));
            SDL_SetTextureBlendMode(pPlanet, SDL_BLENDMODE_BLEND);
            SDL_RenderTexture(renderer, pPlanet, &src, &field);
            SDL_SetTextureAlphaMod(pPlanet, 255);
            SDL_SetTextureBlendMode(pPlanet, SDL_BLENDMODE_NONE);
        }
    }

    if(mapAlpha > 0.0f && hd.map) {
        SDL_SetTextureAlphaMod(hd.map.get(), static_cast<Uint8>(255.0f * mapAlpha));
        SDL_RenderTexture(renderer, hd.map.get(), nullptr, &field);
    }

    if(mapAlpha >= 1.0f) {
        for(int r = 1; r < 28; r++) {
            if(hdOwner[r] >= 0) {
                drawHDRegion(hd, r, hdOwner[r], 1.0f, false);
            }
        }
        // regions taken on this screen fade in one after another
        const float fadeTime = bFastBlending ? 150.0f : 700.0f;
        for(const HDFade& fade : hdFades) {
            drawHDRegion(hd, fade.region, fade.house, static_cast<float>(now - fade.start) / fadeTime, false);
        }
    }
}

void MapChoice::drawArrow(int attackRegionIndex, HDMap* pHD) {
    const auto& attackRegion = group[lastScenario].attackRegion[attackRegionIndex];
    const int arrowNum = std::max<int>(0, std::min<int>(8, attackRegion.arrowNum));
    SDL_Texture* arrow = pGFXManager->getUIGraphic(UI_MapChoiceArrow_None + arrowNum, house);
    const int arrowFrame = (SDL_GetTicks() / 128) % 4;
    SDL_Rect src = calcSpriteSourceRect(arrow, arrowFrame, 4);

    if(pHD != nullptr && pHD->arrows && attackRegion.regionNum > 0 && attackRegion.regionNum < 28 && arrowNum < pHD->arrowRows) {
        // HD arrow in the house color (Fremen: accent blue), its tip on the region's center
        float tw = 0.0f, th = 0.0f;
        SDL_GetTextureSize(pHD->arrows.get(), &tw, &th);
        const float cw = tw / static_cast<float>(pHD->arrowColumns);
        const float ch = th / static_cast<float>(pHD->arrowRows);
        const int frame = static_cast<int>((SDL_GetTicks() / 128) % static_cast<Uint64>(pHD->arrowColumns));
        const SDL_FRect srcCell = { cw * frame, ch * arrowNum, cw, ch };
        const SDL_FPoint tip = pHD->center[attackRegion.regionNum];
        const SDL_FRect dest = { centerAreaRect.x + tip.x - pHD->arrowCell.x, centerAreaRect.y + tip.y - pHD->arrowCell.y, pHD->arrowCell.w, pHD->arrowCell.h };
        const SDL_Color color = (house == HOUSE_FREMEN) ? FREMEN_ACCENT : HDUI::get()->getGlowColor(house);
        SDL_SetTextureColorMod(pHD->arrows.get(), color.r, color.g, color.b);
        SDL_RenderTexture(renderer, pHD->arrows.get(), &srcCell, &dest);
        return;
    }

    if(pHD != nullptr && attackRegion.regionNum > 0 && attackRegion.regionNum < 28) {
        // HD regions have other shapes: the tip of the arrow points at the region's center from map.ini
        const SDL_Rect frame = calcSpriteDrawingRect(arrow, 0, 0, 4, 1);
        const float fw = static_cast<float>(frame.w);
        const float fh = static_cast<float>(frame.h);
        // tip of the arrow inside its frame: none, left-up, up, right-up, right, right-down, down, left-down, left
        static constexpr float TIP_X[9] = { 0.5f, 0.0f, 0.5f, 1.0f, 1.0f, 1.0f, 0.5f, 0.0f, 0.0f };
        static constexpr float TIP_Y[9] = { 0.5f, 0.0f, 0.0f, 0.0f, 0.5f, 1.0f, 1.0f, 1.0f, 0.5f };
        const SDL_FPoint tip = pHD->center[attackRegion.regionNum];
        const SDL_FRect dest = { centerAreaRect.x + tip.x - TIP_X[arrowNum] * fw, centerAreaRect.y + tip.y - TIP_Y[arrowNum] * fh, fw, fh };
        const SDL_FRect srcF = { static_cast<float>(src.x), static_cast<float>(src.y), static_cast<float>(src.w), static_cast<float>(src.h) };
        SDL_RenderTexture(renderer, arrow, &srcF, &dest);
        return;
    }

    SDL_Rect dest = calcSpriteDrawingRect(arrow, attackRegion.arrowPosition.x + centerAreaRect.x, attackRegion.arrowPosition.y + centerAreaRect.y, 4, 1);
    sdl3::renderTexture(renderer, arrow, &src, &dest);
}
