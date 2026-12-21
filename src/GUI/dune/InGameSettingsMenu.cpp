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

#include <GUI/dune/InGameSettingsMenu.h>

#include <globals.h>
#include <misc/draw_util.h>

#include <FileClasses/GFXManager.h>
#include <FileClasses/TextManager.h>
#include <FileClasses/music/MusicPlayer.h>
#include <Game.h>
#include <main.h>
#include <House.h>
#include <SoundPlayer.h>
#include <ScreenBorder.h>

#include <GUI/Spacer.h>
#include <HDUI.h>

namespace {
    constexpr int EFFECTS_HEIGHT = 62;     // the two rows for effect strength and light mood (HD look)
    constexpr int EFFECT_STRENGTH_STEP = 10;
    const char* const LIGHT_MOODS[] = { "auto", "noon", "morning", "evening", "haze" };
}


InGameSettingsMenu::InGameSettingsMenu() : Window(0,0,0,0) {
    int houseID = pLocalHouse->getHouseID();
    Uint32 color1 = SDL2RGB(getHouseRampColor(houseToPaletteIndex[houseID]+2));
    Uint32 color2 = SDL2RGB(getHouseRampColor(houseToPaletteIndex[houseID]+3));

    // set up window
    SDL_Texture *pBackground = pGFXManager->getUIGraphic(UI_OptionsMenu, houseID);
    setBackground(pBackground);

    // the HD look draws its own panel, so the dialog can grow by the rows for the HD effects
    bEffects = (HDUI::get() != nullptr);
    const int extra = bEffects ? EFFECTS_HEIGHT : 0;
    SDL_Rect dialogRect = calcAlignedDrawingRect(pBackground, HAlign::Center, VAlign::Center);
    dialogRect.y -= extra / 2;
    dialogRect.h += extra;
    setCurrentPosition(dialogRect);

    setWindowWidget(&windowWidget);

    // HD look: the classic picture has the title and the captions baked in
    setHDTitle(_("Game settings"));
    addHDCaption(_("Game speed"), SDL_FRect{ 9.0f, 33.0f, 170.0f, 18.0f });
    addHDCaption(_("Sound volume"), SDL_FRect{ 9.0f, 64.0f, 170.0f, 18.0f });
    addHDCaption(_("Scroll speed"), SDL_FRect{ 9.0f, 95.0f, 170.0f, 18.0f });
    for(HDPictureButton* pButton : { &gameSpeedMinus, &volumeMinus, &scrollSpeedMinus }) {
        pButton->setHDLabel("-");
    }
    for(HDPictureButton* pButton : { &gameSpeedPlus, &volumePlus, &scrollSpeedPlus }) {
        pButton->setHDLabel("+");
    }
    for(ProgressBar* pBar : { &gameSpeedBar, &volumeBar, &scrollSpeedBar }) {
        pBar->setHDBar(true);
    }

    // Game speed
    gameSpeedMinus.setTextures(pGFXManager->getUIGraphic(UI_Minus, houseID), pGFXManager->getUIGraphic(UI_Minus_Pressed, houseID));
    gameSpeedMinus.setOnClick(std::bind(&InGameSettingsMenu::onGameSpeedMinus, this));
    windowWidget.addWidget(&gameSpeedMinus, Point(5,52), gameSpeedMinus.getSize());

    gameSpeedBar.setColor(color1);
    windowWidget.addWidget(&gameSpeedBar, Point(23,56), Point(146,6));

    gameSpeedPlus.setTextures(pGFXManager->getUIGraphic(UI_Plus, houseID), pGFXManager->getUIGraphic(UI_Plus_Pressed, houseID));
    gameSpeedPlus.setOnClick(std::bind(&InGameSettingsMenu::onGameSpeedPlus, this));
    windowWidget.addWidget(&gameSpeedPlus, Point(172,52), gameSpeedPlus.getSize());

    // Volume
    volumeMinus.setTextures(pGFXManager->getUIGraphic(UI_Minus, houseID), pGFXManager->getUIGraphic(UI_Minus_Pressed, houseID));
    volumeMinus.setOnClick(std::bind(&InGameSettingsMenu::onVolumeMinus, this));
    windowWidget.addWidget(&volumeMinus, Point(5,83), volumeMinus.getSize());

    volumeBar.setColor(color1);
    windowWidget.addWidget(&volumeBar, Point(23,87), Point(146,6));

    volumePlus.setTextures(pGFXManager->getUIGraphic(UI_Plus, houseID), pGFXManager->getUIGraphic(UI_Plus_Pressed, houseID));
    volumePlus.setOnClick(std::bind(&InGameSettingsMenu::onVolumePlus, this));
    windowWidget.addWidget(&volumePlus, Point(172,83), volumePlus.getSize());


    // Scroll speed
    scrollSpeedMinus.setTextures(pGFXManager->getUIGraphic(UI_Minus, houseID), pGFXManager->getUIGraphic(UI_Minus_Pressed, houseID));
    scrollSpeedMinus.setOnClick(std::bind(&InGameSettingsMenu::onScrollSpeedMinus, this));
    windowWidget.addWidget(&scrollSpeedMinus, Point(5,114), scrollSpeedMinus.getSize());

    scrollSpeedBar.setColor(color1);
    windowWidget.addWidget(&scrollSpeedBar, Point(23,118), Point(146,6));

    scrollSpeedPlus.setTextures(pGFXManager->getUIGraphic(UI_Plus, houseID), pGFXManager->getUIGraphic(UI_Plus_Pressed, houseID));
    scrollSpeedPlus.setOnClick(std::bind(&InGameSettingsMenu::onScrollSpeedPlus, this));
    windowWidget.addWidget(&scrollSpeedPlus, Point(172,114), scrollSpeedPlus.getSize());

    if(bEffects) {
        // Effect strength: sand, hot air, glitter, storms, shock waves, embers and the light of explosions
        addHDCaption(_("Effects"), SDL_FRect{ 9.0f, 126.0f, 170.0f, 18.0f });
        effectStrengthMinus.setHDLabel("-");
        effectStrengthPlus.setHDLabel("+");
        effectStrengthBar.setHDBar(true);
        effectStrengthMinus.setTextures(pGFXManager->getUIGraphic(UI_Minus, houseID), pGFXManager->getUIGraphic(UI_Minus_Pressed, houseID));
        effectStrengthMinus.setOnClick(std::bind(&InGameSettingsMenu::onEffectStrengthMinus, this));
        windowWidget.addWidget(&effectStrengthMinus, Point(5,145), effectStrengthMinus.getSize());

        effectStrengthBar.setColor(color1);
        windowWidget.addWidget(&effectStrengthBar, Point(23,149), Point(146,6));

        effectStrengthPlus.setTextures(pGFXManager->getUIGraphic(UI_Plus, houseID), pGFXManager->getUIGraphic(UI_Plus_Pressed, houseID));
        effectStrengthPlus.setOnClick(std::bind(&InGameSettingsMenu::onEffectStrengthPlus, this));
        windowWidget.addWidget(&effectStrengthPlus, Point(172,145), effectStrengthPlus.getSize());

        // Light mood: one click shows the next one
        addHDCaption(_("Daylight"), SDL_FRect{ 9.0f, 162.0f, 80.0f, 18.0f });
        lightMoodButton.setTextColor(color2);
        lightMoodButton.setOnClick(std::bind(&InGameSettingsMenu::onLightMood, this));
        windowWidget.addWidget(&lightMoodButton, Point(90,164), Point(95,14));
    }

    // Credits SFX checkbox
    playCreditsSFXCheckbox.setText(_("Credits SFX"));
    playCreditsSFXCheckbox.setTextColor(color2);
    playCreditsSFXCheckbox.setChecked(settings.audio.playCreditsSFX);
    windowWidget.addWidget(&playCreditsSFXCheckbox, Point(5,127+extra), Point(180,22));

    // buttons
    okButton.setText(_("OK"));
    okButton.setTextColor(color2);
    okButton.setOnClick(std::bind(&InGameSettingsMenu::onOK, this));
    windowWidget.addWidget(&okButton, Point(12,152+extra), Point(79,13));

    cancelButton.setText(_("Cancel"));
    cancelButton.setTextColor(color2);
    cancelButton.setOnClick(std::bind(&InGameSettingsMenu::onCancel, this));
    windowWidget.addWidget(&cancelButton, Point(101,152+extra), Point(79,13));

    init();
}

InGameSettingsMenu::~InGameSettingsMenu() = default;

void InGameSettingsMenu::init() {
    newGamespeed = settings.gameOptions.gameSpeed;
    gameSpeedBar.setProgress(100.0 - ((newGamespeed-GAMESPEED_MIN)*100.0)/(GAMESPEED_MAX - GAMESPEED_MIN));

    previousVolume = volume = soundPlayer->getSfxVolume();
    volumeBar.setProgress((100.0*volume)/MIX_MAX_VOLUME);

    scrollSpeed = settings.general.scrollSpeed;
    scrollSpeedBar.setProgress(scrollSpeed);

    previousEffectStrength = effectStrength = settings.video.effectStrength;
    previousLightMood = lightMood = settings.video.lightMood;
    if(bEffects) {
        showEffects();
    }
}

bool InGameSettingsMenu::handleKeyPress(SDL_KeyboardEvent& key) {
    switch( key.key ) {
        case SDLK_RETURN:
            if(SDL_GetModState() & FULLSCREEN_KEY_MODS) {
                toogleFullscreen();
            }
            break;

        case SDLK_TAB:
            if(SDL_GetModState() & SDL_KMOD_ALT) {
                SDL_MinimizeWindow(window);
            }
            break;

        default:
            break;
    }

    return Window::handleKeyPress(key);
}

void InGameSettingsMenu::onCancel() {
    soundPlayer->setSfxVolume(previousVolume);
    musicPlayer->setMusicVolume(previousVolume);
    if(bEffects) {
        effectStrength = previousEffectStrength;
        lightMood = previousLightMood;
        showEffects();
    }

    Window* pParentWindow = dynamic_cast<Window*>(getParent());
    if(pParentWindow != nullptr) {
        pParentWindow->closeChildWindow();
    }
}

void InGameSettingsMenu::onOK() {
    settings.general.scrollSpeed = scrollSpeed;
    settings.audio.sfxVolume = soundPlayer->getSfxVolume();
    settings.audio.musicVolume = musicPlayer->getMusicVolume();
    settings.audio.playCreditsSFX = playCreditsSFXCheckbox.isChecked();
    settings.gameOptions.gameSpeed = newGamespeed;

    INIFile myINIFile(getConfigFilepath());
    myINIFile.setIntValue("General","Scroll Speed", settings.general.scrollSpeed);
    myINIFile.setIntValue("Audio","Music Volume", settings.audio.musicVolume);
    myINIFile.setIntValue("Audio","SFX Volume", settings.audio.sfxVolume);
    myINIFile.setBoolValue("Audio","Play Credits SFX", settings.audio.playCreditsSFX);
    myINIFile.setIntValue("Game Options","Game Speed", settings.gameOptions.gameSpeed);
    if(bEffects) {
        myINIFile.setIntValue("Video","Effect Strength", settings.video.effectStrength);
        myINIFile.setStringValue("Video","Light Mood", settings.video.lightMood);
    }
    myINIFile.saveChangesTo(getConfigFilepath());

    Window* pParentWindow = dynamic_cast<Window*>(getParent());
    if(pParentWindow != nullptr) {
        pParentWindow->closeChildWindow();
    }
}

void InGameSettingsMenu::onGameSpeedPlus() {
    if(newGamespeed > GAMESPEED_MIN)
        newGamespeed -= 1;

    gameSpeedBar.setProgress(100 - ((newGamespeed-GAMESPEED_MIN)*100)/(GAMESPEED_MAX - GAMESPEED_MIN));
}

void InGameSettingsMenu::onGameSpeedMinus() {
    if(newGamespeed < GAMESPEED_MAX)
        newGamespeed += 1;

    gameSpeedBar.setProgress(100 - ((newGamespeed-GAMESPEED_MIN)*100)/(GAMESPEED_MAX - GAMESPEED_MIN));
}

void InGameSettingsMenu::onVolumePlus() {
    if(volume <= MIX_MAX_VOLUME - 4) {
        volume += 4;
        volumeBar.setProgress((100*volume)/MIX_MAX_VOLUME);
        soundPlayer->setSfxVolume(volume);
        musicPlayer->setMusicVolume(volume);
    }
}

void InGameSettingsMenu::onVolumeMinus() {
    if(volume >= 4) {
        volume -= 4;
        volumeBar.setProgress((100*volume)/MIX_MAX_VOLUME);
        soundPlayer->setSfxVolume(volume);
        musicPlayer->setMusicVolume(volume);
    }
}

void InGameSettingsMenu::onScrollSpeedPlus() {
    scrollSpeed = std::min(scrollSpeed+4, 100);
    scrollSpeedBar.setProgress(scrollSpeed);
}

void InGameSettingsMenu::onScrollSpeedMinus() {
    scrollSpeed = std::max(scrollSpeed-4, 1);
    scrollSpeedBar.setProgress(scrollSpeed);
}

void InGameSettingsMenu::onEffectStrengthPlus() {
    effectStrength = std::min(effectStrength + EFFECT_STRENGTH_STEP, 150);
    showEffects();
}

void InGameSettingsMenu::onEffectStrengthMinus() {
    effectStrength = std::max(effectStrength - EFFECT_STRENGTH_STEP, 0);
    showEffects();
}

void InGameSettingsMenu::onLightMood() {
    constexpr int count = static_cast<int>(std::size(LIGHT_MOODS));
    int index = 0;
    for(int i = 0; i < count; i++) {
        if(lightMood == LIGHT_MOODS[i]) {
            index = i;
        }
    }
    lightMood = LIGHT_MOODS[(index + 1) % count];
    showEffects();
}

void InGameSettingsMenu::showEffects() {
    effectStrengthBar.setProgress((100.0 * effectStrength) / 150.0);
    const char* names[] = { "Each map", "Noon", "Morning", "Evening", "Haze" };
    std::string name = _(names[0]);
    for(size_t i = 0; i < std::size(LIGHT_MOODS); i++) {
        if(lightMood == LIGHT_MOODS[i]) {
            name = _(names[i]);
        }
    }
    lightMoodButton.setText(name);

    // the running game shows the choice at once (OK keeps it, Cancel goes back)
    settings.video.effectStrength = effectStrength;
    settings.video.lightMood = lightMood;
    if(currentGame != nullptr) {
        currentGame->applyLightMood();
    }
}
