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

#include <Menu/MentatMenu.h>

#include <globals.h>

#include <FileClasses/GFXManager.h>
#include <FileClasses/FileManager.h>
#include <FileClasses/INIFile.h>
#include <HDUI.h>

#include <mmath.h>

#include <algorithm>
#include <cmath>
#include <regex>

/// the HD mentat of a house; rectangles in the virtual 640x400 screen
struct MentatMenu::HDMentat {
    sdl2::texture_ptr background;
    sdl2::texture_ptr eyes;         ///< 5 frames side by side: normal, left, right, down, closed
    sdl2::texture_ptr mouth;        ///< 5 frames side by side: closed, open 1-4
    SDL_FRect eyesRect{};
    SDL_FRect mouthRect{};
};

MentatMenu::MentatMenu(int newHouse)
 : MenuBase(), currentMentatTextIndex(-1), nextMentatTextSwitch(0)
{
    nextSpecialAnimation = SDL_GetTicks() + getRandomInt(8000, 20000);

    Animation* anim;

    disableQuiting(true);
    house = newHouse;
    HDUI::animationHouse = house;   // HD briefing pictures in the variant of this house, if there is one

    // set up window
    SDL_Texture *pBackground;
    if(house == HOUSE_INVALID) {
        pBackground = pGFXManager->getUIGraphic(UI_MentatBackgroundBene);
    } else {
        pBackground = pGFXManager->getUIGraphic(UI_MentatBackground,house);
    }

    setBackground(pBackground);

    setCurrentPosition(calcAlignedDrawingRect(pBackground, HAlign::Center, VAlign::Center));

    setWindowWidget(&windowWidget);

    switch(house) {
        case HOUSE_HARKONNEN: {
            anim = pGFXManager->getAnimation(Anim_HarkonnenEyes);
            eyesAnim.setAnimation(anim);
            windowWidget.addWidget(&eyesAnim,Point(64,176),eyesAnim.getMinimumSize());

            anim = pGFXManager->getAnimation(Anim_HarkonnenMouth);
            mouthAnim.setAnimation(anim);
            windowWidget.addWidget(&mouthAnim,Point(64,208),mouthAnim.getMinimumSize());

            anim = pGFXManager->getAnimation(Anim_HarkonnenShoulder);
            shoulderAnim.setAnimation(anim);
            // don't add shoulderAnim, draw it in DrawSpecificStuff
        } break;

        case HOUSE_ATREIDES: {
            anim = pGFXManager->getAnimation(Anim_AtreidesEyes);
            eyesAnim.setAnimation(anim);
            windowWidget.addWidget(&eyesAnim,Point(80,160),eyesAnim.getMinimumSize());

            anim = pGFXManager->getAnimation(Anim_AtreidesMouth);
            mouthAnim.setAnimation(anim);
            windowWidget.addWidget(&mouthAnim,Point(80,192),mouthAnim.getMinimumSize());

            anim = pGFXManager->getAnimation(Anim_AtreidesBook);
            specialAnim.setAnimation(anim);
            windowWidget.addWidget(&specialAnim,Point(145,305),specialAnim.getMinimumSize());

            anim = pGFXManager->getAnimation(Anim_AtreidesShoulder);
            shoulderAnim.setAnimation(anim);
            // don't add shoulderAnim, draw it in DrawSpecificStuff
        } break;

        case HOUSE_ORDOS: {
            anim = pGFXManager->getAnimation(Anim_OrdosEyes);
            eyesAnim.setAnimation(anim);
            windowWidget.addWidget(&eyesAnim,Point(32,160),eyesAnim.getMinimumSize());

            anim = pGFXManager->getAnimation(Anim_OrdosMouth);
            mouthAnim.setAnimation(anim);
            windowWidget.addWidget(&mouthAnim,Point(32,192),mouthAnim.getMinimumSize());

            anim = pGFXManager->getAnimation(Anim_OrdosRing);
            specialAnim.setAnimation(anim);
            specialAnim.getAnimation()->setCurrentFrameNumber(specialAnim.getAnimation()->getNumberOfFrames()-1);
            windowWidget.addWidget(&specialAnim,Point(178,289),specialAnim.getMinimumSize());

            anim = pGFXManager->getAnimation(Anim_OrdosShoulder);
            shoulderAnim.setAnimation(anim);
            // don't add shoulderAnim, draw it in DrawSpecificStuff
        } break;

        case HOUSE_FREMEN: {
            anim = pGFXManager->getAnimation(Anim_FremenEyes);
            eyesAnim.setAnimation(anim);
            windowWidget.addWidget(&eyesAnim,Point(80,160),eyesAnim.getMinimumSize());

            anim = pGFXManager->getAnimation(Anim_FremenMouth);
            mouthAnim.setAnimation(anim);
            windowWidget.addWidget(&mouthAnim,Point(80,192),mouthAnim.getMinimumSize());

            anim = pGFXManager->getAnimation(Anim_FremenBook);
            specialAnim.setAnimation(anim);
            windowWidget.addWidget(&specialAnim,Point(145,305),specialAnim.getMinimumSize());

            anim = pGFXManager->getAnimation(Anim_FremenShoulder);
            shoulderAnim.setAnimation(anim);
            // don't add shoulderAnim, draw it in DrawSpecificStuff
        } break;

        case HOUSE_SARDAUKAR: {
            anim = pGFXManager->getAnimation(Anim_SardaukarEyes);
            eyesAnim.setAnimation(anim);
            windowWidget.addWidget(&eyesAnim,Point(64,176),eyesAnim.getMinimumSize());

            anim = pGFXManager->getAnimation(Anim_SardaukarMouth);
            mouthAnim.setAnimation(anim);
            windowWidget.addWidget(&mouthAnim,Point(64,208),mouthAnim.getMinimumSize());

            anim = pGFXManager->getAnimation(Anim_SardaukarShoulder);
            shoulderAnim.setAnimation(anim);
            // don't add shoulderAnim, draw it in DrawSpecificStuff
        } break;

        case HOUSE_MERCENARY: {
            anim = pGFXManager->getAnimation(Anim_MercenaryEyes);
            eyesAnim.setAnimation(anim);
            windowWidget.addWidget(&eyesAnim,Point(32,160),eyesAnim.getMinimumSize());

            anim = pGFXManager->getAnimation(Anim_MercenaryMouth);
            mouthAnim.setAnimation(anim);
            windowWidget.addWidget(&mouthAnim,Point(32,192),mouthAnim.getMinimumSize());

            anim = pGFXManager->getAnimation(Anim_MercenaryRing);
            specialAnim.setAnimation(anim);
            specialAnim.getAnimation()->setCurrentFrameNumber(specialAnim.getAnimation()->getNumberOfFrames()-1);
            windowWidget.addWidget(&specialAnim,Point(178,289),specialAnim.getMinimumSize());

            anim = pGFXManager->getAnimation(Anim_MercenaryShoulder);
            shoulderAnim.setAnimation(anim);
            // don't add shoulderAnim, draw it in DrawSpecificStuff
        } break;

        default: {
            // bene gese
            anim = pGFXManager->getAnimation(Anim_BeneEyes);
            eyesAnim.setAnimation(anim);
            windowWidget.addWidget(&eyesAnim,Point(128,160),eyesAnim.getMinimumSize());

            anim = pGFXManager->getAnimation(Anim_BeneMouth);
            mouthAnim.setAnimation(anim);
            windowWidget.addWidget(&mouthAnim,Point(112,192),mouthAnim.getMinimumSize());
        } break;
    }

    textLabel.setTextColor(COLOR_WHITE, COLOR_TRANSPARENT);
    textLabel.setAlignment((Alignment_Enum) (Alignment_Left | Alignment_Top));
    textLabel.setVisible(false);
}

MentatMenu::~MentatMenu() {
    if(HDUI::animationHouse == house) {
        HDUI::animationHouse = -1;
    }
}

MentatMenu::HDMentat* MentatMenu::getHDMentat() {
    if(HDUI::get() == nullptr) {
        return nullptr;
    }
    if(!bHDMentatLoaded) {
        bHDMentatLoaded = true;
        static const char* DIRS[] = { "harkonnen", "atreides", "ordos", "fremen", "sardaukar", "mercenary" };
        const std::string dir = std::string("hd/ui/mentat/") + ((house >= 0 && house < NUM_HOUSES) ? DIRS[house] : "bene") + "/";
        try {
            if(pFileManager->exists(dir + "background.png")) {
                auto hd = std::make_unique<HDMentat>();
                hd->background = HDUI::loadImageTexture(dir + "background.png");
                if(pFileManager->exists(dir + "mentat.ini")) {
                    INIFile ini(pFileManager->openFile(dir + "mentat.ini").get());
                    const auto readRect = [&ini](const std::string& section) {
                        return SDL_FRect{ static_cast<float>(ini.getIntValue(section, "X")), static_cast<float>(ini.getIntValue(section, "Y")),
                                          static_cast<float>(ini.getIntValue(section, "W")), static_cast<float>(ini.getIntValue(section, "H")) };
                    };
                    hd->eyesRect = readRect("Eyes");
                    hd->mouthRect = readRect("Mouth");
                    if(pFileManager->exists(dir + "eyes.png")) hd->eyes = HDUI::loadImageTexture(dir + "eyes.png");
                    if(pFileManager->exists(dir + "mouth.png")) hd->mouth = HDUI::loadImageTexture(dir + "mouth.png");
                }
                pHDMentat = std::move(hd);
            }
        } catch(std::exception& e) {
            SDL_Log("Warning: the HD mentat in %s could not be loaded: %s", dir.c_str(), e.what());
            pHDMentat.reset();
        }
    }
    return pHDMentat.get();
}

void MentatMenu::draw() {
    const bool bHD = (getHDMentat() != nullptr);
    if(bHD) {
        // the dark menu backdrop also fills the bars around the 640x400 screen
        HDUI::get()->drawMenuBackdrop(SDL_FRect{ 0.0f, 0.0f, static_cast<float>(getRendererWidth()), static_cast<float>(getRendererHeight()) }, true, "house_" + HDUI::getHudHouseName(house));
    }
    // in HD the painted eyes and mouth replace the classic animations (ring, book and shoulder are not used)
    eyesAnim.setVisible(!bHD);
    mouthAnim.setVisible(!bHD);
    specialAnim.setVisible(!bHD);
    MenuBase::draw();
}

bool MentatMenu::drawHDBackground() {
    HDMentat* pHD = getHDMentat();
    if(pHD == nullptr) {
        return Window::drawHDBackground();
    }

    const SDL_FRect screen = { static_cast<float>(getPosition().x), static_cast<float>(getPosition().y), static_cast<float>(getSize().x), static_cast<float>(getSize().y) };
    SDL_RenderTexture(renderer, pHD->background.get(), nullptr, &screen);

    // eyes and mouth follow the classic animations frame by frame (blinking, looking at the mouse, talking)
    const auto drawFrame = [&screen](SDL_Texture* pSheet, const SDL_FRect& rect, unsigned int frame) {
        if(pSheet == nullptr || rect.w <= 0.0f || rect.h <= 0.0f) {
            return;
        }
        float tw = 0.0f, th = 0.0f;
        SDL_GetTextureSize(pSheet, &tw, &th);
        const float fw = tw / 5.0f;
        const SDL_FRect src = { fw * static_cast<float>(std::min(frame, 4u)), 0.0f, fw, th };
        const SDL_FRect dest = { screen.x + rect.x, screen.y + rect.y, rect.w, rect.h };
        SDL_RenderTexture(renderer, pSheet, &src, &dest);
    };
    if(eyesAnim.getAnimation() != nullptr) {
        drawFrame(pHD->eyes.get(), pHD->eyesRect, eyesAnim.getAnimation()->getCurrentFrameNumber());
    }
    if(mouthAnim.getAnimation() != nullptr) {
        drawFrame(pHD->mouth.get(), pHD->mouthRect, mouthAnim.getAnimation()->getCurrentFrameNumber());
    }
    return true;
}

void MentatMenu::setText(const std::string& text) {
    std::regex rgx("[^\\.\\!\\?]*[\\.\\!\\?]\\s?");
    mentatTexts = std::vector<std::string>(std::sregex_token_iterator(text.begin(), text.end(), rgx), std::sregex_token_iterator());
    if(mentatTexts.empty()) {
        mentatTexts.push_back(text);
    }

    mouthAnim.getAnimation()->setNumLoops(mentatTexts[0].empty() ? 0 : mentatTexts[0].length()/25 + 1);
    textLabel.setText(mentatTexts[0]);
    textLabel.setVisible(true);
    textLabel.resize(620,240);

    currentMentatTextIndex = 0;
    nextMentatTextSwitch = SDL_GetTicks() + mentatTexts[0].length() * 75 + 1000;
}

void MentatMenu::update() {
    // speedup blink of the eye
    eyesAnim.getAnimation()->setFrameRate((eyesAnim.getAnimation()->getCurrentFrameNumber() == MentatEyesClosed) ? 4.0 : 0.5);

    if(SDL_GetTicks() > nextMentatTextSwitch) {
        currentMentatTextIndex++;

        std::string text;
        if(currentMentatTextIndex >= (int) mentatTexts.size()) {
            onMentatTextFinished();
            nextMentatTextSwitch = 0xFFFFFFFF;
            text = "";
        } else {
            text = mentatTexts[currentMentatTextIndex];
            if(text.empty()) {
                onMentatTextFinished();
                nextMentatTextSwitch = 0xFFFFFFFF;
                currentMentatTextIndex = mentatTexts.size();
            } else {
                nextMentatTextSwitch = SDL_GetTicks() + text.length() * 75 + 1000;
            }
        }

        mouthAnim.getAnimation()->setNumLoops(text.empty() ? 0 : text.length()/25 + 1);

        textLabel.setText(text);
        textLabel.setVisible(true);
        textLabel.resize(620,240);
    }

    if(specialAnim.getAnimation() != nullptr && specialAnim.getAnimation()->isFinished()) {
        if(nextSpecialAnimation < SDL_GetTicks()) {
            specialAnim.getAnimation()->setNumLoops(1);
            nextSpecialAnimation = SDL_GetTicks() + getRandomInt(8000, 20000);
        }
    }

    const Point mouse(drawnMouseX - getPosition().x, drawnMouseY - getPosition().y);
    bool bPressed = (SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_MASK(SDL_BUTTON_LEFT));

    const HDMentat* pHD = getHDMentat();
    const Point eyesPos = (pHD != nullptr) ? Point(lround(pHD->eyesRect.x), lround(pHD->eyesRect.y)) : windowWidget.getWidgetPosition(&eyesAnim);
    const Point eyesSize = (pHD != nullptr) ? Point(lround(pHD->eyesRect.w), lround(pHD->eyesRect.h)) : eyesAnim.getSize();
    const Point eyesCenter = eyesPos + eyesSize/2;
    const Point mouseEyePos = mouse - eyesCenter;

    eyesAnim.getAnimation()->resetFrameOverride();

    if((mouseEyePos.x >= -eyesSize.x/2 - 30) && (mouseEyePos.x <= -eyesSize.x/2) && (mouseEyePos.y >= -eyesSize.y/2 - 20) && (mouseEyePos.y <= eyesSize.y/2)) {
         eyesAnim.getAnimation()->setFrameOverride(MentatEyesLeft);
    } else if((mouseEyePos.x <= eyesSize.x/2 + 30) && (mouseEyePos.x >= eyesSize.x/2) && (mouseEyePos.y >= -eyesSize.y/2 - 20) && (mouseEyePos.y <= eyesSize.y/2)) {
         eyesAnim.getAnimation()->setFrameOverride(MentatEyesRight);
    } else if((abs(mouseEyePos.x) < eyesSize.x) && (mouseEyePos.y >= -eyesSize.y/2 - 20) && (mouseEyePos.y <= eyesSize.y/2)) {
         eyesAnim.getAnimation()->setFrameOverride(MentatEyesNormal);
    } else if((abs(mouseEyePos.x) < eyesSize.x) && (mouseEyePos.y > eyesSize.y/2) && (mouseEyePos.y <= eyesSize.y/2 + 15)) {
         eyesAnim.getAnimation()->setFrameOverride(MentatEyesDown);
    }

    if(bPressed && (abs(mouseEyePos.x) <= eyesSize.x/2) && (abs(mouseEyePos.y) <= eyesSize.y/2)) {
        eyesAnim.getAnimation()->setFrameOverride(MentatEyesClosed);
    }

    const Point mouthPos = (pHD != nullptr) ? Point(lround(pHD->mouthRect.x), lround(pHD->mouthRect.y)) : windowWidget.getWidgetPosition(&mouthAnim);
    const Point mouthSize = (pHD != nullptr) ? Point(lround(pHD->mouthRect.w), lround(pHD->mouthRect.h)) : mouthAnim.getSize();
    const Point mouthCenter = mouthPos + mouthSize/2;
    const Point mouseMouthPos = mouse - mouthCenter;

    if(bPressed) {
        if((abs(mouseMouthPos.x) <= mouthSize.x/2) && (abs(mouseMouthPos.y) <= mouthSize.y/2)) {
            if(mouthAnim.getAnimation()->getCurrentFrameOverride() == INVALID_FRAME) {
                mouthAnim.getAnimation()->setFrameOverride(getRandomOf({MentatMouthOpen1, MentatMouthOpen2, MentatMouthOpen3, MentatMouthOpen4}));
            }
        } else {
            mouthAnim.getAnimation()->resetFrameOverride();
        }
    } else {
        mouthAnim.getAnimation()->resetFrameOverride();
    }
}

void MentatMenu::drawSpecificStuff() {
    Point shoulderPos;
    switch(house) {
        case HOUSE_HARKONNEN:
        case HOUSE_SARDAUKAR: {
            shoulderPos = Point(256,209) + getPosition();
        } break;

        case HOUSE_ATREIDES:
        case HOUSE_FREMEN: {
            shoulderPos = Point(256,257) + getPosition();
        } break;

        case HOUSE_ORDOS:
        case HOUSE_MERCENARY: {
            shoulderPos = Point(256,257) + getPosition();
        } break;

        default: {
            shoulderPos = Point(256,257) + getPosition();
        } break;
    }

    if(getHDMentat() == nullptr) {
        shoulderAnim.draw(shoulderPos);
    }
    textLabel.draw(Point(10,5) + getPosition());
}



int MentatMenu::getMissionSpecificAnim(int missionnumber) const {

    static const int missionnumber2AnimID[] = { Anim_ConstructionYard,
                                                Anim_Harvester,
                                                Anim_Radar,
                                                Anim_Quad,
                                                Anim_Tank,
                                                Anim_RepairYard,
                                                Anim_HeavyFactory,
                                                Anim_IX,
                                                Anim_Palace,
                                                Anim_Sardaukar };

    if(missionnumber < 0 || missionnumber > 9) {
        return missionnumber2AnimID[0];
    } else {
        return missionnumber2AnimID[missionnumber];
    }
}
