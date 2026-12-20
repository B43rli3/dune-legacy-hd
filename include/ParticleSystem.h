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

#ifndef PARTICLESYSTEM_H
#define PARTICLESYSTEM_H

#include <DataTypes.h>
#include <LightPass.h>
#include <misc/SDL2pp.h>

#include <SDL3/SDL.h>

#include <cstddef>
#include <vector>

class HDSprite;

/**
    Sparks, smoke, light and dust on top of the classic explosions and rockets (HD effects).

    Pure decoration: the simulation never reads anything from here, particles are not saved and the random numbers
    come from an own generator, so multiplayer, replays and savegames are unaffected.

    The state of a particle follows from its age, there is no update step. Ages are measured in game cycles, so the
    particles stop when the game is paused. A fixed budget limits the work per frame: new particles replace the oldest.
*/
class ParticleSystem {
public:
    static constexpr int MAX_PARTICLES = 4000;

    ParticleSystem();
    ~ParticleSystem();

    ParticleSystem(const ParticleSystem&) = delete;
    ParticleSystem& operator=(const ParticleSystem&) = delete;

    /// the only place that decides whether HD effects are shown
    static bool isEnabled();

    /**
        Lets a round area of the world that is already drawn shimmer like hot air (sandworm, sonic bullet).
        \param screenX, screenY  center (screen coordinates)
        \param radius            the effect fades out towards it (screen pixels)
        \param seed              different for each shimmering object
        \return false if it is not possible, then the classic shimmer has to be drawn
    */
    bool drawShimmer(float screenX, float screenY, float radius, Uint32 seed, Uint32 cycle);

    /// the level in use, never Auto; correct after the first draw()
    LightQuality getLightQuality() const { return isEnabled() ? lightPass.getQuality() : LightQuality::Off; }

    /// loads the explosion pictures once; otherwise it happens at the first explosion
    void loadAnimations();

    /**
        Adds the particles of an explosion.
        \param explosionID  type of the explosion (Explosion_...)
        \param position     center in world coordinates
        \param house        owner of a gas cloud
        \param cycle        current game cycle
    */
    void addExplosion(Uint32 explosionID, const Coord& position, int house, Uint32 cycle);

    /// adds only the HD animation of an explosion that started at the given cycle, without light and particles
    void addAnimation(Uint32 explosionID, const Coord& position, int house, Uint32 birth, float scale = 1.0f);

    /// how far the view is moved by the last big explosion (world pixels); only for drawing
    Coord getShake(Uint32 cycle) const;

    /// a ring that runs away from a big explosion, see PostPass::Wave
    struct ShockWave {
        float  x, y;            ///< center in tiles
        float  radius;          ///< in tiles
        float  strength;        ///< way of the pixels in tiles
    };

    /// shock waves of visible explosions at this game cycle, strongest first
    std::vector<ShockWave> getShockWaves(Uint32 cycle) const;

    /// hot air above a visible fire or explosion of the last draw()
    struct HeatSpot {
        float  x, y;            ///< center in tiles
        float  radius;          ///< in tiles
        float  strength;        ///< 0..1
    };

    /// fires and explosions of the last draw(), strongest first
    const std::vector<HeatSpot>& getHeatSpots() const { return heatSpots; }

    /// glowing embers where something was destroyed, visible on the screen at this game cycle, strongest first
    std::vector<HeatSpot> getEmbers(Uint32 cycle) const;

    /// HD animation that replaces the classic graphic of this explosion, or nullptr
    static const HDSprite* getAnimation(Uint32 explosionID);

    /**
        Adds the trail of a rocket for one game cycle.
        \param x, y     position of the rocket before this cycle in world coordinates
        \param dx, dy   movement in this cycle
        \param scale    size, 1 = normal rocket
        \param cycle    current game cycle
    */
    void addRocketTrail(float x, float y, float dx, float dy, float scale, Uint32 cycle, const SDL_Color* tint = nullptr);

    /**
        The wave of a sonic tank is here in this game cycle; the post pass ripples the air ahead of it and in its wake.
        \param x, y     front of the wave in world coordinates
        \param dx, dy   movement in this cycle
    */
    void addSonicWave(float x, float y, float dx, float dy, Uint32 cycle);

    /// waves of sonic tanks visible on the screen: x, y in tiles, radius and strength = direction with the strength as length
    std::vector<HeatSpot> getSonicWaves(Uint32 cycle) const;

    /**
        Thin trails of condensed air behind the wing tips of a fast aircraft. Call it once per game cycle.
        \param angle    direction of flight in radians, counter-clockwise
        \param speed    world pixels per game cycle
        \param span     half the width of the wings in world pixels
    */
    void addContrails(float x, float y, float angle, float speed, float span, Uint32 cycle);

    /**
        Adds the glowing trace of a shell for one game cycle.
        \param x, y     drawn position of the shell before this cycle in world coordinates
        \param dx, dy   movement in this cycle
        \param scale    size, 1 = shell of a tank
    */
    void addTracer(float x, float y, float dx, float dy, float scale, Uint32 cycle);

    /// smoke at the barrel after a shot of this bullet type
    void addMuzzleSmoke(int bulletID, float x, float y, Uint32 cycle);

    /**
        Shows the muzzle flash in the next draw() only. Call it in every frame with the current position of the barrel.
        \param x, y        end of the barrel in world coordinates
        \param direction   direction of the barrel in radians, counter-clockwise
        \param shotCycle   game cycle of the shot, the flash is over after a few cycles
    */
    void showMuzzleFlash(int bulletID, float x, float y, float direction, Uint32 shotCycle, Uint32 cycle);

    /**
        Shows a column of smoke in the next draw() only, replaces the classic smoke of damaged things. Call it in every
        frame; the picture depends only on the arguments, so it is the same after loading a game.
        \param seed        makes columns different, e.g. an object ID
        \param x, y        source of the smoke in world coordinates
        \param scale       1 = a damaged tank
        \param start       game cycle when it began to smoke
        \param end         game cycle when the source stops
    */
    void showSmoke(Uint32 seed, float x, float y, float scale, Uint32 start, Uint32 end, Uint32 cycle, SDL_Color color = { 24, 24, 24, 255 },
                   float alpha = 0.85f, float rise = 1.0f);

    /**
        Shows smoke, steam or dust of a working object in the next draw() only, e.g. steam of a refinery that unloads spice.
        Call it in every frame; while it works the source stays on, afterwards the last puffs fade.
        \param from, to   game cycles when it began and last worked
    */
    void showWork(Uint32 seed, float x, float y, float scale, Uint32 from, Uint32 to, SDL_Color color, float alpha, float rise, Uint32 cycle);

    /**
        Dust that the rotor wind of a hovering carryall blows over the ground. Call it once per game cycle.
        \param x, y   ground below the carryall in world coordinates
    */
    void addDownwash(float x, float y, Uint32 cycle);

    /**
        Shows the damage of a structure in the next draw() only: below half of its health it smokes, below a quarter it
        burns. Call it in every frame; the picture depends only on the arguments, so it is the same after loading a game.
        \param seed        e.g. the object ID: where the smoke and fire come from
        \param x, y        left upper corner of the structure in world coordinates
        \param sizeX, sizeY size of the structure in tiles
        \param health      0..1
    */
    void showDamage(Uint32 seed, float x, float y, int sizeX, int sizeY, float health, Uint32 cycle);

    /// visual test: muzzle flashes stay for a second
    void holdMuzzleFlashes(bool hold) { muzzleFlashesHeld = hold; }

    /// call it before the world is drawn: remembers the HD sprites for the light until draw()
    void beginFrame();

    /**
        Dust behind a vehicle that drives on sand or spice, nothing on other ground. Call it once per game cycle.
        \param seed        spreads the puffs of several vehicles over time, e.g. an object ID
        \param x, y        middle of the vehicle in world coordinates
        \param dx, dy      movement in this cycle
        \param scale       1 = tank
    */
    void addVehicleDust(Uint32 seed, float x, float y, float dx, float dy, float scale, Uint32 cycle);

    /**
        Sand thrown up by a sandworm.
        \param radius      the puffs start at about this distance (world pixels) from x, y: 0 = above the worm, larger = ring around the mouth
    */
    void addWormSand(float x, float y, float radius, float scale, int count, Uint32 cycle);

    /**
        A sandworm burrows here: it leaves a track of moved sand that calms down after a few seconds. Call it once per
        game cycle while the worm moves under the sand.
        \param worm   object ID of the worm
        \param x, y   middle of the worm in world coordinates
    */
    void addWormTrack(Uint32 worm, float x, float y, Uint32 cycle);

    /// tracks of sandworms visible on the screen at this game cycle, the youngest first (strength 1 = the worm is here now)
    std::vector<HeatSpot> getWormTrack(Uint32 cycle) const;

    /**
        A sandworm comes out of the sand to eat: a fountain of sand and a ring of dust.
        \param x, y   middle of the mouth in world coordinates
    */
    void addSandFountain(float x, float y, Uint32 cycle);

    /// draws all living particles; smoke and dust first, glowing particles on top
    void draw(Uint32 cycle);

private:
    enum class Kind : Uint8 { None, Smoke, Fire, Spark, Light, Flash, Debris };

    struct Particle {
        Kind   kind = Kind::None;
        Uint8  cell = 0;                ///< cell in the texture atlas
        Uint8  r = 255, g = 255, b = 255;
        float  alpha = 1.0f;
        float  x = 0.0f, y = 0.0f;      ///< start position (world coordinates)
        float  vx = 0.0f, vy = 0.0f;    ///< start speed (world units per game cycle)
        float  drag = 0.0f;             ///< how fast the start speed is lost, 0 = never
        float  rise = 0.0f;             ///< constant upward speed (world units per game cycle)
        float  size0 = 1.0f;            ///< diameter at birth (world units)
        float  size1 = 1.0f;            ///< diameter at the end of its life
        float  rotation = 0.0f;         ///< radians
        float  spin = 0.0f;             ///< Debris: radians per game cycle until it lands
        float  height = 0.0f;           ///< Debris: highest point of its flight (world units)
        float  flight = 1.0f;           ///< Debris: game cycles until it lands
        Uint32 birth = 0;               ///< game cycle, may be in the future
        Uint32 life = 1;                ///< game cycles
    };

    /// HD animation of an explosion; it has its own duration, so it can be longer than the classic one
    struct Animation {
        Uint32 explosionID;
        Coord  position;
        int    house;
        float  scale;                   ///< 1 = size of the picture
        Uint32 birth;                   ///< game cycle, may be in the future
        Uint32 life;                    ///< game cycles
    };

    void drawAnimations(Uint32 cycle);

    void add(const Particle& particle);
    float random(float from, float to);
    static float muzzleScale(int bulletID);

    void addLight(float x, float y, float size, float alpha, Uint32 birth, Uint32 life);
    void addFire(float x, float y, float size, Uint32 birth, Uint32 life);
    void addSparks(float x, float y, int count, float speed, Uint32 cycle);
    void addPuff(float x, float y, float size0, float size1, SDL_Color color, float alpha, float rise, Uint32 birth, Uint32 life);
    void addDust(float x, float y, float scale, int count, Uint32 cycle);

    /// what a hit throws up depends on what is there: sand sprays, rock splinters, metal throws sparks
    void addImpact(float x, float y, float scale, Uint32 cycle);
    void addDebris(float x, float y, float scale, int count, Uint32 cycle);
    void addDestruction(Uint32 explosionID, const Coord& position, int house, Uint32 cycle);

    bool createTexture();
    bool prepareLight();
    void addToPicture(const Particle& particle, float age, float originX, float originY, float zoom);
    void appendDebris(const Particle& particle, float age, float originX, float originY, float zoom);
    void appendQuad(std::vector<SDL_Vertex>& target, const Particle& particle, float age, float originX, float originY, float zoom) const;
    void render(const std::vector<SDL_Vertex>& quads, SDL_BlendMode blendMode);

    std::vector<LitSurface> surfaces;       ///< HD sprites of this frame
    std::vector<Animation>  animations;     ///< oldest first
    bool                    animationsLoaded = false;
    std::vector<Particle>   flashes;        ///< muzzle flashes of the current frame
    bool                    muzzleFlashesHeld = false;
    std::vector<Particle>   particles;      ///< ring buffer
    size_t                  nextParticle = 0;
    Uint32                  randomState = 0x9E3779B9u;
    Uint32                  shakeStart = 0;
    float                   shakeStrength = 0.0f;   ///< world pixels
    struct WaveStart {
        float  x, y;            ///< center in world pixels
        float  radius;          ///< tiles
        float  strength;        ///< tiles
        Uint32 birth;
    };
    std::vector<WaveStart>  waveStarts;     ///< oldest first
    std::vector<HeatSpot>   heatSpots;      ///< of the last draw()
    struct Ember {
        float  x, y;            ///< center in world pixels
        float  radius;          ///< tiles
        Uint32 birth;
        Uint32 life;            ///< game cycles
        int    parts;           ///< explosions in this spot, e.g. the tiles of a structure
    };
    std::vector<Ember>      embers;         ///< oldest first
    struct TrackPoint {
        float  x, y;            ///< world pixels
        Uint32 worm;            ///< object ID
        Uint32 birth;           ///< game cycle
    };
    std::vector<TrackPoint> wormTrack;      ///< oldest first
    std::vector<TrackPoint> wormHeads;      ///< where each worm was in the last game cycle
    struct SonicPoint {
        float  x, y;            ///< world pixels
        float  dx, dy;          ///< movement per game cycle
        Uint32 cycle;
    };
    std::vector<SonicPoint> sonicPoints;    ///< waves of the last game cycles
    struct ShownFlame {
        Coord  position;        ///< world pixels
        float  scale;
        Uint32 seed;
    };
    std::vector<ShownFlame> shownFlames;    ///< fires of damaged structures for the next draw()
    void addEmbers(float x, float y, float radius, Uint32 cycle, Uint32 life);
    void addShockWave(float x, float y, float radius, float strength, Uint32 cycle);

    sdl2::texture_ptr       texture;
    sdl2::texture_ptr       shimmerTexture;     ///< copy of the part of the screen that shimmers
    bool                    textureFailed = false;
    LightPass               lightPass;      ///< lights the world; without it lights are drawn as glowing dots
    std::vector<SDL_Vertex> debrisQuads;
    std::vector<SDL_Vertex> smokeQuads;
    std::vector<SDL_Vertex> glowQuads;
    std::vector<int>        indices;

    // statistics for the log
    size_t                  maxAlive = 0;
    Uint32                  framesDrawn = 0;
    double                  drawMs = 0.0;
    double                  lightMs = 0.0;
};

#endif // PARTICLESYSTEM_H
