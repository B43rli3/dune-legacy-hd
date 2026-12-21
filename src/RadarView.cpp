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
#include <RadarView.h>
#include <misc/MemoryLog.h>

#include <HDUI.h>

#include <globals.h>

#include <FileClasses/GFXManager.h>
#include <FileClasses/HDTerrain.h>

#include <Game.h>
#include <Map.h>
#include <House.h>
#include <ScreenBorder.h>
#include <Tile.h>
#include <ObjectBase.h>
#include <units/UnitBase.h>
#include <sand.h>
#include <SoundPlayer.h>

#include <globals.h>

#include <misc/draw_util.h>


RadarView::RadarView()
 : RadarViewBase(), currentRadarMode(RadarMode::RadarOff), animFrame(NUM_STATIC_FRAMES - 1), animCounter(NUM_STATIC_FRAME_TIME)
{
    radarStaticAnimation = pGFXManager->getUIGraphic(UI_RadarAnimation);

    radarSurface = sdl2::surface_ptr{ sdl3::createRGBSurface(0, 128, 128, SCREEN_BPP, RMASK, GMASK, BMASK, AMASK) };
    if(radarSurface == nullptr) {
        THROW(std::runtime_error, "RadarView::RadarView(): Cannot create new surface!");
    }
    SDL_FillSurfaceRect(radarSurface.get(), nullptr, COLOR_BLACK);

    radarTexture = sdl2::texture_ptr{ MemoryLog::track(MemoryLog::Category::Other, SDL_CreateTexture(renderer, SCREEN_FORMAT, SDL_TEXTUREACCESS_STREAMING, 128, 128)) };

    // HD look: a real mini map from the HD terrain. Tiles the local team never saw stay black (nothing is drawn for them,
    // so not even the soft fog edge can give away the terrain); fogged tiles show what was seen last, a little darker.
    hdRadar.setDetail(
        [](int tileX, int tileY, int x, int y, int px) {
            const Tile* pTile = currentGameMap->getTile(tileX, tileY);
            if(!debug && !pTile->isExploredByTeam(pLocalHouse->getTeamID())) {
                return;
            }
            const HDTerrain* pHDTerrain = pGFXManager->getHDTerrain();
            const int type = pTile->getDrawnType();
            if((pHDTerrain == nullptr) || !HDTerrain::coversTerrain(type) || !pHDTerrain->draw(renderer, tileX, tileY, [](int nx, int ny) {
                    // fogged tiles: as the player saw them last
                    return currentGameMap->tileExists(nx, ny) ? currentGameMap->getTile(nx, ny)->getDrawnType() : -1;
                }, x, y, px)) {
                const SDL_Color c = RGBA2SDL(getColorByTerrainType(type));
                SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
                SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, 255);
                const SDL_FRect cell = { static_cast<float>(x), static_cast<float>(y), static_cast<float>(px), static_cast<float>(px) };
                SDL_RenderFillRect(renderer, &cell);
            }
        },
        [](int tileX, int tileY) {
            const Tile* pTile = currentGameMap->getTile(tileX, tileY);
            const bool bSeen = debug || pTile->isExploredByTeam(pLocalHouse->getTeamID());
            return bSeen ? pTile->getDrawnType() : -1;
        },
        [](int tileX, int tileY) -> Uint8 {
            return currentGameMap->getTile(tileX, tileY)->isFoggedByTeam(pLocalHouse->getTeamID()) ? 110 : 0;
        });
}


RadarView::~RadarView() = default;

int RadarView::getMapSizeX() const {
    return currentGameMap->getSizeX();
}

int RadarView::getMapSizeY() const {
    return currentGameMap->getSizeY();
}


void RadarView::draw(Point position)
{
    HDUI* pUI = HDUI::get();
    const SDL_FRect hdFrame = { static_cast<float>(position.x) - 3.0f, static_cast<float>(position.y) - 3.0f,
                                static_cast<float>(getSize().x) + 6.0f, static_cast<float>(getSize().y) + 6.0f };
    const bool bBezel = (pUI != nullptr) && (pUI->getHudArt("radar_bezel") != nullptr);
    if(bBezel) {
        // HUD variant A: dark backing, the brass bezel goes on top after the map
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
        SDL_SetRenderDrawColor(renderer, 12, 9, 6, 255);
        SDL_RenderFillRect(renderer, &hdFrame);
    } else if(pUI != nullptr) {
        // HD look: the radar sits in a dark field with a faint house glow
        SDL_Color glow = pUI->getGlowColor();
        glow.a = 110;
        pUI->drawPart(HDUI::Field, hdFrame, glow);
    }
    SDL_Rect radarPosition = { position.x + RADARVIEW_BORDERTHICKNESS, position.y + RADARVIEW_BORDERTHICKNESS, RADARWIDTH, RADARHEIGHT};
    const SDL_FRect radarFRect = { static_cast<float>(radarPosition.x), static_cast<float>(radarPosition.y), static_cast<float>(radarPosition.w), static_cast<float>(radarPosition.h) };

    switch(currentRadarMode) {
        case RadarMode::RadarOff:
        case RadarMode::RadarOn: {
            int mapSizeX = currentGameMap->getSizeX();
            int mapSizeY = currentGameMap->getSizeY();

            RadarScaleInfo scaleInfo = calculateScaleAndOffsets(mapSizeX, mapSizeY);

            if(pUI != nullptr) {
                drawHD(radarPosition, scaleInfo, mapSizeX, mapSizeY);
                if(currentRadarMode == RadarMode::RadarOff) {
                    // no radar station: a faint static over the dark map, like a screen without signal
                    pUI->drawHudAnimation("radar_noise", radarFRect, SDL_Color{ 255, 255, 255, 70 });
                }
                break;
            }

            updateRadarSurface(mapSizeX, mapSizeY, scaleInfo);

            SDL_UpdateTexture(radarTexture.get(), nullptr, radarSurface->pixels, radarSurface->pitch);

            SDL_Rect dest = calcDrawingRect(radarTexture.get(), radarPosition.x, radarPosition.y);
            sdl3::renderTexture(renderer, radarTexture.get(), nullptr, &dest);

            SDL_Rect radarRect;
            const float viewLeftTiles = screenborder->getLeft() / static_cast<float>(TILESIZE);
            const float viewTopTiles = screenborder->getTop() / static_cast<float>(TILESIZE);
            const float viewWidthTiles = (screenborder->getRight() - screenborder->getLeft()) / static_cast<float>(TILESIZE);
            const float viewHeightTiles = (screenborder->getBottom() - screenborder->getTop()) / static_cast<float>(TILESIZE);

            radarRect.x = static_cast<int>(std::floor(viewLeftTiles * scaleInfo.scale)) + scaleInfo.offsetX;
            radarRect.y = static_cast<int>(std::floor(viewTopTiles * scaleInfo.scale)) + scaleInfo.offsetY;
            radarRect.w = std::max(1, static_cast<int>(std::ceil(viewWidthTiles * scaleInfo.scale)));
            radarRect.h = std::max(1, static_cast<int>(std::ceil(viewHeightTiles * scaleInfo.scale)));

            const int mapLeft = scaleInfo.offsetX;
            const int mapTop = scaleInfo.offsetY;
            const int mapRight = scaleInfo.offsetX + scaleInfo.scaledWidth;
            const int mapBottom = scaleInfo.offsetY + scaleInfo.scaledHeight;

            if(radarRect.x < mapLeft) {
                radarRect.w -= (mapLeft - radarRect.x);
                radarRect.x = mapLeft;
            }

            if(radarRect.y < mapTop) {
                radarRect.h -= (mapTop - radarRect.y);
                radarRect.y = mapTop;
            }

            radarRect.w = std::min(mapRight, radarRect.x + radarRect.w) - radarRect.x;
            radarRect.h = std::min(mapBottom, radarRect.y + radarRect.h) - radarRect.y;

            radarRect.w = std::max(0, radarRect.w);
            radarRect.h = std::max(0, radarRect.h);

            renderDrawRect( renderer,
                            radarPosition.x + radarRect.x,
                            radarPosition.y + radarRect.y,
                            radarPosition.x + (radarRect.x + radarRect.w),
                            radarPosition.y + (radarRect.y + radarRect.h),
                            COLOR_WHITE);

        } break;

        case RadarMode::AnimationRadarOff:
        case RadarMode::AnimationRadarOn: {
            if(pUI != nullptr && pUI->drawHudAnimation("radar_noise", radarFRect)) {
                break;  // HD static while the radar switches on or off
            }
            SDL_Rect source = calcSpriteSourceRect( radarStaticAnimation,
                                                    animFrame % NUM_STATIC_ANIMATIONS_PER_ROW,
                                                    NUM_STATIC_ANIMATIONS_PER_ROW,
                                                    animFrame / NUM_STATIC_ANIMATIONS_PER_ROW,
                                                    (NUM_STATIC_FRAMES + NUM_STATIC_ANIMATIONS_PER_ROW - 1) / NUM_STATIC_ANIMATIONS_PER_ROW);
            SDL_Rect dest = calcSpriteDrawingRect(  radarStaticAnimation,
                                                    radarPosition.x,
                                                    radarPosition.y,
                                                    NUM_STATIC_ANIMATIONS_PER_ROW,
                                                    (NUM_STATIC_FRAMES + NUM_STATIC_ANIMATIONS_PER_ROW - 1) / NUM_STATIC_ANIMATIONS_PER_ROW);
            sdl3::renderTexture(renderer, radarStaticAnimation, &source, &dest);
        } break;
    }

    if(bBezel) {
        pUI->drawHud("radar_bezel", SDL_FRect{ radarFRect.x - 4.0f, radarFRect.y - 4.0f, radarFRect.w + 8.0f, radarFRect.h + 8.0f }, SDL_Color{ 255, 255, 255, 255 }, 0.55f);
    }
}

void RadarView::drawHD(const SDL_Rect& radarPosition, const RadarScaleInfo& scaleInfo, int mapSizeX, int mapSizeY) {
    const bool bRadar = (currentRadarMode == RadarMode::RadarOn) || (currentRadarMode == RadarMode::AnimationRadarOff);
    const int teamID = pLocalHouse->getTeamID();

    // looking at every tile of a large map takes longer than drawing the whole ground: 20 times per second is enough,
    // the camera frame still moves with every picture
    const Uint64 now = SDL_GetTicks();
    const bool bRefresh = (hdRefreshTime == 0) || (now - hdRefreshTime >= HD_REFRESH_MS) || (bRadar != bHDRadarShown);
    if(bRefresh) {
        hdRefreshTime = now;
        bHDRadarShown = bRadar;
        hdMarks.clear();
    }

    // the terrain callback also collects the units and structures; HDRadar draws them after the terrain
    auto terrainColor = [&](int tileX, int tileY) -> Uint32 {
        Tile* pTile = currentGameMap->getTile(tileX, tileY);
        const Uint32 color = pTile->getRadarColor(pLocalHouse, bRadar);
        ObjectBase* pObject = pTile->getObject();
        if(bRadar && pTile->isFoggedByTeam(teamID)) {
            // under the fog the radar shows what was seen last: a remembered structure gets the same crisp block
            const Uint32 terrain = getColorByTerrainType(pTile->getType());
            bool bTerrainColor = (color == COLOR_BLACK);
            for(int type = Terrain_Slab; type <= Terrain_SpecialBloom && !bTerrainColor; type++) {
                bTerrainColor = (color == getColorByTerrainType(type));    // remembered terrain (e.g. spice harvested since)
            }
            if(!bTerrainColor) {
                hdMarks.push_back(HDRadar::Mark{ static_cast<float>(tileX), static_cast<float>(tileY), 1.0f, 1.0f, color, false });
                return terrain;
            }
            return color;
        }
        if(pObject == nullptr || color == COLOR_BLACK) {
            return color;   // terrain or black
        }
        int angle = -1;
        if(pObject->isAUnit() && !pObject->isInfantry()) {
            angle = static_cast<UnitBase*>(pObject)->getAngle();
        }
        HDRadar::Mark mark{ static_cast<float>(tileX), static_cast<float>(tileY), 1.0f, 1.0f, color, pObject->isAUnit(), angle };
        mark.bSelected = pObject->isSelected() && (pObject->getOwner() == pLocalHouse);
        mark.bAir = pObject->isAFlyingUnit();
        mark.bAttacked = !pObject->isAUnit() && hdRadar.isAttacked(pObject->getObjectID());
        hdMarks.push_back(mark);
        return (bRadar || debug) ? getColorByTerrainType(pTile->getType()) : COLOR_BLACK;
    };

    const SDL_FRect viewTiles = { screenborder->getLeft() / static_cast<float>(TILESIZE), screenborder->getTop() / static_cast<float>(TILESIZE),
                                  (screenborder->getRight() - screenborder->getLeft()) / static_cast<float>(TILESIZE),
                                  (screenborder->getBottom() - screenborder->getTop()) / static_cast<float>(TILESIZE) };
    hdRadar.draw(radarPosition, scaleInfo, mapSizeX, mapSizeY, terrainColor, hdMarks, viewTiles, bRefresh);
}

void RadarView::update() {
    if(pLocalHouse->hasRadarOn()) {
        if(currentRadarMode != RadarMode::RadarOn && currentRadarMode != RadarMode::AnimationRadarOn && currentRadarMode != RadarMode::AnimationRadarOff) {
            switchRadarMode(true);
        }
    } else {
        if(currentRadarMode != RadarMode::RadarOff && currentRadarMode != RadarMode::AnimationRadarOn && currentRadarMode != RadarMode::AnimationRadarOff) {
            switchRadarMode(false);
        }
    }

    switch(currentRadarMode) {
        case RadarMode::RadarOff: {

        } break;

        case RadarMode::RadarOn: {

        } break;

        case RadarMode::AnimationRadarOff: {
            if(animFrame >= NUM_STATIC_FRAMES-1) {
                currentRadarMode = RadarMode::RadarOff;
            } else {
                animCounter--;
                if(animCounter <= 0) {
                    animFrame++;
                    animCounter = NUM_STATIC_FRAME_TIME;
                }
            }
        } break;

        case RadarMode::AnimationRadarOn: {
            if(animFrame <= 0) {
                currentRadarMode = RadarMode::RadarOn;
            } else {
                animCounter--;
                if(animCounter <= 0) {
                    animFrame--;
                    animCounter = NUM_STATIC_FRAME_TIME;
                }
            }
        } break;
    }
}

void RadarView::switchRadarMode(bool bOn) {
    soundPlayer->playSound(Sound_RadarNoise);

    if(bOn == true) {
        soundPlayer->playVoice(RadarActivated,pLocalHouse->getHouseID());
        currentRadarMode = RadarMode::AnimationRadarOn;
    } else {
        soundPlayer->playVoice(RadarDeactivated,pLocalHouse->getHouseID());
        currentRadarMode = RadarMode::AnimationRadarOff;
    }
}

void RadarView::updateRadarSurface(int mapSizeX, int mapSizeY, const RadarScaleInfo& scaleInfo) {
    SDL_FillSurfaceRect(radarSurface.get(), nullptr, COLOR_BLACK);

    sdl2::surface_lock lock{ radarSurface.get() };

    const int maxTileX = mapSizeX - 1;
    const int maxTileY = mapSizeY - 1;

    auto getTileColor = [&](int tileX, int tileY) {
        Tile* pTile = currentGameMap->getTile(tileX, tileY);

        /* Selecting the right color is handled in Tile::getRadarColor() */
        Uint32 color = pTile->getRadarColor(pLocalHouse, ((currentRadarMode == RadarMode::RadarOn) || (currentRadarMode == RadarMode::AnimationRadarOff)));
        return MapRGBA(radarSurface, color);
    };

    for(int pixelY = 0; pixelY < scaleInfo.scaledHeight; ++pixelY) {
        const int tileY = std::clamp(static_cast<int>(pixelY / scaleInfo.scale), 0, maxTileY);
        Uint32* p = reinterpret_cast<Uint32*>(reinterpret_cast<Uint8*>(radarSurface->pixels)
                            + (scaleInfo.offsetY + pixelY) * radarSurface->pitch)
                    + scaleInfo.offsetX;

        for(int pixelX = 0; pixelX < scaleInfo.scaledWidth; ++pixelX, ++p) {
            const int tileX = std::clamp(static_cast<int>(pixelX / scaleInfo.scale), 0, maxTileX);
            *p = getTileColor(tileX, tileY);
        }
    }
}
