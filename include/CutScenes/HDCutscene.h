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

#ifndef HDCUTSCENE_H
#define HDCUTSCENE_H

#include <SDL3/SDL.h>

#include <string>

class Wsafile;

/**
    HD pictures for the cut scenes (intro, meanwhile, finale).

    Every classic picture of a cut scene (a frame of a WSA animation or a CPS still) can be replaced by a painted HD
    picture. The order of events, their timing, the texts, music, voices and sounds stay exactly as in the original:
    only the picture that is drawn changes, and only while the HD look is on (F8). A missing picture is drawn classic.

    File format, one folder per clip (lowercase name of the first WSA file without extension, e.g. intro2, intro7a,
    meanwhil, efinala, or bigplan / mapplan_<house> for the planet stills of the finale):

        data/hd/cutscenes/<clip>/base.png|jpg       optional still picture behind the frames (usually 2560x1600 = 16:10)
        data/hd/cutscenes/<clip>/frame_000.png|jpg  optional animation frames, numbered from 000 without gaps
        data/hd/cutscenes/<clip>/clip.ini           optional:
            [Clip]
            Map=0,0,1,1,2,...   HD frame for every classic frame (lip sync); default: spread evenly over the classic frames
            Blend=1             cross fade between neighboring frames
            Loop=1, FPS=8       frames run in a loop on their own clock (e.g. drifting sand) instead of following the classic frames
            [Overlay]
            X=, Y=, W=, H=      where the frames are drawn on the base picture (in its pixels); default: the whole picture

    The picture always fills the classic 640x400 screen area (centered, whatever the size of the classic animation,
    which is often a low strip): its height is 400 logical pixels and its width follows its aspect ratio, so a wider
    picture (e.g. 16:9) fills wide screens. The subtitles run over its bottom fifth, which gets a soft dark shade. Textures are loaded on first use and freed at the end
    of the cut scene (at most a few clips stay loaded at once).
*/
struct HDCutsceneRef {
    std::string clip;       ///< empty = no HD picture
    int frame = 0;          ///< classic frame number
    int numFrames = 1;      ///< number of classic frames of the clip

    bool empty() const { return clip.empty(); }
};

namespace HDCutscene {

    /// remembers the clip name of a WSA animation (called when a cut scene loads its WSA files)
    void registerWsa(const Wsafile* pWsafile, const std::string& wsaFilename);

    /// the HD picture for a frame of a registered WSA animation
    HDCutsceneRef ref(const Wsafile* pWsafile, int frame);

    /// the HD picture of a still (e.g. "bigplan")
    HDCutsceneRef still(const std::string& clip);

    /// true if the HD look is on and the picture exists
    bool has(const HDCutsceneRef& ref);

    /**
        Draws the HD picture in place of the classic picture.
        \param  alpha       opacity of the picture
        \param  bWhiteBehind fill the picture rectangle white first (fades from/to white)
        \return false if there is no HD picture (draw the classic picture then)
    */
    bool draw(const HDCutsceneRef& ref, Uint8 alpha = 255, bool bWhiteBehind = false);

    /// frees all textures and forgets the registered animations (end of a cut scene)
    void clear();
}

#endif // HDCUTSCENE_H
