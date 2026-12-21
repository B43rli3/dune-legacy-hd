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

#ifndef RADARVIEW_H
#define RADARVIEW_H

#include <RadarViewBase.h>
#include <HDRadar.h>

#include <DataTypes.h>

#include <vector>

#include <misc/SDL2pp.h>


/// This class manages the mini map at the top right corner of the screen
class RadarView : public RadarViewBase
{
public:
    /// HD look: an alert ring on the mini map at this tile (see HDRadar::addPing)
    void addPing(int tileX, int tileY, SDL_Color color) {
        hdRadar.addPing(static_cast<float>(tileX), static_cast<float>(tileY), color);
    }

    /// HD look: the mark of this structure blinks for a few seconds (it was hit)
    void addAttacked(Uint32 objectID) {
        hdRadar.addAttacked(objectID);
    }

    /**
        Constructor
    */
    RadarView();

    /**
        Destructor
    */
    virtual ~RadarView();

    /**
        Get the map size in x direction
        \return map width
    */
    int getMapSizeX() const override;

    /**
        Get the map size in y direction
        \return map height
    */
    int getMapSizeY() const override;


    /**
        Draws the radar to screen. This method is called before drawOverlay().
        \param  Position    Position to draw the radar to
    */
    void draw(Point position) override;


    /**
        This method updates the radar. It should be called every game tick
    */
    void update();


    /**
        This method sets the radar mode directly. To show the static animation use switchRadarMode().
        \param bStatus  true = switches the radar on, false = switches the radar off
    */
    void setRadarMode(bool bStatus) {
        if(bStatus == true) {
            currentRadarMode = RadarMode::RadarOn;
            animFrame = 0;
            animCounter = NUM_STATIC_FRAME_TIME;
        } else {
            currentRadarMode = RadarMode::RadarOff;
            animFrame = NUM_STATIC_FRAMES - 1;
            animCounter = NUM_STATIC_FRAME_TIME;
        }
    }

    /**
        This method switches the radar on or off
        \param bOn  true = switches the radar on, false = switches the radar off
    */
    void switchRadarMode(bool bOn);

private:

    enum class RadarMode {
        RadarOff,
        RadarOn,
        AnimationRadarOff,
        AnimationRadarOn
    };

    void updateRadarSurface(int mapSizeX, int mapSizeY, const RadarScaleInfo& scaleInfo);

    /// HD look: smooth terrain, crisp unit and structure marks, HD camera frame
    void drawHD(const SDL_Rect& radarPosition, const RadarScaleInfo& scaleInfo, int mapSizeX, int mapSizeY);

    RadarMode currentRadarMode;             ///< the current mode of the radar

    int animFrame;                          ///< the current animation frame

    int animCounter;                        ///< this counter is for counting the ticks one animation frame is shown

    sdl2::surface_ptr radarSurface;         ///< contains the image to be drawn when the radar is active
    sdl2::texture_ptr radarTexture;         ///< streaming texture to be used when the radar is active
    HDRadar hdRadar;                        ///< the radar in the HD look (F8)
    std::vector<HDRadar::Mark> hdMarks;     ///< units and structures for the HD radar (as of hdRefreshTime)
    static constexpr Uint64 HD_REFRESH_MS = 50;     ///< how often the HD radar looks at all tiles
    Uint64 hdRefreshTime = 0;               ///< SDL_GetTicks() of the last look at all tiles, 0 = never
    bool bHDRadarShown = false;             ///< was the radar on at that time?
    SDL_Texture* radarStaticAnimation;      ///< holds the animation graphic for radar static

};

#endif // RADARVIEW_H
