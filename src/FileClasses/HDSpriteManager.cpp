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
#include <FileClasses/HDSprite.h>

#include <FileClasses/FileManager.h>
#include <FileClasses/GFXManager.h>
#include <FileClasses/INIFile.h>

#include <globals.h>

#include <exception>

static std::vector<uint8_t> readWholeFile(const std::string& filename) {
    sdl2::RWops_ptr rw = pFileManager->openFile(filename);
    std::vector<uint8_t> data;
    const Sint64 size = SDL_GetIOSize(rw.get());
    if(size > 0) {
        data.resize(static_cast<size_t>(size));
        if(sdl3::readIO(rw.get(), data.data(), data.size(), 1) != 1) {
            data.clear();
        }
    }
    return data;
}

std::unique_ptr<HDSprite> HDSpriteManager::load(const std::string& name) {
    const std::string dir = "hd/units/" + name + "/";
    if(!pFileManager->exists(dir + "sprite.ini")) {
        return nullptr;
    }

    try {
        INIFile ini(pFileManager->openFile(dir + "sprite.ini").get());
        HDSpriteInfo info;
        info.directions = ini.getIntValue("Sprite", "Directions", info.directions);
        info.frames     = ini.getIntValue("Sprite", "Frames", info.frames);
        info.frameSize  = ini.getIntValue("Sprite", "FrameSize", info.frameSize);
        info.columns    = ini.getIntValue("Sprite", "Columns", info.columns);
        info.anchorX    = ini.getFloatValue("Sprite", "AnchorX", info.anchorX);
        info.anchorY    = ini.getFloatValue("Sprite", "AnchorY", info.anchorY);
        info.worldScale = ini.getFloatValue("Sprite", "WorldScale", info.worldScale);
        info.muzzleForward = ini.getFloatValue("Sprite", "MuzzleForward", info.muzzleForward);
        info.muzzleHeight  = ini.getFloatValue("Sprite", "MuzzleHeight", info.muzzleHeight);
        info.muzzleSpread  = ini.getFloatValue("Sprite", "MuzzleSpread", info.muzzleSpread);
        info.classicFrames = HDSpriteUtil::parseClassicFrames(ini.getStringValue("Sprite", "ClassicFrames", ""), info.frames);
        info.mask       = ini.getStringValue("Sprite", "Mask", "");
        info.accent     = ini.getStringValue("Sprite", "Accent", "");
        info.emissive   = ini.getStringValue("Sprite", "Emissive", "");

        HDImage color = HDSpriteUtil::decodePNG(readWholeFile(dir + "color.png"));
        HDImage mask;
        if(!info.mask.empty()) {
            mask = HDSpriteUtil::decodePNG(readWholeFile(dir + info.mask));
        }

        HDImage accent;
        if(!info.accent.empty()) {
            accent = HDSpriteUtil::decodePNG(readWholeFile(dir + info.accent));
        }

        HDImage emissive;
        if(!info.emissive.empty()) {
            emissive = HDSpriteUtil::decodePNG(readWholeFile(dir + info.emissive));
        }

        auto sprite = std::make_unique<HDSprite>(info, color, mask, HDSpriteUtil::maxFrameForScreen(info, screenTextureScale), accent, emissive);
        SDL_Log("HD sprite for '%s' loaded: %d directions, %d frames, %d px", name.c_str(), info.directions, info.frames, info.frameSize);
        return sprite;
    } catch(std::exception& e) {
        SDL_Log("Warning: HD sprite for '%s' could not be loaded, using the classic graphic: %s", name.c_str(), e.what());
        return nullptr;
    }
}

const HDSprite* HDSpriteManager::getSprite(unsigned int objPicID) {
    if(!settings.video.hdGraphics || !settings.video.hdUnits || objPicID >= NUM_OBJPICS) {
        return nullptr;
    }

    if(sprites.empty()) {
        sprites.resize(NUM_OBJPICS);
        tried.assign(NUM_OBJPICS, false);
    }

    if(!tried[objPicID]) {
        tried[objPicID] = true;
        sprites[objPicID] = load(ObjPicNames.at(objPicID));
    }

    return sprites[objPicID].get();
}

const HDSprite* HDSpriteManager::getSprite(const std::string& name) {
    if(!settings.video.hdGraphics || !settings.video.hdUnits) {
        return nullptr;
    }
    auto iter = namedSprites.find(name);
    if(iter == namedSprites.end()) {
        iter = namedSprites.emplace(name, load(name)).first;
    }
    return iter->second.get();
}
