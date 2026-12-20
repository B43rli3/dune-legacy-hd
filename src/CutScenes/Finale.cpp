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

#include <globals.h>

#include <CutScenes/Finale.h>
#include <CutScenes/WSAVideoEvent.h>
#include <CutScenes/HoldPictureVideoEvent.h>
#include <CutScenes/FadeOutVideoEvent.h>
#include <CutScenes/FadeInVideoEvent.h>
#include <CutScenes/CrossBlendVideoEvent.h>
#include <CutScenes/TextEvent.h>
#include <CutScenes/CutSceneSoundTrigger.h>
#include <CutScenes/CutSceneMusicTrigger.h>

#include <FileClasses/FileManager.h>
#include <FileClasses/TextManager.h>
#include <FileClasses/Pakfile.h>
#include <FileClasses/Wsafile.h>
#include <FileClasses/Cpsfile.h>
#include <FileClasses/Vocfile.h>
#include <FileClasses/IndexedTextFile.h>

#include <misc/draw_util.h>
#include <misc/sound_util.h>
#include <misc/string_util.h>
#include <sand.h>
#include <CutScenes/HDCutscene.h>

#include <string>

Finale::Finale(int house) {

    switch(house) {
        case HOUSE_HARKONNEN: {
            pPalace1 = create_wsafile("HFINALA.WSA");
            pPalace2 = create_wsafile("HFINALB.WSA", "HFINALC.WSA");
        } break;

        case HOUSE_ATREIDES: {
            pPalace1 = create_wsafile("AFINALA.WSA");
            pPalace2 = create_wsafile("AFINALB.WSA");
        } break;

        case HOUSE_ORDOS: {
            pPalace1 = create_wsafile("OFINALA.WSA", "OFINALB.WSA", "OFINALC.WSA");
            pPalace2 = create_wsafile("OFINALD.WSA");
        } break;

        default: {
            // Nothing
        } break;
    }

    if(house == HOUSE_HARKONNEN || house == HOUSE_ATREIDES || house == HOUSE_ORDOS) {
        pImperator = create_wsafile("EFINALA.WSA");
        pImperatorShocked = create_wsafile("EFINALB.WSA");
    }

    auto pPlanetDuneNormalSurface = LoadCPS_RW(pFileManager->openFile("BIGPLAN.CPS").get());
    if(pPlanetDuneNormalSurface == nullptr) {
        THROW(std::runtime_error, "Finale::Finale(): Cannot open BIGPLAN.CPS!");
    }

    auto pPlanetDuneInHouseColorSurface = LoadCPS_RW(pFileManager->openFile("MAPPLAN.CPS").get());
    if(pPlanetDuneInHouseColorSurface == nullptr) {
        THROW(std::runtime_error, "Finale::Finale(): Cannot open MAPPLAN.CPS!");
    }
    pPlanetDuneInHouseColorSurface = mapSurfaceColorRange(pPlanetDuneInHouseColorSurface.get(), houseToPaletteIndex[HOUSE_HARKONNEN], houseToPaletteIndex[house]);

    if(house == HOUSE_HARKONNEN || house == HOUSE_ATREIDES || house == HOUSE_ORDOS) {
        lizard = getChunkFromFile("LIZARD1.VOC");
        glass = getChunkFromFile("GLASS6.VOC");
        click = getChunkFromFile("CLICK.VOC");
        blaster = getChunkFromFile("BLASTER.VOC");
        blowup = getChunkFromFile("BLOWUP1.VOC");
    }

    const auto pIntroText = std::make_unique<IndexedTextFile>(pFileManager->openFile("INTRO." + _("LanguageFileExtension")).get());

    const Uint32 color = SDL2RGB(getHouseRampColor(houseToPaletteIndex[house]+1));
    const Uint32 sardaukarColor = SDL2RGB(palette[PALCOLOR_SARDAUKAR+1]);

    switch(house) {
        case HOUSE_HARKONNEN: {
            startNewScene();

            addVideoEvent(std::make_unique<FadeInVideoEvent>(pPalace1.get(), 0, 20));
            addVideoEvent(std::make_unique<HoldPictureVideoEvent>(pPalace1.get(), 0, 25));
            addVideoEvent(std::make_unique<WSAVideoEvent>(pPalace1.get()));
            addVideoEvent(std::make_unique<HoldPictureVideoEvent>(pPalace1.get(), 0, 52));
            addVideoEvent(std::make_unique<WSAVideoEvent>(pPalace1.get()));
            addVideoEvent(std::make_unique<HoldPictureVideoEvent>(pPalace1.get(), 0, 23));
            addTextEvent(std::make_unique<TextEvent>(pIntroText->getString(FinaleText_You_are_indeed_not_entirely),color,22,47,false,true,false));
            addTextEvent(std::make_unique<TextEvent>(pIntroText->getString(FinaleText_You_have_lied_to_us),color,70,60,true,true,false));
            addTrigger(std::make_unique<CutSceneMusicTrigger>(0,MUSIC_FINALE_H));

            startNewScene();

            addVideoEvent(std::make_unique<WSAVideoEvent>(pImperator.get()));
            addVideoEvent(std::make_unique<HoldPictureVideoEvent>(pImperator.get(), pImperator->getNumFrames()-1, 3));
            addTextEvent(std::make_unique<TextEvent>(pIntroText->getString(FinaleText_What_lies_What_are),sardaukarColor,2,100,false,true,false));

            startNewScene();

            addVideoEvent(std::make_unique<HoldPictureVideoEvent>(pPalace1.get(), 0, 50));
            addTextEvent(std::make_unique<TextEvent>(pIntroText->getString(FinaleText_Your_lies_of_loyalty),color,0,50,true,true,false));

            startNewScene();

            addVideoEvent(std::make_unique<HoldPictureVideoEvent>(pImperatorShocked.get(), 0, 45));
            addVideoEvent(std::make_unique<HoldPictureVideoEvent>(pImperatorShocked.get(), 1, 15));
            addTextEvent(std::make_unique<TextEvent>(pIntroText->getString(FinaleText_A_crime_for_which_you),color,2,38,true,false,false));
            addTextEvent(std::make_unique<TextEvent>(pIntroText->getString(FinaleText_with_your_life),color,42,100,false,false,false));

            startNewScene();

            addVideoEvent(std::make_unique<HoldPictureVideoEvent>(pPalace2.get(), 0, 5));
            addVideoEvent(std::make_unique<WSAVideoEvent>(pPalace2.get()));
            addVideoEvent(std::make_unique<HoldPictureVideoEvent>(pPalace2.get(), pPalace2->getNumFrames()-1, 15));
            addVideoEvent(std::make_unique<FadeOutVideoEvent>(pPalace2.get(), pPalace2->getNumFrames()-1, 20));
            addTextEvent(std::make_unique<TextEvent>(pIntroText->getString(FinaleText_NO_NO_NOOO),sardaukarColor,10,30,false,true,false));
            addTrigger(std::make_unique<CutSceneSoundTrigger>(10,click.get()));
            addTrigger(std::make_unique<CutSceneSoundTrigger>(15,blaster.get()));
            addTrigger(std::make_unique<CutSceneSoundTrigger>(17,blowup.get()));
            addTrigger(std::make_unique<CutSceneSoundTrigger>(38,click.get()));
            addTrigger(std::make_unique<CutSceneSoundTrigger>(43,blaster.get()));
            addTrigger(std::make_unique<CutSceneSoundTrigger>(45,blowup.get()));
            addTrigger(std::make_unique<CutSceneSoundTrigger>(67,glass.get()));

        } break;

        case HOUSE_ATREIDES: {
            startNewScene();

            addVideoEvent(std::make_unique<FadeInVideoEvent>(pPalace1.get(), 0, 20));
            addVideoEvent(std::make_unique<HoldPictureVideoEvent>(pPalace1.get(), 0, 50));
            addTextEvent(std::make_unique<TextEvent>(pIntroText->getString(FinaleText_Greetings_Emperor),color,15,48,false,true,false));
            addTrigger(std::make_unique<CutSceneMusicTrigger>(0,MUSIC_FINALE_A));

            startNewScene();

            addVideoEvent(std::make_unique<WSAVideoEvent>(pImperator.get()));
            addVideoEvent(std::make_unique<HoldPictureVideoEvent>(pImperator.get(), pImperator->getNumFrames()-1, 3));
            addTextEvent(std::make_unique<TextEvent>(pIntroText->getString(FinaleText_What_is_the_meaning),sardaukarColor,2,100,false,false,false));

            startNewScene();

            addVideoEvent(std::make_unique<WSAVideoEvent>(pPalace1.get()));
            addVideoEvent(std::make_unique<HoldPictureVideoEvent>(pPalace1.get(), pPalace1->getNumFrames()-1, 25));
            addTextEvent(std::make_unique<TextEvent>(pIntroText->getString(FinaleText_You_are_formally_charged),color,0,105,true,false,false));

            startNewScene();

            addVideoEvent(std::make_unique<HoldPictureVideoEvent>(pImperatorShocked.get(), 0, 34));
            addVideoEvent(std::make_unique<HoldPictureVideoEvent>(pImperatorShocked.get(), 1, 20));
            addTextEvent(std::make_unique<TextEvent>(pIntroText->getString(FinaleText_The_House_shall_determine),color,2,40,false,false,false));

            startNewScene();

            addVideoEvent(std::make_unique<HoldPictureVideoEvent>(pPalace2.get(), 0, 15));
            addVideoEvent(std::make_unique<WSAVideoEvent>(pPalace2.get()));
            addVideoEvent(std::make_unique<HoldPictureVideoEvent>(pPalace2.get(), pPalace2->getNumFrames()-1, 30));
            addVideoEvent(std::make_unique<FadeOutVideoEvent>(pPalace2.get(), pPalace2->getNumFrames()-1, 20));
            addTextEvent(std::make_unique<TextEvent>(pIntroText->getString(FinaleText_Until_then_you_shall_no),color,2,48,false,true,false));

        } break;

        case HOUSE_ORDOS: {
            startNewScene();

            addVideoEvent(std::make_unique<FadeInVideoEvent>(pPalace1.get(), 0, 20));
            addVideoEvent(std::make_unique<HoldPictureVideoEvent>(pPalace1.get(), 0, 50));
            addTextEvent(std::make_unique<TextEvent>(pIntroText->getString(FinaleText_You_are_aware_Emperor),color,22,46,false,true,false));
            addTrigger(std::make_unique<CutSceneMusicTrigger>(0,MUSIC_FINALE_O));

            startNewScene();

            addVideoEvent(std::make_unique<WSAVideoEvent>(pImperator.get()));
            addVideoEvent(std::make_unique<HoldPictureVideoEvent>(pImperator.get(), pImperator->getNumFrames()-1, 3));
            addTextEvent(std::make_unique<TextEvent>(pIntroText->getString(FinaleText_What_games_What_are_you),sardaukarColor,2,100,false,true,false));

            startNewScene();

            addVideoEvent(std::make_unique<HoldPictureVideoEvent>(pPalace1.get(), 0, 40));
            addVideoEvent(std::make_unique<WSAVideoEvent>(pPalace1.get()));
            addVideoEvent(std::make_unique<HoldPictureVideoEvent>(pPalace1.get(), pPalace1->getNumFrames()-1, 65));
            addTextEvent(std::make_unique<TextEvent>(pIntroText->getString(FinaleText_I_am_referring_to_your_game),color,2,35,false,true,false));
            addTextEvent(std::make_unique<TextEvent>(pIntroText->getString(FinaleText_We_were_your_pawns_and_Dune),color,40,45,true,true,false));
            addTextEvent(std::make_unique<TextEvent>(pIntroText->getString(FinaleText_We_have_decided_to_take),color,88,105,true,false,false));
            addTrigger(std::make_unique<CutSceneSoundTrigger>(42,lizard.get()));
            addTrigger(std::make_unique<CutSceneSoundTrigger>(62,lizard.get()));

            startNewScene();

            addVideoEvent(std::make_unique<HoldPictureVideoEvent>(pImperatorShocked.get(), 0, 29));
            addVideoEvent(std::make_unique<HoldPictureVideoEvent>(pImperatorShocked.get(), 1, 20));
            addTextEvent(std::make_unique<TextEvent>(pIntroText->getString(FinaleText_You_are_to_be_our_pawn),color,2,47,false,true,false));

            startNewScene();

            addVideoEvent(std::make_unique<WSAVideoEvent>(pPalace2.get()));
            addVideoEvent(std::make_unique<HoldPictureVideoEvent>(pPalace2.get(), pPalace2->getNumFrames()-1, 15));
            addVideoEvent(std::make_unique<FadeOutVideoEvent>(pPalace2.get(), pPalace2->getNumFrames()-1, 20));

        } break;

        default: {
            // Nothing
        } break;
    }

    // HD: the planet (bigplan) and the planet in the color of the winner (mapplan_<house>, else mapplan)
    const HDCutsceneRef hdPlanet = HDCutscene::still("bigplan");
    HDCutsceneRef hdPlanetHouse = HDCutscene::still("mapplan_" + strToLower(getHouseNameByNumber(static_cast<HOUSETYPE>(house))));
    if(!HDCutscene::has(hdPlanetHouse)) {
        hdPlanetHouse = HDCutscene::still("mapplan");
    }

    auto withHD = [](auto pEvent, const HDCutsceneRef& hd, const HDCutsceneRef& hdEnd = HDCutsceneRef()) {
        pEvent->setHD(hd, hdEnd);
        return pEvent;
    };

    addVideoEvent(withHD(std::make_unique<FadeInVideoEvent>(pPlanetDuneNormalSurface.get(), 20), hdPlanet));
    addVideoEvent(withHD(std::make_unique<HoldPictureVideoEvent>(pPlanetDuneNormalSurface.get(), 10), hdPlanet));
    addVideoEvent(withHD(std::make_unique<CrossBlendVideoEvent>(pPlanetDuneNormalSurface.get(), pPlanetDuneInHouseColorSurface.get()), hdPlanet, hdPlanetHouse));
    addVideoEvent(withHD(std::make_unique<HoldPictureVideoEvent>(pPlanetDuneInHouseColorSurface.get(), 50), hdPlanetHouse));
    addVideoEvent(withHD(std::make_unique<FadeOutVideoEvent>(pPlanetDuneInHouseColorSurface.get(), 20), hdPlanetHouse));
    addVideoEvent(std::make_unique<HoldPictureVideoEvent>(nullptr, 10));
}

Finale::~Finale() = default;

