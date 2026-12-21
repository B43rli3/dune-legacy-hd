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

#include <ParticleSystem.h>

#include <Game.h>
#include <Tile.h>
#include <misc/MemoryLog.h>

#include <globals.h>

#include <FileClasses/GFXManager.h>

#include <Map.h>
#include <ScreenBorder.h>
#include <data.h>
#include <misc/draw_util.h>
#include <sand.h>

#include <algorithm>
#include <cmath>

namespace {
    constexpr int CELL_SIZE = 64;           ///< pixels per cell of the texture atlas
    constexpr int NUM_SMOKE_CELLS = 3;
    constexpr int NUM_DEBRIS_CELLS = 3;
    constexpr int FIRST_DEBRIS_CELL = 1 + NUM_SMOKE_CELLS;
    constexpr int NUM_CELLS = FIRST_DEBRIS_CELL + NUM_DEBRIS_CELLS;     ///< cell 0 = soft dot, then smoke puffs, then broken pieces
    constexpr Uint32 SHAKE_CYCLES = 26;
    constexpr Uint32 WAVE_CYCLES = 34;      ///< life of a shock wave

    /// smooth random field, repeats every 8 units
    float valueNoise(float x, float y, Uint32 seed) {
        const auto corner = [seed](int ix, int iy) {
            Uint32 h = seed + static_cast<Uint32>(ix & 7) * 374761393u + static_cast<Uint32>(iy & 7) * 668265263u;
            h = (h ^ (h >> 13)) * 1274126177u;
            return static_cast<float>((h ^ (h >> 16)) & 0xFFFFu) / 65535.0f;
        };
        const int ix = static_cast<int>(std::floor(x));
        const int iy = static_cast<int>(std::floor(y));
        const float fx = x - ix;
        const float fy = y - iy;
        const float sx = fx*fx*(3.0f - 2.0f*fx);
        const float sy = fy*fy*(3.0f - 2.0f*fy);
        const float top = corner(ix, iy) + (corner(ix + 1, iy) - corner(ix, iy)) * sx;
        const float bottom = corner(ix, iy + 1) + (corner(ix + 1, iy + 1) - corner(ix, iy + 1)) * sx;
        return top + (bottom - top) * sy;
    }

    Uint8 toByte(float value) {
        return static_cast<Uint8>(std::lround(std::min(1.0f, std::max(0.0f, value)) * 255.0f));
    }
}

ParticleSystem::ParticleSystem() {
    particles.resize(MAX_PARTICLES);
}

ParticleSystem::~ParticleSystem() {
    if(framesDrawn > 0) {
        SDL_Log("HD effects: at most %d particles at once, CPU time per frame: %.3f ms particles, %.3f ms light", static_cast<int>(maxAlive),
                drawMs / framesDrawn, lightMs / framesDrawn);
    }
}

bool ParticleSystem::isEnabled() {
    return settings.video.hdGraphics && settings.video.hdEffects;     // F8 switches hdGraphics
}

float ParticleSystem::random(float from, float to) {
    // xorshift; never use the generator of the game here, it must stay in sync between the players
    randomState ^= randomState << 13;
    randomState ^= randomState >> 17;
    randomState ^= randomState << 5;
    return from + (to - from) * (static_cast<float>(randomState >> 8) / 16777216.0f);
}

void ParticleSystem::add(const Particle& particle) {
    particles[nextParticle] = particle;
    nextParticle = (nextParticle + 1) % particles.size();
}

void ParticleSystem::addLight(float x, float y, float size, float alpha, Uint32 birth, Uint32 life) {
    Particle p;
    p.kind = Kind::Light;
    p.r = 255;
    p.g = 165;
    p.b = 80;
    p.alpha = alpha;
    p.x = x;
    p.y = y;
    p.size0 = size;
    p.size1 = size * 0.8f;
    p.birth = birth;
    p.life = life;
    add(p);
}

void ParticleSystem::addFire(float x, float y, float size, Uint32 birth, Uint32 life) {
    Particle p;
    p.kind = Kind::Fire;
    p.cell = static_cast<Uint8>(1 + static_cast<int>(random(0.0f, NUM_SMOKE_CELLS - 0.01f)));
    p.r = 255;
    p.g = 205;
    p.b = 120;
    p.alpha = 0.65f;
    p.x = x;
    p.y = y;
    p.vx = random(-0.6f, 0.6f);
    p.vy = random(-0.6f, 0.6f);
    p.drag = 0.06f;
    p.rise = 0.25f;
    p.size0 = size * 0.5f;
    p.size1 = size;
    p.rotation = random(0.0f, 6.28f);
    p.birth = birth;
    p.life = life;
    add(p);
}

void ParticleSystem::addSparks(float x, float y, int count, float speed, Uint32 cycle) {
    for(int i = 0; i < count; i++) {
        const float direction = random(0.0f, 6.2832f);
        const float v = speed * random(0.35f, 1.0f);
        Particle p;
        p.kind = Kind::Spark;
        p.r = 255;
        p.g = 200;
        p.b = 110;
        p.x = x;
        p.y = y;
        p.vx = v * std::cos(direction);
        p.vy = v * std::sin(direction);
        p.drag = 0.07f;
        p.size0 = random(3.0f, 5.0f);
        p.size1 = 1.5f;
        p.birth = cycle;
        p.life = static_cast<Uint32>(random(18.0f, 42.0f));
        add(p);
    }
}

void ParticleSystem::addPuff(float x, float y, float size0, float size1, SDL_Color color, float alpha, float rise, Uint32 birth, Uint32 life) {
    Particle p;
    p.kind = Kind::Smoke;
    p.cell = static_cast<Uint8>(1 + static_cast<int>(random(0.0f, NUM_SMOKE_CELLS - 0.01f)));
    p.r = color.r;
    p.g = color.g;
    p.b = color.b;
    p.alpha = alpha;
    p.x = x;
    p.y = y;
    p.vx = random(-0.15f, 0.15f);
    p.rise = rise;
    p.size0 = size0;
    p.size1 = size1;
    p.rotation = random(0.0f, 6.28f);
    p.birth = birth;
    p.life = life;
    add(p);
}

void ParticleSystem::addVehicleDust(Uint32 seed, float x, float y, float dx, float dy, float scale, Uint32 cycle) {
    constexpr Uint32 INTERVAL = 3;      // game cycles between two puffs
    if(!isEnabled() || ((cycle + seed) % INTERVAL != 0) || (currentGameMap == nullptr)) {
        return;
    }
    const float speed = std::sqrt(dx*dx + dy*dy);
    if(speed <= 0.0f) {
        return;
    }
    dx /= speed;
    dy /= speed;

    // at the rear, alternating behind the left and the right track
    const float side = (((cycle + seed) / INTERVAL) % 2 == 0) ? 11.0f : -11.0f;
    x += (-26.0f * dx - side * dy) * scale;
    y += (-26.0f * dy + side * dx) * scale;

    const int tileX = static_cast<int>(std::floor(x / TILESIZE));
    const int tileY = static_cast<int>(std::floor(y / TILESIZE));
    if(!currentGameMap->tileExists(tileX, tileY)) {
        return;
    }
    const Tile* pTile = currentGameMap->getTile(tileX, tileY);
    if(!pTile->isSand() && !pTile->isDunes() && !pTile->isSpice()) {
        return;
    }
    const SDL_Color color = pTile->isSpice() ? SDL_Color{ 222, 152, 98, 255 } : SDL_Color{ 246, 222, 180, 255 };
    addPuff(x, y, 13.0f * scale, random(34.0f, 50.0f) * scale, color, 0.6f, 0.10f, cycle, static_cast<Uint32>(random(55.0f, 90.0f)));
}

void ParticleSystem::addWormSand(float x, float y, float radius, float scale, int count, Uint32 cycle) {
    if(!isEnabled()) {
        return;
    }

    for(int i = 0; i < count; i++) {
        // lighter and darker than the ground, sand in its own color cannot be seen on sand
        const SDL_Color color = (i % 3 == 2) ? SDL_Color{ 150, 108, 66, 255 } : SDL_Color{ 244, 222, 180, 255 };
        const float direction = random(0.0f, 6.2832f);
        const float distance = radius + random(0.0f, 18.0f);
        addPuff(x + distance * std::cos(direction), y + distance * std::sin(direction), 8.0f * scale, random(22.0f, 36.0f) * scale,
                color, 0.6f, 0.15f, cycle, static_cast<Uint32>(random(35.0f, 70.0f)));
        Particle& p = particles[(nextParticle + particles.size() - 1) % particles.size()];
        const float v = random(0.5f, 1.4f) * scale;
        p.vx = v * std::cos(direction);
        p.vy = v * std::sin(direction);
        p.drag = 0.05f;
    }
}

void ParticleSystem::addDust(float x, float y, float scale, int count, Uint32 cycle) {
    const int tileX = static_cast<int>(std::floor(x / TILESIZE));
    const int tileY = static_cast<int>(std::floor(y / TILESIZE));
    SDL_Color color = { 125, 115, 105, 255 };       // rock and everything else
    if((currentGameMap != nullptr) && currentGameMap->tileExists(tileX, tileY)) {
        const Tile* pTile = currentGameMap->getTile(tileX, tileY);
        if(pTile->isSpice()) {
            color = { 190, 110, 55, 255 };
        } else if(pTile->isSand() || pTile->isDunes()) {
            color = { 214, 178, 122, 255 };
        }
    }

    for(int i = 0; i < count; i++) {
        const float direction = random(0.0f, 6.2832f);
        addPuff(x + random(-4.0f, 4.0f), y + random(-4.0f, 4.0f), 10.0f * scale, random(26.0f, 40.0f) * scale, color, 0.45f, 0.12f,
                cycle, static_cast<Uint32>(random(28.0f, 55.0f)));
        Particle& p = particles[(nextParticle + particles.size() - 1) % particles.size()];
        const float v = random(0.5f, 1.6f) * scale;
        p.vx = v * std::cos(direction);
        p.vy = v * std::sin(direction);
        p.drag = 0.06f;
    }
}

void ParticleSystem::addDebris(float x, float y, float scale, int count, Uint32 cycle) {
    for(int i = 0; i < count; i++) {
        const float direction = random(0.0f, 6.2832f);
        const float distance = random(18.0f, 85.0f) * scale;
        const auto gray = random(58.0f, 120.0f);
        Particle p;
        p.kind = Kind::Debris;
        p.cell = static_cast<Uint8>(FIRST_DEBRIS_CELL + static_cast<int>(random(0.0f, NUM_DEBRIS_CELLS - 0.01f)));
        p.r = static_cast<Uint8>(gray);
        p.g = static_cast<Uint8>(gray * 0.94f);
        p.b = static_cast<Uint8>(gray * 0.86f);
        p.x = x + random(-8.0f, 8.0f) * scale;
        p.y = y + random(-8.0f, 8.0f) * scale;
        p.height = random(20.0f, 75.0f) * scale;
        p.flight = 5.5f * std::sqrt(p.height);      // higher = longer, all fall equally fast
        p.vx = distance * std::cos(direction) / p.flight;
        p.vy = 0.75f * distance * std::sin(direction) / p.flight;
        p.size0 = p.size1 = random(6.0f, 13.0f) * std::sqrt(scale);
        p.rotation = random(0.0f, 6.28f);
        p.spin = random(-0.3f, 0.3f);
        p.birth = cycle;
        p.life = static_cast<Uint32>(p.flight + random(90.0f, 190.0f));
        add(p);

        if(i % 3 == 0) {    // burning pieces leave a trail of smoke
            constexpr int NUM_PUFFS = 6;
            for(int k = 1; k <= NUM_PUFFS; k++) {
                const float t = static_cast<float>(k) / (NUM_PUFFS + 1);
                const float age = t * p.flight;
                addPuff(p.x + p.vx * age, p.y + p.vy * age - 4.0f * p.height * t * (1.0f - t), 5.0f * scale, 17.0f * scale, SDL_Color{ 70, 64, 60, 255 },
                        0.42f, 0.08f, cycle + static_cast<Uint32>(age), static_cast<Uint32>(random(24.0f, 42.0f)));
            }
        }
    }
}

void ParticleSystem::addDestruction(Uint32 explosionID, const Coord& position, int house, Uint32 cycle) {
    if(getLightQuality() == LightQuality::Off) {
        return;
    }
    const float x = static_cast<float>(position.x);
    const float y = static_cast<float>(position.y);
    float shake = 0.0f;
    switch(explosionID) {
        case Explosion_SmallUnit: {
            addDebris(x, y, 0.75f, 7, cycle);
        } break;

        case Explosion_Medium1:
        case Explosion_Medium2:
        case Explosion_Flames: {
            addDebris(x, y, 1.0f, 12, cycle);
            addDust(x, y, 1.5f, 10, cycle);
            if(explosionID == Explosion_Flames) {       // the burning wreck has no explosion of its own
                addAnimation(Explosion_Medium1, position, house, cycle, 1.25f);
                addLight(x, y, 230.0f, 0.55f, cycle, 26);
                addSparks(x, y, 20, 7.0f, cycle);
            }
            shake = 2.5f;
            addShockWave(x, y, 2.2f, 0.16f, cycle);
            addEmbers(x, y, 0.55f, cycle, MILLI2CYCLES(9000));
        } break;

        case Explosion_Large1:
        case Explosion_Large2: {
            // a structure has one of these on each of its tiles
            addDebris(x, y, 1.25f, 9, cycle);
            addDust(x, y, 2.0f, 8, cycle);
            if(random(0.0f, 1.0f) < 0.6f) {
                const Coord second(position.x + static_cast<int>(random(-26.0f, 26.0f)), position.y + static_cast<int>(random(-26.0f, 26.0f)));
                const Uint32 later = cycle + static_cast<Uint32>(random(10.0f, 34.0f));
                addAnimation(Explosion_Medium2, second, house, later, random(0.8f, 1.1f));
                addLight(static_cast<float>(second.x), static_cast<float>(second.y), 200.0f, 0.5f, later, 22);
            }
            shake = 5.0f;
            addShockWave(x, y, 3.2f, 0.26f, cycle);
            addEmbers(x, y, 0.8f, cycle, MILLI2CYCLES(14000));
        } break;

        default: return;
    }

    // only what the player can see shakes the view, everything else would give away a hidden fight
    if(screenborder->isInsideScreen(position, Coord(TILESIZE, TILESIZE)) && !Tile::isWorldPosHiddenInHD(x, y)) {
        const Uint32 age = cycle - shakeStart;
        const float rest = (age < SHAKE_CYCLES) ? shakeStrength * (1.0f - static_cast<float>(age) / SHAKE_CYCLES) : 0.0f;
        if(shake > rest) {
            shakeStart = cycle;
            shakeStrength = shake;
        }
    }
}

void ParticleSystem::addShockWave(float x, float y, float radius, float strength, Uint32 cycle) {
    // a structure explodes on all its tiles at once: one wave from the middle instead of one per tile
    for(WaveStart& wave : waveStarts) {
        if((cycle - wave.birth <= 2) && (std::fabs(wave.x - x) <= 2.5f * TILESIZE) && (std::fabs(wave.y - y) <= 2.5f * TILESIZE)) {
            const float n = wave.strength / strength;       // about the number of explosions so far
            wave.x = (wave.x * n + x) / (n + 1.0f);
            wave.y = (wave.y * n + y) / (n + 1.0f);
            wave.radius = std::min(wave.radius + 0.25f * radius, 1.6f * radius);
            wave.strength = std::min(wave.strength + 0.25f * strength, 1.6f * strength);
            return;
        }
    }
    waveStarts.erase(std::remove_if(waveStarts.begin(), waveStarts.end(), [&](const WaveStart& wave) { return cycle - wave.birth >= WAVE_CYCLES; }),
                     waveStarts.end());
    waveStarts.push_back({ x, y, radius, strength, cycle });
}

void ParticleSystem::addEmbers(float x, float y, float radius, Uint32 cycle, Uint32 life) {
    constexpr size_t MAX_STORED = 48;
    embers.erase(std::remove_if(embers.begin(), embers.end(), [&](const Ember& e) { return cycle - e.birth >= e.life; }), embers.end());
    // a structure explodes on all its tiles at once: one spot from its middle that grows with the structure
    for(Ember& e : embers) {
        if((cycle - e.birth <= 2) && (std::fabs(e.x - x) <= 2.5f * TILESIZE) && (std::fabs(e.y - y) <= 2.5f * TILESIZE)) {
            const float n = static_cast<float>(e.parts);
            e.x = (e.x * n + x) / (n + 1.0f);
            e.y = (e.y * n + y) / (n + 1.0f);
            e.parts++;
            e.radius = std::min(radius * (0.8f + 0.25f * std::sqrt(static_cast<float>(e.parts))), 1.6f);
            e.life = std::max(e.life, life);
            return;
        }
    }
    if(embers.size() >= MAX_STORED) {
        embers.erase(embers.begin());
    }
    embers.push_back({ x, y, radius, cycle, life, 1 });
}

std::vector<ParticleSystem::HeatSpot> ParticleSystem::getEmbers(Uint32 cycle) const {
    std::vector<HeatSpot> visible;
    if(getLightQuality() != LightQuality::High) {
        return visible;
    }
    for(const Ember& e : embers) {
        const Uint32 age = cycle - e.birth;
        const int size = static_cast<int>(2.0f * e.radius * TILESIZE);
        if((age >= e.life) || !screenborder->isInsideScreen(Coord(static_cast<int>(e.x), static_cast<int>(e.y)), Coord(size, size))
           || Tile::isWorldPosHiddenInHD(e.x, e.y)) {
            continue;
        }
        const float rest = 1.0f - static_cast<float>(age) / e.life;
        const float rise = std::min(1.0f, static_cast<float>(age) / 20.0f);      // the fire of the explosion comes first
        visible.push_back({ e.x / TILESIZE, e.y / TILESIZE, e.radius, rise * rest * std::sqrt(rest) });
    }
    std::sort(visible.begin(), visible.end(), [](const HeatSpot& a, const HeatSpot& b) { return a.strength > b.strength; });
    return visible;
}

namespace {
    constexpr float TRACK_SPACING = 0.45f * TILESIZE;   ///< world pixels between the points of a track
    constexpr float TRACK_RADIUS = 0.65f;               ///< tiles
    constexpr float HEAD_RADIUS = 0.85f;                ///< tiles: the sand above the worm bulges most
    constexpr size_t MAX_TRACK = 96;
    const Uint32 TRACK_CYCLES = MILLI2CYCLES(6000);
}

void ParticleSystem::addWormTrack(Uint32 worm, float x, float y, Uint32 cycle) {
    wormHeads.erase(std::remove_if(wormHeads.begin(), wormHeads.end(), [&](const TrackPoint& p) { return (p.worm == worm) || (cycle - p.birth > 2); }),
                    wormHeads.end());
    wormHeads.push_back({ x, y, worm, cycle });

    wormTrack.erase(std::remove_if(wormTrack.begin(), wormTrack.end(), [&](const TrackPoint& p) { return cycle - p.birth >= TRACK_CYCLES; }), wormTrack.end());
    for(auto it = wormTrack.rbegin(); it != wormTrack.rend(); ++it) {
        if(it->worm == worm) {
            if(std::hypot(it->x - x, it->y - y) < TRACK_SPACING) {
                return;
            }
            break;
        }
    }
    if(wormTrack.size() >= MAX_TRACK) {
        wormTrack.erase(wormTrack.begin());
    }
    wormTrack.push_back({ x, y, worm, cycle });
}

std::vector<ParticleSystem::HeatSpot> ParticleSystem::getWormTrack(Uint32 cycle) const {
    std::vector<HeatSpot> visible;
    if(!isEnabled() || (getLightQuality() != LightQuality::High)) {
        return visible;
    }
    const auto add = [&](const TrackPoint& p, float radius, float strength) {
        const int size = static_cast<int>(4.0f * radius * TILESIZE);
        if(screenborder->isInsideScreen(Coord(static_cast<int>(p.x), static_cast<int>(p.y)), Coord(size, size)) && !Tile::isWorldPosHiddenInHD(p.x, p.y)) {
            visible.push_back({ p.x / TILESIZE, p.y / TILESIZE, radius, strength });
        }
    };
    for(const TrackPoint& head : wormHeads) {
        if(cycle - head.birth <= 2) {
            add(head, HEAD_RADIUS, 1.0f);
        }
    }
    for(auto it = wormTrack.rbegin(); it != wormTrack.rend(); ++it) {
        const Uint32 age = cycle - it->birth;
        if(age < TRACK_CYCLES) {
            add(*it, TRACK_RADIUS, 0.9f * (1.0f - static_cast<float>(age) / TRACK_CYCLES));
        }
    }
    std::stable_sort(visible.begin(), visible.end(), [](const HeatSpot& a, const HeatSpot& b) { return a.strength > b.strength; });
    return visible;
}

void ParticleSystem::addSandFountain(float x, float y, Uint32 cycle) {
    if(!isEnabled() || Tile::isWorldPosHiddenInHD(x, y)) {
        return;
    }
    const float strength = std::min(1.0f, currentGame->getEffectStrength());
    if(strength <= 0.0f) {
        return;
    }
    // clumps of sand fly up in a steep fountain and fall back; each one pulls a veil of sand behind it
    const int clumps = static_cast<int>(std::lround(16 * strength));
    for(int i = 0; i < clumps; i++) {
        const float direction = random(0.0f, 6.2832f);
        const float distance = random(10.0f, 46.0f);
        const float brightness = random(0.82f, 1.0f);
        Particle p;
        p.kind = Kind::Debris;
        p.cell = static_cast<Uint8>(FIRST_DEBRIS_CELL + static_cast<int>(random(0.0f, NUM_DEBRIS_CELLS - 0.01f)));
        p.r = static_cast<Uint8>(214 * brightness);
        p.g = static_cast<Uint8>(176 * brightness);
        p.b = static_cast<Uint8>(120 * brightness);
        p.x = x + random(-6.0f, 6.0f);
        p.y = y + random(-6.0f, 6.0f);
        p.height = random(45.0f, 110.0f);
        p.flight = 5.5f * std::sqrt(p.height);
        p.vx = distance * std::cos(direction) / p.flight;
        p.vy = 0.75f * distance * std::sin(direction) / p.flight;
        p.size0 = p.size1 = random(5.0f, 10.0f);
        p.rotation = random(0.0f, 6.28f);
        p.spin = random(-0.4f, 0.4f);
        p.birth = cycle;
        p.life = static_cast<Uint32>(p.flight + 2.0f);      // sand does not lie around like stones
        add(p);

        constexpr int NUM_PUFFS = 5;
        for(int k = 1; k <= NUM_PUFFS; k++) {
            const float t = static_cast<float>(k) / (NUM_PUFFS + 1);
            const float age = t * p.flight;
            addPuff(p.x + p.vx * age, p.y + p.vy * age - 4.0f * p.height * t * (1.0f - t), 7.0f, 22.0f, SDL_Color{ 236, 208, 160, 255 },
                    0.45f, 0.05f, cycle + static_cast<Uint32>(age), static_cast<Uint32>(random(30.0f, 55.0f)));
        }
    }
    // the sand falls back as a ring of dust that rolls outwards
    const int dust = static_cast<int>(std::lround(14 * strength));
    for(int i = 0; i < dust; i++) {
        const float direction = random(0.0f, 6.2832f);
        addPuff(x + 30.0f * std::cos(direction), y + 22.0f * std::sin(direction), 16.0f, random(42.0f, 64.0f), SDL_Color{ 222, 190, 140, 255 },
                0.5f, 0.06f, cycle + static_cast<Uint32>(random(10.0f, 22.0f)), static_cast<Uint32>(random(60.0f, 100.0f)));
        Particle& p = particles[(nextParticle + particles.size() - 1) % particles.size()];
        const float v = random(0.6f, 1.1f);
        p.vx = v * std::cos(direction);
        p.vy = 0.75f * v * std::sin(direction);
        p.drag = 0.04f;
    }
}

std::vector<ParticleSystem::ShockWave> ParticleSystem::getShockWaves(Uint32 cycle) const {
    std::vector<ShockWave> waves;
    if(getLightQuality() != LightQuality::High) {
        return waves;
    }
    for(const WaveStart& wave : waveStarts) {
        const Uint32 age = cycle - wave.birth;
        if((age >= WAVE_CYCLES) || Tile::isWorldPosHiddenInHD(wave.x, wave.y)) {
            continue;
        }
        const float rest = 1.0f - static_cast<float>(age) / WAVE_CYCLES;
        // fast at first, then slower; it fades while it grows
        waves.push_back({ wave.x / TILESIZE, wave.y / TILESIZE, wave.radius * (1.0f - rest * rest * rest), wave.strength * rest * std::sqrt(rest) });
    }
    std::sort(waves.begin(), waves.end(), [](const ShockWave& a, const ShockWave& b) { return a.strength > b.strength; });
    return waves;
}

Coord ParticleSystem::getShake(Uint32 cycle) const {
    const Uint32 age = cycle - shakeStart;
    if(!isEnabled() || !settings.video.screenShake || (age >= SHAKE_CYCLES)) {
        return Coord(0, 0);
    }
    const float rest = 1.0f - static_cast<float>(age) / SHAKE_CYCLES;
    const float way = shakeStrength * rest * rest;
    return Coord(static_cast<int>(std::lround(way * std::cos(1.9f * age))), static_cast<int>(std::lround(way * std::sin(2.5f * age + 1.0f))));
}

namespace {
    constexpr struct { Uint32 explosionID; unsigned int objPicID; } animationTable[] = {
        { Explosion_Small,          ObjPic_ExplosionSmall },
        { Explosion_Medium1,        ObjPic_ExplosionMedium1 },
        { Explosion_Medium2,        ObjPic_ExplosionMedium2 },
        { Explosion_Large1,         ObjPic_ExplosionLarge1 },
        { Explosion_Large2,         ObjPic_ExplosionLarge2 },
        { Explosion_Gas,            ObjPic_Hit_Gas },
        { Explosion_ShellSmall,     ObjPic_Hit_ShellSmall },
        { Explosion_ShellMedium,    ObjPic_Hit_ShellMedium },
        { Explosion_ShellLarge,     ObjPic_Hit_ShellLarge },
        { Explosion_SmallUnit,      ObjPic_ExplosionSmallUnit },
        { Explosion_Flames,         ObjPic_ExplosionFlames },
        { Explosion_SpiceBloom,     ObjPic_ExplosionSpiceBloom }
    };
}

const HDSprite* ParticleSystem::getAnimation(Uint32 explosionID) {
    for(const auto& entry : animationTable) {
        if(entry.explosionID == explosionID) {
            return pGFXManager->getHDEffect(entry.objPicID);
        }
    }
    return nullptr;
}

namespace {
    /// duration of an HD animation in game cycles (62 per second at normal speed)
    Uint32 animationCycles(Uint32 explosionID) {
        switch(explosionID) {
            case Explosion_ShellSmall:
            case Explosion_ShellMedium:     return 26;
            case Explosion_ShellLarge:      return 32;
            case Explosion_Small:
            case Explosion_SmallUnit:       return 42;
            case Explosion_Large1:
            case Explosion_Large2:          return 62;
            case Explosion_Gas:             return 62;
            case Explosion_SpiceBloom:      return 80;
            case Explosion_Flames:          return 126;     // like the classic animation: 21 frames of 6 cycles
            default:                        return 52;
        }
    }
}

void ParticleSystem::loadAnimations() {
    if(animationsLoaded) {
        return;
    }
    // all at once, otherwise the game would stutter at the first explosion of each type
    animationsLoaded = true;
    const Uint64 start = SDL_GetTicksNS();
    std::vector<unsigned int> ids;
    for(const auto& entry : animationTable) {
        ids.push_back(entry.objPicID);
    }
    pGFXManager->preloadHDEffects(ids);
    int count = 0;
    for(const unsigned int id : ids) {
        if(const HDSprite* pSprite = pGFXManager->getHDEffect(id)) {
            pSprite->createTextures(renderer);
            count++;
        }
    }
    HDSpriteManager::finishUploads();
    SDL_Log("HD effects: %d explosion animations loaded in %d ms", count, static_cast<int>((SDL_GetTicksNS() - start) / 1000000));
}

void ParticleSystem::addAnimation(Uint32 explosionID, const Coord& position, int house, Uint32 birth, float scale) {
    animations.push_back({ explosionID, position, house, scale, birth, animationCycles(explosionID) });
}

void ParticleSystem::drawAnimations(Uint32 cycle) {
    loadAnimations();

    animations.erase(std::remove_if(animations.begin(), animations.end(),
                                    [cycle](const Animation& a) { return static_cast<Sint32>(cycle - a.birth) >= static_cast<Sint32>(a.life); }),
                     animations.end());

    constexpr float GLOW_STRENGTH = 0.25f;      // the fire is already bright in the color atlas
    constexpr Uint32 FLAMES_FRAME_CYCLES = 3;
    constexpr Uint32 FLAMES_FADE_CYCLES = 24;
    const int tilePixels = world2zoomedWorld(TILESIZE);
    heatSpots.clear();
    for(const Animation& a : animations) {
        const HDSprite* pSprite = getAnimation(a.explosionID);
        if((pSprite == nullptr) || (static_cast<Sint32>(cycle - a.birth) < 0)) {
            continue;
        }
        const HDSpriteInfo& info = pSprite->getInfo();
        const int size = static_cast<int>(std::ceil(info.worldScale * TILESIZE * a.scale));
        if(!screenborder->isInsideScreen(a.position, Coord(size, size))
           || Tile::isWorldPosHiddenInHD(static_cast<float>(a.position.x), static_cast<float>(a.position.y))) {
            continue;
        }
        const Uint32 age = cycle - a.birth;
        int frame = static_cast<int>(age * static_cast<Uint32>(info.frames) / a.life);
        float alpha = 1.0f;
        if(a.explosionID == Explosion_Flames) {
            // a loop; not every fire starts with the same picture
            frame = static_cast<int>((age / FLAMES_FRAME_CYCLES + static_cast<Uint32>(a.position.x + 3*a.position.y)) % static_cast<Uint32>(info.frames));
            alpha = std::min(1.0f, static_cast<float>(a.life - age) / FLAMES_FADE_CYCLES);
        }
        const int x = screenborder->world2screenX(a.position.x);
        const int y = screenborder->world2screenY(a.position.y);
        pSprite->draw(renderer, 0.0f, x, y, static_cast<int>(std::lround(tilePixels * a.scale)), a.house, frame, alpha, GLOW_STRENGTH);

        // the air above fire trembles; an explosion is hottest at the start
        if((a.explosionID != Explosion_Gas) && (a.explosionID != Explosion_SpiceBloom)) {
            const float rest = 1.0f - static_cast<float>(age) / a.life;
            const float strength = (a.explosionID == Explosion_Flames) ? alpha : rest * std::sqrt(rest);
            heatSpots.push_back({ a.position.x / static_cast<float>(TILESIZE), a.position.y / static_cast<float>(TILESIZE),
                                  0.55f * info.worldScale * a.scale, strength });
        }
    }

    // fires of damaged structures burn as long as they are damaged
    const HDSprite* pFlames = getAnimation(Explosion_Flames);
    for(const ShownFlame& flame : shownFlames) {
        const float x = static_cast<float>(flame.position.x);
        const float y = static_cast<float>(flame.position.y);
        if(Tile::isWorldPosHiddenInHD(x, y)) {
            continue;
        }
        if(pFlames != nullptr) {
            const HDSpriteInfo& info = pFlames->getInfo();
            const int size = static_cast<int>(std::ceil(info.worldScale * TILESIZE * flame.scale));
            if(!screenborder->isInsideScreen(flame.position, Coord(size, size))) {
                continue;
            }
            const int frame = static_cast<int>((cycle / FLAMES_FRAME_CYCLES + flame.seed) % static_cast<Uint32>(info.frames));
            pFlames->draw(renderer, 0.0f, screenborder->world2screenX(flame.position.x), screenborder->world2screenY(flame.position.y),
                          static_cast<int>(std::lround(tilePixels * flame.scale)), HOUSE_INVALID, frame, 1.0f, GLOW_STRENGTH);
            heatSpots.push_back({ x / TILESIZE, y / TILESIZE, 0.55f * info.worldScale * flame.scale, 0.8f });
        } else {
            // without the HD animation: tongues of fire, the same after loading a game
            constexpr Uint32 INTERVAL = 3;
            constexpr Uint32 LIFE = 18;
            for(Uint32 k = 0; (k < LIFE / INTERVAL) && (k <= cycle / INTERVAL); k++) {
                const Uint32 number = cycle / INTERVAL - k;
                Uint32 hash = (flame.seed * 2654435761u) ^ (number * 2246822519u);
                hash ^= hash >> 15;
                hash *= 3266489917u;
                Particle p;
                p.kind = Kind::Fire;
                p.cell = static_cast<Uint8>(1 + (hash >> 24) % NUM_SMOKE_CELLS);
                p.r = 255;
                p.g = 205;
                p.b = 120;
                p.alpha = 0.65f;
                p.x = x + (((hash >> 8) & 0xFF) / 255.0f - 0.5f) * 16.0f * flame.scale;
                p.y = y;
                p.rise = 0.6f;
                p.size0 = 14.0f * flame.scale;
                p.size1 = 30.0f * flame.scale;
                p.birth = number * INTERVAL;
                p.life = LIFE;
                flashes.push_back(p);
            }
            heatSpots.push_back({ x / TILESIZE, y / TILESIZE, 0.5f, 0.8f });
        }
    }
    shownFlames.clear();
    std::sort(heatSpots.begin(), heatSpots.end(), [](const HeatSpot& p, const HeatSpot& q) { return p.strength > q.strength; });
}

void ParticleSystem::addExplosion(Uint32 explosionID, const Coord& position, int house, Uint32 cycle) {
    if(!isEnabled()) {
        return;
    }

    // the animation already contains fire, smoke and dust: add only light, sparks and some lingering smoke
    loadAnimations();
    const bool animated = (getAnimation(explosionID) != nullptr);
    if(animated) {
        // things that blow up look bigger than the classic explosion, hits do not
        const bool destruction = (explosionID == Explosion_SmallUnit) || (explosionID == Explosion_Medium1) || (explosionID == Explosion_Medium2)
                                 || (explosionID == Explosion_Large1) || (explosionID == Explosion_Large2);
        addAnimation(explosionID, position, house, cycle, (destruction && (getLightQuality() != LightQuality::Off)) ? 1.25f : 1.0f);
    }
    // smoke, dust and broken pieces are drawn where they are: those of a hidden explosion would come out of the fog
    if(Tile::isWorldPosHiddenInHD(static_cast<float>(position.x), static_cast<float>(position.y))) {
        return;
    }
    addDestruction(explosionID, position, house, cycle);

    const float x = static_cast<float>(position.x);
    const float y = static_cast<float>(position.y);

    float scale = 0.0f;
    switch(explosionID) {
        case Explosion_ShellSmall:
        case Explosion_ShellMedium:
        case Explosion_ShellLarge: {
            const float s = (explosionID == Explosion_ShellSmall) ? 0.5f : ((explosionID == Explosion_ShellMedium) ? 0.75f : 1.0f);
            addLight(x, y, 70.0f * s, 0.5f, cycle, 8);
            addSparks(x, y, static_cast<int>(4 + 5*s), 3.0f + 2.0f*s, cycle);
            if(!animated) {
                addDust(x, y, 0.6f * s + 0.3f, static_cast<int>(2 + 3*s), cycle);
            }
            addImpact(x, y, s, cycle);
        } return;

        case Explosion_Gas: {
            // the gas cloud has the color of the house, the classic graphic shows it best; a thin veil of it lingers
            const float strength = std::min(1.0f, currentGame->getEffectStrength());
            if((strength > 0.0f) && (house >= 0) && (house < NUM_HOUSES)) {
                const SDL_Color houseColor = getHouseRampColor(houseToPaletteIndex[house] + 3);
                for(int i = 0; i < 10; i++) {
                    const float direction = random(0.0f, 6.2832f);
                    const float distance = random(4.0f, 30.0f);
                    const SDL_Color color = { static_cast<Uint8>((2 * houseColor.r + 180) / 3), static_cast<Uint8>((2 * houseColor.g + 190) / 3),
                                              static_cast<Uint8>((2 * houseColor.b + 160) / 3), 255 };
                    addPuff(x + distance * std::cos(direction), y + 0.75f * distance * std::sin(direction), 20.0f, random(56.0f, 84.0f), color,
                            0.32f * strength, 0.04f, cycle + static_cast<Uint32>(random(8.0f, 24.0f)), static_cast<Uint32>(random(150.0f, 230.0f)));
                    Particle& p = particles[(nextParticle + particles.size() - 1) % particles.size()];
                    p.vx = 0.25f * std::cos(direction);
                    p.vy = 0.2f * std::sin(direction);
                    p.drag = 0.02f;
                }
            }
        } return;

        case Explosion_SpiceBloom: {
            if(animated) {
                addLight(x, y, 200.0f, 0.4f, cycle, 30);
                // the spice is blown over the new field, which is there at once, and settles on it
                constexpr int NUM_PUFFS = 44;
                for(int i = 0; i < NUM_PUFFS; i++) {
                    const float angle = (i + random(-0.4f, 0.4f)) * 6.2831853f / NUM_PUFFS;
                    const float distance = random(40.0f, 290.0f);
                    addPuff(x + std::cos(angle) * distance, y + std::sin(angle) * distance, 44.0f, random(110.0f, 170.0f),
                            SDL_Color{ 246, 186, 130, 255 }, 0.6f, 0.06f, cycle + static_cast<Uint32>(distance * 0.07f + random(0.0f, 6.0f)),
                            static_cast<Uint32>(random(110.0f, 190.0f)));
                }
                return;
            }
            addDust(x, y, 2.5f, 24, cycle);
            for(int i = 0; i < 16; i++) {
                addPuff(x + random(-40.0f, 40.0f), y + random(-40.0f, 40.0f), 30.0f, random(80.0f, 130.0f), SDL_Color{ 196, 112, 52, 255 },
                        0.45f, 0.35f, cycle + static_cast<Uint32>(random(0.0f, 20.0f)), static_cast<Uint32>(random(50.0f, 110.0f)));
            }
        } return;

        case Explosion_Flames: {
            // a wreck keeps burning as long as the classic animation runs (21 frames of 6 cycles)
            for(int i = 0; i < 24; i++) {
                const auto delay = static_cast<Uint32>(i * 5);
                if(!animated) {
                    addFire(x + random(-12.0f, 12.0f), y + random(-10.0f, 10.0f), random(18.0f, 30.0f), cycle + delay, static_cast<Uint32>(random(14.0f, 26.0f)));
                }
                addPuff(x + random(-10.0f, 10.0f), y - 8.0f, 14.0f, random(40.0f, 62.0f), SDL_Color{ 48, 44, 42, 255 }, 0.45f, 0.65f,
                        cycle + delay + 4, static_cast<Uint32>(random(55.0f, 100.0f)));
                if(i % 3 == 0) {
                    addLight(x, y, random(80.0f, 120.0f), 0.28f, cycle + delay, 20);
                }
            }
        } return;

        case Explosion_Small:       scale = 0.6f;   addImpact(x, y, 0.9f, cycle);   break;      // rockets
        case Explosion_SmallUnit:   scale = 0.8f;   break;
        case Explosion_Medium1:
        case Explosion_Medium2:     scale = 1.0f;   break;
        case Explosion_Large1:
        case Explosion_Large2:      scale = 1.5f;   break;
        default:                                    return;
    }

    addLight(x, y, 230.0f * scale, 0.55f, cycle, static_cast<Uint32>(16 + 10*scale));

    const int numFire = animated ? 0 : static_cast<int>(4 + 6*scale);
    for(int i = 0; i < numFire; i++) {
        addFire(x + random(-14.0f, 14.0f) * scale, y + random(-14.0f, 14.0f) * scale, random(34.0f, 58.0f) * scale,
                cycle + static_cast<Uint32>(random(0.0f, 7.0f)), static_cast<Uint32>(random(16.0f, 32.0f)));
    }

    addSparks(x, y, static_cast<int>(8 + 14*scale), 4.0f + 3.0f*scale, cycle);
    if(!animated) {
        addDust(x, y, 0.9f * scale, static_cast<int>(3 + 3*scale), cycle);
    }

    const Uint32 smokeDelay = animated ? animationCycles(explosionID) / 2 : 0;
    const int numSmoke = animated ? 3 : static_cast<int>(4 + 6*scale);
    for(int i = 0; i < numSmoke; i++) {
        const auto gray = static_cast<Uint8>(random(40.0f, 72.0f));
        addPuff(x + random(-16.0f, 16.0f) * scale, y + random(-16.0f, 16.0f) * scale, 24.0f * scale, random(58.0f, 92.0f) * scale,
                SDL_Color{ gray, gray, gray, 255 }, 0.5f, random(0.2f, 0.5f),
                cycle + smokeDelay + static_cast<Uint32>(random(6.0f, 20.0f)), static_cast<Uint32>(random(60.0f, 120.0f)));
    }
}

void ParticleSystem::addRocketTrail(float x, float y, float dx, float dy, float scale, Uint32 cycle, const SDL_Color* tint) {
    if(!isEnabled()) {
        return;
    }

    constexpr int PUFFS_PER_CYCLE = 2;
    for(int i = 0; i < PUFFS_PER_CYCLE; i++) {
        const float f = static_cast<float>(i) / PUFFS_PER_CYCLE;
        const auto gray = static_cast<Uint8>(random(222.0f, 245.0f));
        SDL_Color color = { gray, gray, gray, 255 };
        if(tint != nullptr) {       // e.g. the gas of a deviator rocket
            color = { static_cast<Uint8>((gray + 2 * tint->r) / 3), static_cast<Uint8>((gray + 2 * tint->g) / 3), static_cast<Uint8>((gray + 2 * tint->b) / 3), 255 };
        }
        addPuff(x + f*dx, y + f*dy, 13.0f * scale, random(24.0f, 36.0f) * scale, color, 0.75f, 0.08f,
                cycle, static_cast<Uint32>(random(32.0f, 55.0f)));
        addLight(x + f*dx, y + f*dy, 20.0f * scale, 0.7f, cycle, 5);
    }
    addLight(x + dx, y + dy, 50.0f * scale, 0.22f, cycle, 3);
}

void ParticleSystem::addTracer(float x, float y, float dx, float dy, float scale, Uint32 cycle) {
    if(!isEnabled() || (currentGame->getEffectStrength() <= 0.0f)) {
        return;
    }
    // a spark that flies a little slower than the shell: the streak of the last cycles stays behind it and cools down
    Particle p;
    p.kind = Kind::Spark;
    p.r = 255;
    p.g = 226;
    p.b = 160;
    p.alpha = std::min(1.0f, 0.85f * currentGame->getEffectStrength());
    p.x = x - 0.5f * dx;
    p.y = y - 0.5f * dy;
    p.vx = 0.35f * dx;
    p.vy = 0.35f * dy;
    p.size0 = 3.2f * scale;
    p.size1 = 1.6f * scale;
    p.birth = cycle;
    p.life = 5;
    add(p);
}

void ParticleSystem::addImpact(float x, float y, float scale, Uint32 cycle) {
    const int tileX = static_cast<int>(std::floor(x / TILESIZE));
    const int tileY = static_cast<int>(std::floor(y / TILESIZE));
    if((currentGameMap == nullptr) || !currentGameMap->tileExists(tileX, tileY)) {
        return;
    }
    const float strength = std::min(1.0f, currentGame->getEffectStrength());
    if(strength <= 0.0f) {
        return;     // nothing at all: no invisible particles, the other effects stay as they were
    }
    const Tile* pTile = currentGameMap->getTile(tileX, tileY);
    if(pTile->hasAStructure() || pTile->hasANonInfantryGroundObject()) {
        // metal: a short burst of bright sparks
        addSparks(x, y, static_cast<int>(std::lround((4 + 6 * scale) * strength)), 4.0f + 2.0f * scale, cycle);
        return;
    }

    const bool rock = pTile->isRock();
    const bool spice = pTile->isSpice();
    const int pieces = static_cast<int>(std::lround((rock ? 5 + 5 * scale : 7 + 7 * scale) * strength));
    for(int i = 0; i < pieces; i++) {
        const float direction = random(0.0f, 6.2832f);
        const float distance = random(6.0f, 26.0f) * (0.6f + 0.5f * scale);
        const float shade = random(0.8f, 1.0f);
        Particle p;
        p.kind = Kind::Debris;
        p.cell = static_cast<Uint8>(FIRST_DEBRIS_CELL + static_cast<int>(random(0.0f, NUM_DEBRIS_CELLS - 0.01f)));
        if(rock) {
            p.r = static_cast<Uint8>(120 * shade);
            p.g = static_cast<Uint8>(108 * shade);
            p.b = static_cast<Uint8>(96 * shade);
        } else if(spice) {
            p.r = static_cast<Uint8>(206 * shade);
            p.g = static_cast<Uint8>(120 * shade);
            p.b = static_cast<Uint8>(62 * shade);
        } else {
            p.r = static_cast<Uint8>(222 * shade);
            p.g = static_cast<Uint8>(186 * shade);
            p.b = static_cast<Uint8>(130 * shade);
        }
        p.x = x + random(-3.0f, 3.0f);
        p.y = y + random(-3.0f, 3.0f);
        p.height = random(10.0f, rock ? 26.0f : 40.0f) * (0.6f + 0.5f * scale);    // sand sprays higher, splinters fly flat
        p.flight = 5.5f * std::sqrt(p.height);
        p.vx = distance * std::cos(direction) / p.flight;
        p.vy = 0.75f * distance * std::sin(direction) / p.flight;
        p.size0 = p.size1 = random(2.5f, 5.0f) * (0.7f + 0.4f * scale);
        p.rotation = random(0.0f, 6.28f);
        p.spin = random(-0.5f, 0.5f);
        p.birth = cycle;
        p.life = static_cast<Uint32>(p.flight + (rock ? random(20.0f, 40.0f) : 1.0f));     // splinters lie a moment, sand is gone at once
        add(p);
    }
    if(rock) {
        addSparks(x, y, static_cast<int>(std::lround((2 + 3 * scale) * strength)), 3.0f + 2.0f * scale, cycle);
        addPuff(x, y, 8.0f * scale, 30.0f * scale, SDL_Color{ 140, 128, 116, 255 }, 0.45f * strength, 0.1f, cycle, static_cast<Uint32>(random(30.0f, 50.0f)));
    } else {
        // a fan of fine sand that hangs in the air for a moment
        const SDL_Color color = spice ? SDL_Color{ 214, 140, 80, 255 } : SDL_Color{ 236, 210, 162, 255 };
        for(int i = 0; i < 3; i++) {
            addPuff(x + random(-6.0f, 6.0f) * scale, y - random(0.0f, 10.0f) * scale, 10.0f * scale, random(30.0f, 44.0f) * scale, color,
                    0.55f * strength, 0.12f, cycle + static_cast<Uint32>(i * 2), static_cast<Uint32>(random(35.0f, 60.0f)));
        }
    }
}

void ParticleSystem::addSonicWave(float x, float y, float dx, float dy, Uint32 cycle) {
    sonicPoints.erase(std::remove_if(sonicPoints.begin(), sonicPoints.end(), [cycle](const SonicPoint& p) { return p.cycle != cycle; }), sonicPoints.end());
    sonicPoints.push_back({ x, y, dx, dy, cycle });
}

std::vector<ParticleSystem::HeatSpot> ParticleSystem::getSonicWaves(Uint32 cycle) const {
    std::vector<HeatSpot> visible;
    if(!isEnabled() || (getLightQuality() != LightQuality::High)) {
        return visible;
    }
    for(const SonicPoint& p : sonicPoints) {
        const float length = std::hypot(p.dx, p.dy);
        if((p.cycle != cycle) || (length <= 0.0f) || Tile::isWorldPosHiddenInHD(p.x, p.y)
           || !screenborder->isInsideScreen(Coord(static_cast<int>(p.x), static_cast<int>(p.y)), Coord(8 * TILESIZE, 8 * TILESIZE))) {
            continue;
        }
        visible.push_back({ p.x / TILESIZE, p.y / TILESIZE, p.dx / length, p.dy / length });
    }
    return visible;
}

void ParticleSystem::addContrails(float x, float y, float angle, float speed, float span, Uint32 cycle) {
    const float strength = std::min(1.0f, currentGame->getEffectStrength());
    if(!isEnabled() || (strength <= 0.0f) || (speed < 1.5f)) {
        return;     // hovering or landing aircraft leave no trails
    }
    if(Tile::isWorldPosHiddenInHD(x, y)) {
        return;     // nothing at all for an aircraft in the fog, not even a number of the random generator: it would give it away
    }
    const float forwardX = std::cos(angle);
    const float forwardY = -std::sin(angle);
    const float alpha = 0.26f * strength * std::min(1.0f, (speed - 1.5f) / 2.0f);
    for(int side = -1; side <= 1; side += 2) {
        Particle p;
        p.kind = Kind::Smoke;
        p.cell = static_cast<Uint8>(1 + static_cast<int>(random(0.0f, NUM_SMOKE_CELLS - 0.01f)));
        p.r = 248;
        p.g = 246;
        p.b = 240;
        p.alpha = alpha;
        p.x = x - forwardX * 0.25f * span - forwardY * side * span;
        p.y = y - forwardY * 0.25f * span + forwardX * side * span;
        p.size0 = 3.5f;
        p.size1 = 13.0f;
        p.rotation = random(0.0f, 6.28f);
        p.birth = cycle;
        p.life = static_cast<Uint32>(random(26.0f, 36.0f));
        add(p);
    }
}

float ParticleSystem::muzzleScale(int bulletID) {
    switch(bulletID) {
        case Bullet_ShellSmall:     return 0.55f;
        case Bullet_ShellMedium:
        case Bullet_ShellTurret:    return 1.0f;
        case Bullet_ShellLarge:     return 1.3f;
        case Bullet_Rocket:
        case Bullet_TurretRocket:
        case Bullet_DRocket:        return 0.8f;
        case Bullet_SmallRocket:    return 0.5f;
        default:                    return 0.0f;    // e.g. the sonic wave: no fire
    }
}

void ParticleSystem::addMuzzleSmoke(int bulletID, float x, float y, Uint32 cycle) {
    const float scale = muzzleScale(bulletID);
    if(!isEnabled() || (scale <= 0.0f)) {
        return;
    }
    for(int i = 0; i < 3; i++) {
        addPuff(x + random(-3.0f, 3.0f), y + random(-3.0f, 3.0f), 9.0f * scale, random(20.0f, 30.0f) * scale, SDL_Color{ 190, 184, 176, 255 },
                0.5f, 0.15f, cycle + 3, static_cast<Uint32>(random(20.0f, 36.0f)));
    }
}

void ParticleSystem::showSmoke(Uint32 seed, float x, float y, float scale, Uint32 start, Uint32 end, Uint32 cycle, SDL_Color color, float alpha, float rise) {
    if(!isEnabled()) {
        return;
    }
    constexpr Uint32 INTERVAL = 6;      // game cycles between two puffs
    constexpr Uint32 LIFE = 114;
    const Uint32 phase = (seed * 5) % INTERVAL;
    const Uint32 newest = (cycle + phase) / INTERVAL;
    for(Uint32 i = LIFE / INTERVAL + 1; i-- > 0; ) {       // oldest first
        if(newest < i) {
            continue;
        }
        const Uint32 number = newest - i;
        if(number * INTERVAL < phase) {
            continue;
        }
        const Uint32 birth = number * INTERVAL - phase;
        if((birth < start) || (birth >= end) || (cycle - birth >= LIFE)) {
            continue;
        }
        // always the same random numbers for this puff
        Uint32 hash = (seed * 2654435761u) ^ (number * 2246822519u);
        hash ^= hash >> 15;
        hash *= 3266489917u;
        hash ^= hash >> 13;
        const auto part = [hash](int shift) { return static_cast<float>((hash >> shift) & 0xFF) / 255.0f; };

        Particle p;
        p.kind = Kind::Smoke;
        p.cell = static_cast<Uint8>(1 + (hash >> 24) % NUM_SMOKE_CELLS);
        const float lighter = 30.0f * part(0);
        p.r = static_cast<Uint8>(std::min(255.0f, color.r + lighter));
        p.g = static_cast<Uint8>(std::min(255.0f, color.g + lighter));
        p.b = static_cast<Uint8>(std::min(255.0f, color.b + lighter));
        p.alpha = alpha;
        p.x = x + (part(8) - 0.5f) * 7.0f * scale;
        p.y = y + (part(16) - 0.5f) * 5.0f * scale;
        p.vx = (0.10f + 0.12f * part(4)) * scale;           // a light wind from the west
        p.rise = (0.42f + 0.14f * part(12)) * scale * rise;
        p.size0 = 12.0f * scale;
        p.size1 = (38.0f + 16.0f * part(20)) * scale;
        p.rotation = 6.28f * part(2);
        p.birth = birth;
        p.life = LIFE;
        flashes.push_back(p);
    }
}

void ParticleSystem::showWork(Uint32 seed, float x, float y, float scale, Uint32 from, Uint32 to, SDL_Color color, float alpha, float rise, Uint32 cycle) {
    const float strength = std::min(1.0f, currentGame->getEffectStrength());
    if(strength > 0.0f) {
        showSmoke(seed, x, y, scale, from, to + 1, cycle, color, alpha * strength, rise);
    }
}

void ParticleSystem::addDownwash(float x, float y, Uint32 cycle) {
    const float strength = std::min(1.0f, currentGame->getEffectStrength());
    if(!isEnabled() || (strength <= 0.0f) || (cycle % 2 != 0) || Tile::isWorldPosHiddenInHD(x, y)) {
        return;
    }
    const int tileX = static_cast<int>(std::floor(x / TILESIZE));
    const int tileY = static_cast<int>(std::floor(y / TILESIZE));
    if((currentGameMap == nullptr) || !currentGameMap->tileExists(tileX, tileY)) {
        return;
    }
    const Tile* pTile = currentGameMap->getTile(tileX, tileY);
    SDL_Color color = { 176, 166, 152, 255 };       // rock and concrete: less dust, but light enough to be seen
    float alpha = 0.5f;
    if(pTile->isSpice()) {
        color = { 210, 132, 72, 255 };
        alpha = 0.7f;
    } else if(pTile->isSand() || pTile->isDunes()) {
        color = { 236, 210, 162, 255 };
        alpha = 0.7f;
    }
    // the wind of the rotors pushes the dust outwards in a ring
    for(int i = 0; i < 3; i++) {
        const float direction = random(0.0f, 6.2832f);
        const float distance = random(10.0f, 34.0f);
        addPuff(x + distance * std::cos(direction), y + 0.75f * distance * std::sin(direction), 16.0f, random(44.0f, 64.0f), color,
                alpha * strength, 0.02f, cycle, static_cast<Uint32>(random(40.0f, 64.0f)));
        Particle& p = particles[(nextParticle + particles.size() - 1) % particles.size()];
        const float v = random(1.0f, 1.8f);
        p.vx = v * std::cos(direction);
        p.vy = 0.75f * v * std::sin(direction);
        p.drag = 0.06f;
    }
}

void ParticleSystem::showDamage(Uint32 seed, float x, float y, int sizeX, int sizeY, float health, Uint32 cycle) {
    const float strength = std::min(1.0f, currentGame->getEffectStrength());
    if(!isEnabled() || (health >= 0.5f) || (strength <= 0.0f)) {
        return;
    }
    // the same places as long as the structure stands
    const auto spot = [&](Uint32 number, float& spotX, float& spotY) {
        Uint32 hash = (seed * 2654435761u) ^ (number * 2246822519u);
        hash ^= hash >> 15;
        hash *= 3266489917u;
        hash ^= hash >> 13;
        const float tileX = static_cast<float>(hash % static_cast<Uint32>(std::max(1, sizeX)));
        const float tileY = static_cast<float>((hash >> 8) % static_cast<Uint32>(std::max(1, sizeY)));
        spotX = x + (tileX + 0.3f + 0.4f * ((hash >> 16) & 0xFF) / 255.0f) * TILESIZE;
        spotY = y + (tileY + 0.3f + 0.4f * ((hash >> 24) & 0xFF) / 255.0f) * TILESIZE;
    };
    const bool big = sizeX * sizeY >= 6;
    const bool burning = (health < 0.25f);
    // more damage, more and darker smoke
    const int columns = burning ? (big ? 3 : 2) : 1;
    for(int i = 0; i < columns; i++) {
        float spotX = 0.0f, spotY = 0.0f;
        spot(static_cast<Uint32>(i), spotX, spotY);
        showSmoke(seed * 7 + i, spotX, spotY, burning ? 1.25f : 0.9f, 0, cycle + 1, cycle, burning ? SDL_Color{ 22, 22, 22, 255 } : SDL_Color{ 70, 70, 70, 255 }, (burning ? 0.8f : 0.5f) * strength);
    }
    if(burning) {
        const int fires = big ? 2 : 1;
        for(int i = 0; i < fires; i++) {
            float spotX = 0.0f, spotY = 0.0f;
            spot(static_cast<Uint32>(i), spotX, spotY);
            shownFlames.push_back({ Coord(static_cast<int>(spotX), static_cast<int>(spotY) + 4), 0.55f + 0.15f * strength, seed * 7 + i });
            // the fire lights its surroundings and flickers
            const float flicker = 0.8f + 0.2f * std::sin(0.9f * cycle + 1.7f * i + seed) * std::sin(0.37f * cycle + i);
            Particle light;
            light.kind = Kind::Light;
            light.r = 255;
            light.g = 150;
            light.b = 70;
            light.alpha = 0.35f * flicker * strength;
            light.x = spotX;
            light.y = spotY;
            light.size0 = light.size1 = 150.0f;
            light.birth = cycle;
            light.life = 1000;      // only this frame: it does not fade
            flashes.push_back(light);
        }
    }
}

void ParticleSystem::showMuzzleFlash(int bulletID, float x, float y, float direction, Uint32 shotCycle, Uint32 cycle) {
    constexpr Uint32 FLASH_CYCLES = 8;
    const float scale = muzzleScale(bulletID);
    Uint32 age = cycle - shotCycle;
    if(muzzleFlashesHeld && (age < MILLI2CYCLES(1000))) {
        age = 1;
    }
    if(!isEnabled() || (scale <= 0.0f) || (age >= FLASH_CYCLES)) {
        return;
    }

    Particle p;
    p.kind = Kind::Flash;
    p.r = 255;
    p.birth = cycle - age;
    p.life = FLASH_CYCLES;
    p.rotation = -direction;        // the screen's y axis points down

    const float forwardX = std::cos(direction);
    const float forwardY = -std::sin(direction);
    const auto addPart = [&](float forward, float size, Uint8 g, Uint8 b, float alpha) {
        p.x = x + forward * scale * forwardX;
        p.y = y + forward * scale * forwardY;
        p.size0 = p.size1 = size * scale;
        p.g = g;
        p.b = b;
        p.alpha = alpha;
        flashes.push_back(p);
    };
    addPart(12.0f, 22.0f, 150, 50, 1.0f);       // flame
    addPart(8.0f, 15.0f, 225, 150, 1.0f);       // hot core
    p.kind = Kind::Light;
    addPart(6.0f, 75.0f, 170, 85, 0.4f);        // light on the surroundings
}

bool ParticleSystem::drawShimmer(float screenX, float screenY, float radius, Uint32 seed, Uint32 cycle) {
    if(!isEnabled() || (screenTexture == nullptr) || (SDL_GetRenderTarget(renderer) != screenTexture) || (radius < 1.0f)) {
        return false;
    }

    // the screen cannot be read while drawing to it: copy the area first, with a border for the moved pixels
    const float amplitude = 0.055f * radius;
    const int halfSize = static_cast<int>(std::ceil(radius + 2.0f * amplitude)) + 1;
    const SDL_Rect area = { static_cast<int>(std::floor(screenX)) - halfSize, static_cast<int>(std::floor(screenY)) - halfSize, 2 * halfSize, 2 * halfSize };
    const SDL_Rect pixels = scaleToScreenTexture(area);
    if((shimmerTexture == nullptr) || (shimmerTexture->w < pixels.w) || (shimmerTexture->h < pixels.h)) {
        shimmerTexture = sdl2::texture_ptr{ MemoryLog::track(MemoryLog::Category::Other, SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, pixels.w, pixels.h)) };
        if(shimmerTexture == nullptr) {
            return false;
        }
        SDL_SetTextureScaleMode(shimmerTexture.get(), SDL_SCALEMODE_LINEAR);
        SDL_SetTextureBlendMode(shimmerTexture.get(), SDL_BLENDMODE_BLEND);
    }
    SDL_SetRenderTarget(renderer, shimmerTexture.get());
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 0);
    SDL_RenderClear(renderer);
    SDL_SetTextureBlendMode(screenTexture, SDL_BLENDMODE_NONE);
    const SDL_Rect copy = { 0, 0, pixels.w, pixels.h };
    sdl3::renderTexture(renderer, screenTexture, &pixels, &copy);
    setRenderTarget(screenTexture);

    constexpr int Rings = 8;
    constexpr int Segments = 32;
    const float time = (cycle + seed * 37u) * 0.11f;
    const float wave = 7.0f / radius;
    std::vector<SDL_Vertex> vertices;
    std::vector<int> mesh;
    vertices.reserve((Rings + 1) * Segments);
    mesh.reserve(Rings * Segments * 6);
    for(int ring = 0; ring <= Rings; ring++) {
        const float r = static_cast<float>(ring) / Rings;
        const float fade = std::min(1.0f, (1.0f - r) * 2.5f);
        const float alpha = fade * fade * (3.0f - 2.0f * fade);
        for(int segment = 0; segment < Segments; segment++) {
            const float angle = 6.2831853f * segment / Segments;
            const float dx = std::cos(angle) * r * radius;
            const float dy = std::sin(angle) * r * radius;
            const float x = screenX + dx + amplitude * (std::sin(dy * wave + time) + 0.5f * std::sin(dx * wave * 1.7f - time * 1.3f));
            const float y = screenY + dy + amplitude * 0.6f * std::sin(dx * wave * 1.3f + time * 0.8f);
            SDL_Vertex vertex;
            vertex.position = { screenX + dx, screenY + dy };
            vertex.color = { 1.0f, 1.0f, 1.0f, alpha };
            vertex.tex_coord = { (x - area.x) / area.w * pixels.w / shimmerTexture->w, (y - area.y) / area.h * pixels.h / shimmerTexture->h };
            vertices.push_back(vertex);
            if(ring < Rings) {
                const int next = (segment + 1) % Segments;
                const int a = ring * Segments + segment;
                const int b = ring * Segments + next;
                for(const int index : { a, b, b + Segments, a, b + Segments, a + Segments }) {
                    mesh.push_back(index);
                }
            }
        }
    }
    SDL_RenderGeometry(renderer, shimmerTexture.get(), vertices.data(), static_cast<int>(vertices.size()), mesh.data(), static_cast<int>(mesh.size()));
    return true;
}

bool ParticleSystem::createTexture() {
    const int width = CELL_SIZE * NUM_CELLS;
    std::vector<Uint8> pixels(static_cast<size_t>(width) * CELL_SIZE * 4, 255);

    for(int cell = 0; cell < NUM_CELLS; cell++) {
        for(int py = 0; py < CELL_SIZE; py++) {
            for(int px = 0; px < CELL_SIZE; px++) {
                const float nx = (px + 0.5f) / (CELL_SIZE/2) - 1.0f;
                const float ny = (py + 0.5f) / (CELL_SIZE/2) - 1.0f;
                // keep a transparent border, so neighboring cells never shine through
                const float falloff = std::max(0.0f, 1.0f - std::sqrt(nx*nx + ny*ny) * 1.06f);

                float a = falloff * falloff;
                if(cell >= FIRST_DEBRIS_CELL) {
                    // a piece with five uneven corners; every side has its own brightness, as if it were bent
                    const Uint32 seed = static_cast<Uint32>(cell) * 104729u;
                    constexpr int SIDES = 5;
                    float edge = 1.0f;
                    float shade = 1.0f;
                    for(int side = 0; side < SIDES; side++) {
                        const float angle = (side + 0.7f * valueNoise(static_cast<float>(side), 1.0f, seed)) * 6.2831853f / SIDES;
                        const float size = 0.34f + 0.5f * valueNoise(static_cast<float>(side), 3.0f, seed);
                        const float inside = size - (nx * std::cos(angle) + ny * std::sin(angle));
                        if(inside < edge) {
                            edge = inside;
                            shade = 0.55f + 0.45f * valueNoise(static_cast<float>(side), 5.0f, seed);
                        }
                    }
                    a = std::min(1.0f, std::max(0.0f, edge * 12.0f));
                    for(int channel = 0; channel < 3; channel++) {
                        pixels[(static_cast<size_t>(py) * width + cell * CELL_SIZE + px) * 4 + channel] = toByte(shade);
                    }
                } else if(cell > 0) {
                    const Uint32 seed = static_cast<Uint32>(cell) * 7919u;
                    const float noise = 0.65f * valueNoise(px / 11.0f, py / 11.0f, seed) + 0.35f * valueNoise(px / 5.0f, py / 5.0f, seed + 101u);
                    a = std::min(1.0f, falloff * 2.0f) * std::min(1.0f, std::max(0.0f, noise * 1.9f - 0.45f + falloff * 0.35f));
                }
                pixels[(static_cast<size_t>(py) * width + cell * CELL_SIZE + px) * 4 + 3] = toByte(a);
            }
        }
    }

    texture = sdl2::texture_ptr{ MemoryLog::track(MemoryLog::Category::Other, SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, width, CELL_SIZE)) };
    if((texture == nullptr) || !SDL_UpdateTexture(texture.get(), nullptr, pixels.data(), width * 4)) {
        SDL_Log("Warning: HD effects are off, the particle texture cannot be created: %s", SDL_GetError());
        texture.reset();
        textureFailed = true;
        return false;
    }
    SDL_SetTextureScaleMode(texture.get(), SDL_SCALEMODE_LINEAR);
    return true;
}

void ParticleSystem::appendDebris(const Particle& p, float age, float originX, float originY, float zoom) {
    const float t = std::min(1.0f, age / p.flight);
    const float height = 4.0f * p.height * t * (1.0f - t);
    Particle piece = p;
    piece.x += p.vx * t * p.flight;
    piece.y += p.vy * t * p.flight;
    piece.rotation += p.spin * t * p.flight;
    piece.vx = piece.vy = 0.0f;
    piece.alpha = std::min(1.0f, (p.life - age) / 40.0f);       // it fades away at the end

    // the shadow falls to the right like all others and is further away the higher the piece flies
    Particle shadow = piece;
    shadow.r = shadow.g = shadow.b = 0;
    shadow.alpha *= 0.45f;
    shadow.x += 2.0f + 0.35f * height;
    shadow.y += 1.0f + 0.15f * height;
    appendQuad(debrisQuads, shadow, age, originX, originY, zoom);

    piece.y -= height;
    appendQuad(debrisQuads, piece, age, originX, originY, zoom);
}

void ParticleSystem::appendQuad(std::vector<SDL_Vertex>& target, const Particle& p, float age, float originX, float originY, float zoom) const {
    const float t = age / p.life;                                                       // 0 = birth, 1 = end
    const float way = (p.drag > 0.0f) ? (1.0f - std::exp(-p.drag * age)) / p.drag : age;
    const float centerX = originX + (p.x + p.vx * way) * zoom;
    const float centerY = originY + (p.y + p.vy * way - p.rise * age) * zoom;
    const float halfSize = 0.5f * zoom * (p.size0 + (p.size1 - p.size0) * std::sqrt(t));

    float alpha = p.alpha;
    float g = p.g / 255.0f;
    float b = p.b / 255.0f;
    float c = std::cos(p.rotation);
    float s = std::sin(p.rotation);
    float halfLength = halfSize;

    if(p.kind == Kind::Smoke) {
        alpha *= std::min(1.0f, t * 8.0f) * (1.0f - t);
    } else if(p.kind != Kind::Debris) {
        alpha *= (1.0f - t) * (1.0f - t);
        if(p.kind == Kind::Flash) {
            halfLength = halfSize * 2.0f;
        } else if(p.kind != Kind::Light) {
            // cools down from yellow to red
            g *= 1.0f - 0.65f * t;
            b *= 1.0f - t;
        }
        if(p.kind == Kind::Spark) {
            const float speed = std::sqrt(p.vx*p.vx + p.vy*p.vy);
            if(speed > 0.0f) {
                c = p.vx / speed;
                s = p.vy / speed;
            }
            halfLength = halfSize + speed * std::exp(-p.drag * age) * 1.6f * zoom;
        }
    }

    if(centerX + halfLength < 0.0f || centerX - halfLength > settings.video.width
       || centerY + halfLength < 0.0f || centerY - halfLength > settings.video.height) {
        return;
    }

    const SDL_Color color = { p.r, toByte(g), toByte(b), toByte(alpha) };
    const float u0 = static_cast<float>(p.cell) / NUM_CELLS;
    const float u1 = static_cast<float>(p.cell + 1) / NUM_CELLS;

    static constexpr float cornerX[4] = { -1.0f, 1.0f, 1.0f, -1.0f };
    static constexpr float cornerY[4] = { -1.0f, -1.0f, 1.0f, 1.0f };
    for(int i = 0; i < 4; i++) {
        const float dx = cornerX[i] * halfLength;
        const float dy = cornerY[i] * halfSize;
        SDL_Vertex vertex;
        vertex.position = { centerX + dx*c - dy*s, centerY + dx*s + dy*c };
        vertex.color = { color.r / 255.0f, color.g / 255.0f, color.b / 255.0f, color.a / 255.0f };
        vertex.tex_coord = { (cornerX[i] < 0.0f) ? u0 : u1, (cornerY[i] < 0.0f) ? 0.0f : 1.0f };
        target.push_back(vertex);
    }
}

void ParticleSystem::render(const std::vector<SDL_Vertex>& quads, SDL_BlendMode blendMode) {
    if(quads.empty()) {
        return;
    }
    const size_t numIndices = quads.size() / 4 * 6;
    while(indices.size() < numIndices) {
        const int first = static_cast<int>(indices.size() / 6 * 4);
        for(const int offset : { 0, 1, 2, 0, 2, 3 }) {
            indices.push_back(first + offset);
        }
    }
    SDL_SetTextureBlendMode(texture.get(), blendMode);
    SDL_RenderGeometry(renderer, texture.get(), quads.data(), static_cast<int>(quads.size()), indices.data(), static_cast<int>(numIndices));
}

bool ParticleSystem::prepareLight() {
    if((screenTexture == nullptr) || (SDL_GetRenderTarget(renderer) != screenTexture)) {
        return false;
    }
    const bool active = lightPass.prepare(renderer, screenTexture->w, screenTexture->h, static_cast<LightQuality>(settings.video.lightQuality));
    setRenderTarget(screenTexture);     // the first call measures the speed with a target of its own
    return active;
}

void ParticleSystem::addToPicture(const Particle& p, float age, float originX, float originY, float zoom) {
    if(p.kind == Kind::Debris) {
        appendDebris(p, age, originX, originY, zoom);
        return;
    }
    if(p.kind != Kind::Light) {
        appendQuad((p.kind == Kind::Smoke) ? smokeQuads : glowQuads, p, age, originX, originY, zoom);
        return;
    }
    // the light of explosions, rockets and muzzle flashes follows the effect strength (0 to 150 %)
    const float effectStrength = (currentGame != nullptr) ? currentGame->getEffectStrength() : 1.0f;
    if(effectStrength <= 0.0f) {
        return;
    }
    if(!lightPass.isActive()) {
        Particle glow = p;
        glow.alpha = std::min(1.0f, p.alpha * effectStrength);
        appendQuad(glowQuads, glow, age, originX, originY, zoom);
        return;
    }

    constexpr float LIGHT_RADIUS = 1.4f;        // real light reaches further than a glowing dot, but shows only on surfaces
    constexpr float LIGHT_GAIN = 1.8f;
    const float t = age / p.life;
    const float pixels = zoom * screenTextureScale;
    const float diameter = p.size0 + (p.size1 - p.size0) * std::sqrt(t);
    const float brightness = LIGHT_GAIN * effectStrength * p.alpha * (1.0f - t) * (1.0f - t) / 255.0f;
    lightPass.addLight((originX + p.x * zoom) * screenTextureScale, (originY + p.y * zoom) * screenTextureScale,
                       0.5f * diameter * LIGHT_RADIUS * pixels, p.r * brightness, p.g * brightness, p.b * brightness);
}

void ParticleSystem::beginFrame() {
    surfaces.clear();
    HDSprite::recordSurfaces((isEnabled() && lightPass.wantsSurfaces()) ? &surfaces : nullptr);
}

static double milliseconds(Uint64 from, Uint64 to) {
    return static_cast<double>(to - from) * 1000.0 / static_cast<double>(SDL_GetPerformanceFrequency());
}

void ParticleSystem::draw(Uint32 cycle) {
    if(!isEnabled()) {
        heatSpots.clear();
        shownFlames.clear();
        HDSprite::recordSurfaces(nullptr);
        flashes.clear();
        return;
    }
    drawAnimations(cycle);
    HDSprite::recordSurfaces(nullptr);
    if(textureFailed) {
        flashes.clear();
        return;
    }

    const Uint64 start = SDL_GetPerformanceCounter();

    debrisQuads.clear();
    smokeQuads.clear();
    glowQuads.clear();
    const bool lit = prepareLight();

    const float zoom = static_cast<float>(world2zoomedWorld(TILESIZE)) / TILESIZE;
    const auto originX = static_cast<float>(screenborder->world2screenX(0));
    const auto originY = static_cast<float>(screenborder->world2screenY(0));

    size_t alive = 0;
    for(size_t i = 0; i < particles.size(); i++) {
        Particle& p = particles[(nextParticle + i) % particles.size()];     // oldest first
        if(p.kind == Kind::None) {
            continue;
        }
        const auto age = static_cast<Sint32>(cycle - p.birth);
        if(age >= static_cast<Sint32>(p.life)) {
            p.kind = Kind::None;
            continue;
        }
        alive++;
        if(age >= 0 && !Tile::isWorldPosHiddenInHD(p.x, p.y)) {     // the fog reveals nothing
            addToPicture(p, static_cast<float>(age), originX, originY, zoom);
        }
    }

    alive += flashes.size();
    for(const Particle& p : flashes) {
        if(Tile::isWorldPosHiddenInHD(p.x, p.y)) {
            continue;
        }
        addToPicture(p, static_cast<float>(cycle - p.birth), originX, originY, zoom);
    }
    flashes.clear();

    if((alive > 0) && ((texture != nullptr) || createTexture())) {
        render(debrisQuads, SDL_BLENDMODE_BLEND);
        render(smokeQuads, SDL_BLENDMODE_BLEND);
        double lightMsNow = 0.0;
        if(lit) {
            // the light changes the render target, so SDL has to send the whole world to the graphics card first:
            // do it here, otherwise that would be counted as light
            const Uint64 flushStart = SDL_GetPerformanceCounter();
            SDL_FlushRenderer(renderer);
            const Uint64 lightStart = SDL_GetPerformanceCounter();
            // may replace screenTexture by another texture of the same size
            lightPass.addSurfaces(surfaces);
            lightPass.render(screenTexture, SDL_FColor{ 1.0f, 1.0f, 1.0f, 1.0f });
            const Uint64 lightEnd = SDL_GetPerformanceCounter();
            lightMs += milliseconds(lightStart, lightEnd);
            lightMsNow = milliseconds(flushStart, lightEnd);
        }
        render(glowQuads, SDL_BLENDMODE_ADD);

        maxAlive = std::max(maxAlive, alive);
        framesDrawn++;
        drawMs += milliseconds(start, SDL_GetPerformanceCounter()) - lightMsNow;
    }
}
