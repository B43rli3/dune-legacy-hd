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

/*
    hdsprite_preview: renders an HD unit with the game's own HDSprite code into a PNG,
    without the original Dune II data files and without a window.

    Rows = the 6 houses, columns = 32 angles in steps of 1/4 of a classic direction,
    turret turned against the hull. Three blocks for the three zoom levels (16/32/48 px tiles).

    Usage: hdsprite_preview <hull pack dir> [<turret pack dir>] <out.png>
*/

#include <FileClasses/HDSprite.h>
#include <FileClasses/lodepng.h>

#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>
#include <string>

static std::vector<uint8_t> readFile(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if(!f) {
        throw std::runtime_error("cannot open " + path);
    }
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

// tiny reader for the [Sprite] section; the game itself uses INIFile
static HDSpriteInfo readInfo(const std::string& dir) {
    std::ifstream f(dir + "/sprite.ini");
    std::map<std::string, std::string> kv;
    std::string line;
    while(std::getline(f, line)) {
        auto eq = line.find('=');
        if(eq != std::string::npos) {
            kv[line.substr(0, eq)] = line.substr(eq + 1);
        }
    }
    HDSpriteInfo info;
    if(kv.count("Directions")) info.directions = std::stoi(kv["Directions"]);
    if(kv.count("FrameSize"))  info.frameSize  = std::stoi(kv["FrameSize"]);
    if(kv.count("Frames"))     info.frames     = std::stoi(kv["Frames"]);
    if(kv.count("Columns"))    info.columns    = std::stoi(kv["Columns"]);
    if(kv.count("AnchorX"))    info.anchorX    = std::stof(kv["AnchorX"]);
    if(kv.count("AnchorY"))    info.anchorY    = std::stof(kv["AnchorY"]);
    if(kv.count("WorldScale")) info.worldScale = std::stof(kv["WorldScale"]);
    if(kv.count("Mask"))       info.mask       = kv["Mask"];
    if(kv.count("Accent"))     info.accent     = kv["Accent"];
    return info;
}

static std::unique_ptr<HDSprite> loadPack(const std::string& dir) {
    HDSpriteInfo info = readInfo(dir);
    HDImage color = HDSpriteUtil::decodePNG(readFile(dir + "/color.png"));
    HDImage mask;
    if(!info.mask.empty()) {
        mask = HDSpriteUtil::decodePNG(readFile(dir + "/" + info.mask));
    }
    HDImage accent;
    if(!info.accent.empty()) {
        accent = HDSpriteUtil::decodePNG(readFile(dir + "/" + info.accent));
    }
    return std::make_unique<HDSprite>(info, color, mask, 128, accent);
}

static int check(bool cond, const char* what) {
    if(!cond) {
        std::fprintf(stderr, "FAILED: %s\n", what);
        return 1;
    }
    return 0;
}

int main(int argc, char* argv[]) {
    if(argc < 3) {
        std::fprintf(stderr, "Usage: %s <hull pack dir> [<turret pack dir>] <out.png>\n", argv[0]);
        return 2;
    }

    // self checks of the angle mapping (8 = 360 degrees, direction 0 = east, counter-clockwise)
    int failures = 0;
    HDSpriteInfo refinery;
    refinery.frames = 2;
    failures += check(HDSpriteUtil::structureFrame(refinery, 3) == 1 && HDSpriteUtil::structureFrame(refinery, 4) == 0, "structure frames wrap around");
    refinery.classicFrames = HDSpriteUtil::parseClassicFrames("0, 0,0,0,0,0,1,1", refinery.frames);
    failures += check(HDSpriteUtil::structureFrame(refinery, 2) == 0 && HDSpriteUtil::structureFrame(refinery, 7) == 0, "refinery without harvester -> frame 0");
    failures += check(HDSpriteUtil::structureFrame(refinery, 8) == 1 && HDSpriteUtil::structureFrame(refinery, 20) == 1, "refinery with harvester -> frame 1");
    bool rejected = false;
    try { HDSpriteUtil::parseClassicFrames("0,2", 2); } catch(std::exception&) { rejected = true; }
    failures += check(rejected, "ClassicFrames entry without a frame is rejected");
    failures += check(HDSpriteUtil::directionForAngle(0.0f, 16) == 0, "angle 0 -> dir 0");
    failures += check(HDSpriteUtil::directionForAngle(2.0f, 16) == 4, "angle 2 (north) -> dir 4");
    failures += check(HDSpriteUtil::directionForAngle(0.5f, 16) == 1, "angle 0.5 -> dir 1");
    failures += check(HDSpriteUtil::directionForAngle(7.8f, 16) == 0, "angle 7.8 wraps to dir 0");
    failures += check(HDSpriteUtil::directionForAngle(-0.5f, 16) == 15, "angle -0.5 -> dir 15");
    failures += check(HDSpriteUtil::directionForAngle(3.0f, 8) == 3, "8-dir sheets keep classic mapping");

    try {
        auto hull = loadPack(argv[1]);
        std::unique_ptr<HDSprite> turret;
        if(argc >= 4) {
            turret = loadPack(argv[2]);
        }
        const std::string outFile = argv[argc - 1];

        const int cols = 32;
        const int houses = 6;
        const int tileSizes[3] = { 16, 32, 48 };
        int width = 0, height = 0;
        for(int t : tileSizes) {
            width = std::max(width, cols * 2 * t);
            height += houses * 2 * t + 8;
        }

        SDL_Surface* surface = SDL_CreateSurface(width, height, SDL_PIXELFORMAT_RGBA32);
        SDL_Renderer* renderer = SDL_CreateSoftwareRenderer(surface);
        if(renderer == nullptr) {
            throw std::runtime_error(SDL_GetError());
        }
        SDL_SetRenderDrawColor(renderer, 205, 165, 105, 255);   // sand
        SDL_RenderClear(renderer);

        int y0 = 0;
        for(int t : tileSizes) {
            const int cell = 2 * t;
            for(int h = 0; h < houses; h++) {
                for(int c = 0; c < cols; c++) {
                    const float hullAngle = c * 8.0f / cols;
                    const float turretAngle = std::fmod(hullAngle + 2.0f, 8.0f);
                    const int x = c * cell + cell / 2;
                    const int y = y0 + h * cell + cell / 2;
                    hull->draw(renderer, hullAngle, x, y, t, h);
                    if(turret) {
                        turret->draw(renderer, turretAngle, x, y, t, h);
                    }
                }
            }
            y0 += houses * cell + 8;
        }
        SDL_RenderPresent(renderer);

        // the paint layer must actually tint: a Harkonnen and an Atreides tank must differ
        const int t = tileSizes[2];
        auto px = [&](int x, int y) { return static_cast<uint8_t*>(surface->pixels) + y * surface->pitch + x * 4; };
        const int yBase = (houses * 2 * tileSizes[0] + 8) + (houses * 2 * tileSizes[1] + 8);
        long diff = 0;
        for(int dy = -t + 1; dy < t; dy++) {     // whole cell: some units are only painted at the ends
            for(int dx = -t + 1; dx < t; dx++) {
                const uint8_t* a = px(t + dx, yBase + t + dy);                // Harkonnen, dir 0
                const uint8_t* b = px(t + dx, yBase + 3 * t + dy);            // Atreides, dir 0
                diff += std::abs(a[0] - b[0]) + std::abs(a[2] - b[2]);
            }
        }
        // packs without a mask (e.g. Harvester_Sand) look the same for every house
        if(hull->hasMask() || (turret && turret->hasMask())) {
            failures += check(diff > 1000, "house colors are visible (Harkonnen vs Atreides differ)");
        }

        unsigned error = lodepng_encode32_file(outFile.c_str(), static_cast<unsigned char*>(surface->pixels), surface->w, surface->h);
        if(error != 0) {
            throw std::runtime_error(lodepng_error_text(error));
        }
        std::printf("wrote %s (%dx%d), house color difference %ld\n", outFile.c_str(), surface->w, surface->h, diff);

        SDL_DestroyRenderer(renderer);
        SDL_DestroySurface(surface);
    } catch(std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }

    if(failures != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("all checks passed\n");
    return 0;
}
