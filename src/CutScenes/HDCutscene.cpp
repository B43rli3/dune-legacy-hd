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

#include <CutScenes/HDCutscene.h>

#include <FileClasses/FileManager.h>
#include <FileClasses/INIFile.h>
#include <FileClasses/Wsafile.h>
#include <HDUI.h>
#include <misc/string_util.h>
#include <misc/DrawingRectHelper.h>

#include <globals.h>

#include <algorithm>
#include <cmath>
#include <list>
#include <map>
#include <memory>
#include <vector>

namespace {

    constexpr size_t MAX_LOADED_CLIPS = 3;      ///< clips whose textures stay loaded at once
    constexpr int MAX_FRAMES = 1000;
    constexpr int MAX_LOOPS = 8;
    constexpr int SCREEN_AREA_H = 400;          ///< height of the classic cut scene screen (320x200 doubled)

    /// a texture that is loaded on first use
    struct LazyTexture {
        std::string filename;       ///< empty = no file
        sdl2::texture_ptr tex;
        bool bTried = false;

        SDL_Texture* get() {
            if(!bTried) {
                bTried = true;
                if(!filename.empty()) {
                    try {
                        tex = HDUI::loadImageTexture(filename);
                    } catch(std::exception& e) {
                        SDL_Log("Warning: HD cut scene picture %s could not be loaded: %s", filename.c_str(), e.what());
                        tex.reset();
                    }
                }
            }
            return tex.get();
        }

        void unload() {
            tex.reset();
            bTried = false;
        }
    };

    /// a layer that runs on its own clock (fire, smoke, dust), drawn on top of the frames
    struct Loop {
        std::vector<LazyTexture> frames;
        SDL_FRect rect{};           ///< in picture pixels
        float fps = 10.0f;
        bool bAdditive = false;
    };

    struct Clip {
        bool bExists = false;
        LazyTexture base;
        std::vector<LazyTexture> frames;
        std::vector<int> map;       ///< HD frame per classic frame (empty = spread evenly)
        bool bBlend = false;        ///< cross fade between neighboring HD frames (key frames)
        bool bLoop = false;         ///< the frames run in a loop on their own clock instead of following the classic frames
        float fps = 8.0f;           ///< speed of that loop
        bool bHasOverlayRect = false;
        SDL_FRect overlay{};        ///< where the frames go on the base picture
        float width = 0.0f;         ///< size of the picture (base or first frame), 0 = not known yet
        float height = 0.0f;

        // slow camera move over the picture (Ken Burns), by time since the clip was first shown
        bool bCamera = false;
        float camStart[3] = { 0.5f, 0.5f, 1.0f };     ///< center x, center y (0..1 of the picture), zoom (1 = whole picture)
        float camEnd[3] = { 0.5f, 0.5f, 1.0f };
        float camDurationMs = 5000.0f;
        Uint64 firstShown = 0;

        std::vector<Loop> loops;

        void unload() {
            base.unload();
            for(auto& f : frames) { f.unload(); }
            for(auto& l : loops) { for(auto& f : l.frames) { f.unload(); } }
        }
    };

    std::map<const Wsafile*, std::pair<std::string, int>> wsaNames;   ///< clip name and number of classic frames
    std::map<std::string, std::unique_ptr<Clip>> clips;
    std::list<std::string> recentlyUsed;                                ///< clips with loaded textures, most recent first

    std::string findPicture(const std::string& base) {
        if(pFileManager->exists(base + ".png")) {
            return base + ".png";
        }
        if(pFileManager->exists(base + ".jpg")) {
            return base + ".jpg";
        }
        return std::string();
    }

    std::string frameName(const std::string& dir, const std::string& prefix, int i) {
        char num[8];
        SDL_snprintf(num, sizeof(num), "%03d", i);
        return findPicture(dir + prefix + "_" + num);
    }

    void parseFloats(const std::string& s, float* out, int n) {
        std::vector<std::string> parts = splitStringToStringVector(s, ",");
        for(int i = 0; i < n && i < static_cast<int>(parts.size()); i++) {
            try {
                out[i] = std::stof(trim(parts[i]));
            } catch(std::exception&) {
                // keep the default
            }
        }
    }

    Clip& getClip(const std::string& name) {
        auto iter = clips.find(name);
        if(iter != clips.end()) {
            return *iter->second;
        }

        auto pClip = std::make_unique<Clip>();
        Clip& clip = *pClip;
        clips[name] = std::move(pClip);

        const std::string dir = "hd/cutscenes/" + name + "/";
        clip.base.filename = findPicture(dir + "base");
        for(int i = 0; i < MAX_FRAMES; i++) {
            std::string file = frameName(dir, "frame", i);
            if(file.empty()) {
                break;
            }
            clip.frames.emplace_back();
            clip.frames.back().filename = file;
        }
        clip.bExists = !clip.base.filename.empty() || !clip.frames.empty();
        if(!clip.bExists) {
            return clip;
        }

        if(pFileManager->exists(dir + "clip.ini")) {
            try {
                INIFile ini(pFileManager->openFile(dir + "clip.ini").get());

                const std::string mapString = trim(ini.getStringValue(ini.hasSection("Clip") ? "Clip" : "Playback", "Map", ""));
                for(const std::string& s : mapString.empty() ? std::vector<std::string>() : splitStringToStringVector(mapString, ",")) {
                    try {
                        clip.map.push_back(std::stoi(trim(s)));
                    } catch(std::exception&) {
                        clip.map.push_back(0);
                    }
                }
                // [Playback] is accepted as another name of [Clip] (first Grafik deliveries used it)
                const std::string clipSection = ini.hasSection("Clip") ? "Clip" : "Playback";
                clip.bBlend = ini.getBoolValue(clipSection, "Blend", false);
                clip.bLoop = ini.getBoolValue(clipSection, "Loop", false);
                clip.fps = std::max(0.1f, ini.getFloatValue(clipSection, "FPS", 8.0f));

                if(ini.hasSection("Overlay")) {
                    clip.bHasOverlayRect = true;
                    clip.overlay = { ini.getFloatValue("Overlay", "X", 0.0f), ini.getFloatValue("Overlay", "Y", 0.0f),
                                     ini.getFloatValue("Overlay", "W", 0.0f), ini.getFloatValue("Overlay", "H", 0.0f) };
                }

                if(ini.hasSection("Camera")) {
                    clip.bCamera = true;
                    parseFloats(ini.getStringValue("Camera", "Start", "0.5,0.5,1"), clip.camStart, 3);
                    parseFloats(ini.getStringValue("Camera", "End", "0.5,0.5,1"), clip.camEnd, 3);
                    clip.camDurationMs = std::max(1.0f, ini.getFloatValue("Camera", "Duration", 5000.0f));
                }

                for(int l = 1; l <= MAX_LOOPS; l++) {
                    const std::string section = "Loop" + std::to_string(l);
                    if(!ini.hasSection(section)) {
                        continue;
                    }
                    Loop loop;
                    const std::string prefix = ini.getStringValue(section, "Name", "loop" + std::to_string(l));
                    for(int i = 0; i < MAX_FRAMES; i++) {
                        std::string file = frameName(dir, prefix, i);
                        if(file.empty()) {
                            break;
                        }
                        loop.frames.emplace_back();
                        loop.frames.back().filename = file;
                    }
                    loop.rect = { ini.getFloatValue(section, "X", 0.0f), ini.getFloatValue(section, "Y", 0.0f),
                                  ini.getFloatValue(section, "W", 0.0f), ini.getFloatValue(section, "H", 0.0f) };
                    loop.fps = std::max(0.1f, ini.getFloatValue(section, "FPS", 10.0f));
                    loop.bAdditive = ini.getBoolValue(section, "Additive", false);
                    if(!loop.frames.empty()) {
                        clip.loops.push_back(std::move(loop));
                    }
                }
            } catch(std::exception& e) {
                SDL_Log("Warning: %sclip.ini could not be read: %s", dir.c_str(), e.what());
            }
        }

        return clip;
    }

    void markUsed(const std::string& name) {
        recentlyUsed.remove(name);
        recentlyUsed.push_front(name);
        while(recentlyUsed.size() > MAX_LOADED_CLIPS) {
            auto iter = clips.find(recentlyUsed.back());
            if(iter != clips.end()) {
                iter->second->unload();
            }
            recentlyUsed.pop_back();
        }
    }

    /// HD frame position for a classic frame: index of the frame and the blend factor towards the next one
    void mapFrame(const Clip& clip, const HDCutsceneRef& ref, int& index, float& blend) {
        const int n = static_cast<int>(clip.frames.size());
        index = 0;
        blend = 0.0f;
        if(n <= 1) {
            return;
        }
        const int classicFrame = std::max(0, ref.frame);
        if(!clip.map.empty()) {
            index = clip.map[std::min<size_t>(classicFrame, clip.map.size() - 1)];
        } else {
            const int classicCount = std::max(1, ref.numFrames);
            if(classicCount <= 1) {
                index = 0;
            } else {
                // first classic frame shows the first HD frame, the last one the last
                const float pos = static_cast<float>(std::min(classicFrame, classicCount - 1)) * (n - 1) / (classicCount - 1);
                index = static_cast<int>(std::floor(pos));
                blend = clip.bBlend ? (pos - index) : 0.0f;
                if(!clip.bBlend) {
                    index = static_cast<int>(std::lround(pos));
                }
            }
        }
        index = std::clamp(index, 0, n - 1);
        if(index >= n - 1) {
            blend = 0.0f;
        }
    }

    void ensureSize(Clip& clip) {
        if(clip.width > 0.0f) {
            return;
        }
        SDL_Texture* tex = clip.base.get();
        if(tex == nullptr && !clip.frames.empty()) {
            tex = clip.frames[0].get();
        }
        if(tex != nullptr) {
            SDL_GetTextureSize(tex, &clip.width, &clip.height);
        }
    }

    float lerp(float a, float b, float t) { return a + (b - a) * t; }
}

namespace HDCutscene {

void registerWsa(const Wsafile* pWsafile, const std::string& wsaFilename) {
    if(pWsafile == nullptr) {
        return;
    }
    std::string name = strToLower(wsaFilename);
    const size_t dot = name.rfind('.');
    if(dot != std::string::npos) {
        name = name.substr(0, dot);
    }
    wsaNames[pWsafile] = { name, pWsafile->getNumFrames() };
}

HDCutsceneRef ref(const Wsafile* pWsafile, int frame) {
    HDCutsceneRef r;
    auto iter = wsaNames.find(pWsafile);
    if(iter != wsaNames.end()) {
        r.clip = iter->second.first;
        r.numFrames = iter->second.second;
        r.frame = frame;
    }
    return r;
}

HDCutsceneRef still(const std::string& clip) {
    HDCutsceneRef r;
    r.clip = clip;
    return r;
}

bool has(const HDCutsceneRef& ref) {
    if(ref.empty() || !settings.video.hdGraphics) {
        return false;
    }
    return getClip(ref.clip).bExists;
}

bool draw(const HDCutsceneRef& ref, Uint8 alpha, bool bWhiteBehind) {
    if(!has(ref)) {
        return false;
    }

    Clip& clip = getClip(ref.clip);
    markUsed(ref.clip);
    ensureSize(clip);
    if(clip.width <= 0.0f || clip.height <= 0.0f) {
        return false;
    }

    // the picture fills the classic 640x400 screen area in the middle of the screen, its width follows its aspect ratio
    const SDL_Rect screen = getRendererSize();
    const float h = static_cast<float>(SCREEN_AREA_H);
    const float w = h * clip.width / clip.height;
    const SDL_FRect dest = { 0.5f * (screen.w - w), 0.5f * (screen.h - h), w, h };

    // visible part of the picture (camera)
    SDL_FRect view = { 0.0f, 0.0f, clip.width, clip.height };
    const Uint64 now = SDL_GetTicks();
    if(clip.firstShown == 0) {
        clip.firstShown = std::max<Uint64>(now, 1);
    }
    if(clip.bCamera) {
        float t = std::clamp(static_cast<float>(now - clip.firstShown) / clip.camDurationMs, 0.0f, 1.0f);
        t = t * t * (3.0f - 2.0f * t);      // ease in and out
        const float zoom = std::max(1.0f, lerp(clip.camStart[2], clip.camEnd[2], t));
        view.w = clip.width / zoom;
        view.h = clip.height / zoom;
        view.x = std::clamp(lerp(clip.camStart[0], clip.camEnd[0], t) * clip.width - 0.5f * view.w, 0.0f, clip.width - view.w);
        view.y = std::clamp(lerp(clip.camStart[1], clip.camEnd[1], t) * clip.height - 0.5f * view.h, 0.0f, clip.height - view.h);
    }
    const float sx = dest.w / view.w;
    const float sy = dest.h / view.h;
    auto toScreen = [&](const SDL_FRect& r) {
        return SDL_FRect{ dest.x + (r.x - view.x) * sx, dest.y + (r.y - view.y) * sy, r.w * sx, r.h * sy };
    };

    SDL_Rect oldClip;
    const bool bHadClip = SDL_RenderClipEnabled(renderer);
    SDL_GetRenderClipRect(renderer, &oldClip);
    const SDL_Rect clipRect = { static_cast<int>(std::floor(dest.x)), static_cast<int>(std::floor(dest.y)),
                                static_cast<int>(std::ceil(dest.w)), static_cast<int>(std::ceil(dest.h)) };
    SDL_SetRenderClipRect(renderer, &clipRect);

    if(bWhiteBehind) {
        SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
        SDL_RenderFillRect(renderer, &dest);
    }

    auto drawTex = [&](SDL_Texture* tex, const SDL_FRect& pictureRect, Uint8 a, SDL_BlendMode mode) {
        if(tex == nullptr || a == 0) {
            return;
        }
        float tw = 0.0f;
        float th = 0.0f;
        SDL_GetTextureSize(tex, &tw, &th);
        SDL_SetTextureBlendMode(tex, mode);
        SDL_SetTextureAlphaMod(tex, a);
        const SDL_FRect d = toScreen(pictureRect);
        SDL_RenderTexture(renderer, tex, nullptr, &d);
    };

    const SDL_FRect whole = { 0.0f, 0.0f, clip.width, clip.height };
    drawTex(clip.base.get(), whole, alpha, SDL_BLENDMODE_BLEND);

    if(!clip.frames.empty()) {
        const int n = static_cast<int>(clip.frames.size());
        int index = 0;
        int next = 0;
        float blend = 0.0f;
        if(clip.bLoop) {
            const float pos = static_cast<float>(now - clip.firstShown) * clip.fps / 1000.0f;
            index = static_cast<int>(std::floor(pos)) % n;
            next = (index + 1) % n;
            blend = clip.bBlend ? (pos - std::floor(pos)) : 0.0f;
        } else {
            mapFrame(clip, ref, index, blend);
            next = std::min(index + 1, n - 1);
        }
        const SDL_FRect frameRect = clip.bHasOverlayRect ? clip.overlay : whole;
        drawTex(clip.frames[index].get(), frameRect, alpha, SDL_BLENDMODE_BLEND);
        if(blend > 0.0f && next != index) {
            drawTex(clip.frames[next].get(), frameRect, static_cast<Uint8>(alpha * blend), SDL_BLENDMODE_BLEND);
        }
    }

    for(Loop& loop : clip.loops) {
        const size_t i = static_cast<size_t>(static_cast<float>(now - clip.firstShown) * loop.fps / 1000.0f) % loop.frames.size();
        drawTex(loop.frames[i].get(), loop.rect, alpha, loop.bAdditive ? SDL_BLENDMODE_ADD : SDL_BLENDMODE_BLEND);
    }

    // soft dark shade under the subtitles (bottom fifth)
    if(alpha > 0) {
        const float top = dest.y + dest.h * 0.72f;
        const float bottom = dest.y + dest.h;
        const SDL_FColor clear = { 0.0f, 0.0f, 0.0f, 0.0f };
        const SDL_FColor dark = { 0.0f, 0.0f, 0.0f, 0.55f * alpha / 255.0f };
        const SDL_Vertex v[4] = { { { dest.x, top }, clear, { 0.0f, 0.0f } }, { { dest.x + dest.w, top }, clear, { 0.0f, 0.0f } },
                                  { { dest.x + dest.w, bottom }, dark, { 0.0f, 0.0f } }, { { dest.x, bottom }, dark, { 0.0f, 0.0f } } };
        const int indices[6] = { 0, 1, 2, 0, 2, 3 };
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        SDL_RenderGeometry(renderer, nullptr, v, 4, indices, 6);
    }

    SDL_SetRenderClipRect(renderer, bHadClip ? &oldClip : nullptr);
    return true;
}

void clear() {
    wsaNames.clear();
    clips.clear();
    recentlyUsed.clear();
}

}
