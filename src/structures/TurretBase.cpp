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

#include <structures/TurretBase.h>

#include <globals.h>

#include <Game.h>
#include <Map.h>
#include <House.h>
#include <Bullet.h>
#include <SoundPlayer.h>

#include <players/HumanPlayer.h>

#include <FileClasses/GFXManager.h>
#include <FileClasses/HDSprite.h>

#include <cmath>

namespace {
const FixPoint kRocketTurretFireTolerance = 15.0_fix / 45.0_fix; // ~15 degrees in turret-angle units
const FixPoint kHalfCircle = 4_fix;  // 8 directions => half-circle is 4 units
const FixPoint kFullCircle = 8_fix;
}

TurretBase::TurretBase(House* newOwner) : StructureBase(newOwner)
{
    TurretBase::init();

    angle = currentGame->randomGen.rand(0, 7);
    drawnAngle = lround(angle);

    // BUG FIX: Stagger initial scans so not all turrets scan on first frame
    // Use objectID for deterministic staggering (no randomness needed for multiplayer)
    findTargetTimer = objectID % 50;  // 0-49 cycle stagger based on object ID
    weaponTimer = 0;
}

TurretBase::TurretBase(InputStream& stream) : StructureBase(stream) {
    TurretBase::init();

    findTargetTimer = stream.readSint32();
    weaponTimer = stream.readSint32();
}

void TurretBase::init() {
    attackSound = Sound_Gun;
    bulletType = Bullet_ShellTurret;

    structureSize.x = 1;
    structureSize.y = 1;

    canAttackStuff = true;
    attackMode = AREAGUARD;
}

TurretBase::~TurretBase() = default;

void TurretBase::save(OutputStream& stream) const {
    StructureBase::save(stream);

    stream.writeSint32(findTargetTimer);
    stream.writeSint32(weaponTimer);
}

void TurretBase::updateStructureSpecificStuff() {
    if(target && (target.getObjPointer() != nullptr)) {
        if(!canAttack(target.getObjPointer()) || !targetInWeaponRange()) {
            // MULTIPLAYER-SAFE: Track when turret loses ornithopter target
            if(getItemID() == Structure_RocketTurret && target.getObjPointer()->getItemID() == Unit_Ornithopter) {
                currentGame->combatStats.rocketTurretLosesOrniTarget++;
            }
            
            setTarget(nullptr);
            // BUG FIX: Reset timer when losing target to prevent immediate rescan spam
            // Use deterministic stagger based on objectID for multiplayer sync
            if(findTargetTimer < 25) {
                findTargetTimer = 25 + (objectID % 15);  // 25-39 cycles, deterministic per turret
            }
        } else if(targetInWeaponRange()) {
            Coord closestPoint = target.getObjPointer()->getClosestPoint(location);
            int wantedAngle = destinationDrawnAngle(location, closestPoint);

            if(angle != wantedAngle) {
                // turn
                FixPoint  angleLeft = 0;
                FixPoint  angleRight = 0;

                if(angle > wantedAngle) {
                    angleRight = angle - wantedAngle;
                    angleLeft = FixPoint::abs(NUM_ANGLES-angle)+wantedAngle;
                }
                else if(angle < wantedAngle) {
                    angleRight = FixPoint::abs(NUM_ANGLES-wantedAngle) + angle;
                    angleLeft = wantedAngle - angle;
                }

                if(angleLeft <= angleRight) {
                    turnLeft();
                } else {
                    turnRight();
                }
            }

            bool shouldFire = false;
            if(bulletType == Bullet_TurretRocket) {
                FixPoint desiredAngle = FixPoint(wantedAngle);
                FixPoint angleDelta = FixPoint::abs(angle - desiredAngle);
                if(angleDelta > kHalfCircle) {
                    angleDelta = kFullCircle - angleDelta;
                }
                if(angleDelta <= kRocketTurretFireTolerance) {
                    shouldFire = true;
                }
                
                // MULTIPLAYER-SAFE: Track firing opportunities for rocket turrets vs ornithopters
                if(getItemID() == Structure_RocketTurret && target.getObjPointer()->getItemID() == Unit_Ornithopter) {
                    if(shouldFire) {
                        currentGame->combatStats.orniInRangeCorrectAngle++;
                    } else {
                        currentGame->combatStats.orniInRangeButWrongAngle++;
                    }
                }
            } else if(drawnAngle == wantedAngle) {
                shouldFire = true;
            }

            if(shouldFire) {
                attack();
            }

        } else {
            setTarget(nullptr);
            // BUG FIX: Reset timer when target moves out of range
            // Use deterministic stagger based on objectID for multiplayer sync
            if(findTargetTimer < 25) {
                findTargetTimer = 25 + (objectID % 15);  // 25-39 cycles, deterministic per turret
            }
        }
    } else if((attackMode != STOP) && (findTargetTimer == 0)) {
        // Measure turret target scan performance
        const Uint64 scanStart = SDL_GetPerformanceCounter();
        const ObjectBase* newTarget = findTarget();
        
        // MULTIPLAYER-SAFE: Track stats unconditionally (doesn't affect game logic)
        if(getItemID() == Structure_RocketTurret && newTarget && newTarget->getItemID() == Unit_Ornithopter) {
            currentGame->combatStats.rocketTurretTargetsOrni++;
        }
        
        setTarget(newTarget);
        const Uint64 scanEnd = SDL_GetPerformanceCounter();
        
        // Record timing to Game's performance tracking system
        const double scanMs = currentGame->getElapsedMs(scanStart, scanEnd);
        currentGame->frameTiming.turretScanMsThisFrame += scanMs;
        currentGame->frameTiming.turretScansThisFrame++;
        
        // Scan every ~1 second at default speed (16ms/cycle) with deterministic stagger
        // Base: 50 cycles, Stagger: 0-19 cycles per turret (based on objectID)
        // Result: 50-69 cycle intervals, averages to ~59.5 cycles = 0.95 seconds
        findTargetTimer = 50 + (objectID % 20);
    }

    if(findTargetTimer > 0) {
        findTargetTimer--;
    }

    if(weaponTimer > 0) {
        weaponTimer--;
    }
}

void TurretBase::handleActionCommand(int xPos, int yPos) {
    if(currentGameMap->tileExists(xPos, yPos)) {
        ObjectBase* tempTarget = currentGameMap->getTile(xPos, yPos)->getObject();
        currentGame->getCommandManager().addCommand(Command(pLocalPlayer->getPlayerID(), CMD_TURRET_ATTACKOBJECT,objectID,tempTarget->getObjectID()));

    }
}

void TurretBase::doAttackObject(Uint32 targetObjectID) {
    const ObjectBase* pObject = currentGame->getObjectManager().getObject(targetObjectID);
    doAttackObject(pObject);
}

void TurretBase::doAttackObject(const ObjectBase* pObject) {
    if(pObject == nullptr) {
        return;
    }

    setDestination(INVALID_POS,INVALID_POS);
    setTarget(pObject);
    setForced(true);
}

void TurretBase::handleDamage(int damage, Uint32 damagerID, House* damagerOwner) {
    // Call base class damage handling
    ObjectBase::handleDamage(damage, damagerID, damagerOwner);
    
    // If turret doesn't have a target, scan soon (but not immediately to prevent spam)
    // This allows turrets to retaliate quickly when attacked
    if(!target && findTargetTimer > 10) {
        findTargetTimer = 10;  // Scan in 10 cycles = quick response to damage
    }
}

void TurretBase::turnLeft() {
    angle += currentGame->objectData.data[itemID][originalHouseID].turnspeed;
    if (angle >= 7.5_fix)    //must keep drawnangle between 0 and 7
        angle -= 8;
    drawnAngle = lround(angle);
    curAnimFrame = firstAnimFrame = lastAnimFrame = ((10-drawnAngle) % 8) + 2;
}

void TurretBase::turnRight() {
    angle -= currentGame->objectData.data[itemID][originalHouseID].turnspeed;
    if(angle < -0.5_fix) {
        //must keep angle between 0 and 7
        angle += 8;
    }
    drawnAngle = lround(angle);
    curAnimFrame = firstAnimFrame = lastAnimFrame = ((10-drawnAngle) % 8) + 2;
}

const HDSprite* TurretBase::getHDGunSprite() const {
    return pGFXManager->getHDSprite((itemID == Structure_RocketTurret) ? "RocketTurret_Gun" : "GunTurret_Gun");
}

const HDSprite* TurretBase::getHDStructureSprite() const {
    if(getConstructionSiteFrame() >= 0) {
        if(const HDSprite* pSite = getHDConstructionSite()) {
            return pSite;
        }
    }
    return (getHDGunSprite() != nullptr) ? pGFXManager->getHDSprite((itemID == Structure_RocketTurret) ? "RocketTurret_Base" : "GunTurret_Base") : nullptr;
}

float TurretBase::getHDGunAngle() const {
    if(fogged) {
        return static_cast<float>((12 - lastVisibleFrame) % NUM_ANGLES);     // reverse of the classic frame, see turnLeft()
    }
    const float simulationAngle = angle.toFloat();
    if(!shotFired || (currentGame->getGameCycleCount() - shotCycle > static_cast<Uint32>(getWeaponReloadTime() + MILLI2CYCLES(1000)))) {
        return simulationAngle;
    }
    // further away the turret has turned to something else
    const float difference = std::abs(std::remainder(shotAngle - simulationAngle, static_cast<float>(NUM_ANGLES)));
    return (difference <= 1.0f) ? shotAngle : simulationAngle;
}

float TurretBase::getDrawnDirection() const {
    const HDSprite* pGun = getHDGunSprite();
    if(pGun == nullptr) {
        return static_cast<float>(drawnAngle) * 6.2831853f / NUM_ANGLES;
    }
    const int directions = pGun->getInfo().directions;
    return static_cast<float>(HDSpriteUtil::directionForAngle(getHDGunAngle(), directions)) * 6.2831853f / static_cast<float>(directions);
}

void TurretBase::drawHDTop(int screenX, int screenY, int tilePixels) const {
    if(const HDSprite* pGun = getHDGunSprite()) {
        pGun->drawShadow(renderer, getHDGunAngle(), screenX + lround(0.12f * tilePixels), screenY + lround(0.04f * tilePixels), tilePixels, 0, 0.45f);
        pGun->draw(renderer, getHDGunAngle(), screenX, screenY, tilePixels, getOwner()->getHouseID());
    }
}

SDL_FPoint TurretBase::getMuzzleOffset() const {
    if(const HDSprite* pGun = getHDGunSprite()) {
        const HDSpriteInfo& info = pGun->getInfo();
        if(info.muzzleForward > 0.0f) {
            // at close range the rocket turret shoots shells out of its cannon
            const bool bCannon = (bulletType == Bullet_TurretRocket) && (shotBulletID == Bullet_ShellTurret) && (info.cannonForward > 0.0f);
            const SDL_FPoint muzzle = bCannon ? HDSpriteUtil::cannonOffset(info, getHDGunAngle())
                                              : HDSpriteUtil::muzzleOffset(info, getHDGunAngle(), shotBarrel);
            return { muzzle.x * TILESIZE, muzzle.y * TILESIZE };
        }
    }

    constexpr float BARREL_LENGTH = 0.42f * TILESIZE;       // the classic barrels end just inside the tile
    const float direction = getDrawnDirection();
    return { BARREL_LENGTH * std::cos(direction), -BARREL_LENGTH * std::sin(direction) };
}

void TurretBase::showShot(Bullet* pBullet, const Coord& target) {
    shotFired = true;
    shotCycle = currentGame->getGameCycleCount();
    shotBulletID = pBullet->getBulletID();
    shotBarrel = -shotBarrel;
    shotAngle = destinationAngleRad(getCenterPoint(), target).toFloat() * static_cast<float>(NUM_ANGLES) / 6.2831853f;
    if(ParticleSystem::isEnabled()) {
        const SDL_FPoint muzzle = getMuzzleOffset();
        const Coord center = getCenterPoint();
        pBullet->setMuzzleOffset(muzzle.x, muzzle.y);
        currentGame->getParticleSystem().addMuzzleSmoke(shotBulletID, center.x + muzzle.x, center.y + muzzle.y, shotCycle);
    }
}

void TurretBase::blitToScreen() {
    StructureBase::blitToScreen();
    if(shotFired && !fogged) {
        const SDL_FPoint muzzle = getMuzzleOffset();
        const Coord center = getCenterPoint();
        currentGame->getParticleSystem().showMuzzleFlash(shotBulletID, center.x + muzzle.x, center.y + muzzle.y,
                                                         getDrawnDirection(), shotCycle,
                                                         currentGame->getGameCycleCount());
    }
}

void TurretBase::attack() {
    if((weaponTimer == 0) && (target.getObjPointer() != nullptr)) {
        Coord centerPoint = getCenterPoint();
        ObjectBase* pObject = target.getObjPointer();
        Coord targetCenterPoint = pObject->getClosestCenterPoint(location);

        bulletList.push_back( new Bullet( objectID, &centerPoint, &targetCenterPoint,bulletType,
                                               currentGame->objectData.data[itemID][originalHouseID].weapondamage,
                                               pObject->isAFlyingUnit(),
                                               pObject) );
        showShot(bulletList.back(), targetCenterPoint);

        currentGameMap->viewMap(pObject->getOwner()->getHouseID(), location, 2);
        soundPlayer->playSoundAt(attackSound, location);
        weaponTimer = getWeaponReloadTime();
    }
}
