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


#include <HDItemPictures.h>

#include <FileClasses/FileManager.h>
#include <misc/MemoryLog.h>
#include <FileClasses/GFXManager.h>
#include <FileClasses/HDSprite.h>
#include <globals.h>
#include <sand.h>
#include <misc/SDL2pp.h>

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <vector>

namespace {

/// folder names in the order of SmallDetailPics_Enum (GFXManager.h)
const char* const pictureNames[NUM_SMALLDETAILPICS] = {
    "Barracks", "ConstructionYard", "Carryall", "Devastator", "Deviator", "DeathHand", "Fremen", "Frigate", "GunTurret",
    "Harvester", "HeavyFactory", "HighTechFactory", "Soldier", "IX", "Launcher", "LightFactory", "MCV", "Ornithopter",
    "Palace", "Quad", "Radar", "RaiderTrike", "Refinery", "RepairYard", "RocketTurret", "Saboteur", "Sandworm",
    "Sardaukar", "SiegeTank", "Silo", "Slab1", "Slab4", "SonicTank", "Special", "StarPort", "Tank", "Trike", "Trooper",
    "Wall", "WindTrap", "WOR"
};

/// decoded pack of one picture; the textures per house are made when first needed
struct Pack {
    bool loaded = false;
    bool valid = false;
    HDImage color;
    HDImage mask;
    std::unordered_map<int, sdl2::texture_ptr> textures;   ///< per house (-1 = no mask)
};

std::unordered_map<int, Pack> packs;

std::vector<uint8_t> readWholeFile(const std::string& filename) {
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

void load(int picID, Pack& pack) {
    pack.loaded = true;
    const std::string dir = std::string("hd/icons/") + pictureNames[picID] + "/";
    if(!pFileManager->exists(dir + "color.png")) {
        return;
    }
    try {
        pack.color = HDSpriteUtil::decodePNG(readWholeFile(dir + "color.png"));
        if(pFileManager->exists(dir + "mask.png")) {
            pack.mask = HDSpriteUtil::decodePNG(readWholeFile(dir + "mask.png"));
            if(pack.mask.width != pack.color.width || pack.mask.height != pack.color.height) {
                SDL_Log("Warning: HD icon '%s': mask.png has another size than color.png, ignoring the mask", pictureNames[picID]);
                pack.mask = HDImage{};
            }
        }
        pack.valid = !pack.color.empty();
    } catch(std::exception& e) {
        SDL_Log("Warning: HD icon '%s' could not be loaded, using the classic picture: %s", pictureNames[picID], e.what());
    }
}

/// color with the masked parts in the house color (luminance times house color, as the unit paint layer)
sdl2::texture_ptr createTexture(const Pack& pack, int house) {
    std::vector<uint8_t> pixels = pack.color.pixels;
    if(!pack.mask.empty() && house >= 0 && house < static_cast<int>(HDSpriteUtil::houseColors.size())) {
        const SDL_Color hc = HDSpriteUtil::houseColors[house];
        const size_t numPixels = static_cast<size_t>(pack.color.width) * pack.color.height;
        for(size_t i = 0; i < numPixels; i++) {
            uint8_t* c = &pixels[i * 4];
            const uint8_t* m = &pack.mask.pixels[i * 4];
            const float weight = (m[3] > 2) ? m[0] / 255.0f : 0.0f;
            if(weight <= 0.0f) {
                continue;
            }
            const float lum = std::min(1.0f, (c[0] + c[1] + c[2]) / (3.0f * 255.0f) * HDSpriteUtil::PaintGain);
            const float painted[3] = { lum * hc.r, lum * hc.g, lum * hc.b };
            for(int k = 0; k < 3; k++) {
                c[k] = static_cast<uint8_t>(std::lround(c[k] * (1.0f - weight) + painted[k] * weight));
            }
        }
    }
    sdl2::texture_ptr tex{ MemoryLog::track(MemoryLog::Category::UserInterface, SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, pack.color.width, pack.color.height)) };
    if(tex) {
        SDL_UpdateTexture(tex.get(), nullptr, pixels.data(), pack.color.width * 4);
        SDL_SetTextureBlendMode(tex.get(), SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(tex.get(), SDL_SCALEMODE_LINEAR);
    }
    return tex;
}

} // namespace

SDL_Texture* HDItemPictures::get(int itemID, int house) {
    if(!settings.video.hdGraphics || renderer == nullptr || pFileManager == nullptr) {
        return nullptr;
    }
    int picID = -1;
    try {
        picID = resolveItemPictureID(itemID, static_cast<HOUSETYPE>(house));
    } catch(std::exception&) {
        return nullptr;
    }
    return getByPicture(picID, house);
}

SDL_Texture* HDItemPictures::getByPicture(int picID, int house) {
    if(!settings.video.hdGraphics || renderer == nullptr || pFileManager == nullptr) {
        return nullptr;
    }
    if(picID < 0 || picID >= NUM_SMALLDETAILPICS) {
        return nullptr;
    }
    Pack& pack = packs[picID];
    if(!pack.loaded) {
        load(picID, pack);
    }
    if(!pack.valid) {
        return nullptr;
    }
    const int key = pack.mask.empty() ? -1 : house;
    auto iter = pack.textures.find(key);
    if(iter == pack.textures.end()) {
        iter = pack.textures.emplace(key, createTexture(pack, house)).first;
    }
    return iter->second.get();
}

void HDItemPictures::shutdown() {
    packs.clear();
}
