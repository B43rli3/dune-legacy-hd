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

#ifndef DEFAULTOBJECTINTERFACE_H
#define DEFAULTOBJECTINTERFACE_H

#include "ObjectInterface.h"

#include <GUI/PictureLabel.h>

#include <globals.h>

#include <Game.h>

#include <sand.h>

#include <misc/exceptions.h>

#include <ObjectBase.h>
#include <House.h>
#include <units/UnitBase.h>


#include <HDUI.h>
#include <HDItemPictures.h>

/**
    The picture of the selected object. In the HD look (F8) it sits in a framed field with a glow in the house
    color, the name of the object above it and a segmented health bar along its lower edge.
*/
class ObjectPictureLabel : public PictureLabel {
public:
    void setObject(int objectID, const std::string& name) {
        this->objectID = objectID;
        this->name = name;
    }

    /// a widget in the space above the picture (upgrade or repair button); the name is hidden while it is visible
    void addNameBlocker(const Widget* pWidget) {
        nameBlockers.push_back(pWidget);
    }

    void draw(Point position) override {
        HDUI* pUI = HDUI::get();
        if(pUI == nullptr || !isVisible()) {
            PictureLabel::draw(position);
            return;
        }

        const SDL_FRect pic = { static_cast<float>(position.x), static_cast<float>(position.y),
                                static_cast<float>(getSize().x), static_cast<float>(getSize().y) };
        const float inset = pUI->getContentInset(HDUI::Field);
        const SDL_FRect frame = { pic.x - inset, pic.y - inset, pic.w + 2 * inset, pic.h + 2 * inset };
        SDL_Color glow = pUI->getGlowColor();
        glow.a = 170;
        pUI->drawPart(HDUI::Field, frame, glow);
        ObjectBase* pPictured = currentGame->getObjectManager().getObject(objectID);
        SDL_Texture* pHDPicture = (pPictured != nullptr) ? HDItemPictures::get(pPictured->getItemID(), pPictured->getOwner()->getHouseID()) : nullptr;
        if(pHDPicture != nullptr) {
            SDL_RenderTexture(renderer, pHDPicture, nullptr, &pic);
        } else {
            PictureLabel::draw(position);
        }

        // name in the free space above the picture
        const bool bBlocked = std::any_of(nameBlockers.begin(), nameBlockers.end(), [](const Widget* pWidget) { return pWidget->isVisible(); });
        if(!name.empty() && !bBlocked) {
            // long names ("Windtrap Power Center") get a smaller font to fit the width of the panel
            // (re-measured, because hinted text does not shrink exactly in proportion to the font size)
            const float maxWidth = frame.w - 4.0f;
            float sizePx = 16.0f;
            float width = pUI->getTextWidth(name, HDUI::Title, sizePx);
            while(width > maxWidth && sizePx > 8.0f) {
                sizePx = std::max(8.0f, std::floor(sizePx * maxWidth / width * 2.0f - 0.01f) / 2.0f);
                width = pUI->getTextWidth(name, HDUI::Title, sizePx);
            }
            const SDL_FRect nameRect = { frame.x + 2.0f, frame.y - 21.0f, maxWidth, 19.0f };
            pUI->drawText(name, HDUI::Title, sizePx, pUI->getColor("text"), nameRect, HDUI::Align::Center);
        }

        // health along the lower edge of the picture
        if(ObjectBase* pObject = currentGame->getObjectManager().getObject(objectID)) {
            const float maxHealth = static_cast<float>(pObject->getMaxHealth());
            const float fraction = (maxHealth > 0.0f) ? std::clamp(pObject->getHealth().toFloat() / maxHealth, 0.0f, 1.0f) : 0.0f;
            const SDL_FRect bar = { pic.x + 3.0f, pic.y + pic.h - 8.0f, pic.w - 6.0f, 5.0f };
            pUI->drawStatusBar(bar, fraction, pUI->getHealthColor(fraction));
        }
    }

private:
    int objectID = -1;
    std::string name;
    std::vector<const Widget*> nameBlockers;
};

class DefaultObjectInterface : public ObjectInterface {
public:
    static DefaultObjectInterface* create(int objectID) {
        DefaultObjectInterface* tmp = new DefaultObjectInterface(objectID);
        tmp->pAllocated = true;
        return tmp;
    }

protected:
    explicit DefaultObjectInterface(int objectID) : ObjectInterface() {
        ObjectBase* pObject = currentGame->getObjectManager().getObject(objectID);
        if(pObject == nullptr) {
            THROW(std::invalid_argument, "Failed to resolve ObjectID %d!", objectID);
        }

        this->objectID = objectID;
        itemID = pObject->getItemID();

        addWidget(&topBox,Point(0,0),Point(SIDEBARWIDTH - 25,80));

        addWidget(&mainHBox,Point(0,80),Point(SIDEBARWIDTH - 25,getRendererHeight() - 80 - 148));

        topBox.addWidget(&topBoxHBox,Point(0,22),Point(SIDEBARWIDTH - 25,58));

        topBoxHBox.addWidget(Spacer::create());
        topBoxHBox.addWidget(&objPicture);

        objPicture.setTexture(resolveItemPicture(itemID, (HOUSETYPE) pObject->getOriginalHouseID()));
        objPicture.setObject(objectID, resolveItemName(itemID));

        topBoxHBox.addWidget(Spacer::create());
    };

    virtual ~DefaultObjectInterface() { ; };

    /**
        This method updates the object interface.
        If the object doesn't exists anymore then update returns false.
        \return true = everything ok, false = the object container should be removed
    */
    bool update() override
    {
        ObjectBase* pObject = currentGame->getObjectManager().getObject(objectID);
        return (pObject != nullptr);
    }

    int             objectID;
    int             itemID;

    StaticContainer topBox;
    HBox            topBoxHBox;
    HBox            mainHBox;
    ObjectPictureLabel objPicture;
};

#endif // DEFAULTOBJECTINTERFACE_H
