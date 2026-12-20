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
#include <misc/MemoryLog.h>

#include <FileClasses/FileManager.h>
#include <FileClasses/GFXManager.h>
#include <FileClasses/INIFile.h>

#include <globals.h>
#include <misc/draw_util.h>

#include <algorithm>
#include <atomic>
#include <exception>

static ByteBuffer readWholeFile(const std::string& filename) {
    sdl2::RWops_ptr rw = pFileManager->openFile(filename);
    ByteBuffer data;
    const Sint64 size = SDL_GetIOSize(rw.get());
    if(size > 0) {
        data.resize(static_cast<size_t>(size));
        if(sdl3::readIO(rw.get(), data.data(), data.size(), 1) != 1) {
            data.clear();
        }
    }
    return data;
}

/// the undecoded files of a pack
struct HDSpriteManager::PackFiles {
    std::string name;
    HDSpriteInfo info;
    ByteBuffer color;
    ByteBuffer mask;
    ByteBuffer accent;
    ByteBuffer emissive;
    ByteBuffer normal;
    int maxFrame = 0;
};

static void logLoadError(const std::string& name, const std::exception& e) {
    SDL_Log("Warning: HD sprite for '%s' could not be loaded, using the classic graphic: %s", name.c_str(), e.what());
}

std::unique_ptr<HDSpriteManager::PackFiles> HDSpriteManager::readPack(const std::string& name) {
    const std::string dir = "hd/" + name + "/";
    if(!pFileManager->exists(dir + "sprite.ini")) {
        return nullptr;
    }

    try {
        auto files = std::make_unique<PackFiles>();
        files->name = name;
        HDSpriteInfo& info = files->info;
        INIFile ini(pFileManager->openFile(dir + "sprite.ini").get());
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
        info.cannonForward = ini.getFloatValue("Sprite", "MuzzleCannonForward", info.cannonForward);
        info.cannonHeight  = ini.getFloatValue("Sprite", "MuzzleCannonHeight", info.cannonHeight);
        info.classicFrames = HDSpriteUtil::parseClassicFrames(ini.getStringValue("Sprite", "ClassicFrames", ""), info.frames);
        info.mask       = ini.getStringValue("Sprite", "Mask", "");
        info.accent     = ini.getStringValue("Sprite", "Accent", "");
        info.emissive   = ini.getStringValue("Sprite", "Emissive", "");
        if((settings.video.lightQuality < 0) || (settings.video.lightQuality >= static_cast<int>(LightQuality::High))) {
            info.normal = ini.getStringValue("Sprite", "Normal", "");       // the other levels do not use it
        }
        if(info.emissive.empty() && (name.rfind("fx/", 0) == 0) && pFileManager->exists(dir + "glow.png")) {
            info.emissive = "glow.png";
        }
        info.softEmissive = (name.rfind("fx/", 0) == 0);

        const auto readOptional = [&dir](const std::string& filename) {
            return filename.empty() ? ByteBuffer{} : readWholeFile(dir + filename);
        };
        files->color = readWholeFile(dir + "color.png");
        files->mask = readOptional(info.mask);
        files->accent = readOptional(info.accent);
        files->emissive = readOptional(info.emissive);
        files->normal = readOptional(info.normal);
        files->maxFrame = HDSpriteUtil::maxFrameForScreen(info, screenTextureScale);
        return files;
    } catch(std::exception& e) {
        logLoadError(name, e);
        return nullptr;
    }
}

/// where the shadow of a pack in data/hd/units/ comes from, see docs/HD_SPRITES.md
static HDShadowKind shadowKindOf(const std::string& name) {
    const size_t slash = name.find_last_of('/');
    const std::string pack = (slash == std::string::npos) ? name : name.substr(slash + 1);
    const auto startsWith = [&pack](const char* text) { return pack.rfind(text, 0) == 0; };
    const auto endsWith = [&pack](const std::string& text) {
        return (pack.size() >= text.size()) && (pack.compare(pack.size() - text.size(), text.size(), text) == 0);
    };
    if((name.find("units/") == std::string::npos) || startsWith("Bullet_") || startsWith("Dead") || startsWith("Terrain_") || endsWith("Damage")
       || (pack == "Concrete") || (pack == "DestroyedStructure") || (pack == "Sandworm") || (pack == "Harvester_Sand")) {
        return HDShadowKind::Painted;
    }
    if(endsWith("_Gun") || (pack == "Carryall") || (pack == "Frigate") || (pack == "Ornithopter")) {
        return HDShadowKind::Silhouette;
    }
    if((pack == "Soldier") || (pack == "Trooper") || (pack == "Saboteur")) {
        return HDShadowKind::CastShort;
    }
    return HDShadowKind::Cast;
}

std::unique_ptr<HDSprite> HDSpriteManager::decodePack(PackFiles& files) {
    try {
        const HDSpriteInfo& info = files.info;
        const auto decodeOptional = [](const std::string& filename, const ByteBuffer& data) {
            return filename.empty() ? HDImage{} : HDSpriteUtil::decodePNG(data);
        };
        auto sprite = std::make_unique<HDSprite>(info, HDSpriteUtil::decodePNG(files.color), decodeOptional(info.mask, files.mask), files.maxFrame,
                                                 decodeOptional(info.accent, files.accent), decodeOptional(info.emissive, files.emissive),
                                                 decodeOptional(info.normal, files.normal), shadowKindOf(files.name));
        SDL_Log("HD sprite for '%s' loaded: %d directions, %d frames, %d px", files.name.c_str(), info.directions, info.frames, info.frameSize);
        return sprite;
    } catch(std::exception& e) {
        logLoadError(files.name, e);
        return nullptr;
    }
}

std::unique_ptr<HDSprite> HDSpriteManager::load(const std::string& name) {
    const std::unique_ptr<PackFiles> files = readPack(name);
    return (files != nullptr) ? decodePack(*files) : nullptr;
}

void HDSpriteManager::preloadEffects(const std::vector<unsigned int>& objPicIDs) {
    if(!settings.video.hdGraphics || !settings.video.hdEffects) {
        return;
    }
    std::vector<std::string> names;
    for(const unsigned int id : objPicIDs) {
        names.push_back("fx/" + ObjPicNames.at(id));
    }
    preload(names);
}

void HDSpriteManager::preloadUnits() {
    if(!settings.video.hdGraphics || !settings.video.hdUnits || unitsPreloaded) {
        return;
    }
    unitsPreloaded = true;
    const Uint64 start = SDL_GetTicksNS();

    std::vector<std::string> names;
    for(const std::string& name : ObjPicNames) {
        names.push_back("units/" + name);
    }
    for(const char* name : { "Concrete", "Deviator_Gun", "RaiderTrike", "ConstructionSite_1x1", "ConstructionSite_2x2", "ConstructionSite_3x2", "ConstructionSite_3x3" }) {
        names.push_back(std::string("units/") + name);
    }

    // a few packs at a time: the decoded pictures need a lot of memory until they are on the graphics card
    names.erase(std::remove_if(names.begin(), names.end(), [](const std::string& name) { return !pFileManager->exists("hd/" + name + "/sprite.ini"); }), names.end());
    constexpr size_t BatchSize = 16;
    for(size_t i = 0; i < names.size(); i += BatchSize) {
        const std::vector<std::string> batch(names.begin() + i, names.begin() + std::min(names.size(), i + BatchSize));
        preload(batch);
        for(const std::string& name : batch) {
            if(const HDSprite* pSprite = getNamed(name)) {
                pSprite->createTextures(renderer);
            }
        }
        finishUploads();
    }
    SDL_Log("HD units: loaded in %d ms", static_cast<int>((SDL_GetTicksNS() - start) / 1000000));
}

void HDSpriteManager::finishUploads() {
    // SDL keeps a copy of all new pixels until the commands are sent; reading a pixel sends them and waits
    sdl2::texture_ptr target{ MemoryLog::track(MemoryLog::Category::Other, SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, 1, 1)) };
    if(target == nullptr) {
        return;
    }
    SDL_Texture* pOldTarget = SDL_GetRenderTarget(renderer);
    SDL_SetRenderTarget(renderer, target.get());
    SDL_RenderClear(renderer);
    sdl2::surface_ptr pixel{ SDL_RenderReadPixels(renderer, nullptr) };
    setRenderTarget(pOldTarget);
}

void HDSpriteManager::preload(const std::vector<std::string>& names) {
    struct Job {
        std::unique_ptr<PackFiles> files;
        std::unique_ptr<HDSprite>  sprite;
    };
    std::vector<Job> jobs;
    for(const std::string& name : names) {
        if(namedSprites.count(name) == 0) {
            if(auto files = readPack(name)) {
                jobs.push_back({ std::move(files), nullptr });
            } else {
                namedSprites.emplace(name, nullptr);
            }
        }
    }

    struct Work {
        std::vector<Job>& jobs;
        std::atomic<size_t> next{ 0 };
    } work{ jobs };
    const auto run = [](void* data) -> int {
        auto& w = *static_cast<Work*>(data);
        for(size_t i = w.next++; i < w.jobs.size(); i = w.next++) {
            w.jobs[i].sprite = decodePack(*w.jobs[i].files);
        }
        return 0;
    };
    std::vector<SDL_Thread*> threads;
    const size_t numThreads = std::min(jobs.size(), static_cast<size_t>(std::max(1, SDL_GetNumLogicalCPUCores())));
    for(size_t i = 1; i < numThreads; i++) {
        if(SDL_Thread* pThread = SDL_CreateThread(run, "HD sprites", &work)) {
            threads.push_back(pThread);
        }
    }
    run(&work);     // this thread helps, and does everything if no other thread could be created
    for(SDL_Thread* pThread : threads) {
        SDL_WaitThread(pThread, nullptr);
    }

    for(Job& job : jobs) {
        namedSprites.emplace(job.files->name, std::move(job.sprite));
    }
}

const HDSprite* HDSpriteManager::getSprite(unsigned int objPicID) {
    if(!settings.video.hdGraphics || !settings.video.hdUnits || objPicID >= NUM_OBJPICS) {
        return nullptr;
    }

    if(sprites.empty()) {
        sprites.assign(NUM_OBJPICS, nullptr);
        tried.assign(NUM_OBJPICS, false);
    }

    if(!tried[objPicID]) {
        tried[objPicID] = true;
        sprites[objPicID] = getNamed("units/" + ObjPicNames.at(objPicID));
    }

    return sprites[objPicID];
}

const HDSprite* HDSpriteManager::getSprite(const std::string& name) {
    if(!settings.video.hdGraphics || !settings.video.hdUnits) {
        return nullptr;
    }
    return getNamed("units/" + name);
}

const HDSprite* HDSpriteManager::getEffect(unsigned int objPicID) {
    if(!settings.video.hdGraphics || !settings.video.hdEffects || objPicID >= NUM_OBJPICS) {
        return nullptr;
    }
    return getNamed("fx/" + ObjPicNames.at(objPicID));
}

const HDSprite* HDSpriteManager::getNamed(const std::string& name) {
    auto iter = namedSprites.find(name);
    if(iter == namedSprites.end()) {
        iter = namedSprites.emplace(name, load(name)).first;
    }
    return iter->second.get();
}
