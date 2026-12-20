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
#include <Tile.h>
#include <HDUI.h>

#include <cmath>

#include <globals.h>

#include <FileClasses/GFXManager.h>
#include <FileClasses/HDSprite.h>

#include <sand.h>
#include <Game.h>
#include <Map.h>
#include <House.h>
#include <SoundPlayer.h>
#include <ScreenBorder.h>
#include <Explosion.h>

#include <structures/StructureBase.h>
#include <units/InfantryBase.h>
#include <units/AirUnit.h>

#define FOGTIME MILLI2CYCLES(10 * 1000)

Tile::Tile() {
    type = Terrain_Sand;

    for (auto i = 0; i < NUM_TEAMS; i++) {
        explored[i] = currentGame->getGameInitSettings().getGameOptions().startWithExploredMap;
        lastAccess[i] = 0;
    }

    fogColor = COLOR_BLACK;

    owner = INVALID;
    sandRegion = NONE_ID;

    spice = 0;

    sprite = pGFXManager->getObjPic(ObjPic_Terrain);

    for (auto& time : tracksCreationTime) {
        time = 0;
    }

    location.x = 0;
    location.y = 0;

    destroyedStructureTile = DestroyedStructure_None;
}


Tile::~Tile() = default;

void Tile::load(InputStream& stream) {
    type = stream.readUint32();

    stream.readBools(&explored[0], &explored[1], &explored[2], &explored[3], &explored[4], &explored[5], &explored[6]);

    bool bLastAccess[NUM_TEAMS];
    stream.readBools(&bLastAccess[0], &bLastAccess[1], &bLastAccess[2], &bLastAccess[3], &bLastAccess[4], &bLastAccess[5], &bLastAccess[6]);

    for (int i = 0; i < NUM_TEAMS; i++) {
        if (bLastAccess[i] == true) {
            lastAccess[i] = stream.readUint32();
        }
    }

    fogColor = stream.readUint32();

    owner = stream.readSint32();
    sandRegion = stream.readUint32();

    spice = stream.readFixPoint();

    bool bHasDamage, bHasDeadUnits, bHasAirUnits, bHasInfantry, bHasUndergroundUnits, bHasNonInfantryGroundObjects;
    stream.readBools(&bHasDamage, &bHasDeadUnits, &bHasAirUnits, &bHasInfantry, &bHasUndergroundUnits, &bHasNonInfantryGroundObjects);

    if (bHasDamage) {
        damage.clear();
        Uint32 numDamage = stream.readUint32();
        damage.reserve(numDamage);
        for (Uint32 i = 0; i < numDamage; i++) {
            DAMAGETYPE newDamage;
            newDamage.damageType = stream.readUint32();
            newDamage.tile = stream.readSint32();
            newDamage.realPos.x = stream.readSint32();
            newDamage.realPos.y = stream.readSint32();

            damage.push_back(newDamage);
        }
    }

    if (bHasDeadUnits) {
        deadUnits.clear();
        Uint32 numDeadUnits = stream.readUint32();
        deadUnits.reserve(numDeadUnits);
        for (Uint32 i = 0; i < numDeadUnits; i++) {
            DEADUNITTYPE newDeadUnit;
            newDeadUnit.type = stream.readUint8();
            newDeadUnit.house = stream.readUint8();
            newDeadUnit.onSand = stream.readBool();
            newDeadUnit.realPos.x = stream.readSint32();
            newDeadUnit.realPos.y = stream.readSint32();
            newDeadUnit.timer = stream.readSint16();

            deadUnits.push_back(newDeadUnit);
        }
    }

    destroyedStructureTile = stream.readSint32();

    bool bTrackCounter[NUM_ANGLES];
    stream.readBools(&bTrackCounter[0], &bTrackCounter[1], &bTrackCounter[2], &bTrackCounter[3], &bTrackCounter[4], &bTrackCounter[5], &bTrackCounter[6], &bTrackCounter[7]);

    for (int i = 0; i < NUM_ANGLES; i++) {
        if (bTrackCounter[i] == true) {
            tracksCreationTime[i] = stream.readUint32();
        }
    }

    if (bHasAirUnits) {
        assignedAirUnitList = stream.readUint32List();
    }

    if (bHasInfantry) {
        assignedInfantryList = stream.readUint32List();
    }

    if (bHasUndergroundUnits) {
        assignedUndergroundUnitList = stream.readUint32List();
    }

    if (bHasNonInfantryGroundObjects) {
        assignedNonInfantryGroundObjectList = stream.readUint32List();
    }
}

void Tile::save(OutputStream& stream) const {
    stream.writeUint32(type);

    stream.writeBools(explored[0], explored[1], explored[2], explored[3], explored[4], explored[5], explored[6]);

    stream.writeBools((lastAccess[0] != 0), (lastAccess[1] != 0), (lastAccess[2] != 0), (lastAccess[3] != 0), (lastAccess[4] != 0), (lastAccess[5] != 0), (lastAccess[6] != 0));
    for (auto lastAccessFromTeam : lastAccess) {
        if (lastAccessFromTeam != 0) {
            stream.writeUint32(lastAccessFromTeam);
        }
    }

    stream.writeUint32(fogColor);

    stream.writeUint32(owner);
    stream.writeUint32(sandRegion);

    stream.writeFixPoint(spice);

    stream.writeBools(!damage.empty(), !deadUnits.empty(), !assignedAirUnitList.empty(),
        !assignedInfantryList.empty(), !assignedUndergroundUnitList.empty(), !assignedNonInfantryGroundObjectList.empty());

    if (!damage.empty()) {
        stream.writeUint32(damage.size());
        for (const auto& damageItem : damage) {
            stream.writeUint32(damageItem.damageType);
            stream.writeSint32(damageItem.tile);
            stream.writeSint32(damageItem.realPos.x);
            stream.writeSint32(damageItem.realPos.y);
        }
    }

    if (!deadUnits.empty()) {
        stream.writeUint32(deadUnits.size());
        for (const auto& deadUnit : deadUnits) {
            stream.writeUint8(deadUnit.type);
            stream.writeUint8(deadUnit.house);
            stream.writeBool(deadUnit.onSand);
            stream.writeSint32(deadUnit.realPos.x);
            stream.writeSint32(deadUnit.realPos.y);
            stream.writeSint16(deadUnit.timer);
        }
    }

    stream.writeSint32(destroyedStructureTile);

    // clean-up tracksCreationTime to save space in the save game
    Uint32 tracksCreationTimeToSave[NUM_ANGLES];
    for (int i = 0; i < NUM_ANGLES; i++) {
        tracksCreationTimeToSave[i] = (tracksCreationTime[i] + TRACKSTIME < currentGame->getGameCycleCount()) ? 0 : tracksCreationTime[i];
    }

    stream.writeBools((tracksCreationTimeToSave[0] != 0), (tracksCreationTimeToSave[1] != 0), (tracksCreationTimeToSave[2] != 0), (tracksCreationTimeToSave[3] != 0),
        (tracksCreationTimeToSave[4] != 0), (tracksCreationTimeToSave[5] != 0), (tracksCreationTimeToSave[6] != 0), (tracksCreationTimeToSave[7] != 0));
    for (auto i : tracksCreationTimeToSave) {
        if (i != 0) {
            stream.writeUint32(i);
        }
    }

    if (!assignedAirUnitList.empty()) {
        stream.writeUint32List(assignedAirUnitList);
    }

    if (!assignedInfantryList.empty()) {
        stream.writeUint32List(assignedInfantryList);
    }

    if (!assignedUndergroundUnitList.empty()) {
        stream.writeUint32List(assignedUndergroundUnitList);
    }

    if (!assignedNonInfantryGroundObjectList.empty()) {
        stream.writeUint32List(assignedNonInfantryGroundObjectList);
    }
}

void Tile::assignAirUnit(Uint32 newObjectID) {
    assignedAirUnitList.push_back(newObjectID);
}

void Tile::assignNonInfantryGroundObject(Uint32 newObjectID) {
    // Only increment revision if tile transitions from passable to blocked
    bool wasPassable = assignedNonInfantryGroundObjectList.empty();
    
    assignedNonInfantryGroundObjectList.push_back(newObjectID);
    
    if(currentGameMap != nullptr && wasPassable) {
        // Tile just became blocked (0 -> 1 unit) - invalidate paths
        currentGameMap->incrementPathingRevision();
    }
}

int Tile::assignInfantry(Uint32 newObjectID, Sint8 currentPosition) {
    Sint8 newPosition = currentPosition;

    if (currentPosition < 0) {
        bool used[NUM_INFANTRY_PER_TILE]{ false };

        for (auto objectID : assignedInfantryList) {
            const auto pInfantry = dynamic_cast<InfantryBase*>(currentGame->getObjectManager().getObject(objectID));
            if (pInfantry == nullptr) {
                continue;
            }

            const auto pos = pInfantry->getTilePosition();
            if ((pos >= 0) && (pos < NUM_INFANTRY_PER_TILE)) {
                used[pos] = true;
            }
        }

        for (newPosition = 0; newPosition < NUM_INFANTRY_PER_TILE; newPosition++) {
            if (used[newPosition] == false) {
                break;
            }
        }

        newPosition = std::max(static_cast<Sint8>(0), std::min(newPosition, static_cast<Sint8>(NUM_INFANTRY_PER_TILE)));
    }

    assignedInfantryList.push_back(newObjectID);
    return newPosition;
}


void Tile::assignUndergroundUnit(Uint32 newObjectID) {
    assignedUndergroundUnitList.push_back(newObjectID);
}

bool Tile::isGroundHidden() const {
    return hasANonInfantryGroundObject() && getNonInfantryGroundObject()->isAStructure()
           && (static_cast<StructureBase*>(getNonInfantryGroundObject())->getHDStructureSprite() == nullptr);
}

bool Tile::isTerrainVisible() const {
    return !isGroundHidden() && ((destroyedStructureTile == DestroyedStructure_None) || (destroyedStructureTile == DestroyedStructure_Wall)
                                 || (pGFXManager->getHDSprite(ObjPic_DestroyedStructure) != nullptr));
}

void Tile::blitGround(int xPos, int yPos, bool bHDTerrainDrawn) {
    if (isGroundHidden())
        return;
    const bool bStructure = hasANonInfantryGroundObject() && getNonInfantryGroundObject()->isAStructure();

    const auto tileIndex = getTerrainTile();
    const auto indexX = tileIndex % NUM_TERRAIN_TILES_X;
    const auto indexY = tileIndex / NUM_TERRAIN_TILES_X;
    const auto zoomed_tilesize = world2zoomedWorld(TILESIZE);
    SDL_Rect source = { indexX*zoomed_tilesize, indexY*zoomed_tilesize, zoomed_tilesize, zoomed_tilesize };
    SDL_Rect drawLocation = { xPos, yPos, zoomed_tilesize, zoomed_tilesize };

    const HDSprite* pHDRuin = (destroyedStructureTile != DestroyedStructure_None) ? pGFXManager->getHDSprite(ObjPic_DestroyedStructure) : nullptr;

    //draw terrain
    if (isTerrainVisible() && !(bHDTerrainDrawn && HDTerrain::coversTerrain(getDrawnType()))) {
        sdl3::renderTexture(renderer, sprite[currentZoomlevel], &source, &drawLocation);
    }

    // concrete: without the pack it looks like rock in HD, the variant depends on the place
    if ((getDrawnType() == Terrain_Slab) && (destroyedStructureTile == DestroyedStructure_None)) {
        if (const HDSprite* pHDSlab = pGFXManager->getHDSprite("Concrete")) {
            const unsigned int hash = (static_cast<unsigned int>(location.x) * 73856093u) ^ (static_cast<unsigned int>(location.y) * 19349663u);
            const int number = static_cast<int>(((hash >> 3) ^ (hash >> 11)) % 10);
            const int frame = (number < 6) ? 0 : ((number < 8) ? 1 : (number - 6));       // 60%, 20%, 10%, 10%
            pHDSlab->draw(renderer, 0.0f, xPos + zoomed_tilesize/2, yPos + zoomed_tilesize/2, zoomed_tilesize, HOUSE_INVALID,
                          std::min(frame, pHDSlab->getInfo().frames - 1));
        }
    }

    if (pHDRuin != nullptr) {
        pHDRuin->draw(renderer, 0.0f, xPos + zoomed_tilesize/2, yPos + zoomed_tilesize/2, zoomed_tilesize, HOUSE_INVALID,
                      getHDRuinFrame(pHDRuin->getInfo().frames));
    } else if (destroyedStructureTile != DestroyedStructure_None) {
        SDL_Texture* pDestroyedStructureTex = pGFXManager->getZoomedObjPic(ObjPic_DestroyedStructure, currentZoomlevel);
        SDL_Rect source2 = { destroyedStructureTile*zoomed_tilesize, 0, zoomed_tilesize, zoomed_tilesize };
        sdl3::renderTexture(renderer, pDestroyedStructureTex, &source2, &drawLocation);
    }

    // no old tracks and craters under structures
    if (bStructure || isFoggedByTeam(pLocalHouse->getTeamID()))
        return;

    source.y = 0;

    // tracks
    SDL_Texture* pTracks = pGFXManager->getZoomedObjPic(ObjPic_Terrain_Tracks, currentZoomlevel);
    const bool bHDTracks = (pGFXManager->getHDSprite(ObjPic_Terrain_Tracks) != nullptr);        // see blitGroundMarks()
    for (auto i = 0; (i < NUM_ANGLES) && !bHDTracks; i++) {
        const auto tracktime = static_cast<int>(currentGame->getGameCycleCount() - tracksCreationTime[i]);
        if ((tracksCreationTime[i] != 0) && (tracktime < TRACKSTIME)) {
            source.x = ((10 - i) % 8)*zoomed_tilesize;
            SDL_SetTextureAlphaMod(pTracks, std::min(255, 256 * (TRACKSTIME - tracktime) / TRACKSTIME));
            sdl3::renderTexture(renderer, pTracks, &source, &drawLocation);
        }
    }

    // damage
    for (const auto& damageItem : damage) {
        if (pGFXManager->getHDSprite((damageItem.damageType == Terrain_RockDamage) ? ObjPic_RockDamage : ObjPic_SandDamage) != nullptr)
            continue;       // see blitGroundMarks()

        source.x = damageItem.tile*zoomed_tilesize;
        SDL_Rect dest = { screenborder->world2screenX(damageItem.realPos.x) - zoomed_tilesize / 2,
            screenborder->world2screenY(damageItem.realPos.y) - zoomed_tilesize / 2,
            zoomed_tilesize,
            zoomed_tilesize };

        if (damageItem.damageType == Terrain_RockDamage) {
            sdl3::renderTexture(renderer, pGFXManager->getZoomedObjPic(ObjPic_RockDamage, currentZoomlevel), &source, &dest);
        }
        else {
            sdl3::renderTexture(renderer, pGFXManager->getZoomedObjPic(ObjPic_SandDamage, currentZoomlevel), &source, &drawLocation);
        }
    }
}

void Tile::blitGroundMarks(int xPos, int yPos) const {
    bool bTracks = false;
    for (const auto time : tracksCreationTime) {
        bTracks |= (time != 0);
    }
    if ((!bTracks && damage.empty()) || isHiddenForLocalTeam())
        return;

    // no old tracks and craters under structures
    if (hasANonInfantryGroundObject() && getNonInfantryGroundObject()->isAStructure())
        return;

    const auto zoomed_tilesize = world2zoomedWorld(TILESIZE);
    const auto centerX = xPos + zoomed_tilesize/2;
    const auto centerY = yPos + zoomed_tilesize/2;

    if (const HDSprite* pHDTracks = bTracks ? pGFXManager->getHDSprite(ObjPic_Terrain_Tracks) : nullptr) {
        for (auto i = 0; i < NUM_ANGLES; i++) {
            const auto tracktime = static_cast<int>(currentGame->getGameCycleCount() - tracksCreationTime[i]);
            if ((tracksCreationTime[i] != 0) && (tracktime < TRACKSTIME)) {
                pHDTracks->draw(renderer, 0.0f, centerX, centerY, zoomed_tilesize, HOUSE_INVALID, (10 - i) % 8,
                                static_cast<float>(TRACKSTIME - tracktime) / TRACKSTIME);
            }
        }
    }

    for (const auto& damageItem : damage) {
        const bool bRock = (damageItem.damageType == Terrain_RockDamage);
        const HDSprite* pHDCrater = pGFXManager->getHDSprite(bRock ? ObjPic_RockDamage : ObjPic_SandDamage);
        if (pHDCrater == nullptr)
            continue;

        // first half of the frames = small craters, second half = large ones; which one of them depends on the place
        const int variants = std::max(1, pHDCrater->getInfo().frames / 2);
        const bool bLarge = bRock ? (damageItem.tile >= RockDamage2) : (damageItem.tile >= SandDamage3);
        const int variant = (damageItem.realPos.x * 7 + damageItem.realPos.y * 13) % variants;
        pHDCrater->draw(renderer, 0.0f, screenborder->world2screenX(damageItem.realPos.x), screenborder->world2screenY(damageItem.realPos.y),
                        zoomed_tilesize, HOUSE_INVALID, (bLarge ? variants : 0) + variant);
    }
}

int Tile::getHDRuinFrame(int numFrames) const {
    if (numFrames < 21)
        return destroyedStructureTile;      // pack in the classic order

    // The classic numbers are shared by structures of different sizes, the tiles around tell them apart.
    // Frames: 0 wall, 1 1x1, 2-5 2x2, 6-11 3x2, 12-20 3x3
    const auto ruinAt = [this](int dx, int dy) {
        return currentGameMap->tileExists(location.x + dx, location.y + dy)
            ? currentGameMap->getTile(location.x + dx, location.y + dy)->getDestroyedStructureTile() : static_cast<int>(DestroyedStructure_None);
    };

    const int ruin = destroyedStructureTile;
    switch (ruin) {
        case DestroyedStructure_Wall:
            return 0;
        case Destroyed1x1Structure:
            return ((ruinAt(1, 0) == Destroyed2x2Structure_TopRight) || (ruinAt(0, 1) == Destroyed2x2Structure_BottomLeft)) ? 2 : 1;
        case Destroyed2x2Structure_TopRight:
        case Destroyed2x2Structure_BottomLeft:
        case Destroyed2x2Structure_BottomRight:
            return 3 + (ruin - Destroyed2x2Structure_TopRight);
        case Destroyed3x3Structure_TopLeft:
        case Destroyed3x3Structure_TopCenter:
        case Destroyed3x3Structure_TopRight:
            return 12 + (ruin - Destroyed3x3Structure_TopLeft);
        case Destroyed3x3Structure_CenterLeft:
        case Destroyed3x3Structure_CenterCenter:
        case Destroyed3x3Structure_CenterRight:
            return ((ruinAt(0, -1) == ruin - 3) ? 15 : 6) + (ruin - Destroyed3x3Structure_CenterLeft);
        default:
            return (((ruinAt(0, -1) == ruin - 3) && (ruinAt(0, -2) == ruin - 6)) ? 18 : 9) + (ruin - Destroyed3x3Structure_BottomLeft);
    }
}

bool Tile::isHiddenForLocalTeam() const {
    // HD sprites reach beyond their tile: units on unexplored tiles must not be drawn at all, otherwise their edges
    // would show next to the shroud. The classic graphics were fully covered by the shroud, so nothing changes there.
    const int teamID = pLocalHouse->getTeamID();
    return (!debug && !isExploredByTeam(teamID)) || isFoggedByTeam(teamID);
}

int Tile::getDrawnType() const {
    if((seenType < 0) || (seenType == type) || !settings.video.hdGraphics || !isFoggedByTeam(pLocalHouse->getTeamID())) {
        return type;
    }
    return seenType;
}

bool Tile::isWorldPosHiddenInHD(float worldX, float worldY) {
    if(!settings.video.hdGraphics || debug) {
        return false;
    }
    const int x = static_cast<int>(std::floor(worldX / TILESIZE));
    const int y = static_cast<int>(std::floor(worldY / TILESIZE));
    if(!currentGameMap->tileExists(x, y)) {
        return true;
    }
    return currentGameMap->getTile(x, y)->isHiddenForLocalTeam();
}

void Tile::blitUndergroundUnits(int xPos, int yPos) const {
    if (!hasAnUndergroundUnit() || isHiddenForLocalTeam())
        return;

    auto current = getUndergroundUnit();

    if (current->isVisible(pLocalHouse->getTeamID())) {
        if (location == current->getLocation()) {
            current->blitToScreen();
        }
    }
}

void Tile::blitDeadUnits(int xPos, int yPos) {
    if (isHiddenForLocalTeam())
        return;

    const auto zoomed_tile = world2zoomedWorld(TILESIZE);

    for (const auto& deadUnit : deadUnits) {
        SDL_Rect source = { 0, 0, zoomed_tile, zoomed_tile };
        SDL_Texture* pTexture = nullptr;
        switch (deadUnit.type) {
            case DeadUnit_Infantry: {
                pTexture = pGFXManager->getZoomedObjPic(ObjPic_DeadInfantry, deadUnit.house, currentZoomlevel);
                source.x = (deadUnit.timer < 1000 && deadUnit.onSand) ? zoomed_tile : 0;
            } break;

            case DeadUnit_Infantry_Squashed1: {
                pTexture = pGFXManager->getZoomedObjPic(ObjPic_DeadInfantry, deadUnit.house, currentZoomlevel);
                source.x = 4 * zoomed_tile;
            } break;

            case DeadUnit_Infantry_Squashed2: {
                pTexture = pGFXManager->getZoomedObjPic(ObjPic_DeadInfantry, deadUnit.house, currentZoomlevel);
                source.x = 5 * zoomed_tile;
            } break;

            case DeadUnit_Carrall: {
                pTexture = pGFXManager->getZoomedObjPic(ObjPic_DeadAirUnit, deadUnit.house, currentZoomlevel);
                if (deadUnit.onSand) {
                    source.x = (deadUnit.timer < 1000) ? 5 * zoomed_tile : 4 * zoomed_tile;
                }
                else {
                    source.x = 3 * zoomed_tile;
                }
            } break;

            case DeadUnit_Ornithopter: {
                pTexture = pGFXManager->getZoomedObjPic(ObjPic_DeadAirUnit, deadUnit.house, currentZoomlevel);
                if (deadUnit.onSand) {
                    source.x = (deadUnit.timer < 1000) ? 2 * zoomed_tile : zoomed_tile;
                }
                else {
                    source.x = 0;
                }
            } break;

            default:
                break;
        }

        // HD: DeadAirUnit has the classic order, DeadInfantry leaves out the two unused classic frames 2 and 3
        const bool bAirUnit = (deadUnit.type == DeadUnit_Carrall) || (deadUnit.type == DeadUnit_Ornithopter);
        const HDSprite* pHDSprite = (pTexture != nullptr) ? pGFXManager->getHDSprite(bAirUnit ? ObjPic_DeadAirUnit : ObjPic_DeadInfantry) : nullptr;
        if (pHDSprite != nullptr) {
            constexpr float FADE_CYCLES = 250.0f;
            const int classicFrame = source.x / zoomed_tile;
            const int frame = (!bAirUnit && (classicFrame >= 4)) ? (classicFrame - 2) : classicFrame;
            pHDSprite->draw(renderer, 0.0f, screenborder->world2screenX(deadUnit.realPos.x), screenborder->world2screenY(deadUnit.realPos.y),
                            zoomed_tile, deadUnit.house, frame, std::min(1.0f, deadUnit.timer / FADE_CYCLES));
            continue;
        }

        if (pTexture != nullptr) {
            SDL_Rect dest = { screenborder->world2screenX(deadUnit.realPos.x) - zoomed_tile / 2,
                screenborder->world2screenY(deadUnit.realPos.y) - zoomed_tile / 2,
                zoomed_tile,
                zoomed_tile };
            sdl3::renderTexture(renderer, pTexture, &source, &dest);
        }
    }
}

void Tile::getVisibleGroundUnits(std::vector<UnitBase*>& units) const {
    if (isHiddenForLocalTeam())
        return;

    const auto add = [&](Uint32 objectID) {
        auto pObject = currentGame->getObjectManager().getObject(objectID);
        if ((pObject != nullptr) && pObject->isAUnit() && pObject->isVisible(pLocalHouse->getTeamID()) && (location == pObject->getLocation())) {
            units.push_back(static_cast<UnitBase*>(pObject));
        }
    };
    for (const auto objectID : assignedInfantryList) {
        add(objectID);
    }
    for (const auto objectID : assignedNonInfantryGroundObjectList) {
        add(objectID);
    }
}

void Tile::blitInfantry(int xPos, int yPos) {
    if (isHiddenForLocalTeam())
        return;

    for (auto objectID : assignedInfantryList) {
        auto pInfantry = static_cast<InfantryBase*>(currentGame->getObjectManager().getObject(objectID));
        if (pInfantry == nullptr) {
            continue;
        }

        if (pInfantry->isVisible(pLocalHouse->getTeamID())) {
            if (location == pInfantry->getLocation()) {
                pInfantry->drawHDSelectionRing();
                HDSprite::setShadowsSeparate(!pInfantry->isOnStructure());
                pInfantry->blitToScreen();
            }
        }
    }
}

void Tile::blitNonInfantryGroundUnits(int xPos, int yPos) {
    if (isHiddenForLocalTeam())
        return;

    for (auto objectID : assignedNonInfantryGroundObjectList) {
        auto pObject = currentGame->getObjectManager().getObject(objectID);

        if (pObject->isAUnit() && pObject->isVisible(pLocalHouse->getTeamID())) {
            if (location == pObject->getLocation()) {
                static_cast<UnitBase*>(pObject)->drawHDSelectionRing();
                HDSprite::setShadowsSeparate(!static_cast<UnitBase*>(pObject)->isOnStructure());
                pObject->blitToScreen();
            }
        }
    }
}


void Tile::blitAirUnits(int xPos, int yPos) {
    for (auto objectID : assignedAirUnitList) {
        auto pAirUnit = static_cast<AirUnit*>(currentGame->getObjectManager().getObject(objectID));
        if (pAirUnit == nullptr) {
            continue;
        }

        if (!isHiddenForLocalTeam() || (pAirUnit->getOwner() == pLocalHouse)) {
            if (pAirUnit->isVisible(pLocalHouse->getTeamID())) {
                if (location == pAirUnit->getLocation()) {
                    pAirUnit->drawHDSelectionRing();
                    pAirUnit->blitToScreen();
                }
            }
        }
    }
}

void Tile::blitSelectionRects(int xPos, int yPos) const {
    if (isFoggedByTeam(pLocalHouse->getTeamID()))
        return;

    const auto blitObjectSelectionRect =
        [&](Uint32 objectID) {
        auto pObject = currentGame->getObjectManager().getObject(objectID);
        if (pObject == nullptr) {
            return;
        }

        // possibly draw selection rectangle multiple times, e.g. for structures
        if (pObject->isVisible(pLocalHouse->getTeamID())) {
            if (pObject->isSelected()) {
                pObject->drawSelectionBox();
            }

            if (pObject->isSelectedByOtherPlayer()) {
                pObject->drawOtherPlayerSelectionBox();
            }

            if (!pObject->isSelected() && objectID == HDUI::hoveredObjectID && HDUI::get() != nullptr) {
                pObject->drawHDHover();
            }
        }
    };

    // draw underground selection rectangles

    std::for_each(  assignedUndergroundUnitList.begin(),
                    assignedUndergroundUnitList.end(),
                    blitObjectSelectionRect);

    std::for_each(  assignedInfantryList.begin(),
                    assignedInfantryList.end(),
                    blitObjectSelectionRect);

    std::for_each(  assignedNonInfantryGroundObjectList.begin(),
                    assignedNonInfantryGroundObjectList.end(),
                    blitObjectSelectionRect);

    std::for_each(  assignedAirUnitList.begin(),
                    assignedAirUnitList.end(),
                    blitObjectSelectionRect);
}

void Tile::update_impl()
{
    deadUnits.erase(
        std::remove_if(std::begin(deadUnits), std::end(deadUnits),
            [](DEADUNITTYPE& dut)
            {
                if (0 == dut.timer)
                    return true;
                --dut.timer;
                return false;
            }),
        std::end(deadUnits));
}


void Tile::clearTerrain() {
    damage.clear();
    deadUnits.clear();
}

void Tile::setTrack(Uint8 direction) {
    if (type == Terrain_Sand || type == Terrain_Dunes || type == Terrain_Spice || type == Terrain_ThickSpice) {
        tracksCreationTime[direction] = currentGame->getGameCycleCount();
    }
}

void Tile::selectAllPlayersUnits(int houseID, ObjectBase** lastCheckedObject, ObjectBase** lastSelectedObject) {
    selectFilter(houseID, lastCheckedObject, lastSelectedObject,
        [](ObjectBase* obj) { return  obj->isAUnit() && obj->isRespondable(); });
}


void Tile::selectAllPlayersUnitsOfType(int houseID, int itemID, ObjectBase** lastCheckedObject, ObjectBase** lastSelectedObject) {
    selectFilter(houseID, lastCheckedObject, lastSelectedObject,
        [=](ObjectBase* obj) { return  obj->getItemID() == itemID; });
}

void Tile::unassignAirUnit(Uint32 objectID) {
    assignedAirUnitList.remove(objectID);
}

void Tile::unassignNonInfantryGroundObject(Uint32 objectID) {
    assignedNonInfantryGroundObjectList.remove(objectID);
    
    // Only increment revision if tile transitions from blocked to passable
    bool isNowPassable = assignedNonInfantryGroundObjectList.empty();
    
    if(currentGameMap != nullptr && isNowPassable) {
        // Tile just became passable (1 -> 0 units) - invalidate paths
        currentGameMap->incrementPathingRevision();
    }
}

void Tile::unassignUndergroundUnit(Uint32 objectID) {
    assignedUndergroundUnitList.remove(objectID);
}

void Tile::unassignInfantry(Uint32 objectID, int currentPosition) {
    assignedInfantryList.remove(objectID);
}

void Tile::unassignObject(Uint32 objectID) {
    if (hasInfantry()) unassignInfantry(objectID, -1);
    if (hasAnUndergroundUnit()) unassignUndergroundUnit(objectID);
    if (hasANonInfantryGroundObject()) unassignNonInfantryGroundObject(objectID);
    if (hasAnAirUnit()) unassignAirUnit(objectID);
}


void Tile::setType(int newType) {
    type = newType;
    destroyedStructureTile = DestroyedStructure_None;

    if (type == Terrain_Spice) {
        spice = currentGame->randomGen.rand(RANDOMSPICEMIN, RANDOMSPICEMAX);
    }
    else if (type == Terrain_ThickSpice) {
        spice = currentGame->randomGen.rand(RANDOMTHICKSPICEMIN, RANDOMTHICKSPICEMAX);
    }
    else if (type == Terrain_Dunes) {
    }
    else {
        spice = 0;

        if (isRock()) {
            sandRegion = NONE_ID;
            if (hasAnUndergroundUnit()) {
                auto iter = assignedUndergroundUnitList.begin();

                do {
                    ObjectBase* current = currentGame->getObjectManager().getObject(*iter);
                    ++iter;

                    if(current == nullptr)
                        continue;

                    unassignUndergroundUnit(current->getObjectID());
                    current->destroy();
                } while(iter != assignedUndergroundUnitList.end());
            }

            if (type == Terrain_Mountain) {
                if (hasANonInfantryGroundObject()) {
                    auto iter = assignedNonInfantryGroundObjectList.begin();

                    do {
                        ObjectBase* current = currentGame->getObjectManager().getObject(*iter);
                        ++iter;

                        if(current == nullptr)
                            continue;

                        unassignNonInfantryGroundObject(current->getObjectID());
                        current->destroy();
                    } while(iter != assignedNonInfantryGroundObjectList.end());
                }
            }
        }
    }

    currentGameMap->for_each(location.x, location.y, location.x + 4, location.y + 4, [](Tile &t) { t.clearTerrain(); });
}


void Tile::squash() const {
    if (!hasInfantry()) return;

    auto iter = assignedInfantryList.begin();
    do {
        InfantryBase* current = static_cast<InfantryBase*>(currentGame->getObjectManager().getObject(*iter));
        ++iter;

        if(current == nullptr)
            continue;

        current->squash();
    } while(iter != assignedInfantryList.end());
}


int Tile::getInfantryTeam() const {
    int team = INVALID;
    if (hasInfantry())
        team = getInfantry()->getOwner()->getTeamID();
    return team;
}


FixPoint Tile::harvestSpice() {
    const auto oldSpice = spice;

    if ((spice - HARVESTSPEED) >= 0) {
        spice -= HARVESTSPEED;
    }
    else {
        spice = 0;
    }

    if (oldSpice >= RANDOMTHICKSPICEMIN && spice < RANDOMTHICKSPICEMIN) {
        setType(Terrain_Spice);
    }

    if (oldSpice > 0 && spice == 0) {
        setType(Terrain_Sand);
    }

    return (oldSpice - spice);
}


void Tile::setSpice(FixPoint newSpice) {
    if (newSpice <= 0) {
        type = Terrain_Sand;
    }
    else if (newSpice >= RANDOMTHICKSPICEMIN) {
        type = Terrain_ThickSpice;
    }
    else {
        type = Terrain_Spice;
    }
    spice = newSpice;
}


AirUnit* Tile::getAirUnit() const {
    return dynamic_cast<AirUnit*>(currentGame->getObjectManager().getObject(assignedAirUnitList.front()));
}

ObjectBase* Tile::getGroundObject() const {
    if (hasANonInfantryGroundObject())
        return getNonInfantryGroundObject();
    else if (hasInfantry())
        return getInfantry();
    else
        return nullptr;
}

InfantryBase* Tile::getInfantry() const {
    return dynamic_cast<InfantryBase*>(currentGame->getObjectManager().getObject(assignedInfantryList.front()));
}

ObjectBase* Tile::getNonInfantryGroundObject() const {
    return currentGame->getObjectManager().getObject(assignedNonInfantryGroundObjectList.front());
}

UnitBase* Tile::getUndergroundUnit() const {
    return dynamic_cast<UnitBase*>(currentGame->getObjectManager().getObject(assignedUndergroundUnitList.front()));
}


/*ObjectBase* Tile::getInfantry(int i)
{
    int count;
    InfantryBase* infantry;
    assignedInfantry.reset();
    while (assignedInfantry.currentNotNull())
    {
        ((InfantryBase*)assignedInfantry.getCurrent())->squash();
        assignedInfantry.nextLink();
    }
    return assignedInfantry.removeElement();
}*/


ObjectBase* Tile::getObject() const {
    ObjectBase* temp = nullptr;
    if (hasAnAirUnit())
        temp = getAirUnit();
    else if (hasANonInfantryGroundObject())
        temp = getNonInfantryGroundObject();
    else if (hasInfantry())
        temp = getInfantry();
    else if (hasAnUndergroundUnit())
        temp = getUndergroundUnit();
    return temp;
}


ObjectBase* Tile::getObjectAt(int x, int y) const {
    ObjectBase* pObject = nullptr;
    if (hasAnAirUnit()) {
        pObject = getAirUnit();
    }
    else if (hasANonInfantryGroundObject()) {
        pObject = getNonInfantryGroundObject();
    }
    else if (hasInfantry()) {
        auto closestDistance = FixPt_MAX;
        const Coord atPos(x, y);

        for (const auto objectID : assignedInfantryList) {
            const auto pInfantry = dynamic_cast<InfantryBase*>(currentGame->getObjectManager().getObject(objectID));
            if (pInfantry == nullptr) {
                continue;
            }

            const auto centerPoint = pInfantry->getCenterPoint();
            const auto distance = distanceFrom(atPos, centerPoint);
            if (distance < closestDistance) {
                closestDistance = distance;
                pObject = pInfantry;
            }
        }
    }
    else if (hasAnUndergroundUnit()) {
        pObject = getUndergroundUnit();
    }

    return pObject;
}


ObjectBase* Tile::getObjectWithID(Uint32 objectID) const {
    for (Uint32 curObjectID : assignedInfantryList) {
        if (curObjectID == objectID) {
            return currentGame->getObjectManager().getObject(curObjectID);
        }
    }

    for (Uint32 curObjectID : assignedNonInfantryGroundObjectList) {
        if (curObjectID == objectID) {
            return currentGame->getObjectManager().getObject(curObjectID);
        }
    }

    for (Uint32 curObjectID : assignedUndergroundUnitList) {
        if (curObjectID == objectID) {
            return currentGame->getObjectManager().getObject(curObjectID);
        }
    }
    for (Uint32 curObjectID : assignedAirUnitList) {
        if (curObjectID == objectID) {
            return currentGame->getObjectManager().getObject(curObjectID);
        }
    }

    return nullptr;
}

void Tile::triggerSpiceBloom(House* pTrigger) {
    if (!isSpiceBloom()) return;

    //a spice bloom
    soundPlayer->playSoundAt(Sound_Bloom, getLocation());
    screenborder->shakeScreen(18);
    if (pTrigger == pLocalHouse) {
        soundPlayer->playVoice(BloomLocated, pLocalHouse->getHouseID());
    }

    setType(Terrain_Spice); // Set this tile to spice first
    currentGameMap->createSpiceField(location, 5);

    const auto realLocation = location * TILESIZE + Coord(TILESIZE / 2, TILESIZE / 2);

    if (damage.size() < DAMAGE_PER_TILE) {
        DAMAGETYPE newDamage;
        newDamage.tile = SandDamage1;
        newDamage.damageType = Terrain_SandDamage;
        newDamage.realPos = realLocation;

        damage.push_back(newDamage);
    }

    currentGame->getExplosionList().push_back(new Explosion(Explosion_SpiceBloom, realLocation, pTrigger->getHouseID()));
}

void Tile::triggerSpecialBloom(House* pTrigger) {
    if (!isSpecialBloom()) return;

    setType(Terrain_Sand);

    switch (currentGame->randomGen.rand(0, 3)) {
        case 0: {
            // the player gets an randomly choosen amount of credits between 150 and 400
            pTrigger->addCredits(currentGame->randomGen.rand(150, 400), false);
        } break;

        case 1: {
            // The house gets a Trike for free. It spawns beside the special bloom.
            auto pNewUnit = pTrigger->createUnit(Unit_Trike);
            if (pNewUnit != nullptr) {
                const auto spot = currentGameMap->findDeploySpot(pNewUnit, location, currentGame->randomGen);
                pNewUnit->deploy(spot);
            }
        } break;

        case 2: {
            // One of the AI players on the map (one that has at least one unit) gets a Trike for free. It spawns beside the special bloom.
            int numCandidates = 0;
            for (int i = 0; i < NUM_HOUSES; i++) {
                const auto pHouse = currentGame->getHouse(i);
                if (pHouse != nullptr && pHouse->getTeamID() != pTrigger->getTeamID() && pHouse->getNumUnits() > 0) {
                    numCandidates++;
                }
            }

            if (numCandidates == 0) {
                break;
            }

            int candidate = currentGame->randomGen.rand(0, numCandidates - 1);

            House* pEnemyHouse = nullptr;
            for (int i = 0; i < NUM_HOUSES; i++) {
                const auto pHouse = currentGame->getHouse(i);
                if (pHouse != nullptr && pHouse->getTeamID() != pTrigger->getTeamID() && pHouse->getNumUnits() > 0) {
                    if (candidate == 0) {
                        pEnemyHouse = pHouse;
                        break;
                    }
                    candidate--;
                }
            }

            if(pEnemyHouse) {
                const auto pNewUnit = pEnemyHouse->createUnit(Unit_Trike);
                if (pNewUnit != nullptr) {
                    const auto spot = currentGameMap->findDeploySpot(pNewUnit, location, currentGame->randomGen);
                    pNewUnit->deploy(spot);
                }
            }

        } break;

        case 3:
        default: {
            // One of the AI players on the map (one that has at least one unit) gets an Infantry unit (3 Soldiers) for free. The spawn beside the special bloom.
            int numCandidates = 0;
            for (int i = 0; i < NUM_HOUSES; i++) {
                const auto pHouse = currentGame->getHouse(i);
                if (pHouse != nullptr && pHouse->getTeamID() != pTrigger->getTeamID() && pHouse->getNumUnits() > 0) {
                    numCandidates++;
                }
            }

            if (numCandidates == 0) {
                break;
            }

            int candidate = currentGame->randomGen.rand(0, numCandidates - 1);

            House* pEnemyHouse = nullptr;
            for (int i = 0; i < NUM_HOUSES; i++) {
                const auto pHouse = currentGame->getHouse(i);
                if (pHouse != nullptr && pHouse->getTeamID() != pTrigger->getTeamID() && pHouse->getNumUnits() > 0) {
                    if (candidate == 0) {
                        pEnemyHouse = pHouse;
                        break;
                    }
                    candidate--;
                }
            }

            if(pEnemyHouse) {
                for (int i = 0; i < 3; i++) {
                    const auto pNewUnit = pEnemyHouse->createUnit(Unit_Soldier);
                    if (pNewUnit != nullptr) {
                        const auto spot = currentGameMap->findDeploySpot(pNewUnit, location, currentGame->randomGen);
                        pNewUnit->deploy(spot);
                    }
                }
            }
        } break;
    }
}

bool Tile::hasAStructure() const {
    if (!hasANonInfantryGroundObject()) {
        return false;
    }

    const auto pObject = currentGame->getObjectManager().getObject(assignedNonInfantryGroundObjectList.front());
    return ((pObject != nullptr) && pObject->isAStructure());
}

bool Tile::isExploredByTeam(int teamID) const {
    for (auto h = 0; h < NUM_HOUSES; h++) {
        const auto* pHouse = currentGame->getHouse(h);
        if ((pHouse != nullptr) && (pHouse->getTeamID() == teamID)) {
            if(isExploredByHouse(h)) {
                return true;
            }
        }
    }
    return false;
}

bool Tile::isFoggedByHouse(int houseID) const noexcept {
    if (debug)
        return false;

    if (currentGame->getGameInitSettings().getGameOptions().fogOfWar == false) {
        return false;
    }

    return (currentGame->getGameCycleCount() - lastAccess[houseID]) >= FOGTIME;
}

bool Tile::isFoggedByTeam(int teamID) const noexcept {
    if (debug)
        return false;

    if (currentGame->getGameInitSettings().getGameOptions().fogOfWar == false) {
        return false;
    }

    for (auto h = 0; h < NUM_HOUSES; h++) {
        const auto* pHouse = currentGame->getHouse(h);
        if ((pHouse != nullptr) && (pHouse->getTeamID() == teamID)) {
            if((currentGame->getGameCycleCount() - lastAccess[h]) < FOGTIME) {
                return false;
            }
        }
    }

    return true;
}

Uint32 Tile::getRadarColor(House* pHouse, bool radar) {
    if (!isExploredByTeam(pHouse->getTeamID()) && !debug) {
        return COLOR_BLACK;
    }

    if (isFoggedByTeam(pHouse->getTeamID()) && radar) {
        return fogColor;
    }

    auto pObject = getObject();
    if (pObject != nullptr) {
        Uint32 color;

        if (pObject->getItemID() == Unit_Sandworm) {
            color = COLOR_WHITE;
        }
        else {
            switch (pObject->getOwner()->getHouseID()) {
            case HOUSE_HARKONNEN:   color = SDL2RGB(palette[PALCOLOR_HARKONNEN]);  break;
            case HOUSE_ATREIDES:    color = SDL2RGB(palette[PALCOLOR_ATREIDES]);   break;
            case HOUSE_ORDOS:       color = SDL2RGB(palette[PALCOLOR_ORDOS]);      break;
            case HOUSE_FREMEN:      color = SDL2RGB(getHouseRampColor(PALCOLOR_FREMEN));     break;
            case HOUSE_SARDAUKAR:   color = SDL2RGB(palette[PALCOLOR_SARDAUKAR]);  break;
            case HOUSE_MERCENARY:   color = SDL2RGB(getHouseRampColor(PALCOLOR_MERCENARY));  break;
            default:                color = COLOR_BLACK;                           break;
            }
        }

        if (pObject->isAUnit()) {
            fogColor = getColorByTerrainType(getType());
        }
        else {
            fogColor = color;
        }

        // units and structures of the enemy are not visible if no radar
        if (!radar && !debug && (pObject->getOwner()->getTeamID() != pHouse->getTeamID())) {
            return COLOR_BLACK;
        }

        return color;
    }

    fogColor = getColorByTerrainType(getType());

    if (!radar && !debug) {
        return COLOR_BLACK;
    }

    return fogColor;
}

int Tile::getTerrainTile() const {
    auto terrainType = type;
    if (terrainType == Terrain_ThickSpice) {
        // check if we are surrounded by spice/thick spice
        bool up = (currentGameMap->tileExists(location.x, location.y - 1) == false) || (currentGameMap->getTile(location.x, location.y - 1)->isSpice() == true);
        bool right = (currentGameMap->tileExists(location.x + 1, location.y) == false) || (currentGameMap->getTile(location.x + 1, location.y)->isSpice() == true);
        bool down = (currentGameMap->tileExists(location.x, location.y + 1) == false) || (currentGameMap->getTile(location.x, location.y + 1)->isSpice() == true);
        bool left = (currentGameMap->tileExists(location.x - 1, location.y) == false) || (currentGameMap->getTile(location.x - 1, location.y)->isSpice() == true);

        if (!up || !right || !down || !left) {
            // to avoid graphical glitches (there is no tile for thick spice next to a non-spice tile) we draw this tile as normal spice
            terrainType = Terrain_Spice;
        }
    }

    switch (terrainType) {
    case Terrain_Slab: {
        return TerrainTile_Slab;
    } break;

    case Terrain_Sand: {
        return TerrainTile_Sand;
    } break;

    case Terrain_Rock: {
        // determine which surrounding tiles are rock
        bool up = (currentGameMap->tileExists(location.x, location.y - 1) == false) || (currentGameMap->getTile(location.x, location.y - 1)->isRock() == true);
        bool right = (currentGameMap->tileExists(location.x + 1, location.y) == false) || (currentGameMap->getTile(location.x + 1, location.y)->isRock() == true);
        bool down = (currentGameMap->tileExists(location.x, location.y + 1) == false) || (currentGameMap->getTile(location.x, location.y + 1)->isRock() == true);
        bool left = (currentGameMap->tileExists(location.x - 1, location.y) == false) || (currentGameMap->getTile(location.x - 1, location.y)->isRock() == true);

        return TerrainTile_Rock + (((int)up) | (right << 1) | (down << 2) | (left << 3));
    } break;

    case Terrain_Dunes: {
        // determine which surrounding tiles are dunes
        bool up = (currentGameMap->tileExists(location.x, location.y - 1) == false) || (currentGameMap->getTile(location.x, location.y - 1)->getType() == Terrain_Dunes);
        bool right = (currentGameMap->tileExists(location.x + 1, location.y) == false) || (currentGameMap->getTile(location.x + 1, location.y)->getType() == Terrain_Dunes);
        bool down = (currentGameMap->tileExists(location.x, location.y + 1) == false) || (currentGameMap->getTile(location.x, location.y + 1)->getType() == Terrain_Dunes);
        bool left = (currentGameMap->tileExists(location.x - 1, location.y) == false) || (currentGameMap->getTile(location.x - 1, location.y)->getType() == Terrain_Dunes);

        return TerrainTile_Dunes + (((int)up) | (right << 1) | (down << 2) | (left << 3));
    } break;

    case Terrain_Mountain: {
        // determine which surrounding tiles are mountains
        bool up = (currentGameMap->tileExists(location.x, location.y - 1) == false) || (currentGameMap->getTile(location.x, location.y - 1)->isMountain() == true);
        bool right = (currentGameMap->tileExists(location.x + 1, location.y) == false) || (currentGameMap->getTile(location.x + 1, location.y)->isMountain() == true);
        bool down = (currentGameMap->tileExists(location.x, location.y + 1) == false) || (currentGameMap->getTile(location.x, location.y + 1)->isMountain() == true);
        bool left = (currentGameMap->tileExists(location.x - 1, location.y) == false) || (currentGameMap->getTile(location.x - 1, location.y)->isMountain() == true);

        return TerrainTile_Mountain + (((int)up) | (right << 1) | (down << 2) | (left << 3));
    } break;

    case Terrain_Spice: {
        // determine which surrounding tiles are spice
        bool up = (currentGameMap->tileExists(location.x, location.y - 1) == false) || (currentGameMap->getTile(location.x, location.y - 1)->isSpice() == true);
        bool right = (currentGameMap->tileExists(location.x + 1, location.y) == false) || (currentGameMap->getTile(location.x + 1, location.y)->isSpice() == true);
        bool down = (currentGameMap->tileExists(location.x, location.y + 1) == false) || (currentGameMap->getTile(location.x, location.y + 1)->isSpice() == true);
        bool left = (currentGameMap->tileExists(location.x - 1, location.y) == false) || (currentGameMap->getTile(location.x - 1, location.y)->isSpice() == true);

        return TerrainTile_Spice + (((int)up) | (right << 1) | (down << 2) | (left << 3));
    } break;

    case Terrain_ThickSpice: {
        // determine which surrounding tiles are thick spice
        bool up = (currentGameMap->tileExists(location.x, location.y - 1) == false) || (currentGameMap->getTile(location.x, location.y - 1)->getType() == Terrain_ThickSpice);
        bool right = (currentGameMap->tileExists(location.x + 1, location.y) == false) || (currentGameMap->getTile(location.x + 1, location.y)->getType() == Terrain_ThickSpice);
        bool down = (currentGameMap->tileExists(location.x, location.y + 1) == false) || (currentGameMap->getTile(location.x, location.y + 1)->getType() == Terrain_ThickSpice);
        bool left = (currentGameMap->tileExists(location.x - 1, location.y) == false) || (currentGameMap->getTile(location.x - 1, location.y)->getType() == Terrain_ThickSpice);

        return TerrainTile_ThickSpice + (((int)up) | (right << 1) | (down << 2) | (left << 3));
    } break;

    case Terrain_SpiceBloom: {
        return TerrainTile_SpiceBloom;
    } break;

    case Terrain_SpecialBloom: {
        return TerrainTile_SpecialBloom;
    } break;

    default: {
        THROW(std::runtime_error, "Tile::getTerrainTile(): Invalid terrain type");
    } break;
    }
}

int Tile::getHideTile(int teamID) const {
    // are all surrounding tiles explored?
    if (((currentGameMap->tileExists(location.x, location.y - 1) == false) || (currentGameMap->getTile(location.x, location.y - 1)->isExploredByTeam(teamID) == true))
        && ((currentGameMap->tileExists(location.x + 1, location.y) == false) || (currentGameMap->getTile(location.x + 1, location.y)->isExploredByTeam(teamID) == true))
        && ((currentGameMap->tileExists(location.x, location.y + 1) == false) || (currentGameMap->getTile(location.x, location.y + 1)->isExploredByTeam(teamID) == true))
        && ((currentGameMap->tileExists(location.x - 1, location.y) == false) || (currentGameMap->getTile(location.x - 1, location.y)->isExploredByTeam(teamID) == true))) {
        return 0;
    }

    // determine what tiles are unexplored
    bool up = (currentGameMap->tileExists(location.x, location.y - 1) == false) || (currentGameMap->getTile(location.x, location.y - 1)->isExploredByTeam(teamID) == false);
    bool right = (currentGameMap->tileExists(location.x + 1, location.y) == false) || (currentGameMap->getTile(location.x + 1, location.y)->isExploredByTeam(teamID) == false);
    bool down = (currentGameMap->tileExists(location.x, location.y + 1) == false) || (currentGameMap->getTile(location.x, location.y + 1)->isExploredByTeam(teamID) == false);
    bool left = (currentGameMap->tileExists(location.x - 1, location.y) == false) || (currentGameMap->getTile(location.x - 1, location.y)->isExploredByTeam(teamID) == false);

    return (((int)up) | (right << 1) | (down << 2) | (left << 3));
}

int Tile::getFogTile(int teamID) const {
    // are all surrounding tiles fogged?
    if (((currentGameMap->tileExists(location.x, location.y - 1) == false) || (currentGameMap->getTile(location.x, location.y - 1)->isFoggedByTeam(teamID) == false))
        && ((currentGameMap->tileExists(location.x + 1, location.y) == false) || (currentGameMap->getTile(location.x + 1, location.y)->isFoggedByTeam(teamID) == false))
        && ((currentGameMap->tileExists(location.x, location.y + 1) == false) || (currentGameMap->getTile(location.x, location.y + 1)->isFoggedByTeam(teamID) == false))
        && ((currentGameMap->tileExists(location.x - 1, location.y) == false) || (currentGameMap->getTile(location.x - 1, location.y)->isFoggedByTeam(teamID) == false))) {
        return 0;
    }

    // determine what tiles are fogged
    bool up = (currentGameMap->tileExists(location.x, location.y - 1) == false) || (currentGameMap->getTile(location.x, location.y - 1)->isFoggedByTeam(teamID) == true);
    bool right = (currentGameMap->tileExists(location.x + 1, location.y) == false) || (currentGameMap->getTile(location.x + 1, location.y)->isFoggedByTeam(teamID) == true);
    bool down = (currentGameMap->tileExists(location.x, location.y + 1) == false) || (currentGameMap->getTile(location.x, location.y + 1)->isFoggedByTeam(teamID) == true);
    bool left = (currentGameMap->tileExists(location.x - 1, location.y) == false) || (currentGameMap->getTile(location.x - 1, location.y)->isFoggedByTeam(teamID) == true);

    return (((int)up) | (right << 1) | (down << 2) | (left << 3));
}

template<typename Pred>
void Tile::selectFilter(int houseID, ObjectBase** lastCheckedObject, ObjectBase** lastSelectedObject, Pred&& predicate)
{
    auto changed = false;
    ObjectBase* obj = nullptr;
    ObjectBase* last_selected = nullptr;

    const auto selectUnit = [&](Uint32 objectID) {
                                obj = currentGame->getObjectManager().getObject(objectID);

                                if (obj->isSelected() || houseID != obj->getOwner()->getHouseID())
                                    return;

                                if (!predicate(obj))
                                    return;

                                obj->setSelected(true);

                                if (currentGame->getSelectedList().insert(obj->getObjectID()).second)
                                    changed = true;

                                last_selected = obj;
                            };

    std::for_each(  assignedInfantryList.begin(),
                    assignedInfantryList.end(),
                    selectUnit);

    std::for_each(  assignedNonInfantryGroundObjectList.begin(),
                    assignedNonInfantryGroundObjectList.end(),
                    selectUnit);

    std::for_each(  assignedUndergroundUnitList.begin(),
                    assignedUndergroundUnitList.end(),
                    selectUnit);

    std::for_each(  assignedAirUnitList.begin(),
                    assignedAirUnitList.end(),
                    selectUnit);

    if (changed)
        currentGame->selectionChanged();

    if (obj)
        *lastCheckedObject = obj;

    if (last_selected)
        *lastSelectedObject = last_selected;
}
