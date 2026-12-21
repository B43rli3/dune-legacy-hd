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

#include <main.h>

#include <globals.h>

#include <config.h>

#include <FileClasses/FileManager.h>
#include <FileClasses/GFXManager.h>
#include <FileClasses/SFXManager.h>
#include <FileClasses/FontManager.h>
#include <FileClasses/TextManager.h>
#include <FileClasses/INIFile.h>
#include <FileClasses/Palfile.h>
#include <FileClasses/music/DirectoryPlayer.h>
#include <FileClasses/music/ADLPlayer.h>
#include <FileClasses/music/XMIPlayer.h>

#include <GUI/GUIStyle.h>
#include <GUI/dune/DuneStyle.h>

#include <Menu/MainMenu.h>
#include <Menu/MultiPlayerMenu.h>
#include <Menu/OptionsMenu.h>
#include <Menu/CustomGameStatsMenu.h>
#include <Menu/CampaignStatsMenu.h>
#include <Menu/MapChoice.h>
#include <Menu/BriefingMenu.h>
#include <FileClasses/LoadSavePNG.h>

#include <misc/fnkdat.h>
#include <misc/draw_util.h>
#include <misc/FileSystem.h>
#include <misc/Scaler.h>
#include <misc/string_util.h>
#include <misc/exceptions.h>
#include <misc/MemoryLog.h>
#include <misc/format.h>
#include <misc/SDL2pp.h>

#include <players/QuantBotConfig.h>
#include <mod/ModManager.h>

#include <CrashHandler.h>
#include <SoundPlayer.h>

#include <mmath.h>

#include <CutScenes/Intro.h>
#include <CutScenes/Meanwhile.h>
#include <CutScenes/Finale.h>
#include <CursorManager.h>
#include <Game.h>
#include <HDUI.h>
#include <HDItemPictures.h>
#include <LightPass.h>
#include <GameInitSettings.h>
#include <sand.h>

#include <SDL3_ttf/SDL_ttf.h>

#include <algorithm>
#include <iostream>
#include <fstream>
#include <sstream>
#include <typeinfo>
#include <future>
#include <array>
#include <ctime>
//#include <sys/types.h>
//#include <sys/stat.h>
#include <fcntl.h>


#ifdef _WIN32
    #include <windows.h>
    #include <stdio.h>
    #include <io.h>
#else
    #include <sys/types.h>
    #include <pwd.h>
    #include <unistd.h>
#endif

#ifdef __APPLE__
#include <misc/MacFunctions.h>
#endif

#if !defined(__GNUG__) || (defined(_GLIBCXX_HAS_GTHREADS) && defined(_GLIBCXX_USE_C99_STDINT_TR1) && (ATOMIC_INT_LOCK_FREE > 1) && !defined(_GLIBCXX_HAS_GTHREADS))
// g++ does not provide std::async on all platforms
#define HAS_ASYNC
#endif

#if defined( __clang__ ) || defined(__GNUG__) || defined( __GLIBCXX__ ) || defined( __GLIBCPP__ )
#include <cxxabi.h>
inline std::string demangleSymbol(const char* symbolname) {
    int status = 0;
    std::size_t size = 0;
    char* result = abi::__cxa_demangle(symbolname, nullptr, &size, &status);
    if(status != 0) {
        return std::string(symbolname);
    } else {
        std::string name = std::string(result);
        std::free(result);
        return name;
    }
}
#else
inline std::string demangleSymbol(const char* symbolname) {
    return std::string(symbolname);
}
#endif

void setVideoMode(SDL_DisplayID displayIndex);
static bool SDLCALL fullscreenEventWatch(void* userdata, SDL_Event* event);
void realign_buttons();

static void printUsage() {
    fprintf(stderr, "Usage:\n\tdunelegacy [--showlog] [--fullscreen|--window] [--PlayerName=X] [--ServerPort=X]\n");
    fprintf(stderr, "\tdunelegacy --test-map=<map.ini> [--test-screenshot=<out.png>] [--test-seconds=N] [--test-savegame=<out.sav>] [--test-host=<map.ini>] [--test-join=<host:port>] [--test-select] [--test-select-one=N] [--test-stats=custom|campaign] [--test-mapchoice=HOUSE,MISSION] [--test-briefing=HOUSE,MISSION] [--test-cutscene=intro|meanwhile,HOUSE,1|2|finale,HOUSE] [--test-reveal] [--test-effects] [--test-muzzle] [--test-construction] [--test-storm] [--test-devil] [--test-settings] [--test-queue] [--test-ai=CLASS] [--test-ai-damage] [--test-stale-objects]\n");
    fprintf(stderr, "\t\tAutomated visual test: start the map directly (first house = you, others = qBotDefend,\n");
    fprintf(stderr, "\t\tall on one team), save a screenshot after N seconds of game time (default 3) and quit.\n");
}

float getLogicalToPhysicalResolutionFactor(int physicalWidth, int physicalHeight) {
    // "UI Scale" in the config: physical pixels per logical pixel; bigger = larger map tiles, buttons and menus
    if(settings.video.uiScale >= 1.0f) {
        return settings.video.uiScale;
    }

    // high-density laptop panels (MacBook Retina 3024x1964 / 3456x2234) count like 4K: UI about 1150x740
    if((physicalWidth >= 1280*3 && physicalHeight >= 720*3) || (physicalWidth >= 3000 && physicalHeight >= 1800)) {
        return 3;
    } else if(physicalWidth >= 640*2 && physicalHeight >= 480*2) {
        return 2;
    } else {
        return 1;
    }
}

/**
    Display modes are in pixels, but with SDL_WINDOW_HIGH_PIXEL_DENSITY a window size is in points
    (macOS Retina: 3456x2234 pixels = 1728x1117 points). Keep the window inside the display.
*/
static void clampWindowSizeToDisplay(SDL_DisplayID displayIndex, int& w, int& h) {
    SDL_Rect bounds;
    if(SDL_GetDisplayBounds(displayIndex, &bounds) && bounds.w > 0 && bounds.h > 0) {
        if(w > bounds.w || h > bounds.h) {
            const float f = std::min(static_cast<float>(bounds.w) / w, static_cast<float>(bounds.h) / h);
            w = std::max(1, static_cast<int>(w * f));
            h = std::max(1, static_cast<int>(h * f));
        }
    }
}

/**
    SDL3 display modes are in points plus a pixel density (SDL2 gave pixels): macOS Retina 1728x1117 points
    at density 2 = 3456x2234 pixels. The settings keep pixels, so convert at every place that reads a mode.
*/
static float getDisplayPixelDensity(SDL_DisplayID displayIndex) {
    const SDL_DisplayMode* pMode = SDL_GetDesktopDisplayMode(displayIndex);
    return (pMode != nullptr && pMode->pixel_density > 0.0f) ? pMode->pixel_density : 1.0f;
}

static int modePixelsW(const SDL_DisplayMode& mode) {
    return static_cast<int>(std::lround(mode.w * ((mode.pixel_density > 0.0f) ? mode.pixel_density : 1.0f)));
}

static int modePixelsH(const SDL_DisplayMode& mode) {
    return static_cast<int>(std::lround(mode.h * ((mode.pixel_density > 0.0f) ? mode.pixel_density : 1.0f)));
}

void setVideoMode(SDL_DisplayID displayIndex)
{
    if(displayIndex == 0) {
        displayIndex = SDL_GetPrimaryDisplay();
    }

    // full pixel resolution on Retina displays (window size stays in points; see updateScreenTexture())
    SDL_WindowFlags videoFlags = SDL_WINDOW_HIGH_PIXEL_DENSITY;

    // full screen is switched on after the window is placed (see below): on the Mac a window created with
    // SDL_WINDOW_FULLSCREEN ended up as a normal window when it was positioned afterwards
#ifdef __APPLE__
    // macOS only offers the green full screen button (and View > Enter Full Screen, Ctrl+Cmd+F) for resizable
    // windows; the game follows any window size (updateScreenTexture(), logical presentation)
    videoFlags |= SDL_WINDOW_RESIZABLE;
#endif

    SDL_DisplayMode closestDisplayMode;

    // the settings are in pixels, SDL_GetClosestFullscreenDisplayMode wants points
    const float density = getDisplayPixelDensity(displayIndex);
    const int wantedW = static_cast<int>(std::lround(settings.video.physicalWidth / density));
    const int wantedH = static_cast<int>(std::lround(settings.video.physicalHeight / density));
    if(!SDL_GetClosestFullscreenDisplayMode(displayIndex, wantedW, wantedH, 0.0f, true, &closestDisplayMode)) {
        SDL_Log("Warning: Falling back to a display resolution of 640x480!");
        settings.video.physicalWidth = 640;
        settings.video.physicalHeight = 480;
        float factor = getLogicalToPhysicalResolutionFactor(settings.video.physicalWidth, settings.video.physicalHeight);
        // Prevent division by zero and ensure minimum dimensions
        if(factor < 1.0f) {
            factor = 1.0f;
        }
        settings.video.width = static_cast<int>(std::floor(settings.video.physicalWidth / factor));
        settings.video.height = static_cast<int>(std::floor(settings.video.physicalHeight / factor));
        // Ensure minimum dimensions
        if(settings.video.width < 640) settings.video.width = 640;
        if(settings.video.height < 480) settings.video.height = 480;
    } else {
        settings.video.physicalWidth = modePixelsW(closestDisplayMode);
        settings.video.physicalHeight = modePixelsH(closestDisplayMode);
        float factor = getLogicalToPhysicalResolutionFactor(settings.video.physicalWidth, settings.video.physicalHeight);
        // Prevent division by zero and ensure minimum dimensions
        if(factor < 1.0f) {
            factor = 1.0f;
        }
        settings.video.width = static_cast<int>(std::floor(settings.video.physicalWidth / factor));
        settings.video.height = static_cast<int>(std::floor(settings.video.physicalHeight / factor));
        
        // Ensure minimum dimensions
        if(settings.video.width < 640) settings.video.width = 640;
        if(settings.video.height < 480) settings.video.height = 480;
    }

    // The "gpu" renderer (Direct3D 12 or Vulkan on Windows, Metal on the Mac) is the only one that runs our shaders.
    // SDL tries the list from left to right; the environment variable SDL_RENDER_DRIVER overrides it.
    const bool shadersWanted = settings.video.hdEffects && ((settings.video.lightQuality < 0) || (settings.video.lightQuality > static_cast<int>(LightQuality::Low)));
#ifdef _WIN32
    SDL_SetHint(SDL_HINT_RENDER_DRIVER, shadersWanted ? "gpu,direct3d11" : "direct3d11");
#elif defined(__APPLE__)
    SDL_SetHint(SDL_HINT_RENDER_DRIVER, shadersWanted ? "gpu,metal" : "");
#else
    // let SDL choose the best renderer
    static_cast<void>(shadersWanted);
    SDL_SetHint(SDL_HINT_RENDER_DRIVER, "");
#endif
    // the window size is in points (SDL_WINDOW_HIGH_PIXEL_DENSITY gives the full pixels for drawing)
    int windowW = std::max(1, static_cast<int>(std::lround(settings.video.physicalWidth / density)));
    int windowH = std::max(1, static_cast<int>(std::lround(settings.video.physicalHeight / density)));
    clampWindowSizeToDisplay(displayIndex, windowW, windowH);

    window = SDL_CreateWindow("Dune Legacy", windowW, windowH, videoFlags);
    if (!window) {
        fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        exit(EXIT_FAILURE);
    }
    SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED_DISPLAY(displayIndex), SDL_WINDOWPOS_CENTERED_DISPLAY(displayIndex));
#ifdef __APPLE__
    SDL_SetWindowMinimumSize(window, 640, 480);
#endif
    if(settings.video.fullscreen) {
        // borderless full screen on the desktop resolution (SDL2: SDL_WINDOW_FULLSCREEN_DESKTOP), like Alt+Return
        SDL_SetWindowFullscreenMode(window, nullptr);
        SDL_SetWindowFullscreen(window, true);
        // macOS switches with an animation: wait for it, so the renderer below sees the full screen size
        SDL_SyncWindow(window);
    }
    static bool fullscreenWatchAdded = false;
    if(!fullscreenWatchAdded) {
        fullscreenWatchAdded = SDL_AddEventWatch(fullscreenEventWatch, nullptr);
    }
    // SDL2 sent text input events (chat, player name) without asking; SDL3 needs it switched on per window
    SDL_StartTextInput(window);

    // Create renderer (VSync set separately for macOS compatibility); SDL3 renderers are always accelerated
    // and support render targets, the driver comes from SDL_HINT_RENDER_DRIVER
    renderer = SDL_CreateRenderer(window, nullptr);
    if (!renderer) {
        fprintf(stderr, "SDL_CreateRenderer failed: %s\n", SDL_GetError());
        exit(EXIT_FAILURE);
    }
    SDL_Log("Renderer: %s", SDL_GetRendererName(renderer));
    // SDL2 scaled textures with nearest neighbour unless told otherwise; SDL3 defaults to linear
    SDL_SetDefaultTextureScaleMode(renderer, SDL_SCALEMODE_NEAREST);
    
    // Set VSync after renderer creation (works better on macOS Metal)
    if(settings.video.frameLimit) {
        SDL_SetRenderVSync(renderer, 1);
        SDL_Log("VSync enabled");
    } else {
        SDL_SetRenderVSync(renderer, 0);
        SDL_Log("VSync disabled");
    }
    sdl3::setLogicalSize(renderer, settings.video.width, settings.video.height);
    // the in-game screen is rendered at the full physical resolution (4K, Retina), see updateScreenTexture()
    updateScreenTexture();

    // Enable hardware acceleration
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_ShowCursor();

}

/// keeps the full screen state for the next start (Alt+Return, and on the Mac also the green window button)
static void rememberFullscreenSetting(bool fullscreen)
{
    if(settings.video.fullscreen == fullscreen) {
        return;
    }
    settings.video.fullscreen = fullscreen;
    const std::string configfilepath = getConfigFilepath();
    INIFile myINIFile(configfilepath);
    myINIFile.setBoolValue("Video", "Fullscreen", fullscreen);
    if(!myINIFile.saveChangesTo(configfilepath)) {
        SDL_Log("Warning: Cannot save the full screen setting to '%s'", configfilepath.c_str());
    }
}

/// the green button and Ctrl+Cmd+F change full screen without the game noticing: watch the window events
static bool SDLCALL fullscreenEventWatch(void* /*userdata*/, SDL_Event* event)
{
    if(event->type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN) {
        rememberFullscreenSetting(true);
    } else if(event->type == SDL_EVENT_WINDOW_LEAVE_FULLSCREEN) {
        rememberFullscreenSetting(false);
    }
    return true;
}

void toogleFullscreen()
{
    // Safety checks
    if(window == nullptr || renderer == nullptr) {
        SDL_Log("Warning: Cannot toggle fullscreen - window or renderer not available");
        return;
    }

    if(SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) {
        // switch to windowed mode
        SDL_Log("Switching to windowed mode.");
        SDL_SetWindowFullscreen(window, false);

        int windowW = settings.video.physicalWidth;
        int windowH = settings.video.physicalHeight;
        clampWindowSizeToDisplay(SDL_GetDisplayForWindow(window), windowW, windowH);
        SDL_SetWindowSize(window, windowW, windowH);
        sdl3::setLogicalSize(renderer, settings.video.width, settings.video.height);
    } else {
        // switch to fullscreen mode
        SDL_Log("Switching to fullscreen mode.");
        // borderless fullscreen on the desktop resolution: SDL3 does this when no fullscreen mode is set
        SDL_SetWindowFullscreenMode(window, nullptr);
        SDL_SetWindowFullscreen(window, true);
        sdl3::setLogicalSize(renderer, settings.video.width, settings.video.height);
    }

    // the window size may have changed: adapt the cursor size (the game sets its own cursor again in the next frame)
    CursorManager::showNormalCursor();

    // we just need to flush all events; otherwise we might get them twice
    SDL_PumpEvents();
    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);

    // wait a bit to avoid immediately switching back
    SDL_Delay(100);
}

std::string getConfigFilepath()
{
    // User config file is stored in user directory (AppData on Windows, ~/.config on Linux, etc.)
    char tmp[FILENAME_MAX];
    if(fnkdat(CONFIGFILENAME, tmp, FILENAME_MAX, FNKDAT_USER | FNKDAT_CREAT) < 0) {
        THROW(std::runtime_error, "fnkdat() failed for config file!");
    }
    return std::string(tmp);
}

std::string getConfigTemplateFilepath()
{
    // Template config file is in config subdirectory of game directory
    return getDuneLegacyDataDir() + "/config/" + CONFIGFILENAME;
}

std::string getLogFilepath()
{
    // determine path to config file
    char tmp[FILENAME_MAX];
    if(fnkdat(LOGFILENAME, tmp, FILENAME_MAX, FNKDAT_USER | FNKDAT_CREAT) < 0) {
        THROW(std::runtime_error, "fnkdat() failed!");
    }

    return std::string(tmp);
}

std::string getPerformanceLogFilepath()
{
    // determine path to performance logfile
    char tmp[FILENAME_MAX];
    if(fnkdat("Dune Legacy-Performance.log", tmp, FILENAME_MAX, FNKDAT_USER | FNKDAT_CREAT) < 0) {
        THROW(std::runtime_error, "fnkdat() failed for performance log!");
    }

    return std::string(tmp);
}

std::string getObjectDataConfigFilepath()
{
    // If ModManager is initialized and a non-vanilla mod is active, use mod path
    if (ModManager::instance().isInitialized() && 
        ModManager::instance().getActiveModName() != "vanilla") {
        return ModManager::instance().getActiveObjectDataPath();
    }
    
    // Default: user config directory (preserves existing user customizations)
    char tmp[FILENAME_MAX];
    if(fnkdat("config/ObjectData.ini", tmp, FILENAME_MAX, FNKDAT_USER | FNKDAT_CREAT) < 0) {
        THROW(std::runtime_error, "fnkdat() failed for ObjectData.ini!");
    }
    return std::string(tmp);
}

std::string getObjectDataTemplateFilepath()
{
    // Template ObjectData.ini.default is in config subdirectory of game directory
    return getDuneLegacyDataDir() + "/config/ObjectData.ini.default";
}

static bool copyTemplateFile(const std::string& templateRelativePath, const std::string& destinationPath)
{
    try {
        auto rwSource = pFileManager->openFile(templateRelativePath);
        if(!rwSource) {
            SDL_Log("copyTemplateFile: failed to open template '%s'", templateRelativePath.c_str());
            return false;
        }

        auto rwDest = sdl2::RWops_ptr{ SDL_IOFromFile(destinationPath.c_str(), "wb") };
        if(!rwDest) {
            SDL_Log("copyTemplateFile: failed to open destination '%s': %s", destinationPath.c_str(), SDL_GetError());
            return false;
        }

        SDL_ClearError();
        std::array<char, 4096> buffer{};

        while(true) {
            size_t bytesRead = sdl3::readIO(rwSource.get(), buffer.data(), 1, buffer.size());
            if(bytesRead == 0) {
                const char* err = SDL_GetError();
                if(err != nullptr && err[0] != '\0') {
                    SDL_Log("copyTemplateFile: read error on '%s': %s", templateRelativePath.c_str(), err);
                    return false;
                }
                break; // EOF
            }

            size_t bytesWritten = sdl3::writeIO(rwDest.get(), buffer.data(), 1, bytesRead);
            if(bytesWritten != bytesRead) {
                SDL_Log("copyTemplateFile: write error on '%s': %s", destinationPath.c_str(), SDL_GetError());
                return false;
            }
        }

        return true;
    } catch(const std::exception& ex) {
        SDL_Log("copyTemplateFile: exception while copying '%s' -> '%s': %s", templateRelativePath.c_str(), destinationPath.c_str(), ex.what());
        return false;
    }
}

std::string getDefaultPlayerName() {
    char playername[MAX_PLAYERNAMELENGHT+1] = "Player";

#ifdef _WIN32
    DWORD playernameLength = MAX_PLAYERNAMELENGHT+1;
    GetUserName(playername, &playernameLength);
#else
    struct passwd* pwent = getpwuid(getuid());

    if(pwent != nullptr) {
        strncpy(playername, pwent->pw_name, MAX_PLAYERNAMELENGHT + 1);
        playername[MAX_PLAYERNAMELENGHT] = '\0';
    }
#endif

    playername[0] = toupper(playername[0]);
    return std::string(playername);
}

bool restoreDefaultConfigs() {
    SDL_Log("========== RESTORING DEFAULT CONFIG FILES ==========");
    
    bool success = true;
    
    // Restore ObjectData.ini
    {
        try {
            std::string userPath = getObjectDataConfigFilepath();
            SDL_Log("Restoring ObjectData.ini to: %s", userPath.c_str());
            
            if (copyTemplateFile("config/ObjectData.ini.default", userPath)) {
                SDL_Log("  ✓ ObjectData.ini restored successfully");
            } else {
                SDL_Log("  ✗ Failed to restore ObjectData.ini");
                success = false;
            }
        } catch (std::exception& e) {
            SDL_Log("  ✗ Error restoring ObjectData.ini: %s", e.what());
            success = false;
        }
    }
    
    // Restore QuantBot Config.ini
    {
        try {
            std::string userPath = getQuantBotConfigFilepath();
            SDL_Log("Restoring QuantBot Config.ini to: %s", userPath.c_str());
            
            if (copyTemplateFile("config/QuantBot Config.ini.default", userPath)) {
                SDL_Log("  ✓ QuantBot Config.ini restored successfully");
            } else {
                SDL_Log("  ✗ Failed to restore QuantBot Config.ini");
                success = false;
            }
        } catch (std::exception& e) {
            SDL_Log("  ✗ Error restoring QuantBot Config.ini: %s", e.what());
            success = false;
        }
    }
    
    SDL_Log("====================================================");
    return success;
}

static bool promptToRestoreOutOfSyncConfigurations()
{
    // With the mod system, vanilla mod is automatically seeded from templates
    // by ModManager::initialize() -> vanillaNeedsReseed() -> seedVanillaFromDefaults()
    // This legacy check is no longer needed.
    return false;
}

void createDefaultConfigFile(const std::string& configfilepath, const std::string& language) {
    SDL_Log("Creating user config file '%s'", configfilepath.c_str());

    // Try to copy template file from config directory first
    try {
        // pFileManager does not exist yet on the very first start; then fall back below
        auto templateFile = (pFileManager != nullptr) ? pFileManager->openFile("config/" + std::string(CONFIGFILENAME)) : sdl2::RWops_ptr{};
        if (templateFile) {
            SDL_Log("Copying template from game installation directory...");
            INIFile templateINI(templateFile.get());
            
            // Set user-specific defaults
            templateINI.setStringValue("General", "Player Name", getDefaultPlayerName());
            templateINI.setStringValue("General", "Language", language);
            
            if (templateINI.saveChangesTo(configfilepath)) {
                SDL_Log("User config file created from template successfully");
                SDL_Log("  Template location: %s", getConfigTemplateFilepath().c_str());
                SDL_Log("  User config location: %s", configfilepath.c_str());
                return;
            }
        }
    } catch (std::exception& e) {
        SDL_Log("Warning: Could not copy template from config directory: %s", e.what());
        SDL_Log("Falling back to programmatic creation...");
    }

    // Fallback: create programmatically in user directory
    SDL_Log("Creating default config file in user directory: %s", configfilepath.c_str());
    auto file = sdl2::RWops_ptr{ SDL_IOFromFile(configfilepath.c_str(), "w") };
    if(!file) {
        THROW(sdl_error, "Opening config file failed: %s!", SDL_GetError());
    }

    const char configfile[] =   "[General]\n"
                                "Play Intro = false          # Play the intro when starting the game?\n"
                                "Player Name = %s            # The name of the player\n"
                                "Language = %s               # en = English, fr = French, de = German\n"
                                "Scroll Speed = 50           # Amount to scroll the map when the cursor is near the screen border\n"
                                "Show Tutorial Hints = true  # Show tutorial hints during the game\n"
                                "Modern Controls = false     # Shift queues orders, double click selects all units of a kind on the screen\n"
                                "\n"
                                "[Video]\n"
                                "# Minimum resolution is 640x480\n"
                                "Width = 640\n"
                                "Height = 480\n"
                                "Physical Width = 640\n"
                                "Physical Height = 480\n"
                                "Fullscreen = true\n"
                                "FrameLimit = true           # Enable VSync for smooth, tear-free rendering.\n"
                                "Preferred Zoom Level = 1    # 0 = no zooming, 1 = 2x, 2 = 3x\n"
                                "UI Scale = 0                # 0 = automatic; else physical pixels per UI pixel (e.g. 2, 2.5, 3): bigger = larger map, buttons and menus\n"
                                "Scaler = ScaleHD            # Scaler to use: ScaleHD = apply manual drawn mask to upscale, Scale2x = smooth edges, ScaleNN = nearest neighbour, \n"
                                "RotateUnitGraphics = false  # Freely rotate unit graphics, e.g. carryall graphics\n"
                                "HD Graphics = true          # Classic/HD switch (F8 in game): false = original graphics everywhere\n"
                                "HD Units = true             # Use HD unit sprites from data/hd/units where available\n"
                                "HD Effects = true           # Particles, light and smoke on explosions and rockets\n"
                                "Light Quality = auto        # Light of explosions and shots: auto, off, low, medium or high (high also adds glow, flying sand and warmer colors)\n"
                                "Screen Shake = true         # The view shakes for a moment when something big explodes\n"
                                "Light Mood = auto            # Colors of the daylight with light quality high: auto (each map its own), noon, morning, evening or haze\n"
                                "Effect Strength = 100       # Sand, hot air, glitter, storms, shock waves and embers with light quality high, 0 to 150 percent\n"
                                "Sand Storms = true          # Now and then a sand storm or a dust devil blows over the map, only a picture (light quality high)\n"
                                "HD Terrain = true           # Use HD terrain from data/hd/terrain where available\n"
                                "Grab Mouse = true           # Keep the mouse inside the window while playing (edge scrolling)\n"
                                "\n"
                                "[Audio]\n"
                                "# There are three different possibilities to play music\n"
                                "#  adl       - This option will use the Dune 2 music as used on e.g. SoundBlaster16 cards\n"
                                "#  xmi       - This option plays the xmi files of Dune 2. Sounds more midi-like\n"
                                "#  directory - Plays music from the \"music\"-directory inside your game directory\n"
                                "#              The \"music\"-directory should contain 5 subdirectories named attack, intro, peace, win and lose\n"
                                "#              Put any mp3, ogg or mid file there and it will be played in the particular situation\n"
                                "Music Type = adl\n"
                                "Play Music = true\n"
                                "Music Volume = 64           # Volume between 0 and 128\n"
                                "Play SFX = true\n"
                                "SFX Volume = 64             # Volume between 0 and 128\n"
                                "\n"
                                "[Network]\n"
                                "ServerPort = %d\n"
                                "MetaServer = %s\n"
                                "\n"
                                "[AI]\n"
                                "Campaign AI = CampaignAIPlayer\n"
                                "\n"
                                "[Game Options]\n"
                                "Game Speed = 16                         # The default speed of the game: 32 = very slow, 8 = very fast, 16 = default\n"
                                "Concrete Required = true                # If true building on bare rock will result in 50%% structure health penalty\n"
                                "Structures Degrade On Concrete = true   # If true structures will degrade on power shortage even if built on concrete\n"
                                "Fog of War = false                      # If true explored terrain will become foggy when no unit or structure is next to it\n"
                                "Start with Explored Map = false         # If true the complete map is unhidden at the beginning of the game\n"
                                "Instant Build = false                   # If true the building of structures and units does not take any time\n"
                                "Only One Palace = false                 # If true, only one palace can be build per house\n"
                                "Rocket-Turrets Need Power = false       # If true, rocket turrets are dysfunctional on power shortage\n"
                                "Sandworms Respawn = false               # If true, killed sandworms respawn after some time\n"
                                "Killed Sandworms Drop Spice = false     # If true, killed sandworms drop some spice\n"
                                "Manual Carryall Drops = false           # If true, player can request carryall to transport units\n"
                                "Maximum Number of Units Override = 0    # Override the maximum number of units each house is allowed to build (-1 = use map default, 0 = unlimited, >0 = specific limit)\n"
                                "Maximum Number of Harvesters Override = -1  # Override the maximum number of harvesters each house is allowed to build (-1 = use map size defaults from ObjectData.ini, >=0 = specific limit)\n";

    // replace player name, language, server port and metaserver
    std::string playername = getDefaultPlayerName();
    std::string strConfigfile = fmt::sprintf(configfile, playername, language, DEFAULT_PORT, DEFAULT_METASERVER);

    if(sdl3::writeIO(file.get(), strConfigfile.c_str(), 1, strConfigfile.length()) == 0) {
        THROW(sdl_error, "Writing config file failed: %s!", SDL_GetError());
    }
}

void logOutputFunction(void *userdata, int category, SDL_LogPriority priority, const char *message) {
    /*
    static const char* priorityStrings[] = {
        nullptr,
        "VERBOSE ",
        "DEBUG   ",
        "INFO    ",
        "WARN    ",
        "ERROR   ",
        "CRITICAL"
    };
    fprintf(stderr, "%s:   %s\n", priorityStrings[priority], message);
    */
    fprintf(stderr, "%s\n", message);
    fflush(stderr);
}

void showMissingFilesMessageBox() {
    SDL_ShowCursor();

    // the packages explain in LIESMICH.txt / README.txt where the files go (see tools/package)
#if defined(_WIN32)
    std::string instruction = "Die Dateien deines eigenen Dune II fehlen. Wohin sie gehören, steht in LIESMICH.txt neben dunelegacy.exe.\n"
                              "The files of your own Dune II are missing. README.txt next to dunelegacy.exe explains where they go.\n\n";
#elif defined(__APPLE__)
    // on the Mac they must not go into the app (its signature), the last folder below is the one in the user's Library
    std::string instruction = "Die Dateien deines eigenen Dune II fehlen. Lege sie in den Ordner ~/Library/Application Support/Dune Legacy/data, "
                              "mehr dazu in LIESMICH.txt, die mit der App kam.\n"
                              "The files of your own Dune II are missing. Put them into ~/Library/Application Support/Dune Legacy/data, "
                              "README.txt that came with the app explains more.\n\n";
#else
    std::string instruction = "Die Dateien deines eigenen Dune II fehlen. Lege sie in einen der unten genannten Ordner.\n"
                              "The files of your own Dune II are missing. Put them into one of the folders below.\n\n";
#endif
    instruction += "Dune Legacy uses the data files from original Dune II. The following files are missing:\n";

    for(const std::string& missingFile : FileManager::getMissingFiles()) {
        instruction += " " + missingFile + "\n";
    }

    instruction += "\nPut them in one of the following directories and restart Dune Legacy:\n";
    for(const std::string& searchPath : FileManager::getSearchPath()) {
        instruction += " " + searchPath + "\n";
    }

    instruction += "\nYou may want to add GERMAN.PAK or FRENCH.PAK for playing in these languages.";

    fprintf(stderr, "%s\n", instruction.c_str());
#ifdef _WIN32
    // there is no game window yet: without these flags the message can open behind other windows and the start seems to hang
    const int length = MultiByteToWideChar(CP_UTF8, 0, instruction.c_str(), -1, nullptr, 0);
    std::wstring text(std::max(length, 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, instruction.c_str(), -1, text.data(), length);
    MessageBoxW(nullptr, text.c_str(), L"Dune Legacy", MB_OK | MB_ICONERROR | MB_SYSTEMMODAL | MB_SETFOREGROUND);   // MB_TOPMOST alone is not kept
#else
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Dune Legacy", instruction.c_str(), nullptr);
#endif
}

std::string getUserLanguage() {
    const char* pLang = nullptr;

#ifdef _WIN32
    char ISO639_LanguageName[10];
    if(GetLocaleInfo(GetUserDefaultLCID(), LOCALE_SISO639LANGNAME, ISO639_LanguageName, sizeof(ISO639_LanguageName)) == 0) {
        return "";
    } else {

        pLang = ISO639_LanguageName;
    }

#elif defined (__APPLE__)
    pLang = getMacLanguage();
    if(pLang == nullptr) {
        return "";
    }

#else
    // should work on most unices
    pLang = getenv("LC_ALL");
    if(pLang == nullptr) {
        // try LANG
        pLang = getenv("LANG");
        if(pLang == nullptr) {
            return "";
        }
    }
#endif

    SDL_Log("User locale is '%s'", pLang);

    if(strlen(pLang) < 2) {
        return "";
    } else {
        return strToLower(std::string(pLang, 2));
    }
}


/**
    Automated visual test: starts a custom map directly, without menus, takes a screenshot and quits.
    The first house section found in the map is played by the local human player, all others by qBotDefend.
    All houses share one team so nobody wins or loses during the test.
*/
static std::string testStats;              ///< --test-stats=custom|campaign: after the game, screenshot that stats screen instead
static int testSelectOne = -1;            ///< --test-select-one=N: select only the Nth own object (units first, then structures)
static bool testSelectAllUnits = false;   ///< --test-select: select all own units (shows selection boxes)
static bool testRevealMap = false;        ///< --test-reveal: show the whole map (no shroud)
static bool testSandStorm = false;   ///< --test-storm
static bool testSettingsMenu = false;   ///< --test-settings
static bool testQueuedOrders = false;   ///< --test-queue
static bool testAIDamageHook = false;   ///< --test-ai-damage
static bool testStaleObjectsHook = false;  ///< --test-stale-objects
static bool testDustDevil = false;   ///< --test-devil
static std::string testCutscene;          ///< --test-cutscene=intro | meanwhile,HOUSE,1|2 | finale,HOUSE: play that cut scene (then quit)
static std::string testBriefing;          ///< --test-briefing=HOUSE,MISSION: show the mentat briefing of that mission (then quit)
static std::string testMapChoice;         ///< --test-mapchoice=HOUSE,MISSION: show the campaign map choice after that mission (then quit)
static std::string testHostMap;           ///< --test-host=<map.ini>: see MultiPlayerMenu::testHostMap
static std::string testJoinAddress;       ///< --test-join=<host:port>
static std::string testSavegame;          ///< --test-savegame=<file>: save the game after --test-seconds (determinism test, then quit)
static int testShowEffects = 0;      ///< --test-effects: show all explosions and some rockets again and again; --test-muzzle: units fire; --test-construction: all structures are set up again and again

static std::string testAIClass = "qBotDefend";    ///< --test-ai=<player class>: the AI of the other houses

static void runTestMap(const std::string& mapFile, const std::string& screenshotFile, int seconds) {
    // a savegame instead of a map: the game goes on from there (test of loading old savegames)
    const bool bSavegame = (mapFile.size() > 4) && (mapFile.compare(mapFile.size() - 4, 4, ".dls") == 0);
    std::unique_ptr<GameInitSettings> pInit;
    if(bSavegame) {
        try {
            pInit = std::make_unique<GameInitSettings>(mapFile);
        } catch(std::exception& e) {
            SDL_Log("Test savegame '%s' cannot be loaded: %s", mapFile.c_str(), e.what());
            return;
        }
    } else {
    std::ifstream in(mapFile, std::ios::binary);
    if(!in) {
        SDL_Log("Test map '%s' cannot be opened", mapFile.c_str());
        return;
    }
    std::stringstream buffer;
    buffer << in.rdbuf();

    INIFile mapIni(mapFile);
    pInit = std::make_unique<GameInitSettings>(getBasename(mapFile, true), buffer.str(), false, settings.gameOptions);
    GameInitSettings& init = *pInit;
    // same seed in every test run: two builds can be compared screenshot against screenshot
    init.setRandomSeed(0x44554E45);

    bool bHumanAssigned = false;
    for(int h = 0; h < NUM_HOUSES; h++) {
        const std::string houseName = getHouseNameByNumber((HOUSETYPE) h);
        if(!mapIni.hasSection(houseName)) {
            continue;
        }
        // one team for all as before; with --test-ai every house fights for itself
        GameInitSettings::HouseInfo houseInfo((HOUSETYPE) h, (testAIClass == "qBotDefend") ? 1 : h + 1);
        if(!bHumanAssigned) {
            houseInfo.addPlayerInfo(GameInitSettings::PlayerInfo(settings.general.playerName, HUMANPLAYERCLASS));
            bHumanAssigned = true;
        } else {
            houseInfo.addPlayerInfo(GameInitSettings::PlayerInfo(houseName, testAIClass));
        }
        init.addHouseInfo(houseInfo);
    }
    }

    SDL_Log("Starting test map '%s'...", mapFile.c_str());
    currentGame = new Game();
    currentGame->initGame(*pInit);
    // counted from the start of the test (a savegame starts later)
    const Uint32 testCycle = currentGame->getGameCycleCount() + MILLI2CYCLES(seconds * 1000);
    if(!screenshotFile.empty()) {
        currentGame->testScreenshotFile = testStats.empty() ? screenshotFile : screenshotFile + ".game.png";
        currentGame->testScreenshotCycle = testCycle;
    }
    if(!testSavegame.empty()) {
        currentGame->testSavegameFile = testSavegame;
        currentGame->testScreenshotCycle = testCycle;
    }
    currentGame->testSelectAll = testSelectAllUnits;
    currentGame->testSelectOne = testSelectOne;
    currentGame->testReveal = testRevealMap;
    currentGame->testEffects = testShowEffects;
    currentGame->testStorm = testSandStorm;
    currentGame->testSettings = testSettingsMenu;
    currentGame->testQueue = testQueuedOrders;
    currentGame->testAIDamage = testAIDamageHook;
    currentGame->testStaleObjects = testStaleObjectsHook ? 1 : 0;
    currentGame->testDevil = testDustDevil;
    currentGame->runMainLoop();
    if(!testStats.empty() && !screenshotFile.empty()) {
        // stats screen of the game that just ended: let it animate for a few seconds, then save a screenshot
        const auto shoot = [&screenshotFile](MenuBase& menu) {
            const Uint64 start = SDL_GetTicks();
            while(SDL_GetTicks() - start < 5000) {
                SDL_Event event;
                while(SDL_PollEvent(&event)) { }
                menu.update();
                SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
                SDL_RenderClear(renderer);
                menu.draw();
                if(SDL_GetTicks() - start >= 4900) {
                    sdl2::surface_ptr pScreen = renderReadSurface(renderer);
                    SavePNG(pScreen.get(), screenshotFile.c_str());
                    SDL_Log("Test stats screenshot saved to '%s'", screenshotFile.c_str());
                    break;
                }
                SDL_RenderPresent(renderer);
                SDL_Delay(16);
            }
        };
        if(testStats == "campaign") {
            CampaignStatsMenu stats(1);
            shoot(stats);
        } else {
            CustomGameStatsMenu stats;
            shoot(stats);
        }
    }
    delete currentGame;
    currentGame = nullptr;
}

int main(int argc, char *argv[]) {
    SDL_SetLogOutputFunction(logOutputFunction, nullptr);
    SDL_SetLogPriorities(SDL_LOG_PRIORITY_WARN);
    SDL_SetLogPriority(SDL_LOG_CATEGORY_APPLICATION, SDL_LOG_PRIORITY_VERBOSE);

    SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");

    // global try/catch around everything
    try {

        // init fnkdat
        if(fnkdat(nullptr, nullptr, 0, FNKDAT_INIT) < 0) {
            THROW(std::runtime_error, "Cannot initialize fnkdat!");
        }

        bool bShowDebugLog = false;
        for(int i=1; i < argc; i++) {
            //check for overiding params
            std::string parameter(argv[i]);

            if(parameter == "--showlog") {
                // special parameter which does not overwrite settings
                bShowDebugLog = true;
            } else if((parameter == "-f") || (parameter == "--fullscreen") || (parameter == "-w") || (parameter == "--window") || (parameter.compare(0, 13, "--PlayerName=") == 0) || (parameter.compare(0, 13, "--ServerPort=") == 0)
                      || (parameter.compare(0, 11, "--test-map=") == 0) || (parameter.compare(0, 18, "--test-screenshot=") == 0) || (parameter.compare(0, 15, "--test-seconds=") == 0) || (parameter.compare(0, 16, "--test-savegame=") == 0) || (parameter.compare(0, 12, "--test-host=") == 0) || (parameter.compare(0, 12, "--test-join=") == 0) || (parameter == "--test-select") || (parameter.compare(0, 18, "--test-select-one=") == 0) || (parameter.compare(0, 13, "--test-stats=") == 0) || (parameter.compare(0, 17, "--test-mapchoice=") == 0) || (parameter.compare(0, 16, "--test-briefing=") == 0) || (parameter.compare(0, 16, "--test-cutscene=") == 0) || (parameter == "--test-reveal") || (parameter == "--test-effects") || (parameter == "--test-muzzle") || (parameter == "--test-construction") || (parameter == "--test-storm") || (parameter == "--test-devil") || (parameter == "--test-settings") || (parameter == "--test-queue") || (parameter.compare(0, 10, "--test-ai=") == 0) || (parameter == "--test-ai-damage") || (parameter == "--test-stale-objects")) {
                // normal parameter for overwriting settings
                // handle later
            } else {
                printUsage();
                exit(EXIT_FAILURE);
            }
        }

        if(bShowDebugLog == false) {
            // get utf8-encoded log file path
            std::string logfilePath = getLogFilepath();
            char* pLogfilePath = (char*) logfilePath.c_str();

            #ifdef _WIN32

            // on win32 we need an ansi-encoded filepath
            WCHAR szwLogPath[MAX_PATH];
            char szLogPath[MAX_PATH];

            if(MultiByteToWideChar(CP_UTF8, 0, pLogfilePath, -1, szwLogPath, MAX_PATH) == 0) {
                THROW(std::runtime_error, "Conversion of logfile path from utf-8 to utf-16 failed!");
            }

            if(WideCharToMultiByte(CP_ACP, 0, szwLogPath, -1, szLogPath, MAX_PATH, nullptr, nullptr) == 0) {
                THROW(std::runtime_error, "Conversion of logfile path from utf-16 to ansi failed!");
            }

            pLogfilePath = szLogPath;

            if(freopen(pLogfilePath, "w", stdout) == NULL) {
                THROW(io_error, "Reopening logfile '%s' as stdout failed!", pLogfilePath);
            }
            setbuf(stdout, nullptr);   // No buffering

            if(freopen(pLogfilePath, "w", stderr) == NULL) {
                // use stdout in this error case as stderr is not yet ready
                THROW(io_error, "Reopening logfile '%s' as stderr failed!", pLogfilePath);
            }
            setbuf(stderr, nullptr);   // No buffering

            if(dup2(fileno(stdout), fileno(stderr)) < 0) {
                THROW(io_error, "Redirecting stderr to stdout failed!");
            }

            #else

            int d = open(pLogfilePath, O_WRONLY | O_CREAT | O_TRUNC, 0644);
            if(d < 0) {
                THROW(io_error, "Opening logfile '%s' failed!", pLogfilePath);
            }
            // Hint: fileno(stdout) != STDOUT_FILENO on Win32
            if(dup2(d, fileno(stdout)) < 0) {
                THROW(io_error, "Redirecting stdout failed!");
            }

            // Hint: fileno(stderr) != STDERR_FILENO on Win32
            if(dup2(d, fileno(stderr)) < 0) {
                THROW(io_error, "Redirecting stderr failed!");
            }

            #endif
        }

        // Install crash handlers early, after logging is set up
        std::string crashLogPath = getLogFilepath();
        installCrashHandlers(crashLogPath.c_str());

        SDL_Log("Starting Dune Legacy %s on %s", VERSION, SDL_GetPlatform());

        // First check for missing files
        std::vector<std::string> missingFiles = FileManager::getMissingFiles();

        if(!missingFiles.empty()) {
            // create data directory inside config directory
            char tmp[FILENAME_MAX];
            fnkdat("data/", tmp, FILENAME_MAX, FNKDAT_USER | FNKDAT_CREAT);

            showMissingFilesMessageBox();

            return EXIT_FAILURE;
        }

        bool bExitGame = false;
        bool bFirstInit = true;
        std::string testMapFile;
        std::string testScreenshotFile;
        int testSeconds = 3;
        bool bFirstGamestart = false;

        debug = false;

        SDL_DisplayID currentDisplayIndex = 0;   // 0 = primary display, set after SDL_Init

        do {
            // we do not use rand() but maybe some library does; thus we shall initialize it
            unsigned int seed = (unsigned int) time(nullptr);
            srand(seed);

            // check if configfile exists
            std::string configfilepath = getConfigFilepath();
            if(existsFile(configfilepath) == false) {
                std::string userLanguage = getUserLanguage();
                if(userLanguage.empty()) {
                    userLanguage = "en";
                }

                bFirstGamestart = true;
                createDefaultConfigFile(configfilepath, userLanguage);
            }

            INIFile myINIFile(configfilepath);

            settings.general.playIntro = myINIFile.getBoolValue("General","Play Intro",false);
            settings.general.playerName = myINIFile.getStringValue("General","Player Name","Player");
            settings.general.language = myINIFile.getStringValue("General","Language","en");
            settings.general.scrollSpeed = myINIFile.getIntValue("General","Scroll Speed",50);
            settings.general.showTutorialHints = myINIFile.getBoolValue("General","Show Tutorial Hints",true);
            settings.general.modernControls = myINIFile.getBoolValue("General","Modern Controls",false);
            settings.video.width = myINIFile.getIntValue("Video","Width",640);
            settings.video.height = myINIFile.getIntValue("Video","Height",480);
            settings.video.physicalWidth= myINIFile.getIntValue("Video","Physical Width",640);
            settings.video.physicalHeight = myINIFile.getIntValue("Video","Physical Height",480);
            settings.video.fullscreen = myINIFile.getBoolValue("Video","Fullscreen",false);
            settings.video.frameLimit = myINIFile.getBoolValue("Video","FrameLimit",true);
            settings.video.preferredZoomLevel = myINIFile.getIntValue("Video","Preferred Zoom Level", 0);
            settings.video.uiScale = myINIFile.getFloatValue("Video","UI Scale", 0.0f);
            settings.video.scaler = myINIFile.getStringValue("Video","Scaler","ScaleHD");
            settings.video.rotateUnitGraphics = myINIFile.getBoolValue("Video","RotateUnitGraphics",false);
            settings.video.hdGraphics = myINIFile.getBoolValue("Video","HD Graphics",true);
            settings.video.hdUnits = myINIFile.getBoolValue("Video","HD Units",true);
            settings.video.hdEffects = myINIFile.getBoolValue("Video","HD Effects",true);
            settings.video.lightQuality = static_cast<int>(LightPass::qualityFromName(myINIFile.getStringValue("Video","Light Quality","auto")));
            settings.video.screenShake = myINIFile.getBoolValue("Video","Screen Shake",true);
            settings.video.sandStorms = myINIFile.getBoolValue("Video","Sand Storms",true);
            settings.video.lightMood = myINIFile.getStringValue("Video","Light Mood","auto");
            settings.video.effectStrength = std::clamp(myINIFile.getIntValue("Video","Effect Strength",100), 0, 150);
            settings.video.hdTerrain = myINIFile.getBoolValue("Video","HD Terrain",true);
            settings.video.grabMouse = myINIFile.getBoolValue("Video","Grab Mouse",true);
            settings.audio.musicType = myINIFile.getStringValue("Audio","Music Type","adl");
            settings.audio.playMusic = myINIFile.getBoolValue("Audio","Play Music", true);
            settings.audio.musicVolume = myINIFile.getIntValue("Audio","Music Volume", 64);
            settings.audio.playSFX = myINIFile.getBoolValue("Audio","Play SFX", true);
            settings.audio.sfxVolume = myINIFile.getIntValue("Audio","SFX Volume", 64);
            settings.audio.playCreditsSFX = myINIFile.getBoolValue("Audio","Play Credits SFX", true);

            settings.network.serverPort = myINIFile.getIntValue("Network","ServerPort",DEFAULT_PORT);
            settings.network.metaServer = myINIFile.getStringValue("Network","MetaServer",DEFAULT_METASERVER);
            
            // Migrate old SourceForge metaserver URL to new dunelegacy.com URL
            if(settings.network.metaServer.find("dunelegacy.sourceforge.net") != std::string::npos) {
                SDL_Log("Migrating old SourceForge metaserver URL to dunelegacy.com...");
                size_t pos = settings.network.metaServer.find("dunelegacy.sourceforge.net");
                settings.network.metaServer.replace(pos, strlen("dunelegacy.sourceforge.net"), "dunelegacy.com");
                myINIFile.setStringValue("Network","MetaServer",settings.network.metaServer);
                myINIFile.saveChangesTo(configfilepath);
                SDL_Log("Metaserver URL updated to: %s", settings.network.metaServer.c_str());
            }
            
            settings.network.debugNetwork = myINIFile.getBoolValue("Network","Debug Network",false);

            settings.ai.campaignAI = myINIFile.getStringValue("AI","Campaign AI",DEFAULTAIPLAYERCLASS);

            settings.gameOptions.gameSpeed = myINIFile.getIntValue("Game Options","Game Speed",GAMESPEED_DEFAULT);
            settings.gameOptions.concreteRequired = myINIFile.getBoolValue("Game Options","Concrete Required",true);
            settings.gameOptions.structuresDegradeOnConcrete = myINIFile.getBoolValue("Game Options","Structures Degrade On Concrete",true);
            settings.gameOptions.fogOfWar = myINIFile.getBoolValue("Game Options","Fog of War",false);
            settings.gameOptions.startWithExploredMap = myINIFile.getBoolValue("Game Options","Start with Explored Map",false);
            settings.gameOptions.instantBuild = myINIFile.getBoolValue("Game Options","Instant Build",false);
            settings.gameOptions.onlyOnePalace = myINIFile.getBoolValue("Game Options","Only One Palace",false);
            settings.gameOptions.rocketTurretsNeedPower = myINIFile.getBoolValue("Game Options","Rocket-Turrets Need Power",false);
            settings.gameOptions.sandwormsRespawn = myINIFile.getBoolValue("Game Options","Sandworms Respawn",false);
            settings.gameOptions.killedSandwormsDropSpice = myINIFile.getBoolValue("Game Options","Killed Sandworms Drop Spice",false);
            settings.gameOptions.manualCarryallDrops = myINIFile.getBoolValue("Game Options","Manual Carryall Drops",false);
            settings.gameOptions.maximumNumberOfUnitsOverride = myINIFile.getIntValue("Game Options","Maximum Number of Units Override",0);
            settings.gameOptions.maximumNumberOfHarvestersOverride = myINIFile.getIntValue("Game Options","Maximum Number of Harvesters Override",-1);
            settings.gameOptions.immortalHumanPlayer = myINIFile.getBoolValue("Game Options","Immortal Human Player",false);

            pTextManager = std::make_unique<TextManager>();

            missingFiles = FileManager::getMissingFiles();
            if(!missingFiles.empty()) {
                // set back to English
                std::string setBackToEnglishWarning = fmt::sprintf("The following files are missing for language \"%s\":\n",_("LanguageFileExtension"));
                for(const std::string& filename : missingFiles) {
                    setBackToEnglishWarning += filename + "\n";
                }
                setBackToEnglishWarning += "\nLanguage is changed to English!";
                SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, "Dune Legacy", setBackToEnglishWarning.c_str(), NULL);

                SDL_Log("Warning: Language is changed to English!");

                settings.general.language = "en";
                myINIFile.setStringValue("General","Language",settings.general.language);
                myINIFile.saveChangesTo(configfilepath);

                // reinit text manager
                pTextManager = std::make_unique<TextManager>();
            }

            for(int i=1; i < argc; i++) {
                //check for overiding params
                std::string parameter(argv[i]);

                if((parameter == "-f") || (parameter == "--fullscreen")) {
                    settings.video.fullscreen = true;
                } else if((parameter == "-w") || (parameter == "--window")) {
                    settings.video.fullscreen = false;
                } else if(parameter.compare(0, 13, "--PlayerName=") == 0) {
                    settings.general.playerName = parameter.substr(strlen("--PlayerName="));
                } else if(parameter.compare(0, 13, "--ServerPort=") == 0) {
                    settings.network.serverPort = atol(argv[i] + strlen("--ServerPort="));
                } else if(parameter.compare(0, 11, "--test-map=") == 0) {
                    testMapFile = parameter.substr(11);
                } else if(parameter.compare(0, 18, "--test-screenshot=") == 0) {
                    testScreenshotFile = parameter.substr(18);
                } else if(parameter.compare(0, 12, "--test-host=") == 0) {
                    testHostMap = parameter.substr(12);
                } else if(parameter.compare(0, 12, "--test-join=") == 0) {
                    testJoinAddress = parameter.substr(12);
                } else if(parameter.compare(0, 16, "--test-savegame=") == 0) {
                    testSavegame = parameter.substr(16);
                } else if(parameter.compare(0, 15, "--test-seconds=") == 0) {
                    testSeconds = std::max(1, atoi(parameter.c_str() + 15));
                } else if(parameter.compare(0, 16, "--test-cutscene=") == 0) {
                    testCutscene = parameter.substr(16);
                } else if(parameter.compare(0, 16, "--test-briefing=") == 0) {
                    testBriefing = parameter.substr(16);
                } else if(parameter.compare(0, 17, "--test-mapchoice=") == 0) {
                    testMapChoice = parameter.substr(17);
                } else if(parameter.compare(0, 13, "--test-stats=") == 0) {
                    testStats = parameter.substr(13);
                } else if(parameter.compare(0, 18, "--test-select-one=") == 0) {
                    testSelectOne = std::max(0, atoi(parameter.c_str() + 18));
                } else if(parameter == "--test-select") {
                    testSelectAllUnits = true;
                } else if(parameter == "--test-reveal") {
                    testRevealMap = true;
                } else if(parameter == "--test-effects") {
                    testShowEffects = 1;
                } else if(parameter == "--test-muzzle") {
                    testShowEffects = 2;
                } else if(parameter == "--test-construction") {
                    testShowEffects = 3;
                } else if(parameter == "--test-storm") {
                    testSandStorm = true;
                } else if(parameter == "--test-settings") {
                    testSettingsMenu = true;
                } else if(parameter == "--test-queue") {
                    testQueuedOrders = true;
                } else if(parameter == "--test-ai-damage") {
                    testAIDamageHook = true;
                } else if(parameter == "--test-stale-objects") {
                    testStaleObjectsHook = true;
                } else if(parameter.compare(0, 10, "--test-ai=") == 0) {
                    testAIClass = parameter.substr(10);
                } else if(parameter == "--test-devil") {
                    testDustDevil = true;
                }
            }

            if(bFirstInit == true) {
                SDL_Log("Initializing game...");

                // Force OpenGL rendering on macOS
                SDL_SetHint(SDL_HINT_FRAMEBUFFER_ACCELERATION, "1");
                // "1": the green button of the window gives full screen; "0" made it only zoom the window
                SDL_SetHint(SDL_HINT_VIDEO_MAC_FULLSCREEN_SPACES, "1");
                SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "0");
                // VSync disabled by default - controlled via renderer flags in setVideoMode()
                SDL_SetHint(SDL_HINT_RENDER_VSYNC, "0");
                SDL_SetHint(SDL_HINT_VIDEO_FORCE_EGL, "0");      // Disable EGL
                SDL_SetHint(SDL_HINT_RENDER_LINE_METHOD, "3");   // Best line rendering quality

#if defined(_WIN32) && defined(SDL_HINT_WINDOWS_DPI_AWARENESS)
                // without this Windows scales the window itself and the game never sees the 4K pixels
                SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
#endif
                if(!SDL_Init(SDL_INIT_VIDEO)) {
                    THROW(sdl_error, "Couldn't initialize SDL: %s!", SDL_GetError());
                }

                const int linkedVersion = SDL_GetVersion();
                SDL_Log("SDL runtime v%d.%d.%d", SDL_VERSIONNUM_MAJOR(linkedVersion), SDL_VERSIONNUM_MINOR(linkedVersion), SDL_VERSIONNUM_MICRO(linkedVersion));
                SDL_Log("SDL compile-time v%d.%d.%d", SDL_MAJOR_VERSION, SDL_MINOR_VERSION, SDL_MICRO_VERSION);

                if(!TTF_Init()) {
                    THROW(sdl_error, "Couldn't initialize SDL3_ttf: %s!", SDL_GetError());
                }

                const int ttfLinkedVersion = TTF_Version();
                SDL_Log("SDL3_ttf runtime v%d.%d.%d", SDL_VERSIONNUM_MAJOR(ttfLinkedVersion), SDL_VERSIONNUM_MINOR(ttfLinkedVersion), SDL_VERSIONNUM_MICRO(ttfLinkedVersion));
                SDL_Log("SDL3_ttf compile-time v%d.%d.%d", SDL_TTF_MAJOR_VERSION, SDL_TTF_MINOR_VERSION, SDL_TTF_MICRO_VERSION);
            }

            if(bFirstGamestart == true && bFirstInit == true) {
                SDL_DisplayMode displayMode{};
                if(const SDL_DisplayMode* pDesktopMode = SDL_GetDesktopDisplayMode(currentDisplayIndex != 0 ? currentDisplayIndex : SDL_GetPrimaryDisplay())) {
                    displayMode = *pDesktopMode;
                }

                const int pixelsW = modePixelsW(displayMode);
                const int pixelsH = modePixelsH(displayMode);
                const float factor = std::max(1.0f, getLogicalToPhysicalResolutionFactor(pixelsW, pixelsH));
                settings.video.physicalWidth = pixelsW;
                settings.video.physicalHeight = pixelsH;
                settings.video.width = static_cast<int>(std::floor(pixelsW / factor));
                settings.video.height = static_cast<int>(std::floor(pixelsH / factor));
                settings.video.preferredZoomLevel = 1;

                myINIFile.setIntValue("Video","Width",settings.video.width);
                myINIFile.setIntValue("Video","Height",settings.video.height);
                myINIFile.setIntValue("Video","Physical Width",settings.video.physicalWidth);
                myINIFile.setIntValue("Video","Physical Height",settings.video.physicalHeight);
                myINIFile.setIntValue("Video","Preferred Zoom Level",1);

                myINIFile.saveChangesTo(getConfigFilepath());
            } else if(bFirstInit == true) {
                // SDL2 builds on Retina Macs saved the desktop size in points (1728x1117 instead of 3456x2234 pixels).
                // Such a value matches the desktop mode in points exactly: convert it once to pixels.
                const SDL_DisplayID display = (currentDisplayIndex != 0) ? currentDisplayIndex : SDL_GetPrimaryDisplay();
                const SDL_DisplayMode* pDesktopMode = SDL_GetDesktopDisplayMode(display);
                if((pDesktopMode != nullptr) && (pDesktopMode->pixel_density > 1.0f)
                   && (settings.video.physicalWidth == pDesktopMode->w) && (settings.video.physicalHeight == pDesktopMode->h)) {
                    settings.video.physicalWidth = modePixelsW(*pDesktopMode);
                    settings.video.physicalHeight = modePixelsH(*pDesktopMode);
                    SDL_Log("Physical resolution of an older version converted from points to pixels: %dx%d", settings.video.physicalWidth, settings.video.physicalHeight);
                    myINIFile.setIntValue("Video","Physical Width",settings.video.physicalWidth);
                    myINIFile.setIntValue("Video","Physical Height",settings.video.physicalHeight);
                    myINIFile.saveChangesTo(getConfigFilepath());
                }
            }

            Scaler::setDefaultScaler(Scaler::getScalerByName(settings.video.scaler));

            if(bFirstInit == true) {
                SDL_Log("Initializing audio...");
                if( Mix_OpenAudio(AUDIO_FREQUENCY, SDL_AUDIO_S16, 2, 1024) < 0 ) {
                    SDL_Quit();
                    THROW(sdl_error, "Couldn't set %d Hz 16-bit audio. Reason: %s!", AUDIO_FREQUENCY, SDL_GetError());
                } else {
                    SDL_Log("%d audio channels were allocated.", Mix_AllocateChannels(28));
                }
            }

            pFileManager = std::make_unique<FileManager>();

            // Initialize the mod system (seeds vanilla mod from install defaults if needed)
            SDL_Log("Initializing mod system...");
            ModManager::instance().initialize();

            // Initialize effective game options (base settings + mod overrides)
            effectiveGameOptions = ModManager::instance().loadEffectiveGameOptions(settings.gameOptions);
            SDL_Log("Effective game options initialized (active mod: %s)", 
                    ModManager::instance().getActiveModName().c_str());

            // Create user config files if they don't exist
            // Check and copy ObjectData.ini
            {
                std::string userObjectDataPath = getObjectDataConfigFilepath();
                if (!existsFile(userObjectDataPath)) {
                    SDL_Log("ObjectData.ini not found in user directory, copying template...");
                    try {
                        if (copyTemplateFile("config/ObjectData.ini.default", userObjectDataPath)) {
                            SDL_Log("ObjectData.ini created successfully at: %s", userObjectDataPath.c_str());
                        } else {
                            SDL_Log("Warning: Failed to create ObjectData.ini");
                        }
                    } catch (std::exception& e) {
                        SDL_Log("Warning: Could not copy ObjectData.ini.default template: %s", e.what());
                    }
                }
            }

            // Check and copy QuantBot Config.ini  
            {
                std::string userQuantBotPath = getQuantBotConfigFilepath();
                if (!existsFile(userQuantBotPath)) {
                    SDL_Log("QuantBot Config.ini not found in user directory, copying template...");
                    try {
                        if (copyTemplateFile("config/QuantBot Config.ini.default", userQuantBotPath)) {
                            SDL_Log("QuantBot Config.ini created successfully at: %s", userQuantBotPath.c_str());
                        } else {
                            SDL_Log("Warning: Failed to create QuantBot Config.ini");
                        }
                    } catch (std::exception& e) {
                        SDL_Log("Warning: Could not copy QuantBot Config.ini.default template: %s", e.what());
                    }
                }
            }

            bool abortIteration = false;

            if(promptToRestoreOutOfSyncConfigurations()) {
                SDL_Log("Default configuration restored. Exiting to allow restart.");
                bExitGame = true;
                abortIteration = true;
            }

            if(!abortIteration) {
                // now we can finish loading texts
                pTextManager->loadData();

                palette = LoadPalette_RW(pFileManager->openFile("IBM.PAL").get());
                initHouseRampColors(palette);

                SDL_Log("Setting video mode...");
                setVideoMode(currentDisplayIndex);
                
                // Give the renderer time to fully initialize
                SDL_Delay(100);
                
                SDL_Log("Renderer: %s (max texture size: %d)", SDL_GetRendererName(renderer),
                        static_cast<int>(SDL_GetNumberProperty(SDL_GetRendererProperties(renderer), SDL_PROP_RENDERER_MAX_TEXTURE_SIZE_NUMBER, 0)));

                // Verify renderer is valid before proceeding
                if(renderer == nullptr) {
                    SDL_Log("Error: Renderer is null after setVideoMode!");
                    THROW(std::runtime_error, "Failed to create renderer during video mode initialization");
                }

                MemoryLog::write("window and renderer");
                SDL_Log("Loading fonts...");
                pFontManager = std::make_unique<FontManager>();

                SDL_Log("Loading graphics and sounds...");

#ifdef HAS_ASYNC
                auto gfxManagerFut = std::async(std::launch::async, []() { return std::make_unique<GFXManager>(); } );
                auto sfxManagerFut = std::async(std::launch::async, []() { return std::make_unique<SFXManager>(); } );

                pGFXManager = gfxManagerFut.get();
                pSFXManager = sfxManagerFut.get();
#else
                // g++ does not provide std::launch::async on all platforms
                pGFXManager = std::make_unique<GFXManager>();
                pSFXManager = std::make_unique<SFXManager>();
#endif

                MemoryLog::write("pictures and sounds of Dune II");
                GUIStyle::setGUIStyle(std::make_unique<DuneStyle>());
                CursorManager::showNormalCursor();

                if(bFirstInit == true) {
                    SDL_Log("Starting sound player...");
                    soundPlayer = std::make_unique<SoundPlayer>();

                    if(settings.audio.musicType == "directory") {
                        SDL_Log("Starting directory music player...");
                        musicPlayer = std::make_unique<DirectoryPlayer>();
                    } else if(settings.audio.musicType == "adl") {
                        SDL_Log("Starting ADL music player...");
                        musicPlayer = std::make_unique<ADLPlayer>();
                    } else if(settings.audio.musicType == "xmi") {
                        SDL_Log("Starting XMI music player...");
                        musicPlayer = std::make_unique<XMIPlayer>();
                    } else {
                        THROW(std::runtime_error, "Invalid music type: '%'", settings.audio.musicType);
                    }

                    //musicPlayer->changeMusic(MUSIC_INTRO);
                }

                // Playing intro
                if(((bFirstGamestart == true) || (settings.general.playIntro == true)) && (bFirstInit==true)) {
                    SDL_Log("Playing intro...");
                    Intro().run();
                }

                bFirstInit = false;

                // Re-enable cursor for main menu (fixes Windows cursor visibility issue)
                SDL_ShowCursor();

                if(!testCutscene.empty()) {
                    // cut scene, e.g. --test-cutscene=intro, --test-cutscene=meanwhile,1,2 (Atreides after mission 8), --test-cutscene=finale,2 (Ordos)
                    const std::vector<std::string> args = splitStringToStringVector(testCutscene, ",");
                    const int testHouse = (args.size() > 1) ? std::clamp(atoi(args[1].c_str()), 0, 2) : 0;
                    if(args[0] == "meanwhile") {
                        Meanwhile(testHouse, (args.size() < 3) || (atoi(args[2].c_str()) != 2)).run();
                    } else if(args[0] == "finale") {
                        Finale(testHouse).run();
                    } else {
                        Intro().run();
                    }
                    bExitGame = true;
                } else if(!testBriefing.empty()) {
                    // mentat briefing, e.g. --test-briefing=1,2 (Atreides, mission 2); house 6 = no house (Bene Gesserit)
                    const int testHouse = std::clamp(atoi(testBriefing.c_str()), 0, static_cast<int>(NUM_HOUSES));
                    const size_t comma = testBriefing.find(',');
                    const int testMission = (comma != std::string::npos) ? std::clamp(atoi(testBriefing.c_str() + comma + 1), 1, 22) : 1;
                    BriefingMenu((testHouse == NUM_HOUSES) ? HOUSE_INVALID : testHouse, testMission, BRIEFING).showMenu();
                    bExitGame = true;
                } else if(!testMapChoice.empty()) {
                    // campaign map choice of a house after a mission, e.g. --test-mapchoice=0,4 (Harkonnen after mission 4)
                    const int testHouse = std::clamp(atoi(testMapChoice.c_str()), 0, NUM_HOUSES - 1);
                    const size_t comma = testMapChoice.find(',');
                    const int testMission = (comma != std::string::npos) ? std::clamp(atoi(testMapChoice.c_str() + comma + 1), 1, 22) : 1;
                    MapChoice(testHouse, testMission, 0).showMenu();
                    bExitGame = true;
                } else if(!testMapFile.empty()) {
                    runTestMap(testMapFile, testScreenshotFile, testSeconds);
                    bExitGame = true;
                } else {
                    Game::testSavegameEveryGame = testSavegame;
                    Game::testSavegameSeconds = testSeconds;
                    if(!testHostMap.empty() || !testJoinAddress.empty()) {
                        MultiPlayerMenu::testHostMap = testHostMap;
                        MultiPlayerMenu::testJoinAddress = testJoinAddress;
                        MultiPlayerMenu().showMenu();
                        bExitGame = true;
                        continue;
                    }
                    SDL_Log("Starting main menu...");
                    int menuResult = MainMenu().showMenu();
                    if (menuResult == MENU_QUIT_DEFAULT) {
                        bExitGame = true;
                    } else if (menuResult == MENU_QUIT_REINITIALIZE) {
                        // Reinitialize video mode and continue the loop
                        SDL_Log("Reinitializing video mode...");
                        // The loop will continue and reinitialize everything
                    }
                }
            }

            SDL_Log("Deinitialize...");

            GUIStyle::destroyGUIStyle();
            HDUI::shutdown();     // its textures belong to the renderer
            HDItemPictures::shutdown();

            // clear everything
            if(bExitGame == true) {
                musicPlayer.reset();
                soundPlayer.reset();
                Mix_HaltMusic();
                Mix_CloseAudio();
            } else {
                // save the current display index for later reuse
                if(window != nullptr) {
                    currentDisplayIndex = SDL_GetDisplayForWindow(window);   // 0 if unknown = primary display
                }
            }

            pTextManager.reset();
            pSFXManager.reset();
            pGFXManager.reset();
            pFontManager.reset();
            pFileManager.reset();

            // Safely destroy SDL objects
            if(screenTexture != nullptr) {
                SDL_DestroyTexture(screenTexture);
                screenTexture = nullptr;
            }
            if(renderer != nullptr) {
                SDL_DestroyRenderer(renderer);
                renderer = nullptr;
            }
            if(window != nullptr) {
                SDL_DestroyWindow(window);
                window = nullptr;
            }

            if(bExitGame == true) {
                CursorManager::freeCursors();
                TTF_Quit();
                SDL_Quit();
            }
            SDL_Log("Deinitialization finished!");
        } while(bExitGame == false);

        // deinit fnkdat
        if(fnkdat(nullptr, nullptr, 0, FNKDAT_UNINIT) < 0) {
            THROW(std::runtime_error, "Cannot uninitialize fnkdat!");
        }
    } catch(const std::exception& e) {
        std::string message = std::string("An unhandled exception of type \'") + demangleSymbol(typeid(e).name()) + std::string("\' was thrown:\n\n") + e.what() + std::string("\n\nDune Legacy will now be terminated!");
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Dune Legacy: Unrecoverable error", message.c_str(), nullptr);

        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}
