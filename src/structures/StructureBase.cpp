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
#include <structures/StructureBase.h>

#include <algorithm>

#include <globals.h>

#include <House.h>
#include <HDUI.h>
#include <Game.h>
#include <Map.h>
#include <ScreenBorder.h>
#include <Explosion.h>
#include <SoundPlayer.h>

#include <players/HumanPlayer.h>

#include <misc/draw_util.h>

#include <units/UnitBase.h>
#include <structures/BuilderBase.h>
#include <structures/Refinery.h>

#include <GUI/ObjectInterfaces/DefaultStructureInterface.h>

StructureBase::StructureBase(House* newOwner) : ObjectBase(newOwner) {
    StructureBase::init();

    repairing = false;
    fogged = false;
    degradeTimer = MILLI2CYCLES(15*1000);
}

StructureBase::StructureBase(InputStream& stream): ObjectBase(stream) {
    StructureBase::init();

    repairing = stream.readBool();
    fogged = stream.readBool();
    lastVisibleFrame = stream.readUint32();

    degradeTimer = stream.readSint32();

    size_t numSmoke = stream.readUint32();
    for(size_t i=0;i<numSmoke; i++) {
        smoke.emplace_back(stream);
    }
}

void StructureBase::init() {
    aStructure = true;

    structureSize.x = 0;
    structureSize.y = 0;

    justPlacedTimer = 0;

    lastVisibleFrame = firstAnimFrame = lastAnimFrame = curAnimFrame = 2;
    animationCounter = 0;

    structureList.push_back(this);
}

StructureBase::~StructureBase() {
    try {
        currentGameMap->removeObjectFromMap(getObjectID()); //no map point will reference now
        if(currentGameMap != nullptr) {
            currentGameMap->incrementPathingRevision();
        }
        currentGame->getObjectManager().removeObject(getObjectID());
        structureList.remove(this);
        owner->decrementStructures(itemID, location);

        removeFromSelectionLists();

        for(int i=0; i < NUMSELECTEDLISTS; i++) {
            pLocalPlayer->getGroupList(i).erase(getObjectID());
        }
    } catch(std::exception& e) {
        SDL_Log("StructureBase::~StructureBase(): %s", e.what());
    }
}

void StructureBase::save(OutputStream& stream) const {
    ObjectBase::save(stream);

    stream.writeBool(repairing);
    stream.writeBool(fogged);
    stream.writeUint32(lastVisibleFrame);

    stream.writeSint32(degradeTimer);

    stream.writeUint32(smoke.size());
    for(const StructureSmoke& structureSmoke : smoke) {
        structureSmoke.save(stream);
    }
}

void StructureBase::assignToMap(const Coord& pos) {
    bool bFoundNonConcreteTile = false;

    Coord temp;
    for(int i = pos.x; i < pos.x + structureSize.x; i++) {
        for(int j = pos.y; j < pos.y + structureSize.y; j++) {
            if(currentGameMap->tileExists(i, j)) {
                Tile* pTile = currentGameMap->getTile(i,j);
                pTile->assignNonInfantryGroundObject(getObjectID());
                if(!pTile->isConcrete() && currentGame->getGameInitSettings().getGameOptions().concreteRequired && (currentGame->gameState != GameState::Start)) {
                    bFoundNonConcreteTile = true;

                    if((itemID != Structure_Wall) && (itemID != Structure_ConstructionYard)) {
                        setHealth(getHealth() - FixPoint(getMaxHealth())/(2*structureSize.x*structureSize.y));
                    }
                }
                pTile->setType(Terrain_Rock);
                pTile->setOwner(getOwner()->getHouseID());

                setVisible(VIS_ALL, true);
                setActive(true);
                setRespondable(true);
            }
        }
    }

    currentGameMap->viewMap(getOwner()->getHouseID(), pos, getViewRange());
    currentGameMap->incrementPathingRevision();

    if(!bFoundNonConcreteTile && !currentGame->getGameInitSettings().getGameOptions().structuresDegradeOnConcrete) {
        degradeTimer = -1;
    }
}

int StructureBase::getConstructionSiteFrame() const {
    if(itemID == Structure_Wall) {
        return -1;      // the frame of a wall selects its shape
    }
    if(fogged) {
        return (lastVisibleFrame < 2) ? 0 : -1;
    }
    // The classic graphics blink between the first site and the finished structure. The HD graphics grow instead:
    // first site, second site, structure. The timer counts down from 6, the first step takes twice as long.
    return (justPlacedTimer >= 5) ? 0 : ((justPlacedTimer >= 2) ? 1 : -1);
}

const HDSprite* StructureBase::getHDConstructionSite() const {
    return pGFXManager->getHDSprite("ConstructionSite_" + std::to_string(structureSize.x) + "x" + std::to_string(structureSize.y));
}

const HDSprite* StructureBase::getHDStructureSprite() const {
    if(getConstructionSiteFrame() >= 0) {
        const HDSprite* pSite = getHDConstructionSite();
        if(pSite != nullptr) {
            return pSite;
        }
    }

    if(graphicID < 0) {
        return nullptr;
    }
    return pGFXManager->getHDSprite(static_cast<unsigned int>(graphicID));
}

int StructureBase::getHDFrame(const HDSpriteInfo& info, int classicFrame) const {
    return HDSpriteUtil::structureFrame(info, classicFrame);
}

StructureBase::HDPicture StructureBase::getHDPicture() const {
    HDPicture picture;
    picture.pSprite = getHDStructureSprite();
    if(picture.pSprite == nullptr) {
        return picture;
    }
    const int index = fogged ? lastVisibleFrame : curAnimFrame;
    const int siteFrame = getConstructionSiteFrame();
    if((siteFrame >= 0) && (picture.pSprite == getHDConstructionSite())) {
        picture.frame = siteFrame;
    } else if((index >= 2) || (itemID == Structure_Wall)) {
        picture.frame = getHDFrame(picture.pSprite->getInfo(), index);
        picture.bFinished = true;
    } else {
        picture.pSprite = nullptr;    // no HD construction site: show the classic one, HD packs start with frame 2
        return picture;
    }
    picture.tilePixels = world2zoomedWorld(TILESIZE);
    picture.centerX = screenborder->world2screenX(lround(realX)) + structureSize.x*picture.tilePixels/2;
    picture.centerY = screenborder->world2screenY(lround(realY)) + structureSize.y*picture.tilePixels/2;
    return picture;
}

void StructureBase::castHDShadow(HDShadowScene& scene) const {
    const HDPicture picture = getHDPicture();
    if(picture.pSprite != nullptr) {
        picture.pSprite->drawShadow(renderer, 0.0f, picture.centerX, picture.centerY, picture.tilePixels, picture.frame, 1.0f);
        picture.pSprite->addToShadowScene(scene, picture.centerX, picture.centerY, picture.tilePixels, picture.frame);
    }
}

void StructureBase::blitToScreen() {
    int index = fogged ? lastVisibleFrame : curAnimFrame;

    const HDPicture picture = getHDPicture();
    if(picture.pSprite != nullptr) {
        picture.pSprite->draw(renderer, 0.0f, picture.centerX, picture.centerY, picture.tilePixels, getOwner()->getHouseID(), picture.frame);
        if(picture.bFinished) {
            drawHDTop(picture.centerX, picture.centerY, picture.tilePixels);
        }
    } else {
        int indexX = index % numImagesX;
        int indexY = index / numImagesX;

        SDL_Rect dest = calcSpriteDrawingRect(  graphic[currentZoomlevel],
                                                screenborder->world2screenX(lround(realX)),
                                                screenborder->world2screenY(lround(realY)),
                                                numImagesX, numImagesY);
        SDL_Rect source = calcSpriteSourceRect(graphic[currentZoomlevel],indexX,numImagesX,indexY,numImagesY);

        sdl3::renderTexture(renderer, graphic[currentZoomlevel], &source, &dest);
    }

    if(!fogged && ParticleSystem::isEnabled()) {
        // pictures of effects depend on the place, not on the object ID: hidden objects elsewhere change the IDs
        const Uint32 seed = static_cast<Uint32>(location.x) * 7919u + static_cast<Uint32>(location.y) * 104729u + 1u;
        if(isActive()) {
            showHDWork();
            currentGame->getParticleSystem().showDamage(seed, realX.toFloat(), realY.toFloat(), getStructureSizeX(), getStructureSizeY(),
                                                        getHealth().toFloat() / getMaxHealth(), currentGame->getGameCycleCount());
        }
        constexpr Uint32 SOURCE_CYCLES = MILLI2CYCLES(6*1000);     // the classic smoke ends after 8 s, the last puffs need some time to fade
        for(const StructureSmoke& structureSmoke : smoke) {
            const Coord& pos = structureSmoke.realPos;
            const auto first = std::find_if(smoke.begin(), smoke.end(), [&pos](const StructureSmoke& other) { return other.realPos == pos; });
            if(&*first != &structureSmoke) {
                continue;       // addSmoke() can store a position more than once
            }
            currentGame->getParticleSystem().showSmoke(seed * 31 + pos.x + pos.y * 7, static_cast<float>(pos.x), static_cast<float>(pos.y), 1.3f,
                                                       structureSmoke.firstGameCycle, structureSmoke.startGameCycle + SOURCE_CYCLES,
                                                       currentGame->getGameCycleCount());
        }
    } else if(!fogged) {
        SDL_Texture* pSmokeTex = pGFXManager->getZoomedObjPic(ObjPic_Smoke, getOwner()->getHouseID(), currentZoomlevel);
        SDL_Rect smokeSource = calcSpriteSourceRect(pSmokeTex, 0, 3);
        for(const StructureSmoke& structureSmoke : smoke) {
            SDL_Rect smokeDest = calcSpriteDrawingRect( pSmokeTex,
                                                        screenborder->world2screenX(structureSmoke.realPos.x),
                                                        screenborder->world2screenY(structureSmoke.realPos.y),
                                                        3, 1, HAlign::Center, VAlign::Bottom);
            Uint32 cycleDiff = currentGame->getGameCycleCount() - structureSmoke.startGameCycle;

            Uint32 smokeFrame = (cycleDiff/25) % 4;
            if(smokeFrame == 3) {
                smokeFrame = 1;
            }

            smokeSource.x = smokeFrame * smokeSource.w;
            sdl3::renderTexture(renderer, pSmokeTex, &smokeSource, &smokeDest);
        }
    }
}

void StructureBase::showHDWork() {
    // chimneys of the HD pictures, in tiles from the left upper corner (the pictures reach above the structure)
    struct Chimney { float x, y; };
    static constexpr Chimney refinery[] = { { 0.19f, -0.22f }, { 0.44f, -0.22f } };
    static constexpr Chimney heavyFactory[] = { { 2.44f, -0.19f }, { 2.75f, -0.19f } };
    static constexpr Chimney lightFactory[] = { { 1.61f, 0.62f }, { 1.77f, 0.62f } };

    bool working = false;
    const Chimney* chimneys = nullptr;
    SDL_Color color = { 156, 150, 142, 255 };     // light enough to be seen over rock
    float alpha = 0.55f;
    float scale = 0.8f;
    float rise = 1.0f;
    switch(itemID) {
        case Structure_Refinery: {
            working = !static_cast<const Refinery*>(this)->isFree();
            chimneys = refinery;
            color = { 220, 218, 210, 255 };     // steam, while spice is unloaded
            alpha = 0.32f;
            rise = 0.8f;
            scale = 0.55f;
        } break;
        case Structure_HeavyFactory:
        case Structure_LightFactory: {
            const auto* pBuilder = static_cast<const BuilderBase*>(this);
            working = pBuilder->isUpgrading() || ((pBuilder->getCurrentProducedItem() != ItemID_Invalid) && !pBuilder->isOnHold());
            chimneys = (itemID == Structure_HeavyFactory) ? heavyFactory : lightFactory;
        } break;
        default: return;
    }

    const Uint32 cycle = currentGame->getGameCycleCount();
    if(working) {
        if(!hdWorking || (cycle - hdWorkTo > 2)) {
            hdWorkFrom = cycle;
        }
        hdWorkTo = cycle;
    }
    hdWorking = working;
    if((hdWorkTo == 0) || (cycle - hdWorkTo > MILLI2CYCLES(3000))) {
        return;     // never worked, or the last puffs are gone
    }
    for(int i = 0; i < 2; i++) {
        const Uint32 seed = static_cast<Uint32>(location.x) * 7919u + static_cast<Uint32>(location.y) * 104729u + 1u;     // not the object ID: see blitToScreen()
        currentGame->getParticleSystem().showWork(seed * 13 + i, realX.toFloat() + chimneys[i].x * TILESIZE, realY.toFloat() + chimneys[i].y * TILESIZE,
                                                  scale, hdWorkFrom, hdWorkTo, color, alpha, rise, cycle);
    }
}

ObjectInterface* StructureBase::getInterfaceContainer() {
    if((pLocalHouse == owner) || (debug == true)) {
        return DefaultStructureInterface::create(objectID);
    } else {
        return DefaultObjectInterface::create(objectID);
    }
}

void StructureBase::drawHDHover() {
    HDUI* pUI = HDUI::get();
    if(pUI == nullptr) {
        return;
    }
    // HD look: faint brackets and the health bar of the structure under the mouse
    const SDL_FRect rect = { static_cast<float>(screenborder->world2screenX(realX)), static_cast<float>(screenborder->world2screenY(realY)),
                             static_cast<float>(getWidth(graphic[currentZoomlevel]) / numImagesX), static_cast<float>(getHeight(graphic[currentZoomlevel]) / numImagesY) };
    SDL_Color c = pUI->getRelationColor(getOwner());
    c.a = 110;
    HDUI::drawSelectionBrackets(rect, c);
    const float health = (getHealth() / getMaxHealth()).toFloat();
    pUI->drawStatusBar(SDL_FRect{ rect.x + rect.w * 0.1f, rect.y - 5.0f, rect.w * 0.8f, 3.0f }, health, pUI->getHealthColor(health), pUI->getHealthTrail(getObjectID(), health));
}

void StructureBase::drawSelectionBox() {
    SDL_Rect dest;
    dest.x = screenborder->world2screenX(realX);
    dest.y = screenborder->world2screenY(realY);
    dest.w = getWidth(graphic[currentZoomlevel])/numImagesX;
    dest.h = getHeight(graphic[currentZoomlevel])/numImagesY;

    if(HDUI* pUI = HDUI::get()) {
        // HD look: soft brackets in the selection color, segmented health bar above the structure
        const SDL_FRect rect = { static_cast<float>(dest.x), static_cast<float>(dest.y), static_cast<float>(dest.w), static_cast<float>(dest.h) };
        SDL_Color c = pUI->getRelationColor(getOwner());
        c.a = 230;
        HDUI::drawSelectionBrackets(rect, c);
        const float health = (getHealth() / getMaxHealth()).toFloat();
        pUI->drawStatusBar(SDL_FRect{ rect.x + rect.w * 0.1f, rect.y - 5.0f, rect.w * 0.8f, 3.0f }, health, pUI->getHealthColor(health), pUI->getHealthTrail(getObjectID(), health));
        return;
    }

    //now draw the selection box thing, with parts at all corners of structure

    // top left bit
    for(int i=0;i<=currentZoomlevel;i++) {
        renderDrawHLine(renderer, dest.x+i, dest.y+i, dest.x+(currentZoomlevel+1)*3, COLOR_WHITE);
        renderDrawVLine(renderer, dest.x+i, dest.y+i, dest.y+(currentZoomlevel+1)*3, COLOR_WHITE);
    }

    // top right bit
    for(int i=0;i<=currentZoomlevel;i++) {
        renderDrawHLine(renderer, dest.x + dest.w-1 - i, dest.y+i, dest.x + dest.w-1 - (currentZoomlevel+1)*3, COLOR_WHITE);
        renderDrawVLine(renderer, dest.x + dest.w-1 - i, dest.y+i, dest.y+(currentZoomlevel+1)*3, COLOR_WHITE);
    }

    // bottom left bit
    for(int i=0;i<=currentZoomlevel;i++) {
        renderDrawHLine(renderer, dest.x+i, dest.y + dest.h-1 - i, dest.x+(currentZoomlevel+1)*3, COLOR_WHITE);
        renderDrawVLine(renderer, dest.x+i, dest.y + dest.h-1 - i, dest.y + dest.h-1 - (currentZoomlevel+1)*3, COLOR_WHITE);
    }

    // bottom right bit
    for(int i=0;i<=currentZoomlevel;i++) {
        renderDrawHLine(renderer, dest.x + dest.w-1 - i, dest.y + dest.h-1 - i, dest.x + dest.w-1 - (currentZoomlevel+1)*3, COLOR_WHITE);
        renderDrawVLine(renderer, dest.x + dest.w-1 - i, dest.y + dest.h-1 - i, dest.y + dest.h-1 - (currentZoomlevel+1)*3, COLOR_WHITE);
    }

    // health bar
    for(int i=1;i<=currentZoomlevel+1;i++) {
        renderDrawHLine(renderer, dest.x, dest.y-i-1, dest.x + (lround((getHealth()/getMaxHealth())*(world2zoomedWorld(TILESIZE)*structureSize.x - 1))), getHealthColor());
    }
}

void StructureBase::drawOtherPlayerSelectionBox() {
    if(HDUI::get() != nullptr) {
        const SDL_FRect rect = { static_cast<float>(screenborder->world2screenX(realX)), static_cast<float>(screenborder->world2screenY(realY)),
                                 static_cast<float>(getWidth(graphic[currentZoomlevel])/numImagesX), static_cast<float>(getHeight(graphic[currentZoomlevel])/numImagesY) };
        HDUI::drawSelectionBrackets(SDL_FRect{ rect.x + 3.0f, rect.y + 3.0f, rect.w - 6.0f, rect.h - 6.0f }, SDL_Color{ 120, 190, 255, 200 });
        return;
    }
    SDL_Rect dest;
    dest.x = screenborder->world2screenX(realX) + (currentZoomlevel+1);
    dest.y = screenborder->world2screenY(realY) + (currentZoomlevel+1);
    dest.w = getWidth(graphic[currentZoomlevel])/numImagesX - 2*(currentZoomlevel+1);
    dest.h = getHeight(graphic[currentZoomlevel])/numImagesY - 2*(currentZoomlevel+1);

    //now draw the selection box thing, with parts at all corners of structure

    // top left bit
    for(int i=0;i<=currentZoomlevel;i++) {
        renderDrawHLine(renderer, dest.x+i, dest.y+i, dest.x+(currentZoomlevel+1)*2, COLOR_LIGHTBLUE);
        renderDrawVLine(renderer, dest.x+i, dest.y+i, dest.y+(currentZoomlevel+1)*2, COLOR_LIGHTBLUE);
    }

    // top right bit
    for(int i=0;i<=currentZoomlevel;i++) {
        renderDrawHLine(renderer, dest.x + dest.w-1 - i, dest.y+i, dest.x + dest.w-1 - (currentZoomlevel+1)*2, COLOR_LIGHTBLUE);
        renderDrawVLine(renderer, dest.x + dest.w-1 - i, dest.y+i, dest.y+(currentZoomlevel+1)*2, COLOR_LIGHTBLUE);
    }

    // bottom left bit
    for(int i=0;i<=currentZoomlevel;i++) {
        renderDrawHLine(renderer, dest.x+i, dest.y + dest.h-1 - i, dest.x+(currentZoomlevel+1)*2, COLOR_LIGHTBLUE);
        renderDrawVLine(renderer, dest.x+i, dest.y + dest.h-1 - i, dest.y + dest.h-1 - (currentZoomlevel+1)*2, COLOR_LIGHTBLUE);
    }

    // bottom right bit
    for(int i=0;i<=currentZoomlevel;i++) {
        renderDrawHLine(renderer, dest.x + dest.w-1 - i, dest.y + dest.h-1 - i, dest.x + dest.w-1 - (currentZoomlevel+1)*2, COLOR_LIGHTBLUE);
        renderDrawVLine(renderer, dest.x + dest.w-1 - i, dest.y + dest.h-1 - i, dest.y + dest.h-1 - (currentZoomlevel+1)*2, COLOR_LIGHTBLUE);
    }
}

void StructureBase::drawGatheringPointLine() {
    if(isABuilder() && (getItemID() != Structure_ConstructionYard) && destination.isValid() && (getOwner() == pLocalHouse)) {
        Coord indicatorPosition = destination*TILESIZE + Coord(TILESIZE/2, TILESIZE/2);
        Coord structurePosition = getCenterPoint();

        renderDrawLine( renderer,
                        screenborder->world2screenX(structurePosition.x), screenborder->world2screenY(structurePosition.y),
                        screenborder->world2screenX(indicatorPosition.x), screenborder->world2screenY(indicatorPosition.y),
                        COLOR_HALF_TRANSPARENT);


        SDL_Texture* pUIIndicator = pGFXManager->getUIGraphic(UI_Indicator);
        SDL_Rect source = calcSpriteSourceRect(pUIIndicator, 0, 3);
        SDL_Rect drawLocation = calcSpriteDrawingRect(  pUIIndicator,
                                                        screenborder->world2screenX(indicatorPosition.x),
                                                        screenborder->world2screenY(indicatorPosition.y),
                                                        3, 1,
                                                        HAlign::Center, VAlign::Center);

        // Render twice
        sdl3::renderTexture(renderer, pUIIndicator, &source, &drawLocation);
        sdl3::renderTexture(renderer, pUIIndicator, &source, &drawLocation);
    }
}

/**
    Returns the center point of this structure
    \return the center point in world coordinates
*/
Coord StructureBase::getCenterPoint() const {
    return Coord( lround(realX + structureSize.x*TILESIZE/2),
                  lround(realY + structureSize.y*TILESIZE/2));
}

Coord StructureBase::getClosestCenterPoint(const Coord& objectLocation) const {
    return getClosestPoint(objectLocation) * TILESIZE + Coord(TILESIZE/2, TILESIZE/2);
}

void StructureBase::handleActionClick(int xPos, int yPos) {
    if ((xPos < location.x) || (xPos >= (location.x + structureSize.x)) || (yPos < location.y) || (yPos >= (location.y + structureSize.y))) {
        currentGame->getCommandManager().addCommand(Command(pLocalPlayer->getPlayerID(), CMD_STRUCTURE_SETDEPLOYPOSITION,objectID, (Uint32) xPos, (Uint32) yPos));
    } else {
        currentGame->getCommandManager().addCommand(Command(pLocalPlayer->getPlayerID(), CMD_STRUCTURE_SETDEPLOYPOSITION,objectID, (Uint32) NONE_ID, (Uint32) NONE_ID));
    }
}

void StructureBase::handleRepairClick() {
    currentGame->getCommandManager().addCommand(Command(pLocalPlayer->getPlayerID(), CMD_STRUCTURE_REPAIR,objectID));
}

void StructureBase::doSetDeployPosition(int xPos, int yPos) {
    setTarget(nullptr);
    setDestination(xPos,yPos);
    setForced(true);
}


void StructureBase::doRepair() {
    repairing = true;
}

void StructureBase::setDestination(int newX, int newY) {
    if(currentGameMap->tileExists(newX, newY) || ((newX == INVALID_POS) && (newY == INVALID_POS))) {
        destination.x = newX;
        destination.y = newY;
    }
}

void StructureBase::setJustPlaced() {
    justPlacedTimer = 6;
    curAnimFrame = 0;
    animationCounter = -STRUCTURE_ANIMATIONTIMER; // make first build animation double as long
}

bool StructureBase::update() {
    if(((currentGame->getGameCycleCount() + getObjectID()) % 512) == 0) {
        currentGameMap->viewMap(owner->getHouseID(), location, getViewRange());
    }

    if(!fogged) {
        lastVisibleFrame = curAnimFrame;
    }

    // degrade
    if((degradeTimer >= 0) && currentGame->getGameInitSettings().getGameOptions().concreteRequired && (owner->getPowerRequirement() > owner->getProducedPower())) {
        degradeTimer--;
        if(degradeTimer <= 0) {
            degradeTimer = MILLI2CYCLES(15*1000);

            int damageMultiplyer = 1;
            if(owner->getHouseID() == HOUSE_HARKONNEN || owner->getHouseID() == HOUSE_SARDAUKAR) {
                damageMultiplyer = 3;
            } else if(owner->getHouseID() == HOUSE_ORDOS) {
                damageMultiplyer = 2;
            } else if(owner->getHouseID() == HOUSE_MERCENARY) {
                damageMultiplyer = 5;
            }

            if(getHealth() > getMaxHealth() / 2) {
                setHealth( getHealth() - FixPoint(damageMultiplyer * getMaxHealth())/100);
            }
        }
    }

    updateStructureSpecificStuff();

    if(getHealth() <= 0) {
        destroy();
        return false;
    }

    if(repairing) {
        if(owner->getCredits() >= 5) {
            // Original dune 2 is doing the repair calculation with fix-point math (multiply everything with 256).
            // It is calculating what fraction 2 hitpoints of the maximum health would be.
            int fraction = (2*256)/getMaxHealth();
            FixPoint repairprice = FixPoint(fraction * currentGame->objectData.data[itemID][originalHouseID].price) / 256;

            // Original dune is always repairing 5 hitpoints (for the costs of 2) but we are only repairing 1/30th of that
            const auto repairHealth = 5_fix/30_fix;
            owner->takeCredits(repairprice/30);
            FixPoint newHealth = getHealth() + repairHealth;
            if(newHealth >= getMaxHealth()) {
                setHealth(getMaxHealth());
                repairing = false;
            } else {
                setHealth(newHealth);
            }
        } else {
            repairing = false;
        }
    } else if(owner->isAI() && (getHealth() < getMaxHealth()/2)) {
        doRepair();
    }

    // check smoke
    std::list<StructureSmoke>::iterator iter = smoke.begin();
    while(iter != smoke.end()) {
        if(currentGame->getGameCycleCount() - iter->startGameCycle >= MILLI2CYCLES(8*1000)) {
            smoke.erase(iter++);
        } else {
            ++iter;
        }
    }

    // update animations
    animationCounter++;
    if(animationCounter > STRUCTURE_ANIMATIONTIMER) {
        animationCounter = 0;
        curAnimFrame++;
        if((curAnimFrame < firstAnimFrame) || (curAnimFrame > lastAnimFrame)) {
            curAnimFrame = firstAnimFrame;
        }

        justPlacedTimer--;
        if((justPlacedTimer > 0) && (justPlacedTimer % 2 == 0)) {
            curAnimFrame = 0;
        }
    }

    return true;
}

void StructureBase::destroy() {
    int*    pDestroyedStructureTiles = nullptr;
    int     DestroyedStructureTilesSizeY = 0;
    static int DestroyedStructureTilesWall[] = { DestroyedStructure_Wall };
    static int DestroyedStructureTiles1x1[] = { Destroyed1x1Structure };
    static int DestroyedStructureTiles2x2[] = { Destroyed2x2Structure_TopLeft, Destroyed2x2Structure_TopRight,
                                                Destroyed2x2Structure_BottomLeft, Destroyed2x2Structure_BottomRight };
    static int DestroyedStructureTiles3x2[] = { Destroyed3x2Structure_TopLeft, Destroyed3x2Structure_TopCenter, Destroyed3x2Structure_TopRight,
                                                Destroyed3x2Structure_BottomLeft, Destroyed3x2Structure_BottomCenter, Destroyed3x2Structure_BottomRight};
    static int DestroyedStructureTiles3x3[] = { Destroyed3x3Structure_TopLeft, Destroyed3x3Structure_TopCenter, Destroyed3x3Structure_TopRight,
                                                Destroyed3x3Structure_CenterLeft, Destroyed3x3Structure_CenterCenter, Destroyed3x3Structure_CenterRight,
                                                Destroyed3x3Structure_BottomLeft, Destroyed3x3Structure_BottomCenter, Destroyed3x3Structure_BottomRight};


    if(itemID == Structure_Wall) {
        pDestroyedStructureTiles = DestroyedStructureTilesWall;
        DestroyedStructureTilesSizeY = 1;
    } else {
        switch(structureSize.y) {
            case 1: {
                pDestroyedStructureTiles = DestroyedStructureTiles1x1;
                DestroyedStructureTilesSizeY = 1;
            } break;

            case 2: {
                if(structureSize.x == 2) {
                    pDestroyedStructureTiles = DestroyedStructureTiles2x2;
                    DestroyedStructureTilesSizeY = 2;
                } else if(structureSize.x == 3) {
                    pDestroyedStructureTiles = DestroyedStructureTiles3x2;
                    DestroyedStructureTilesSizeY = 3;
                } else {
                    THROW(std::runtime_error, "StructureBase::destroy(): Invalid structure size");
                }
            } break;

            case 3: {
                pDestroyedStructureTiles = DestroyedStructureTiles3x3;
                DestroyedStructureTilesSizeY = 3;
            } break;

            default: {
                THROW(std::runtime_error, "StructureBase::destroy(): Invalid structure size");
            } break;
        }
    }

    if(itemID != Structure_Wall) {
        for(int j = 0; j < structureSize.y; j++) {
            for(int i = 0; i < structureSize.x; i++) {
                Tile* pTile = currentGameMap->getTile(location.x + i, location.y + j);
                pTile->setDestroyedStructureTile(pDestroyedStructureTiles[DestroyedStructureTilesSizeY*j + i]);

                Coord position((location.x+i)*TILESIZE + TILESIZE/2, (location.y+j)*TILESIZE + TILESIZE/2);
                Uint32 explosionID = currentGame->randomGen.getRandOf({Explosion_Large1,Explosion_Large2});
                currentGame->getExplosionList().push_back(new Explosion(explosionID, position, owner->getHouseID()) );

                if(currentGame->randomGen.rand(1,100) <= getInfSpawnProp()) {
                    UnitBase* pNewUnit = owner->createUnit(Unit_Soldier);
                    pNewUnit->setHealth(pNewUnit->getMaxHealth()/2);
                    pNewUnit->deploy(location + Coord(i,j));
                }
            }
        }
    }

    if(isVisible(pLocalHouse->getTeamID()))
        soundPlayer->playSoundAt(Sound_ExplosionStructure, location);


    delete this;
}

Coord StructureBase::getClosestPoint(const Coord& objectLocation) const {
    Coord closestPoint;

    // find the closest tile of a structure from a location
    if(objectLocation.x <= location.x) {
        // if we are left of the structure
        // set destination, left most point
        closestPoint.x = location.x;
    } else if(objectLocation.x >= (location.x + structureSize.x-1)) {
        //vica versa
        closestPoint.x = location.x + structureSize.x-1;
    } else {
        //we are above or below at least one tile of the structure, closest path is straight
        closestPoint.x = objectLocation.x;
    }

    //same deal but with y
    if(objectLocation.y <= location.y) {
        closestPoint.y = location.y;
    } else if(objectLocation.y >= (location.y + structureSize.y-1)) {
        closestPoint.y = location.y + structureSize.y-1;
    } else {
        closestPoint.y = objectLocation.y;
    }

    return closestPoint;
}
