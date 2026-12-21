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

#include <Game.h>
#include <HDUI.h>
#include <GUI/dune/HDHotkeyHelp.h>
#include <main.h>
#include <misc/MemoryLog.h>
#include <cstdarg>
#include <ctime>
#include <chrono>

// Initialize static performance logging members
std::ofstream Game::performanceLogFile;
std::mutex Game::performanceLogMutex;

#include <globals.h>
#include <config.h>
#include <main.h>

#include <FileClasses/FileManager.h>
#include <FileClasses/GFXManager.h>
#include <FileClasses/FontManager.h>
#include <FileClasses/TextManager.h>
#include <FileClasses/music/MusicPlayer.h>
#include <FileClasses/LoadSavePNG.h>
#include <SoundPlayer.h>
#include <misc/IFileStream.h>
#include <misc/OFileStream.h>
#include <misc/IMemoryStream.h>
#include <misc/FileSystem.h>
#include <misc/fnkdat.h>
#include <misc/draw_util.h>
#include <misc/md5.h>
#include <misc/exceptions.h>
#include <misc/format.h>
#include <misc/SDL2pp.h>

#include <players/HumanPlayer.h>

#include <Network/NetworkManager.h>
#include <mod/ModManager.h>

#include <GUI/dune/InGameMenu.h>
#include <GUI/dune/InGameSettingsMenu.h>
#include <GUI/dune/WaitingForOtherPlayers.h>
#include <Menu/MentatHelp.h>
#include <Menu/BriefingMenu.h>
#include <Menu/MapChoice.h>

#include <House.h>
#include <Map.h>
#include <SpatialGrid.h>
#include <Bullet.h>
#include <AStarSearch.h>
#include <Explosion.h>
#include <GameInitSettings.h>
#include <ScreenBorder.h>
#include <SoftFog.h>
#include <sand.h>

#include <structures/StructureBase.h>
#include <structures/ConstructionYard.h>
#include <units/UnitBase.h>
#include <structures/BuilderBase.h>
#include <structures/Palace.h>
#include <structures/TurretBase.h>
#include <units/Harvester.h>
#include <structures/Refinery.h>
#include <structures/RepairYard.h>
#include <units/MCV.h>
#include <units/Devastator.h>
#include <units/InfantryBase.h>

#include <algorithm>
#include <map>
#include <exception>
#include <sstream>
#include <iomanip>

Game::Game() {
    currentZoomlevel = settings.video.preferredZoomLevel;

    localPlayerName = settings.general.playerName;

    unitList.clear();       //holds all the units
    structureList.clear();  //all the structures
    bulletList.clear();

    sideBarPos = calcAlignedDrawingRect(pGFXManager->getUIGraphic(UI_SideBar), HAlign::Right, VAlign::Top);
    topBarPos = calcAlignedDrawingRect(pGFXManager->getUIGraphic(UI_TopBar), HAlign::Left, VAlign::Top);

    // set to true for now
    debug = false;

    powerIndicatorPos.h = spiceIndicatorPos.h = settings.video.height - 146 - 2;

    musicPlayer->changeMusic(MUSIC_PEACE);
    //////////////////////////////////////////////////////////////////////////
    SDL_Rect gameBoardRect = { 0, topBarPos.h, sideBarPos.x, getRendererHeight() - topBarPos.h };
    screenborder = new ScreenBorder(gameBoardRect);
}

void Game::initializeSpatialGrid(int mapWidth, int mapHeight) {
    constexpr int kSpatialGridCellSize = 4;

    if(mapWidth <= 0 || mapHeight <= 0) {
        spatialGrid.reset();
        return;
    }

    try {
        spatialGrid = std::make_unique<SpatialGrid>(mapWidth, mapHeight, kSpatialGridCellSize);
    } catch(const std::exception& ex) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Failed to initialize spatial grid (%s)", ex.what());
        spatialGrid.reset();
    }
}

void Game::queueTargetRequest(Uint32 objectId) {
    if(objectId == NONE_ID) {
        return;
    }

    if(pendingTargetRequestIds.insert(objectId).second) {
        targetRequestQueue.push_back({objectId});
    }
}

void Game::queuePathRequest(Uint32 objectId) {
    if(objectId == NONE_ID) {
        return;
    }

    if(pendingPathRequestIds.insert(objectId).second) {
        pathRequestQueue.push_back({objectId});
    }
}

/**
    The destructor frees up all the used memory.
*/
Game::~Game() {
    // Close performance log
    closePerformanceLog();

    if(hdSwitchFadeTexture != nullptr) {
        SDL_DestroyTexture(hdSwitchFadeTexture);
        hdSwitchFadeTexture = nullptr;
    }
    if(zoomTexture != nullptr) {
        SDL_DestroyTexture(zoomTexture);
        zoomTexture = nullptr;
    }
    
    // Clean up cursor manager
    cursorManager.cleanup();

    if(pNetworkManager != nullptr) {
        pNetworkManager->setOnReceiveChatMessage(std::function<void (const std::string&, const std::string&)>());
        pNetworkManager->setOnReceiveCommandList(std::function<void (const std::string&, const CommandList&)>());
        pNetworkManager->setOnReceiveSelectionList(std::function<void (const std::string&, const std::set<Uint32>&, int)>());
        pNetworkManager->setOnPeerDisconnected(std::function<void (const std::string&, bool, int)>());
    }

    for(StructureBase* pStructure : structureList) {
        delete pStructure;
    }
    structureList.clear();

    for(UnitBase* pUnit : unitList) {
        delete pUnit;
    }
    unitList.clear();

    for(Bullet* pBullet : bulletList) {
        delete pBullet;
    }
    bulletList.clear();

    for(Explosion* pExplosion : explosionList) {
        delete pExplosion;
    }
    explosionList.clear();

    if(spatialGrid) {
        spatialGrid->clear();
        spatialGrid.reset();
    }

    delete currentGameMap;
    currentGameMap = nullptr;
    delete screenborder;
    screenborder = nullptr;
}

void Game::initPerformanceLog() {
    std::lock_guard<std::mutex> lock(performanceLogMutex);
    
    if(performanceLogFile.is_open()) {
        return;  // Already initialized
    }
    
    std::string logPath = getPerformanceLogFilepath();
    performanceLogFile.open(logPath, std::ios::out | std::ios::trunc);
    
    if(performanceLogFile.is_open()) {
        auto now = std::chrono::system_clock::now();
        std::time_t nowTime = std::chrono::system_clock::to_time_t(now);
        char timeStr[100];
        std::strftime(timeStr, sizeof(timeStr), "%Y-%m-%d %H:%M:%S", std::localtime(&nowTime));
        
        performanceLogFile << "=== Dune Legacy Performance Log Started " << timeStr << " ===" << std::endl;
        performanceLogFile << "Version: " << VERSION << std::endl;
        performanceLogFile << "Platform: " << SDL_GetPlatform() << std::endl;
        performanceLogFile << std::endl;
        performanceLogFile.flush();
        SDL_Log("Performance log initialized: %s", logPath.c_str());
    } else {
        SDL_Log("Warning: Could not open performance log file: %s", logPath.c_str());
    }
}

void Game::closePerformanceLog() {
    std::lock_guard<std::mutex> lock(performanceLogMutex);
    
    if(performanceLogFile.is_open()) {
        auto now = std::chrono::system_clock::now();
        std::time_t nowTime = std::chrono::system_clock::to_time_t(now);
        char timeStr[100];
        std::strftime(timeStr, sizeof(timeStr), "%Y-%m-%d %H:%M:%S", std::localtime(&nowTime));
        
        performanceLogFile << std::endl;
        performanceLogFile << "=== Performance Log Closed " << timeStr << " ===" << std::endl;
        performanceLogFile.close();
    }
}

void Game::logPerformance(const char* format, ...) {
    std::lock_guard<std::mutex> lock(performanceLogMutex);
    
    if(!performanceLogFile.is_open()) {
        return;
    }
    
    char buffer[2048];
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    
    performanceLogFile << buffer << std::endl;
    performanceLogFile.flush();
}


void Game::initGame(const GameInitSettings& newGameInitSettings) {
    gameInitSettings = newGameInitSettings;

    targetRequestQueue.clear();
    pendingTargetRequestIds.clear();
    pathRequestQueue.clear();
    pendingPathRequestIds.clear();

    // Initialize performance logging
    initPerformanceLog();

    // Initialize cursor manager
    cursorManager.initialize();

    switch(gameInitSettings.getGameType()) {
        case GameType::LoadSavegame: {
            if(loadSaveGame(gameInitSettings.getFilename()) == false) {
                THROW(std::runtime_error, "Loading save game failed!");
            }
        } break;

        case GameType::LoadMultiplayer: {
            IMemoryStream memStream(gameInitSettings.getFiledata().c_str(), gameInitSettings.getFiledata().size());

            if(loadSaveGame(memStream) == false) {
                THROW(std::runtime_error, "Loading save game failed!");
            }
        } break;

        case GameType::Campaign:
        case GameType::Skirmish:
        case GameType::CustomGame:
        case GameType::CustomMultiplayer: {
            gameType = gameInitSettings.getGameType();
            randomGen.setSeed(gameInitSettings.getRandomSeed());

            objectData.loadFromINIFile("config/ObjectData.ini");
            objectData.logSettings();

            if(gameInitSettings.getMission() != 0) {
                techLevel = ((gameInitSettings.getMission() + 1)/3) + 1 ;
            }

            INIMapLoader(this, gameInitSettings.getFilename(), gameInitSettings.getFiledata());

            if(bReplay == false && gameInitSettings.getGameType() != GameType::CustomGame && gameInitSettings.getGameType() != GameType::CustomMultiplayer) {
                /* do briefing */
                SDL_Log("Briefing...");
                BriefingMenu(gameInitSettings.getHouseID(), gameInitSettings.getMission(),BRIEFING).showMenu();
            }
        } break;

        default: {
        } break;
    }
}

void Game::initReplay(const std::string& filename) {
    bReplay = true;

    IFileStream fs;

    if(fs.open(filename) == false) {
        THROW(io_error, "Error while opening '%s'!", filename);
    }

    // override local player name as it was when the replay was created
    localPlayerName = fs.readString();

    // read GameInitInfo
    GameInitSettings loadedGameInitSettings(fs);

    // load all commands
    cmdManager.load(fs);

    initGame(loadedGameInitSettings);
}


void Game::processObjects()
{
    processTargetRequests();
    
    // Time pathfinding
    Uint64 pathStart = SDL_GetPerformanceCounter();
    processPathRequests();
    Uint64 pathEnd = SDL_GetPerformanceCounter();
    const double pathMs = getElapsedMs(pathStart, pathEnd);
    frameTiming.pathfindingMs += pathMs;
    frameTiming.pathfindingMsThisFrame += pathMs;

    // update all tiles
    for(int y = 0; y < currentGameMap->getSizeY(); y++) {
        for(int x = 0; x < currentGameMap->getSizeX(); x++) {
            currentGameMap->getTile(x,y)->update();
        }
    }

    // Time structure updates
    Uint64 structStart = SDL_GetPerformanceCounter();
    for(StructureBase* pStructure : structureList) {
        pStructure->update();
    }
    Uint64 structEnd = SDL_GetPerformanceCounter();
    const double structMs = getElapsedMs(structStart, structEnd);
    frameTiming.structuresMs += structMs;
    frameTiming.structuresMsThisFrame += structMs;

    if ((currentCursorMode == CursorMode_Placing) && selectedList.empty()) {
        setCursorMode(CursorMode_Normal);
    }

    // Time unit updates
    Uint64 unitStart = SDL_GetPerformanceCounter();
    frameTiming.unitCount = unitList.size();
    for(UnitBase* pUnit : unitList) {
        pUnit->update();
    }
    Uint64 unitEnd = SDL_GetPerformanceCounter();
    const double unitMs = getElapsedMs(unitStart, unitEnd);
    frameTiming.unitsMs += unitMs;
    frameTiming.unitsMsThisFrame += unitMs;

    for(Bullet* pBullet : bulletList) {
        pBullet->update();
    }

    for(Explosion* pExplosion : explosionList) {
        pExplosion->update();
    }
}

void Game::processTargetRequests() {
    if(targetRequestQueue.empty()) {
        return;
    }

    // MULTIPLAYER FIX (Issue #2): Removed time-based budget check
    // Now uses ONLY deterministic per-cycle request limit
    // Timing is still measured for profiling, but does NOT affect execution

    const Uint64 start = SDL_GetPerformanceCounter();  // PROFILING ONLY

    // Deterministic per-cycle limit (same on all clients regardless of performance)
    // Target acquisition is fast (~0.05ms each), so we can process many per cycle
    static constexpr int TargetRequestsPerCycle = 50;  // ~2.5ms budget at 0.05ms each
    
    int processedCount = 0;
    while(!targetRequestQueue.empty() && processedCount < TargetRequestsPerCycle) {
        TargetRequest request = targetRequestQueue.front();
        targetRequestQueue.pop_front();
        pendingTargetRequestIds.erase(request.objectId);

        auto* unit = dynamic_cast<UnitBase*>(objectManager.getObject(request.objectId));
        if(unit != nullptr) {
            unit->resolvePendingTargetRequest();
        }

        processedCount++;
    }
    
    const Uint64 end = SDL_GetPerformanceCounter();  // PROFILING ONLY
    const double elapsedMs = getElapsedMs(start, end);  // PROFILING ONLY
    
    // MULTIPLAYER TELEMETRY: Log synchronization info and queue starvation warnings
    if(pNetworkManager != nullptr && processedCount > 0) {
        // Log every 10 seconds to verify synchronization
        if((gameCycleCount % MILLI2CYCLES(10000)) == 0) {
            SDL_Log("[MP-Sync Cycle %d] Targets: %d, Queue: %zu, Time: %.2fms",
                    gameCycleCount,
                    processedCount,
                    targetRequestQueue.size(),
                    elapsedMs);
        }
    }
    
    // Queue starvation warning (deterministic across clients)
    if(!targetRequestQueue.empty() && processedCount >= TargetRequestsPerCycle) {
        // Log every 5 seconds if queue is growing
        if((gameCycleCount % MILLI2CYCLES(5000)) == 0 && targetRequestQueue.size() > 50) {
            SDL_Log("[MP-Sync WARNING Cycle %d] Target queue may be starved: %zu requests pending",
                    gameCycleCount, targetRequestQueue.size());
        }
    }
}

void Game::recordPathTokens(size_t totalTokens) {
    const size_t lastIndex = frameTiming.pathTokenHistogram.size() - 1;
    for(size_t i = 0; i < PathTokenBucketBounds.size(); ++i) {
        if(totalTokens < PathTokenBucketBounds[i]) {
            frameTiming.pathTokenHistogram[i]++;
            return;
        }
    }
    frameTiming.pathTokenHistogram[lastIndex]++;
}

void Game::recordCompletedPathTokens(size_t totalTokens) {
    frameTiming.tokensPerCompletedPathStats.add(static_cast<double>(totalTokens));
    if(totalTokens < frameTiming.minTokensPerCompletedPath) {
        frameTiming.minTokensPerCompletedPath = totalTokens;
    }
    if(totalTokens > frameTiming.maxTokensPerCompletedPath) {
        frameTiming.maxTokensPerCompletedPath = totalTokens;
    }
}

void Game::recordFailedPathTokens(size_t totalTokens) {
    frameTiming.tokensPerFailedPathStats.add(static_cast<double>(totalTokens));
    if(totalTokens < frameTiming.minTokensPerFailedPath) {
        frameTiming.minTokensPerFailedPath = totalTokens;
    }
    if(totalTokens > frameTiming.maxTokensPerFailedPath) {
        frameTiming.maxTokensPerFailedPath = totalTokens;
    }
}

void Game::logPathInstrumentationIfNeeded() {
    constexpr Uint32 kInstrumentationInterval = MILLI2CYCLES(30 * 1000);
    if(gameCycleCount - lastPathInstrumentationLogCycle < kInstrumentationInterval) {
        return;
    }

    lastPathInstrumentationLogCycle = gameCycleCount;

    size_t hits = frameTiming.pathReuseHitsWindow;
    size_t misses = frameTiming.pathReuseMissesWindow;
    size_t totalChecks = hits + misses;

    frameTiming.totalPathReuseHits += hits;
    frameTiming.totalPathReuseMisses += misses;

    frameTiming.pathReuseHitsWindow = 0;
    frameTiming.pathReuseMissesWindow = 0;

    const auto poolStats = AStarSearch::getPoolUsageStats();
    const double reuseRate = (totalChecks > 0)
        ? (100.0 * static_cast<double>(hits) / static_cast<double>(totalChecks))
        : 0.0;

    const int mapSize = (currentGameMap != nullptr)
        ? currentGameMap->getSizeX()
        : 0;

    logPerformance("[PathInstrumentation] Cycle %u | Map: %dx%d | Reuse: %zu/%zu (%.1f%%) | Pool hits=%zu grow=%zu fallback=%zu | Pool usage=%zu/%zu",
                   gameCycleCount, mapSize, mapSize, hits, totalChecks, reuseRate,
                   poolStats.reuseHits, poolStats.bufferExpansions, poolStats.fallbackAllocs,
                   poolStats.buffersInUse, poolStats.totalBuffers);
    
    // Log path invalidation reasons
    if(misses > 0) {
        logPerformance("[PathInvalidation] DestChanged=%zu HuntTooFar=%zu Blocked=%zu",
                       frameTiming.pathInvalidDestChanged,
                       frameTiming.pathInvalidHuntTooFar,
                       frameTiming.pathInvalidBlocked);
        
        // Reset counters
        frameTiming.pathInvalidDestChanged = 0;
        frameTiming.pathInvalidHuntTooFar = 0;
        frameTiming.pathInvalidBlocked = 0;
    }
    
    // Log movement pause reasons (for debugging stuttering)
    uint64_t totalPauses = frameTiming.pauseWaitingForPath + frameTiming.pauseWaitingForBlocker +
                           frameTiming.pauseRecalcCooldown + frameTiming.pauseTurningToFace;
    if(totalPauses > 0) {
        logPerformance("[MovementPauses] Total=%llu | WaitPath=%llu WaitBlocker=%llu RecalcCD=%llu Turning=%llu",
                       totalPauses,
                       frameTiming.pauseWaitingForPath,
                       frameTiming.pauseWaitingForBlocker,
                       frameTiming.pauseRecalcCooldown,
                       frameTiming.pauseTurningToFace);
        
        // Reset counters
        frameTiming.pauseWaitingForPath = 0;
        frameTiming.pauseWaitingForBlocker = 0;
        frameTiming.pauseRecalcCooldown = 0;
        frameTiming.pauseTurningToFace = 0;
    }
}

void Game::processPathRequests() {
    if(pathRequestQueue.empty()) {
        frameTiming.pathsPerCycleStats.add(0.0);
        frameTiming.pathTokensPerCycleStats.add(0.0);
        logPathInstrumentationIfNeeded();
        return;
    }

    // MULTIPLAYER FIX (Issue #1): Removed time-based budget checks
    // Now uses ONLY deterministic token budget for multiplayer synchronization
    // Timing is still measured for profiling, but does NOT affect execution

    const Uint64 start = SDL_GetPerformanceCounter();  // PROFILING ONLY

    frameTiming.pathsProcessedThisCycle = 0;
    frameTiming.pathfindingMsThisCycle = 0.0;
    frameTiming.pathTokensThisCycle = 0;

    // Track queue depth
    const int queueDepth = static_cast<int>(pathRequestQueue.size());
    if(queueDepth > frameTiming.maxPathQueueLength) {
        frameTiming.maxPathQueueLength = queueDepth;
    }

    // PHASE 1: NEGOTIATED TOKEN BUDGET WITH CARRY-OVER (single-player only)
    // Start at 15k tokens/cycle, adapt between 5k-25k based on FPS
    // NEVER scale UP aggressively (that caused the freeze!)
    // Carry-over is DISABLED in multiplayer to prevent desync
    
    // Calculate budget with carry-over (capped at kHardCap)
    // Note: carryOverTokens is always 0 in multiplayer
    size_t budget = std::min<size_t>(
        negotiatedBudget + carryOverTokens,
        kHardCap
    );
    carryOverTokens = 0;  // Reset for this cycle
    
    size_t tokensRemaining = budget;
    size_t tokensUsedThisCycle = 0;
    
    // Process paths until token budget exhausted (deterministic stopping condition)
    while(!pathRequestQueue.empty() && tokensRemaining > 0) {
        PathRequest request = pathRequestQueue.front();
        pathRequestQueue.pop_front();
        pendingPathRequestIds.erase(request.objectId);

        auto* unit = dynamic_cast<UnitBase*>(objectManager.getObject(request.objectId));
        if(unit != nullptr) {
            UnitBase::PathRequestStats stats = unit->resolvePendingPathRequest();
            
            frameTiming.pathsProcessedThisCycle++;
            frameTiming.totalPathsProcessedThisFrame++;
            frameTiming.totalPathsProcessed++;
            
            // Track tokens (nodes expanded)
            const size_t tokens = stats.nodesExpanded;
            frameTiming.pathTokensThisCycle += tokens;
            frameTiming.pathTokensThisFrame += tokens;
            frameTiming.totalPathTokens += tokens;
            tokensUsedThisCycle += tokens;
            
            // Deduct from token budget
            if (tokens < tokensRemaining) {
                tokensRemaining -= tokens;
            } else {
                tokensRemaining = 0;
            }
            
            // Track min/max tokens per cycle
            if(frameTiming.pathTokensThisCycle > frameTiming.maxPathTokensPerCycle) {
                frameTiming.maxPathTokensPerCycle = frameTiming.pathTokensThisCycle;
            }
            
            // Record token distribution histogram
            recordPathTokens(tokens);
            
            // Track completed vs failed paths
            if(!stats.invalidDestination) {
                if(stats.pathFound) {
                    recordCompletedPathTokens(tokens);
                } else {
                    frameTiming.pathsFailedThisFrame++;
                    frameTiming.totalPathsFailed++;
                    recordFailedPathTokens(tokens);
                }
            }
        }
    }
    
    // PHASE 1.2: BANK UNUSED TOKENS FOR NEXT CYCLE
    // MULTIPLAYER FIX: Disable carry-over in multiplayer to prevent desync
    // Carry-over can accumulate drift if pathfinding is even slightly non-deterministic
    if (tokensUsedThisCycle < budget && pNetworkManager == nullptr) {
        // Bank unused tokens (capped at kDebtCap) - SINGLE-PLAYER ONLY
        carryOverTokens = std::min<size_t>(
            kDebtCap,
            budget - tokensUsedThisCycle
        );
    } else if(pNetworkManager != nullptr) {
        // Multiplayer: Always discard unused tokens to maintain sync
        carryOverTokens = 0;
    }
    
    // DESYNC DETECTION: Log token usage on specific cycles for debugging
    if(pNetworkManager != nullptr && (gameCycleCount % 375 == 0)) {
        SDL_Log("[DESYNC DEBUG] Cycle %d: budget=%zu, tokensUsed=%zu, carryOver=%zu (always 0 in MP), queue=%zu",
                gameCycleCount, negotiatedBudget, tokensUsedThisCycle, carryOverTokens, pathRequestQueue.size());
    }
    
    // Track token budget exhaustion
    if (tokensRemaining == 0 && !pathRequestQueue.empty()) {
        frameTiming.tokenBudgetExhaustedCount++;
    }
    
    const Uint64 end = SDL_GetPerformanceCounter();  // PROFILING ONLY
    frameTiming.pathfindingMsThisCycle = getElapsedMs(start, end);  // PROFILING ONLY
    
    // Record cycle statistics
    frameTiming.pathsPerCycleStats.add(static_cast<double>(frameTiming.pathsProcessedThisCycle));
    frameTiming.pathTokensPerCycleStats.add(static_cast<double>(frameTiming.pathTokensThisCycle));
    
    // Track max tokens per frame
    if(frameTiming.pathTokensThisFrame > frameTiming.maxPathTokensPerFrame) {
        frameTiming.maxPathTokensPerFrame = frameTiming.pathTokensThisFrame;
    }
    
    // Track max per-cycle values (PROFILING ONLY - does not affect gameplay)
    if(frameTiming.pathfindingMsThisCycle > frameTiming.maxPathfindingMsPerCycle) {
        frameTiming.maxPathfindingMsPerCycle = frameTiming.pathfindingMsThisCycle;
    }
    if(frameTiming.pathsProcessedThisCycle > frameTiming.maxPathsPerCycle) {
        frameTiming.maxPathsPerCycle = frameTiming.pathsProcessedThisCycle;
    }
    
    // MULTIPLAYER TELEMETRY: Log synchronization info
    if(pNetworkManager != nullptr && frameTiming.pathsProcessedThisCycle > 0) {
        // Log every 10 seconds to verify synchronization
        if((gameCycleCount % MILLI2CYCLES(10000)) == 0) {
            SDL_Log("[MP-Sync Cycle %d] Budget: %zu (carry: %zu), Paths: %d, Tokens Used: %zu, Queue: %zu",
                    gameCycleCount,
                    negotiatedBudget,
                    carryOverTokens,
                    frameTiming.pathsProcessedThisCycle,
                    frameTiming.pathTokensThisCycle,
                    pathRequestQueue.size());
        }
    }

    logPathInstrumentationIfNeeded();
}


void Game::requestLowerBudget(int steps) {
    // PHASE 1.4: REQUEST LOWER BUDGET VIA NETWORK COMMAND
    SDL_Log("[PathBudget] requestLowerBudget triggered (current=%zu, steps=%d)",
            negotiatedBudget, steps);
    
    // Calculate target: reduce by steps × 500
    // Examples:
    //   1 step: 15k → 14.5k (gradual reduction)
    //   4 steps: 15k → 13k (aggressive FPS recovery)
    size_t reduction = steps * 500;
    size_t targetBudget;
    if (negotiatedBudget > kMinBudget + reduction) {
        targetBudget = negotiatedBudget - reduction;
    } else {
        targetBudget = kMinBudget;  // Floor at minimum (8k)
    }
    
    targetBudget = std::clamp(targetBudget, kMinBudget, kMaxBudget);
    
    // Don't request if already at minimum
    if (targetBudget >= negotiatedBudget) {
        SDL_Log("[PathBudget] Already at minimum (%zu tokens/cycle)", negotiatedBudget);
        return;
    }
    
    SDL_Log("[PathBudget] Requesting reduction: %zu -> %zu tokens/cycle (%d steps × 500)",
            negotiatedBudget, targetBudget, steps);
    logPerformance("[BUDGET CHANGE] Cycle %d: Requesting reduction %zu -> %zu tokens/cycle (%d steps × 500, queue=%zu)",
            gameCycleCount, negotiatedBudget, targetBudget, steps, pathRequestQueue.size());
    
    // In single-player, apply immediately
    if (pNetworkManager == nullptr) {
        negotiatedBudget = targetBudget;
        carryOverTokens = 0;  // Reset carry-over on budget change
        lastBudgetAction = BudgetAction::DECREASED;  // Track emergency drop for anti-oscillation
        SDL_Log("[PathBudget] Applied immediately (single-player)");
        logPerformance("[BUDGET CHANGE] Cycle %d: Applied immediately - new budget=%zu", 
                gameCycleCount, negotiatedBudget);
        return;
    }
    
    // In multiplayer, use the proper budget negotiation system
    // Only the host can broadcast budget changes
    if(pNetworkManager->isServer()) {
        // HOST: Broadcast the change to all clients
        SDL_Log("[PathBudget] Host broadcasting budget reduction: %zu -> %zu", 
                negotiatedBudget, targetBudget);
        lastBudgetAction = BudgetAction::DECREASED;  // Track emergency drop for anti-oscillation
        broadcastBudgetChange(targetBudget);
    } else {
        // CLIENT: This shouldn't happen - clients don't request budget changes
        // Budget changes are driven by the host's decision logic
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
            "[PathBudget] Client called requestLowerBudget() - ignoring (host controls budget in multiplayer)");
        logPerformance("[PathBudget] Cycle %d: Client incorrectly called requestLowerBudget() - ignoring",
                gameCycleCount);
    }
}

// MULTIPLAYER BUDGET NEGOTIATION IMPLEMENTATION

void Game::checkBudgetAdjustment() {
    if(pNetworkManager != nullptr && !pNetworkManager->isServer()) {
        // CLIENT: Send stats ONE CYCLE BEFORE the check interval
        // This ensures the host has fresh data when it makes its decision
        if((gameCycleCount + 1) % kBudgetCheckInterval == 0 && frameTiming.frameCount > 0) {
            const double avgFps = (frameTiming.frameCount * 1000.0 / frameTiming.totalMs);
            sendStatsToHost(avgFps, frameTiming.simMsAvg, pathRequestQueue.size(), negotiatedBudget);
        }
    }
    else if(gameCycleCount % kBudgetCheckInterval == 0 && frameTiming.frameCount > 0) {
        const double avgFps = (frameTiming.frameCount * 1000.0 / frameTiming.totalMs);
        
        if(pNetworkManager != nullptr && pNetworkManager->isServer()) {
            // HOST: Make decision based on collected stats + handle missing stats
            // At this point, client stats from (cycle - 1) have arrived
            makeHostBudgetDecision();
        } else {
            // SINGLE-PLAYER: Apply adjustment immediately
            applySinglePlayerBudgetAdjustment(avgFps);
        }
    }
}

void Game::applySinglePlayerBudgetAdjustment(float avgFps) {
    // VSync-compatible thresholds: 50/55/58 FPS for decrease, 59.5 FPS for increase
    const double fpsIncreaseThreshold = 59.5;
    const double fpsDecreaseThresholdModerate = 58.0;
    const double fpsDecreaseThresholdAggressive = 55.0;
    const double fpsDecreaseThresholdSevere = 50.0;
    
    // DROP: Three-tier reduction based on severity
    if(avgFps < fpsDecreaseThresholdSevere && negotiatedBudget > kMinBudget) {
        // Severe lag: massive reduction
        size_t oldBudget = negotiatedBudget;
        requestLowerBudget(8);  // Reduce by 4k (8 × 500)
        
        SDL_Log("[PathBudget] Cycle %d: Average FPS below 50: %.1f FPS - reducing budget severely (8 steps × 500) %zu -> %zu", 
                gameCycleCount, avgFps, oldBudget, negotiatedBudget);
        logPerformance("[PathBudget] Cycle %d: Average FPS below 50: %.1f FPS - reducing budget severely %zu -> %zu", 
                gameCycleCount, avgFps, oldBudget, negotiatedBudget);
        
        lastBudgetAction = BudgetAction::DECREASED;
        logFrameTiming();
    }
    else if(avgFps < fpsDecreaseThresholdAggressive && negotiatedBudget > kMinBudget) {
        // Aggressive lag: strong reduction
        size_t oldBudget = negotiatedBudget;
        requestLowerBudget(4);  // Reduce by 2k (4 × 500)
        
        SDL_Log("[PathBudget] Cycle %d: Average FPS below 55: %.1f FPS - reducing budget aggressively (4 steps × 500) %zu -> %zu", 
                gameCycleCount, avgFps, oldBudget, negotiatedBudget);
        logPerformance("[PathBudget] Cycle %d: Average FPS below 55: %.1f FPS - reducing budget aggressively %zu -> %zu", 
                gameCycleCount, avgFps, oldBudget, negotiatedBudget);
        
        lastBudgetAction = BudgetAction::DECREASED;
        logFrameTiming();
    }
    else if(avgFps < fpsDecreaseThresholdModerate && negotiatedBudget > kMinBudget) {
        // Moderate lag: gentle reduction
        size_t oldBudget = negotiatedBudget;
        requestLowerBudget(2);  // Reduce by 1k (2 × 500)
        
        SDL_Log("[PathBudget] Cycle %d: Average FPS below 58: %.1f FPS - reducing budget moderately (2 steps × 500) %zu -> %zu", 
                gameCycleCount, avgFps, oldBudget, negotiatedBudget);
        logPerformance("[PathBudget] Cycle %d: Average FPS below 58: %.1f FPS - reducing budget moderately %zu -> %zu", 
                gameCycleCount, avgFps, oldBudget, negotiatedBudget);
        
        lastBudgetAction = BudgetAction::DECREASED;
        logFrameTiming();
    }
    // RAISE: If average FPS stable at 59.5+ AND pathfinding isn't consuming too much time
    else if(avgFps >= fpsIncreaseThreshold && negotiatedBudget < kMaxBudget) {
        // ANTI-OSCILLATION: Don't increase if we just increased last cycle
        // This ensures at least 2 intervals (12 seconds) between increases
        if(lastBudgetAction == BudgetAction::INCREASED) {
            SDL_Log("[PathBudget] Cycle %d: Skipping increase - just increased last check (anti-oscillation)", 
                    gameCycleCount);
            logPerformance("[PathBudget] Cycle %d: Skipping increase - stabilizing after last increase", 
                    gameCycleCount);
            lastBudgetAction = BudgetAction::NONE;  // Reset for next cycle
            return;
        }
        
        const size_t queueDepth = pathRequestQueue.size();
        
        // Check average pathfinding time per frame over the interval
        // Use frameTiming.pathfindingMs (cumulative) not pathfindingMsThisFrame (single frame)
        const double avgPathfindingMs = (frameTiming.frameCount > 0) 
            ? (frameTiming.pathfindingMs / frameTiming.frameCount) 
            : 0.0;
        
        // Safety check: don't increase if pathfinding is already eating too much time
        if(avgPathfindingMs > 10.0) {
            SDL_Log("[PathBudget] Cycle %d: FPS=%.1f but pathfinding time too high (%.1fms) - blocking budget increase", 
                    gameCycleCount, avgFps, avgPathfindingMs);
            logPerformance("[PathBudget] Cycle %d: FPS=%.1f but pathfinding time too high (%.1fms) - blocking budget increase", 
                    gameCycleCount, avgFps, avgPathfindingMs);
            lastBudgetAction = BudgetAction::NONE;
        } else {
            // KEY INSIGHT: High queue + good FPS = we have CPU headroom to drain the queue!
            // Use consistent 500 token increments with 12-second spacing to prevent oscillation
            size_t oldBudget = negotiatedBudget;
            size_t increaseAmount = 500;  // Always 500, but with anti-oscillation delay
            const char* increaseReason = (queueDepth > 300) ? "queue>300" : "queue<=300";
            
            size_t newBudget = std::min<size_t>(negotiatedBudget + increaseAmount, kMaxBudget);
            
            SDL_Log("[PathBudget] Cycle %d: %s FPS>=59.5 (%.1f) pathfinding=%.1fms queue=%zu - increasing budget %zu -> %zu", 
                    gameCycleCount, increaseReason, avgFps, avgPathfindingMs, queueDepth, oldBudget, newBudget);
            logPerformance("[BUDGET CHANGE] Cycle %d: %s - %zu -> %zu tokens/cycle (FPS=%.1f, pathfinding=%.1fms, queue=%zu)",
                    gameCycleCount, increaseReason, oldBudget, newBudget, avgFps, avgPathfindingMs, queueDepth);
            
            negotiatedBudget = newBudget;
            carryOverTokens = 0;  // Reset carry-over when budget changes
            lastBudgetAction = BudgetAction::INCREASED;  // Track action
            
            SDL_Log("[PathBudget] Applied immediately - new budget=%zu", negotiatedBudget);
            logPerformance("[BUDGET CHANGE] Cycle %d: Applied immediately - new budget=%zu", 
                    gameCycleCount, negotiatedBudget);
        }
    }
    // NOTE: Don't reset lastBudgetAction when FPS is stable (60-80)!
    // We need to preserve the action state for anti-oscillation to work.
    // lastBudgetAction is only reset after we've skipped an increase cycle.
}

void Game::sendStatsToHost(float avgFps, float simMsAvg, size_t queueDepth, size_t currentBudget) {
    if(pNetworkManager == nullptr) {
        return;  // Single-player, nothing to send
    }
    
    // Host doesn't need to send stats to itself (it computes them locally in makeHostBudgetDecision)
    if(pNetworkManager->isServer()) {
        return;  // Host, nothing to send
    }
    
    // LOGGING: Outbound stats to host (before sending)
    SDL_Log("[PathBudget CLIENT] → OUTBOUND to host: FPS=%.1f, SimAvg=%.2fms, queue=%zu, budget=%zu (cycle %d)",
            avgFps, simMsAvg, queueDepth, currentBudget, gameCycleCount);
    logPerformance("[CLIENT OUTBOUND] Cycle %d: Sending stats to host: FPS=%.1f, SimAvg=%.2fms, queue=%zu, budget=%zu, carryOver=%zu",
            gameCycleCount, avgFps, simMsAvg, queueDepth, currentBudget, carryOverTokens);
    
    // Send via NetworkManager (including simulation timing)
    pNetworkManager->sendClientStats(avgFps, simMsAvg, queueDepth, currentBudget, gameCycleCount);
    
    SDL_Log("[PathBudget CLIENT] ✓ Stats sent to host");
    logPerformance("[CLIENT OUTBOUND] Cycle %d: Stats packet sent successfully", gameCycleCount);
}

void Game::handleClientStats(Uint32 clientId, Uint32 gameCycle, float avgFps, float simMsAvg, Uint32 queueDepth, Uint32 currentBudget) {
    // HOST ONLY: Collect stats from clients
    if(pNetworkManager == nullptr || !pNetworkManager->isServer()) {
        return;  // Only host processes client stats
    }
    
    // Store client stats
    ClientPerformanceStats stats;
    stats.clientId = clientId;
    stats.lastUpdateCycle = gameCycle;
    stats.avgFps = avgFps;
    stats.simMsAvg = simMsAvg;  // POST-VSYNC: Primary metric for CPU load
    stats.queueDepth = queueDepth;  // Instantaneous at cycle boundary
    stats.currentBudget = currentBudget;
    stats.missedUpdates = 0;  // Reset counter on successful receive
    
    clientStats[clientId] = stats;
    
    // LOGGING: Inbound client stats
    SDL_Log("[PathBudget HOST] ← INBOUND from Client %d: FPS=%.1f, SimAvg=%.2fms, queue=%d, budget=%d (cycle %d)",
            clientId, avgFps, simMsAvg, queueDepth, currentBudget, gameCycle);
    logPerformance("[HOST INBOUND] Cycle %d: Client %d stats: FPS=%.1f, SimAvg=%.2fms, queue=%d, budget=%d",
            gameCycleCount, clientId, avgFps, simMsAvg, queueDepth, currentBudget);
    
    // Mark that we received stats from this client
    // Don't immediately make a decision - wait for checkBudgetAdjustment to trigger it
}

bool Game::haveStatsFromAllClients() const {
    // NOTE: This function is currently unused since we switched to time-based decision making
    // The host makes decisions every kBudgetCheckInterval, not when all stats arrive
    // Missing stats are handled by handleMissingClientStats() which uses stale data
    
    if(pNetworkManager == nullptr) {
        return false;
    }
    
    // TODO: If we ever need this again, implement getConnectedClientCount()
    // const size_t expectedClientCount = pNetworkManager->getConnectedClientCount();
    // return clientStats.size() >= expectedClientCount;
    
    return false;  // Unused
}

void Game::handleMissingClientStats() {
    // HOST ONLY: Handle clients that haven't sent stats
    if(pNetworkManager == nullptr || !pNetworkManager->isServer()) {
        return;
    }
    
    for(auto& [clientId, stats] : clientStats) {
        const Uint32 cyclesSinceLastUpdate = gameCycleCount - stats.lastUpdateCycle;
        
        // Clients send stats one cycle BEFORE the check interval
        // So we expect stats every kBudgetCheckInterval cycles, but they arrive at (interval - 1)
        // If stats are older than (kBudgetCheckInterval + a few grace cycles), they're stale
        if(cyclesSinceLastUpdate > kBudgetCheckInterval + 5) {
            stats.missedUpdates++;
            
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                "[PathBudget] Client %d stats are stale (last update: %d cycles ago, missed: %d)",
                clientId, cyclesSinceLastUpdate, stats.missedUpdates);
            
            // After 3 consecutive missed updates (3 × 7.5s = 22.5 seconds)
            if(stats.missedUpdates >= 3) {
                // Assume worst-case: client is struggling
                SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                    "[PathBudget] Client %d has missed 3+ updates - assuming poor performance",
                    clientId);
                logPerformance("[PathBudget] Cycle %d: Client %d stale (missed %d) - forcing reduction",
                        gameCycleCount, clientId, stats.missedUpdates);
                
                // Force FPS to 0 to trigger reduction
                stats.avgFps = 0.0f;
                stats.queueDepth = 1000;  // Assume high queue
            }
            // After 2 missed updates: reuse last known values but log warning
            else {
                SDL_Log("[PathBudget] Client %d: Reusing last known values (FPS=%.1f, queue=%d)",
                        clientId, stats.avgFps, stats.queueDepth);
                logPerformance("[PathBudget] Cycle %d: Client %d stats reused (missed %d)",
                        gameCycleCount, clientId, stats.missedUpdates);
            }
        }
    }
}

void Game::makeHostBudgetDecision() {
    // HOST ONLY: Decide budget based on ALL client stats + own stats
    if(pNetworkManager == nullptr || !pNetworkManager->isServer()) {
        return;
    }
    
    // Calculate own stats
    const double hostFps = (frameTiming.frameCount * 1000.0 / frameTiming.totalMs);
    const size_t hostQueueDepth = pathRequestQueue.size();  // Instantaneous
    
    // If we have no client stats yet (first interval), only use host's own stats
    // This is safe because clients send stats one cycle early, so after the first interval
    // we'll always have client data. For the very first decision, host-only is acceptable.
    if(clientStats.empty()) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
            "[PathBudget HOST] First decision with no client stats yet - using host-only (FPS=%.1f, queue=%zu)",
            hostFps, hostQueueDepth);
        logPerformance("[HOST DECISION] Cycle %d: FIRST INTERVAL (no client stats yet - host-only decision)",
                gameCycleCount);
        // Fall through to make decision based on host stats only
    }
    
    // Handle missing client stats (timeout logic)
    handleMissingClientStats();
    
    // Find minimum FPS and maximum CPU load across all peers (slowest peer wins)
    float minFps = hostFps;
    size_t maxQueueDepth = hostQueueDepth;
    float maxSimMsAvg = frameTiming.simMsAvg;  // Track worst CPU load
    
    // Track desync status
    bool allClientsSynced = true;
    
    for(const auto& [clientId, stats] : clientStats) {
        // Validate budget synchronization (sanity check)
        if(stats.currentBudget != negotiatedBudget) {
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                "[PathBudget] DESYNC DETECTED! Client %d budget=%d but host=%zu - triggering re-sync",
                clientId, stats.currentBudget, negotiatedBudget);
            logPerformance("[DESYNC CRITICAL] Client %d has budget=%d but host has %zu - re-syncing immediately",
                    clientId, stats.currentBudget, negotiatedBudget);
            
            // Immediately re-sync this client
            resyncClientBudget(clientId);
            allClientsSynced = false;
        }
        
        // Decision logic uses FPS, queue depth, and CPU load (simMsAvg)
        if(stats.avgFps < minFps) {
            minFps = stats.avgFps;  // Track slowest peer (lowest FPS)
        }
        if(stats.queueDepth > maxQueueDepth) {
            maxQueueDepth = stats.queueDepth;
        }
        if(stats.simMsAvg > maxSimMsAvg) {
            maxSimMsAvg = stats.simMsAvg;  // Track highest CPU load
        }
    }
    
    // If any clients are out of sync, don't make budget changes until they're synced
    if(!allClientsSynced) {
        SDL_Log("[PathBudget] Deferring budget decision until all clients re-synced");
        logPerformance("[PathBudget] Cycle %d: Deferring decision - waiting for client re-sync",
                gameCycleCount);
        return;  // Skip this decision cycle
    }
    
    // Decision logic: "Slowest peer wins" - based on FPS AND CPU load
    size_t newBudget = negotiatedBudget;
    const char* decisionReason = "STABLE";
    
    // VSync-compatible thresholds: 50/55/58 FPS for decrease, 59.5 FPS for increase
    const double fpsIncreaseThreshold = 59.5;
    const double fpsDecreaseThresholdModerate = 58.0;
    const double fpsDecreaseThresholdAggressive = 55.0;
    const double fpsDecreaseThresholdSevere = 50.0;
    
    if(minFps < fpsDecreaseThresholdSevere) {
        // AT LEAST ONE peer is struggling severely → REDUCE budget massively
        newBudget = negotiatedBudget >= 4000 + kMinBudget ? 
                    negotiatedBudget - 4000 : kMinBudget;
        decisionReason = "REDUCE (FPS<50, severe)";
        lastBudgetAction = BudgetAction::DECREASED;  // Track action for multiplayer sync
    }
    else if(minFps < fpsDecreaseThresholdAggressive) {
        // AT LEAST ONE peer is struggling aggressively → REDUCE budget aggressively
        newBudget = negotiatedBudget >= 2000 + kMinBudget ? 
                    negotiatedBudget - 2000 : kMinBudget;
        decisionReason = "REDUCE (FPS<55, aggressive)";
        lastBudgetAction = BudgetAction::DECREASED;  // Track action for multiplayer sync
    }
    else if(minFps < fpsDecreaseThresholdModerate) {
        // AT LEAST ONE peer is struggling moderately → REDUCE budget moderately
        newBudget = negotiatedBudget >= 1000 + kMinBudget ? 
                    negotiatedBudget - 1000 : kMinBudget;
        decisionReason = "REDUCE (FPS<58, moderate)";
        lastBudgetAction = BudgetAction::DECREASED;  // Track action for multiplayer sync
    }
    else if(maxSimMsAvg > 12.0f) {
        // AT LEAST ONE peer is CPU-bound (>12ms per 16ms tick) → REDUCE budget
        // This catches vsync-locked clients that still report 60 FPS but are struggling
        newBudget = negotiatedBudget >= 2000 + kMinBudget ? 
                    negotiatedBudget - 2000 : kMinBudget;
        decisionReason = "REDUCE (high CPU)";
        lastBudgetAction = BudgetAction::DECREASED;  // Track action for multiplayer sync
    }
    else if(minFps > fpsIncreaseThreshold && negotiatedBudget < kMaxBudget) {
        // ALL peers have good FPS → consider INCREASE
        
        // ANTI-OSCILLATION: Don't increase if we just increased last cycle
        if(lastBudgetAction == BudgetAction::INCREASED) {
            decisionReason = "SKIP (stabilizing after increase)";
            newBudget = negotiatedBudget;  // Keep current
            lastBudgetAction = BudgetAction::NONE;  // Reset for next cycle
        } else {
            // Check host's pathfinding time as a safety metric
            // Use frameTiming.pathfindingMs (cumulative) not pathfindingMsThisFrame (single frame)
            const double avgPathfindingMs = (frameTiming.frameCount > 0) 
                ? (frameTiming.pathfindingMs / frameTiming.frameCount) 
                : 0.0;
            
            if(avgPathfindingMs > 10.0) {
                // Pathfinding taking too much time - don't increase
                decisionReason = "BLOCKED (pathfinding>10ms)";
                newBudget = negotiatedBudget;  // Keep current
                lastBudgetAction = BudgetAction::NONE;
            } else {
                // KEY INSIGHT: High queue + good FPS = we have CPU headroom!
                // Use consistent 500 token increments with 12-second spacing to prevent oscillation
                size_t increaseAmount = 500;  // Always 500, anti-oscillation via lastBudgetAction
                decisionReason = (maxQueueDepth > 300) ? "INCREASE (queue>300)" : "INCREASE (queue<=300)";
                
                newBudget = std::min<size_t>(negotiatedBudget + increaseAmount, kMaxBudget);
                lastBudgetAction = BudgetAction::INCREASED;  // Track action for all clients
            }
        }
    }
    else {
        // Stable - no change needed
        decisionReason = "STABLE (FPS in range)";
        // NOTE: Don't reset lastBudgetAction! Preserve it for anti-oscillation.
    }
    
    // LOGGING: Only log on actual budget changes (reduce host overhead)
    if(newBudget != negotiatedBudget) {
        SDL_Log("[PathBudget HOST] ═══ BUDGET CHANGE CYCLE %d ═══", gameCycleCount);
        SDL_Log("[PathBudget HOST] Inputs: minFps=%.1f (host=%.1f), maxQueue=%zu (host=%zu)",
                minFps, hostFps, maxQueueDepth, hostQueueDepth);
        SDL_Log("[PathBudget HOST] Decision: %s → %zu → %zu",
                decisionReason, negotiatedBudget, newBudget);
        logPerformance("[HOST DECISION] Cycle %d: %s %zu → %zu (minFps=%.1f, maxQueue=%zu)",
                gameCycleCount, decisionReason, negotiatedBudget, newBudget, minFps, maxQueueDepth);
        
        broadcastBudgetChange(newBudget);
    }
    // Silent when stable (no logging overhead)
    
    // Don't clear clientStats! We need to keep them to detect missing updates
    // The stats will be updated when new packets arrive (missedUpdates reset to 0)
}

void Game::broadcastBudgetChange(size_t newBudget) {
    // HOST ONLY: Broadcast budget change to all clients
    if(pNetworkManager == nullptr || !pNetworkManager->isServer()) {
        return;
    }
    
    // Calculate apply cycle: NEXT interval boundary (e.g., cycle 750 if we're at cycle 375)
    // This gives a full interval (375 cycles) for the broadcast to reach all clients
    // and ensures budget changes always align with measurement windows
    const Uint32 nextInterval = ((gameCycleCount / kBudgetCheckInterval) + 1) * kBudgetCheckInterval;
    const Uint32 applyCycle = nextInterval;
    
    // LOGGING: Outbound budget broadcast (before sending)
    SDL_Log("[PathBudget HOST] → OUTBOUND to ALL clients: budget %zu → %zu (apply cycle %d)",
            negotiatedBudget, newBudget, applyCycle);
    logPerformance("[HOST OUTBOUND] Cycle %d: Broadcasting budget %zu → %zu (apply cycle %d)",
            gameCycleCount, negotiatedBudget, newBudget, applyCycle);
    
    // Send via NetworkManager broadcast to all clients
    pNetworkManager->broadcastPathBudget(newBudget, applyCycle);
    
    // Also queue locally (host applies the same change)
    handleSetPathBudget(newBudget, applyCycle);
    
    SDL_Log("[PathBudget HOST] ✓ Broadcast sent to all clients and queued locally");
    logPerformance("[HOST OUTBOUND] Cycle %d: Broadcast sent successfully",
            gameCycleCount);
}

void Game::resyncClientBudget(Uint32 clientId) {
    // HOST ONLY: Emergency re-sync for out-of-sync client
    if(pNetworkManager == nullptr || !pNetworkManager->isServer()) {
        return;
    }
    
    SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
        "[PathBudget] Re-syncing client %d with current budget %zu",
        clientId, negotiatedBudget);
    
    // Send immediate sync packet (apply at next interval boundary)
    // Even for desyncs, we apply at the next interval to maintain determinism
    const Uint32 nextInterval = ((gameCycleCount / kBudgetCheckInterval) + 1) * kBudgetCheckInterval;
    const Uint32 applyCycle = nextInterval;
    
    // NOTE: For now, we broadcast to all clients (since ENet doesn't have per-peer send in our current API)
    // This is safe - extra sync messages won't hurt synchronized clients
    pNetworkManager->broadcastPathBudget(negotiatedBudget, applyCycle);
    
    SDL_Log("[PathBudget HOST] ✓ Re-sync broadcast sent to all clients (including client %d)", clientId);
    logPerformance("[DESYNC RECOVERY] Cycle %d: Sent re-sync broadcast to all clients (budget=%zu, apply cycle %d)",
            gameCycleCount, negotiatedBudget, applyCycle);
}

void Game::handleSetPathBudget(size_t newBudget, Uint32 applyCycle) {
    // ALL CLIENTS: Queue the budget change for deterministic application
    
    // LOGGING: Inbound budget order from host
    SDL_Log("[PathBudget CLIENT] ← INBOUND from host: budget %zu → %zu (apply cycle %d, current cycle %d, delta=%d cycles)",
            negotiatedBudget, newBudget, applyCycle, gameCycleCount, 
            (int)(applyCycle - gameCycleCount));
    logPerformance("[CLIENT INBOUND] Cycle %d: Received budget order %zu → %zu (apply cycle %d, carryOver=%zu)",
            gameCycleCount, negotiatedBudget, newBudget, applyCycle, carryOverTokens);
    
    // Store in pending commands queue
    PendingBudgetChange change;
    change.newBudget = newBudget;
    change.applyCycle = applyCycle;
    change.resetCarryOver = true;  // CRITICAL: Must clear carry-over tokens!
    pendingBudgetChanges.push_back(change);
    
    SDL_Log("[PathBudget CLIENT] ✓ Budget order queued (pending: %zu)",
            pendingBudgetChanges.size());
}

void Game::applyPendingBudgetChanges() {
    // Called every cycle to check for pending budget changes
    
    auto it = pendingBudgetChanges.begin();
    while(it != pendingBudgetChanges.end()) {
        if(gameCycleCount >= it->applyCycle) {
            // Apply budget change NOW
            size_t oldBudget = negotiatedBudget;
            negotiatedBudget = std::clamp(it->newBudget, kMinBudget, kMaxBudget);
            
            // CRITICAL FOR SYNC: Reset carry-over tokens on budget change
            // Without this, clients can drift due to accumulated token differences
            size_t oldCarryOver = carryOverTokens;
            if(it->resetCarryOver) {
                carryOverTokens = 0;
            }
            
            // LOGGING: Budget application
            SDL_Log("[PathBudget] ★ APPLIED budget change at cycle %d: %zu → %zu (carryOver %zu → 0)",
                    gameCycleCount, oldBudget, negotiatedBudget, oldCarryOver);
            logPerformance("[BUDGET APPLIED] Cycle %d: %zu → %zu tokens/cycle (carryOver %zu → 0, queue=%zu)",
                    gameCycleCount, oldBudget, negotiatedBudget, oldCarryOver, pathRequestQueue.size());
            
            // Log full performance report on budget change
            logFrameTiming();
            
            // Remove from pending queue
            it = pendingBudgetChanges.erase(it);
        } else {
            ++it;
        }
    }
}


std::vector<StructureBase*> Game::getVisibleStructures() const
{
    const int teamID = pLocalHouse->getTeamID();

    std::vector<StructureBase*> visibleStructures;
    for(StructureBase* pStructure : structureList) {
        // HD graphics reach beyond the structure's tiles (shadow, overhanging roof)
        Coord size = pStructure->getStructureSize() * TILESIZE;
        if(const HDSprite* pHDSprite = pStructure->getHDStructureSprite()) {
            const int hdSize = static_cast<int>(std::ceil(pHDSprite->getDrawnSize() * TILESIZE));
            size.x = std::max(size.x, hdSize);
            size.y = std::max(size.y, hdSize);
        }
        if(!screenborder->isInsideScreen(pStructure->getCenterPoint(), size)) {
            continue;
        }

        // the first explored tile decides about the fog, preferably one that is on the screen
        const Tile* pFirstTile = nullptr;
        bool bFirstTileOnScreen = false;
        for(int i = pStructure->getX(); (i < pStructure->getX() + pStructure->getStructureSizeX()) && !bFirstTileOnScreen; i++) {
            for(int j = pStructure->getY(); (j < pStructure->getY() + pStructure->getStructureSizeY()) && !bFirstTileOnScreen; j++) {
                if(!currentGameMap->tileExists(i, j)) {
                    continue;
                }
                const Tile* pTile = currentGameMap->getTile(i, j);
                if(!debug && !pTile->isExploredByTeam(teamID)) {
                    continue;
                }
                bFirstTileOnScreen = screenborder->isTileInsideScreen(Coord(i, j));
                if((pFirstTile == nullptr) || bFirstTileOnScreen) {
                    pFirstTile = pTile;
                }
            }
        }
        if(pFirstTile != nullptr) {
            pStructure->setFogged(pFirstTile->isFoggedByTeam(teamID));
            visibleStructures.push_back(pStructure);
        }
    }

    // Roofs reach up beyond the structure's tiles: of two structures above each other the upper one must be drawn first
    const auto drawnBefore = [](const StructureBase* a, const StructureBase* b) {
        return (a->getY() != b->getY()) ? (a->getY() < b->getY()) : (a->getX() < b->getX());
    };
    std::sort(visibleStructures.begin(), visibleStructures.end(), drawnBefore);
    return visibleStructures;
}

void Game::drawStructuresAndUnits(const std::vector<StructureBase*>& structures, std::vector<UnitBase*> units, const HDShadowScene* pShadowScene)
{
    constexpr float STRUCTURE_HEIGHT = 0.35f;       // in tiles
    constexpr float UNIT_HEIGHT = 0.12f;

    const auto row = [](const UnitBase* pUnit) { return static_cast<int>(std::floor(pUnit->getRealY().toFloat() / TILESIZE)); };
    std::stable_sort(units.begin(), units.end(), [&row](const UnitBase* a, const UnitBase* b) { return row(a) < row(b); });

    auto nextUnit = units.begin();
    const auto drawUnitsAbove = [&](int y) {
        HDSprite::setShadowScene(pShadowScene, UNIT_HEIGHT);
        for(; (nextUnit != units.end()) && (row(*nextUnit) < y); ++nextUnit) {
            (*nextUnit)->drawHDSelectionRing();
            HDSprite::setShadowsSeparate(!(*nextUnit)->isOnStructure());
            (*nextUnit)->blitToScreen();
        }
        HDSprite::setShadowsSeparate(true);
    };

    for(StructureBase* pStructure : structures) {
        drawUnitsAbove(pStructure->getY());
        HDSprite::setShadowScene(pShadowScene, STRUCTURE_HEIGHT);
        pStructure->blitToScreen();

        // wrecks that fell on the roof
        HDSprite::setShadowScene(pShadowScene, UNIT_HEIGHT);
        for(int y = pStructure->getY(); y < pStructure->getY() + pStructure->getStructureSizeY(); y++) {
            for(int x = pStructure->getX(); x < pStructure->getX() + pStructure->getStructureSizeX(); x++) {
                if(currentGameMap->tileExists(x, y)) {
                    currentGameMap->getTile(x, y)->blitDeadUnits(screenborder->world2screenX(x*TILESIZE), screenborder->world2screenY(y*TILESIZE));
                }
            }
        }
    }
    drawUnitsAbove(currentGameMap->getSizeY() + 1);
}

void Game::drawShadows(const std::vector<StructureBase*>& structures, const std::vector<UnitBase*>& units)
{
    shadowScene.clear();
    const bool bTogether = shadowPass.begin(renderer, screenTexture, particleSystem.getLightQuality());
    HDSprite::setShadowBlendMode(bTogether ? ShadowPass::blendMode() : SDL_BLENDMODE_BLEND);
    for(const StructureBase* pStructure : structures) {
        pStructure->castHDShadow(shadowScene);
    }
    for(const UnitBase* pUnit : units) {
        pUnit->castHDShadow();
    }
    HDSprite::setShadowBlendMode(SDL_BLENDMODE_BLEND);
    if(bTogether) {
        shadowPass.end();
    }
}

void Game::startTestEffects()
{
    if((gameCycleCount == lastTestEffectsCycle) || (gameCycleCount % MILLI2CYCLES((testEffects >= 2) ? 4200 : 2100) != 0)) {
        return;
    }
    lastTestEffectsCycle = gameCycleCount;

    if(testEffects == 3) {
        for(StructureBase* pStructure : structureList) {
            pStructure->setJustPlaced();
        }
        return;
    }

    if(testEffects == 2) {
        // muzzle flashes: the units of the player fire in 16 directions
        particleSystem.holdMuzzleFlashes(true);
        int direction = static_cast<int>((gameCycleCount / MILLI2CYCLES(4200)) % 2) * 8;
        for(UnitBase* pUnit : unitList) {
            if(pUnit->getOwner() == pLocalHouse) {
                const Coord target = pUnit->getCenterPoint() + Coord(lround(FixPoint::cos(direction * FixPt_PI / 8) * 4*TILESIZE),
                                                                     -lround(FixPoint::sin(direction * FixPt_PI / 8) * 4*TILESIZE));
                pUnit->doAttackPos(target.x / TILESIZE, target.y / TILESIZE, true);
                direction = (direction & 8) | ((direction + 1) & 7);
            }
        }
        // turrets fire at the units of the other houses around them, one after the other (everybody is in the same team here)
        for(StructureBase* pStructure : structureList) {
            TurretBase* pTurret = dynamic_cast<TurretBase*>(pStructure);
            if((pTurret == nullptr) || (pTurret->getOwner() != pLocalHouse)) {
                continue;
            }
            std::vector<UnitBase*> targets;
            for(UnitBase* pUnit : unitList) {
                if((pUnit->getOwner() != pLocalHouse) && (blockDistance(pTurret->getLocation(), pUnit->getLocation()) <= 5)) {
                    targets.push_back(pUnit);
                }
            }
            if(!targets.empty()) {
                const UnitBase* pTarget = targets[(gameCycleCount / MILLI2CYCLES(4200)) % targets.size()];
                const int wantedAngle = destinationDrawnAngle(pTurret->getLocation(), pTarget->getLocation());
                for(int i = 0; (i < 10000) && (pTurret->getTurretAngle() != wantedAngle); i++) {
                    pTurret->turnLeft();
                }
                pTurret->doAttackObject(pTarget);
                pTurret->attack();
            }
        }
        return;
    }

    const Coord origin = screenborder->getTopLeftTile() * TILESIZE + Coord(4*TILESIZE, 4*TILESIZE);
    for(int i = Explosion_Small; i <= Explosion_SpiceBloom; i++) {
        explosionList.push_back(new Explosion(i, origin + Coord((i % 4) * 5*TILESIZE, (i / 4) * 4*TILESIZE), HOUSE_ORDOS));
    }

    // the buildings of the player smoke as after a hit
    for(StructureBase* pStructure : structureList) {
        if(pStructure->getOwner() == pLocalHouse) {
            pStructure->addSmoke(pStructure->getCenterPoint(), gameCycleCount);
        }
    }

    for(const UnitBase* pUnit : unitList) {
        if(pUnit->getOwner() != pLocalHouse) {
            continue;
        }
        const int rockets[] = { Bullet_SmallRocket, Bullet_Rocket, Bullet_TurretRocket, Bullet_LargeRocket };
        for(int i = 0; i < 4; i++) {
            Coord start = origin + Coord(21*TILESIZE, (i*3 - 1)*TILESIZE);
            Coord end = start + Coord(8*TILESIZE, TILESIZE);
            bulletList.push_back(new Bullet(pUnit->getObjectID(), &start, &end, rockets[i], 0, false, nullptr));
        }
        break;
    }
}

namespace {
    constexpr Uint32 ZOOM_MS = 220;             ///< duration of the zoom animation
    constexpr float SCROLL_EASE_TIME = 0.06f;   ///< seconds until the camera has reached about 2/3 of its speed

    /// how many pixels on the screen one world pixel takes at a zoom level, see world2zoomedWorld()
    float getZoomScale(int zoomlevel) {
        return (zoomlevel == 0) ? 0.25f : ((zoomlevel == 1) ? 0.5f : 0.75f);
    }
}

Game::CameraView Game::getCameraView() const {
    const Coord center = screenborder->getCurrentCenter();
    const CameraView target = { static_cast<float>(center.x), static_cast<float>(center.y), 1.0f / getZoomScale(currentZoomlevel) };
    if(zoomStart == 0) {
        return target;
    }

    const float t = std::min(1.0f, static_cast<float>(SDL_GetTicks() - zoomStart) / ZOOM_MS);
    const float eased = t * t * (3.0f - 2.0f * t);
    // a linear change of position and size keeps the view inside the map when both ends are inside
    return { zoomFrom.x + (target.x - zoomFrom.x) * eased,
             zoomFrom.y + (target.y - zoomFrom.y) * eased,
             zoomFrom.worldPerPixel + (target.worldPerPixel - zoomFrom.worldPerPixel) * eased };
}

void Game::setZoomLevel(int zoomlevel, const Coord* pFixedScreenPos) {
    if(zoomlevel == currentZoomlevel) {
        return;
    }

    Coord center = screenborder->getCurrentCenter();
    if(pFixedScreenPos != nullptr) {
        // what is under the mouse stays under the mouse
        const SDL_Rect& board = screenborder->getGameBoardRect();
        const float change = 1.0f / getZoomScale(currentZoomlevel) - 1.0f / getZoomScale(zoomlevel);
        center.x += static_cast<int>(std::lround((pFixedScreenPos->x - (board.x + board.w / 2)) * change));
        center.y += static_cast<int>(std::lround((pFixedScreenPos->y - (board.y + board.h / 2)) * change));
    }

    if(settings.video.hdGraphics) {
        const bool running = (zoomStart != 0);
        zoomFrom = getCameraView();
        zoomDrawLevel = std::min({zoomlevel, currentZoomlevel, running ? zoomDrawLevel : currentZoomlevel});
        zoomStart = std::max<Uint32>(SDL_GetTicks(), 1);
    }

    currentZoomlevel = zoomlevel;
    screenborder->adjustScreenBorderToMapsize(currentGameMap->getSizeX(), currentGameMap->getSizeY());
    screenborder->setNewScreenCenter(center);
}

void Game::zoomWithMouseWheel(bool in) {
    const SDL_Rect& board = screenborder->getGameBoardRect();
    const SDL_Point mouse = { drawnMouseX, drawnMouseY };
    if(!settings.video.hdGraphics || (pInGameMenu != nullptr) || (pInGameMentat != nullptr) || !SDL_PointInRect(&mouse, &board)) {
        return;
    }

    // touchpads send many small steps: one level at a time
    if((zoomStart != 0) && (SDL_GetTicks() - zoomStart < ZOOM_MS / 2)) {
        return;
    }

    const Coord mousePos(mouse.x, mouse.y);
    setZoomLevel(std::clamp(currentZoomlevel + (in ? 1 : -1), 0, 2), &mousePos);
}

void Game::updateCamera() {
    const Uint64 now = SDL_GetPerformanceCounter();
    const float seconds = (lastCameraUpdate == 0) ? 0.0f : std::min(0.1f, static_cast<float>(getElapsedMs(lastCameraUpdate, now) / 1000.0));
    lastCameraUpdate = now;

    if((zoomStart != 0) && (!settings.video.hdGraphics || (SDL_GetTicks() - zoomStart >= ZOOM_MS))) {
        zoomStart = 0;
    }

    if(!settings.video.hdGraphics) {
        cameraSpeedX = cameraSpeedY = 0.0f;
        return;
    }

    // as fast as the classic scrolling at normal game speed, but independent of game speed and frame rate
    const float fullSpeed = settings.general.scrollSpeed * (1000.0f / GAMESPEED_DEFAULT);
    const float approach = 1.0f - std::exp(-seconds / SCROLL_EASE_TIME);
    const auto ease = [&](float& speed, bool back, bool forth) {
        const float wanted = fullSpeed * ((forth ? 1.0f : 0.0f) - (back ? 1.0f : 0.0f));
        speed += (wanted - speed) * approach;
        if((wanted == 0.0f) && (std::abs(speed) < fullSpeed * 0.02f)) {
            speed = 0.0f;
        }
    };
    ease(cameraSpeedX, scrollLeftMode, scrollRightMode);
    ease(cameraSpeedY, scrollUpMode, scrollDownMode);
    screenborder->scrollBy(cameraSpeedX * seconds, cameraSpeedY * seconds);
}

void Game::drawWorldZooming() {
    const CameraView view = getCameraView();

    // Sprites only exist for the three zoom levels: draw the world at the level that shows more and enlarge the part in view
    const ScreenBorder finalBorder = *screenborder;
    const int finalZoomlevel = currentZoomlevel;
    currentZoomlevel = zoomDrawLevel;
    screenborder->adjustScreenBorderToMapsize(currentGameMap->getSizeX(), currentGameMap->getSizeY());
    screenborder->setNewScreenCenter(Coord(static_cast<int>(std::lround(view.x)), static_cast<int>(std::lround(view.y))));
    drawWorld();

    const SDL_Rect board = screenborder->getGameBoardRect();
    const Coord drawnCenter = screenborder->getCurrentCenter();
    const float drawScale = getZoomScale(zoomDrawLevel);
    const float part = std::min(1.0f, view.worldPerPixel * drawScale);
    *screenborder = finalBorder;
    currentZoomlevel = finalZoomlevel;

    copyScreen(zoomTexture);
    if(zoomTexture == nullptr) {
        return;
    }

    const float pixels = screenTextureScale;    // pixels of the texture per unit on the screen
    const float centerX = board.x + board.w * 0.5f + (view.x - drawnCenter.x) * drawScale;
    const float centerY = board.y + board.h * 0.5f + (view.y - drawnCenter.y) * drawScale;
    const SDL_FRect source = { (centerX - board.w * part * 0.5f) * pixels, (centerY - board.h * part * 0.5f) * pixels,
                               board.w * part * pixels, board.h * part * pixels };
    const SDL_FRect dest = { static_cast<float>(board.x), static_cast<float>(board.y), static_cast<float>(board.w), static_cast<float>(board.h) };
    SDL_SetTextureScaleMode(zoomTexture, SDL_SCALEMODE_LINEAR);
    SDL_SetTextureBlendMode(zoomTexture, SDL_BLENDMODE_NONE);
    SDL_RenderTexture(renderer, zoomTexture, &source, &dest);
}

float Game::getEffectStrength() const {
    return std::clamp(settings.video.effectStrength, 0, 150) / 100.0f;
}

void Game::applyLightMood() {
    PostPass::Mood mood = PostPass::moodFromName(settings.video.lightMood);
    if(mood == PostPass::Mood::Auto) {
        const bool campaign = (gameInitSettings.getGameType() == GameType::Campaign);
        const std::string key = campaign ? "campaign " + std::to_string(static_cast<int>(gameInitSettings.getHouseID())) + " " + std::to_string(gameInitSettings.getMission())
                                         : gameInitSettings.getFilename();
        mood = PostPass::moodForMap(key);
    }
    const PostPass::Look moodLook = PostPass::lookFor(mood);
    for(int i = 0; i < 3; i++) {
        postPass.look.tint[i] = moodLook.tint[i];
    }
    postPass.look.saturation = moodLook.saturation;
    postPass.look.contrast = moodLook.contrast;
    postPass.look.vignette = moodLook.vignette;
    // the effects of the map get stronger or weaker together; the colors stay
    const float strength = getEffectStrength();
    postPass.look.veil = moodLook.veil * strength;
    postPass.look.heat = moodLook.heat * strength;
    postPass.look.glitter = moodLook.glitter * strength;
    postPass.look.storm = std::min(1.0f, moodLook.storm * strength);
    postPass.look.fireHeat = moodLook.fireHeat * strength;
    postPass.look.emberGlow = moodLook.emberGlow * strength;
    postPass.look.bloomGlow = moodLook.bloomGlow * strength;
    postPass.look.wormSand = moodLook.wormSand * strength;
    postPass.look.sonic = moodLook.sonic * strength;
    SDL_Log("Light mood: %d, effect strength %d %%", static_cast<int>(mood), settings.video.effectStrength);
}

float Game::getSandStorm() const {
    if(!settings.video.sandStorms) {
        return 0.0f;
    }
    if(testStorm) {
        return 1.0f;
    }
    // only a picture: it depends on nothing but the game cycle and the map, so it is the same after loading a game
    constexpr Uint32 PERIOD = MILLI2CYCLES(7 * 60 * 1000);
    constexpr Uint32 LENGTH = MILLI2CYCLES(55 * 1000);
    constexpr Uint32 RAMP = MILLI2CYCLES(12 * 1000);
    const Uint32 period = gameCycleCount / PERIOD;
    if(period == 0) {
        return 0.0f;        // the start of a game stays clear
    }
    Uint32 hash = period * 2654435761u ^ static_cast<Uint32>(currentGameMap->getSizeX() * 131 + currentGameMap->getSizeY()) * 2246822519u;
    hash = (hash ^ (hash >> 15)) * 2246822519u;
    hash ^= hash >> 13;
    if(hash % 100 >= 60) {
        return 0.0f;        // not every period has a storm
    }
    const Uint32 start = (PERIOD - LENGTH) / 8 * ((hash >> 8) % 8);
    const Uint32 time = gameCycleCount % PERIOD;
    if((time < start) || (time >= start + LENGTH)) {
        return 0.0f;
    }
    const float rise = std::min(1.0f, static_cast<float>(time - start) / RAMP);
    const float fall = std::min(1.0f, static_cast<float>(start + LENGTH - time) / RAMP);
    const float t = std::min(rise, fall);
    return t * t * (3.0f - 2.0f * t);
}

std::vector<PostPass::Wave> Game::getDustDevils(float strength) const {
    std::vector<PostPass::Wave> devils;
    if(testDevil) {
        const Coord center = screenborder->getCurrentCenter();
        devils.push_back({ static_cast<float>(center.x) / TILESIZE, static_cast<float>(center.y) / TILESIZE, 1.2f, 1.0f });
        return devils;
    }
    if((strength <= 0.0f) || !settings.video.sandStorms) {
        return devils;
    }
    // only a picture, like the storm: it depends on nothing but the game cycle and the map
    constexpr float CYCLES_PER_SECOND = 1000.0f / GAMESPEED_DEFAULT;
    const int mapWidth = currentGameMap->getSizeX();
    const int mapHeight = currentGameMap->getSizeY();
    const int slots = std::clamp(mapWidth * mapHeight / 1024, 1, PostPass::MAX_DEVILS);
    for(int slot = 0; slot < slots; slot++) {
        const Uint32 period = MILLI2CYCLES((50 + 17 * slot) * 1000);       // a devil lives up to 24 s, then the slot rests
        const Uint32 shifted = gameCycleCount + static_cast<Uint32>(slot) * MILLI2CYCLES(13000);
        const Uint32 round = shifted / period;
        const float age = static_cast<float>(shifted % period) / CYCLES_PER_SECOND;     // seconds
        Uint32 hash = round * 2654435761u ^ static_cast<Uint32>(slot * 97 + mapWidth * 131 + mapHeight) * 2246822519u;
        hash = (hash ^ (hash >> 15)) * 2246822519u;
        hash ^= hash >> 13;
        const auto part = [hash](int shift) { return static_cast<float>((hash >> shift) & 0xFF) / 255.0f; };
        const float life = 14.0f + 10.0f * part(0);
        if((hash % 100 >= 70) || (age >= life)) {
            continue;
        }
        // it drifts with the wind and wobbles
        const float x = 2.0f + part(8) * (mapWidth - 4) + age * 0.32f + 0.6f * std::sin(age * 0.9f + 6.0f * part(16));
        const float y = 2.0f + part(24) * (mapHeight - 4) + age * 0.12f + 0.6f * std::cos(age * 0.7f + 6.0f * part(4));
        // only over open sand, and never in the fog: it fades out smoothly near rock, structures and fog
        const auto open = [&](int tileX, int tileY) {
            if(!currentGameMap->tileExists(tileX, tileY)) {
                return 0.0f;
            }
            const Tile* pTile = currentGameMap->getTile(tileX, tileY);
            return (pTile->isRock() || pTile->hasAStructure() || Tile::isWorldPosHiddenInHD((tileX + 0.5f) * TILESIZE, (tileY + 0.5f) * TILESIZE))
                   ? 0.0f : 1.0f;
        };
        const float gridX = x - 0.5f;
        const float gridY = y - 0.5f;
        const int left = static_cast<int>(std::floor(gridX));
        const int top = static_cast<int>(std::floor(gridY));
        const float fx = gridX - left;
        const float fy = gridY - top;
        const float openness = (open(left, top) * (1.0f - fx) + open(left + 1, top) * fx) * (1.0f - fy)
                             + (open(left, top + 1) * (1.0f - fx) + open(left + 1, top + 1) * fx) * fy;
        const float fade = std::min({ 1.0f, age / 3.0f, (life - age) / 3.0f, openness });
        if(fade <= 0.0f) {
            continue;
        }
        devils.push_back({ x, y, 0.9f + 0.5f * part(12), strength * fade * fade * (3.0f - 2.0f * fade) });
    }
    return devils;
}

void Game::updatePostGround() {
    const int width = currentGameMap->getSizeX();
    const int height = currentGameMap->getSizeY();
    std::vector<SDL_Color> ground;
    ground.reserve(static_cast<size_t>(width) * height);
    for(int y = 0; y < height; y++) {
        for(int x = 0; x < width; x++) {
            const Tile* pTile = currentGameMap->getTile(x, y);
            // no hot air in the fog: where it is missing there would be an enemy structure
            const bool hidden = Tile::isWorldPosHiddenInHD((x + 0.5f) * TILESIZE, (y + 0.5f) * TILESIZE);
            const bool hot = pTile->isRock() && !hidden && !pTile->hasAStructure();
            const int drawnType = pTile->getDrawnType();
            const Uint8 spice = hidden ? 0 : (drawnType == Terrain_ThickSpice) ? 255 : (drawnType == Terrain_Spice) ? 150 : 0;
            const Uint8 bloom = (hidden || ((drawnType != Terrain_SpiceBloom) && (drawnType != Terrain_SpecialBloom))) ? 0 : 255;
            // no flying sand under the fog either: the fog would show whether sand or rock lies below
            const Uint8 flying = hidden ? 0 : pTile->isRock() ? 110 : 255;
            ground.push_back({ static_cast<Uint8>(hot ? 255 : 0), flying, spice,
                               static_cast<Uint8>(255 - bloom) });
        }
    }
    postPass.setGround(width, height, ground);
}

void Game::drawWorld()
{
    // a big explosion moves the picture only while it is drawn: the mouse keeps pointing at the same place
    const Coord oldShakingOffset = screenborder->getShakingOffset();
    screenborder->setShakingOffset(oldShakingOffset + particleSystem.getShake(gameCycleCount));

    Coord TopLeftTile = screenborder->getTopLeftTile();
    Coord BottomRightTile = screenborder->getBottomRightTile();

    // Add margin to avoid pop-in during scrolling
    TopLeftTile.x = std::max(0, TopLeftTile.x - 2);
    TopLeftTile.y = std::max(0, TopLeftTile.y - 2);
    BottomRightTile.x = std::min(currentGameMap->getSizeX()-1, BottomRightTile.x + 2);
    BottomRightTile.y = std::min(currentGameMap->getSizeY()-1, BottomRightTile.y + 2);

    const auto x1 = TopLeftTile.x;
    const auto y1 = TopLeftTile.y;
    const auto x2 = BottomRightTile.x + 1;
    const auto y2 = BottomRightTile.y + 1;

    /* draw ground */
    const HDTerrain* pHDTerrain = pGFXManager->getHDTerrain();
    const bool bHDTerrainDrawn = (pHDTerrain != nullptr) && pHDTerrain->drawArea(renderer, SDL_Rect{ x1, y1, x2 - x1, y2 - y1 },
        // fogged tiles: as the player saw them last
        [](int x, int y) { return currentGameMap->tileExists(x, y) ? currentGameMap->getTile(x, y)->getDrawnType() : -1; },
        [](int x, int y) { return currentGameMap->getTile(x, y)->isTerrainVisible(); },
        screenborder->world2screenX(x1*TILESIZE), screenborder->world2screenY(y1*TILESIZE), world2zoomedWorld(TILESIZE));
    currentGameMap->for_each(x1, y1, x2, y2,
        [bHDTerrainDrawn](Tile& t) {
            t.blitGround(screenborder->world2screenX(t.getLocation().x*TILESIZE),
                screenborder->world2screenY(t.getLocation().y*TILESIZE), bHDTerrainDrawn);
        });

    /* draw tracks and craters */
    currentGameMap->for_each(x1, y1, x2, y2,
        [](Tile& t) {
            t.blitGroundMarks(screenborder->world2screenX(t.getLocation().x*TILESIZE),
                screenborder->world2screenY(t.getLocation().y*TILESIZE));
        });

    /* draw the shadows on the ground (HD graphics only) */
    const std::vector<StructureBase*> visibleStructures = getVisibleStructures();
    std::vector<UnitBase*> visibleUnits;
    if(settings.video.hdGraphics) {
        currentGameMap->for_each(x1, y1, x2, y2, [&visibleUnits](Tile& t) { t.getVisibleGroundUnits(visibleUnits); });
        drawShadows(visibleStructures, visibleUnits);
        HDSprite::setShadowsSeparate(true);
    }

    // after the ground: the light treats everything below the structures and units as flat
    particleSystem.beginFrame();

    // HD roofs and units reach beyond their tiles, there the one that stands further down covers the other
    const bool bSortedByRow = settings.video.hdGraphics && settings.video.hdUnits;

    /* draw structures */
    if(!bSortedByRow) {
        for(StructureBase* pStructure : visibleStructures) {
            pStructure->blitToScreen();
        }
    }

    /* draw underground units */
    currentGameMap->for_each(x1, y1, x2, y2,
        [](Tile& t) {
            t.blitUndergroundUnits(screenborder->world2screenX(t.getLocation().x*TILESIZE),
                screenborder->world2screenY(t.getLocation().y*TILESIZE));
        });

    /* draw dead objects */
    currentGameMap->for_each(x1, y1, x2, y2,
        [bSortedByRow](Tile& t) {
            if(bSortedByRow && t.hasAStructure()) {
                return;     // together with the structure
            }
            t.blitDeadUnits(screenborder->world2screenX(t.getLocation().x*TILESIZE),
                screenborder->world2screenY(t.getLocation().y*TILESIZE));
        });

    if(bSortedByRow) {
        drawStructuresAndUnits(visibleStructures, visibleUnits, shadowScene.empty() ? nullptr : &shadowScene);
    } else {
        /* draw infantry */
        currentGameMap->for_each(x1, y1, x2, y2,
            [](Tile& t) {
                t.blitInfantry(screenborder->world2screenX(t.getLocation().x*TILESIZE),
                    screenborder->world2screenY(t.getLocation().y*TILESIZE));
            });

        /* draw non-infantry ground units */
        currentGameMap->for_each(x1, y1, x2, y2,
            [](Tile& t) {
                t.blitNonInfantryGroundUnits(screenborder->world2screenX(t.getLocation().x*TILESIZE),
                    screenborder->world2screenY(t.getLocation().y*TILESIZE));
            });
    }

    HDSprite::setShadowScene(nullptr);
    HDSprite::setShadowsSeparate(false);

    /* draw bullets */
    for(const Bullet* pBullet : bulletList) {
        if(!Tile::isWorldPosHiddenInHD(pBullet->getRealX().toFloat(), pBullet->getRealY().toFloat())) {
            pBullet->blitToScreen();
        }
    }


    /* draw explosions */
    for(const Explosion* pExplosion : explosionList) {
        const Coord& pos = pExplosion->getPosition();
        if(!Tile::isWorldPosHiddenInHD(static_cast<float>(pos.x), static_cast<float>(pos.y))) {
            pExplosion->blitToScreen();
        }
    }

    if(testEffects != 0) {
        startTestEffects();
    }
    particleSystem.draw(gameCycleCount);

    /* draw air units */
    currentGameMap->for_each(x1, y1, x2, y2,
        [&](Tile& t) {
            t.blitAirUnits(screenborder->world2screenX(t.getLocation().x*TILESIZE),
                screenborder->world2screenY(t.getLocation().y*TILESIZE));
        });

    // the world is complete, what follows is fog and user interface
    if((particleSystem.getLightQuality() == LightQuality::High) && (SDL_GetRenderTarget(renderer) == screenTexture)) {
        constexpr Uint32 GROUND_INTERVAL = 16;      // game cycles
        if(postGroundCycle == INVALID_GAMECYCLE) {
            applyLightMood();
        }
        if((postGroundCycle == INVALID_GAMECYCLE) || (gameCycleCount - postGroundCycle >= GROUND_INTERVAL)) {
            postGroundCycle = gameCycleCount;
            updatePostGround();
        }
        const SDL_Rect board = scaleToScreenTexture(screenborder->getGameBoardRect());
        PostPass::MapView map;
        map.tilePixels = world2zoomedWorld(TILESIZE) * screenTextureScale;
        map.left = -screenborder->world2screenX(0) * screenTextureScale / map.tilePixels;
        map.top = -screenborder->world2screenY(0) * screenTextureScale / map.tilePixels;
        map.seconds = gameCycleCount / 62.0;        // stands still while the game is paused
        std::vector<PostPass::Wave> waves;
        for(const ParticleSystem::ShockWave& wave : particleSystem.getShockWaves(gameCycleCount)) {
            waves.push_back({ wave.x, wave.y, wave.radius, wave.strength * std::min(1.0f, getEffectStrength()) });
        }
        postPass.setWaves(waves);
        std::vector<PostPass::Wave> heatSpots;
        for(const ParticleSystem::HeatSpot& spot : particleSystem.getHeatSpots()) {
            heatSpots.push_back({ spot.x, spot.y, spot.radius, spot.strength });
        }
        postPass.setHeatSpots(heatSpots);
        std::vector<PostPass::Wave> embers;
        for(const ParticleSystem::HeatSpot& ember : particleSystem.getEmbers(gameCycleCount)) {
            embers.push_back({ ember.x, ember.y, ember.radius, ember.strength });
        }
        postPass.setEmbers(embers);
        std::vector<PostPass::Wave> wormTrack;
        for(const ParticleSystem::HeatSpot& point : particleSystem.getWormTrack(gameCycleCount)) {
            wormTrack.push_back({ point.x, point.y, point.radius, point.strength });
        }
        postPass.setWormTrack(wormTrack);
        std::vector<PostPass::Wave> sonicWaves;
        for(const ParticleSystem::HeatSpot& wave : particleSystem.getSonicWaves(gameCycleCount)) {
            sonicWaves.push_back({ wave.x, wave.y, wave.radius, wave.strength });       // radius, strength = direction
        }
        postPass.setSonicWaves(sonicWaves);
        const float storm = getSandStorm();
        postPass.setStorm(storm);
        postPass.setDustDevils(getDustDevils(std::min(1.0f, getEffectStrength()) * (1.0f - storm)));
        postPass.render(renderer, screenTexture, SDL_FRect{ static_cast<float>(board.x), static_cast<float>(board.y),
                                                            static_cast<float>(board.w), static_cast<float>(board.h) }, map);
    }

    // draw the gathering point line if a structure is selected
    if(selectedList.size() == 1) {
        StructureBase *pStructure = dynamic_cast<StructureBase*>(getObjectManager().getObject(*selectedList.begin()));
        if(pStructure != nullptr) {
            pStructure->drawGatheringPointLine();
        }
    }
    drawQueuedOrders();

    /* draw selection rectangles */
    currentGameMap->for_each(x1, y1, x2, y2,
        [](Tile& t) {
            if (debug || t.isExploredByTeam(pLocalHouse->getTeamID())) {
                t.blitSelectionRects(screenborder->world2screenX(t.getLocation().x*TILESIZE),
                    screenborder->world2screenY(t.getLocation().y*TILESIZE));
            }
        });


//////////////////////////////draw unexplored/shade

    if((debug == false) && settings.video.hdGraphics) {
        // HD look: soft gradients instead of the classic edge tiles
        softFog.draw(screenborder->getTopLeftTile().x - 1, screenborder->getTopLeftTile().y - 1,
                     screenborder->getBottomRightTile().x + 1, screenborder->getBottomRightTile().y + 1,
                     pLocalHouse->getTeamID(), gameInitSettings.getGameOptions().fogOfWar);
    } else if(debug == false) {
        SDL_Texture* hiddenTexZoomed = pGFXManager->getZoomedObjPic(ObjPic_Terrain_Hidden, currentZoomlevel);
        SDL_Texture* hiddenFogTexZoomed = pGFXManager->getZoomedObjPic(ObjPic_Terrain_HiddenFog, currentZoomlevel);
        int zoomedTileSize = world2zoomedWorld(TILESIZE);
        for(int x = screenborder->getTopLeftTile().x - 1; x <= screenborder->getBottomRightTile().x + 1; x++) {
            for (int y = screenborder->getTopLeftTile().y - 1; y <= screenborder->getBottomRightTile().y + 1; y++) {

                if((x >= 0) && (x < currentGameMap->getSizeX()) && (y >= 0) && (y < currentGameMap->getSizeY())) {
                    Tile* pTile = currentGameMap->getTile(x, y);

                    if(pTile->isExploredByTeam(pLocalHouse->getTeamID())) {
                        int hideTile = pTile->getHideTile(pLocalHouse->getTeamID());

                        if(hideTile != 0) {
                            SDL_Rect source = { hideTile*zoomedTileSize, 0, zoomedTileSize, zoomedTileSize };
                            SDL_Rect drawLocation = {   screenborder->world2screenX(x*TILESIZE), screenborder->world2screenY(y*TILESIZE),
                                                        zoomedTileSize, zoomedTileSize };
                            sdl3::renderTexture(renderer, hiddenTexZoomed, &source, &drawLocation);
                        }

                        if(gameInitSettings.getGameOptions().fogOfWar == true) {
                            int fogTile = pTile->getFogTile(pLocalHouse->getTeamID());

                            if(pTile->isFoggedByTeam(pLocalHouse->getTeamID()) == true) {
                                fogTile = Terrain_HiddenFull;
                            }

                            if(fogTile != 0) {
                                SDL_Rect source = { fogTile*zoomedTileSize, 0,
                                                    zoomedTileSize, zoomedTileSize };
                                SDL_Rect drawLocation = {   screenborder->world2screenX(x*TILESIZE), screenborder->world2screenY(y*TILESIZE),
                                                            zoomedTileSize, zoomedTileSize };

                                sdl3::renderTexture(renderer, hiddenFogTexZoomed, &source, &drawLocation);
                            }
                        }
                    } else {
                        if(!debug) {
                            SDL_Rect source = { zoomedTileSize*15, 0, zoomedTileSize, zoomedTileSize };
                            SDL_Rect drawLocation = {   screenborder->world2screenX(x*TILESIZE), screenborder->world2screenY(y*TILESIZE),
                                                        zoomedTileSize, zoomedTileSize };
                            sdl3::renderTexture(renderer, hiddenTexZoomed, &source, &drawLocation);
                        }
                    }
                } else {
                    // we are outside the map => draw complete hidden
                    SDL_Rect source = { zoomedTileSize*15, 0, zoomedTileSize, zoomedTileSize };
                    SDL_Rect drawLocation = {   screenborder->world2screenX(x*TILESIZE), screenborder->world2screenY(y*TILESIZE),
                                                zoomedTileSize, zoomedTileSize };
                    sdl3::renderTexture(renderer, hiddenTexZoomed, &source, &drawLocation);
                }
            }
        }
    }

    screenborder->setShakingOffset(oldShakingOffset);
}

void Game::drawScreen()
{
    const bool zooming = (zoomStart != 0);

    // HD look: the object under the mouse gets a faint highlight (ring or brackets) and its health bar
    HDUI::hoveredObjectID = 0;
    if(!zooming && HDUI::get() != nullptr && currentCursorMode != CursorMode_Placing && screenborder->isScreenCoordInsideMap(drawnMouseX, drawnMouseY)) {
        const int mapX = screenborder->screen2MapX(drawnMouseX);
        const int mapY = screenborder->screen2MapY(drawnMouseY);
        if(currentGameMap->tileExists(mapX, mapY)) {
            const Tile* pTile = currentGameMap->getTile(mapX, mapY);
            if(!pTile->isFoggedByTeam(pLocalHouse->getTeamID())) {
                if(const ObjectBase* pObject = pTile->getObjectAt(screenborder->screen2worldX(drawnMouseX), screenborder->screen2worldY(drawnMouseY))) {
                    if(pObject->isVisible(pLocalHouse->getTeamID())) {
                        HDUI::hoveredObjectID = pObject->getObjectID();
                    }
                }
            }
        }
    }
    if(zooming) {
        drawWorldZooming();
    } else {
        drawWorld();
    }

///////////draw placement position

    if(!zooming && (currentCursorMode == CursorMode_Placing)) {
        //if user has selected to place a structure

        if(screenborder->isScreenCoordInsideMap(drawnMouseX, drawnMouseY)) {
            //if mouse is not over game bar

            int xPos = screenborder->screen2MapX(drawnMouseX);
            int yPos = screenborder->screen2MapY(drawnMouseY);

            if(selectedList.size() == 1) {
                auto pBuilder = dynamic_cast<BuilderBase*>(objectManager.getObject(*selectedList.begin()));
                if(pBuilder) {
                    int placeItem = pBuilder->getCurrentProducedItem();
                    Coord structuresize = getStructureSize(placeItem);

                    bool withinRange = false;
                    for (int i = xPos; i < (xPos + structuresize.x); i++) {
                        for (int j = yPos; j < (yPos + structuresize.y); j++) {
                            if (currentGameMap->isWithinBuildRange(i, j, pBuilder->getOwner())) {
                                withinRange = true;         //find out if the structure is close enough to other buildings
                            }
                        }
                    }

                    SDL_Texture* validPlace = nullptr;
                    SDL_Texture* invalidPlace = nullptr;

                    switch(currentZoomlevel) {
                        case 0: {
                            validPlace = pGFXManager->getUIGraphic(UI_ValidPlace_Zoomlevel0);
                            invalidPlace = pGFXManager->getUIGraphic(UI_InvalidPlace_Zoomlevel0);
                        } break;

                        case 1: {
                            validPlace = pGFXManager->getUIGraphic(UI_ValidPlace_Zoomlevel1);
                            invalidPlace = pGFXManager->getUIGraphic(UI_InvalidPlace_Zoomlevel1);
                        } break;

                        case 2:
                        default: {
                            validPlace = pGFXManager->getUIGraphic(UI_ValidPlace_Zoomlevel2);
                            invalidPlace = pGFXManager->getUIGraphic(UI_InvalidPlace_Zoomlevel2);
                        } break;

                    }

                    for(int i = xPos; i < (xPos + structuresize.x); i++) {
                        for(int j = yPos; j < (yPos + structuresize.y); j++) {
                            SDL_Texture* image;

                            if(!withinRange || !currentGameMap->tileExists(i,j) || !currentGameMap->getTile(i,j)->isRock()
                                || currentGameMap->getTile(i,j)->isMountain() || currentGameMap->getTile(i,j)->hasAGroundObject()
                                || (((placeItem == Structure_Slab1) || (placeItem == Structure_Slab4)) && currentGameMap->getTile(i,j)->isConcrete())) {
                                image = invalidPlace;
                            } else {
                                image = validPlace;
                            }

                            SDL_Rect drawLocation = calcDrawingRect(image, screenborder->world2screenX(i*TILESIZE), screenborder->world2screenY(j*TILESIZE));
                            sdl3::renderTexture(renderer, image, nullptr, &drawLocation);
                        }
                    }
                }
            }
        }
    }

///////////draw game selection rectangle
    if(selectionMode && !zooming) {

        int finalMouseX = drawnMouseX;
        int finalMouseY = drawnMouseY;
        if(finalMouseX >= sideBarPos.x) {
            //this keeps the box on the map, and not over game bar
            finalMouseX = sideBarPos.x-1;
        }

        if(finalMouseY < topBarPos.y+topBarPos.h) {
            finalMouseY = topBarPos.x+topBarPos.h;
        }

        // draw the mouse selection rectangle
        renderDrawRect( renderer,
                        screenborder->world2screenX(selectionRect.x),
                        screenborder->world2screenY(selectionRect.y),
                        finalMouseX,
                        finalMouseY,
                        COLOR_WHITE);
    }



///////////draw action indicator

    if(!zooming && (indicatorFrame != NONE_ID) && (screenborder->isInsideScreen(indicatorPosition, Coord(TILESIZE,TILESIZE)) == true)) {
        SDL_Texture* pUIIndicator = pGFXManager->getUIGraphic(UI_Indicator);
        SDL_Rect source = calcSpriteSourceRect(pUIIndicator, indicatorFrame, 3);
        SDL_Rect drawLocation = calcSpriteDrawingRect(  pUIIndicator,
                                                        screenborder->world2screenX(indicatorPosition.x),
                                                        screenborder->world2screenY(indicatorPosition.y),
                                                        3, 1,
                                                        HAlign::Center, VAlign::Center);
        sdl3::renderTexture(renderer, pUIIndicator, &source, &drawLocation);
    }


///////////draw game bar
    pInterface->draw(Point(0,0));
    pInterface->drawOverlay(Point(0,0));

    // HD hotkey overview (F9) over the map
    if(bShowHotkeys && HDUI::get() != nullptr) {
        HDHotkeyHelp::draw(SDL_FRect{ 0.0f, static_cast<float>(topBarPos.h), static_cast<float>(sideBarPos.x), HDUI::getLogicalScreenSize().y - static_cast<float>(topBarPos.h) });
    }

    // draw chat message currently typed
    if(chatMode) {
        sdl2::texture_ptr pChatTexture = pFontManager->createTextureWithText("Chat: " + typingChatMessage + (((SDL_GetTicks() / 150) % 2 == 0) ? "_" : ""), COLOR_WHITE, 14);
        SDL_Rect drawLocation = calcDrawingRect(pChatTexture.get(), 20, getRendererHeight() - 40);
        sdl3::renderTexture(renderer, pChatTexture.get(), nullptr, &drawLocation);
    }

    if(bShowFPS) {
        std::string strFPS = fmt::sprintf("fps: %.1f ", 1000.0f/averageFrameTime);

        sdl2::texture_ptr pFPSTexture = pFontManager->createTextureWithText(strFPS, COLOR_WHITE, 14);
        SDL_Rect drawLocation = calcDrawingRect(pFPSTexture.get(),sideBarPos.x - strFPS.length()*8, 60);
        sdl3::renderTexture(renderer, pFPSTexture.get(), nullptr, &drawLocation);
    }

    if(bShowTime) {
        int seconds = getGameTime() / 1000;
        std::string strTime = fmt::sprintf(" %.2d:%.2d:%.2d", seconds / 3600, (seconds % 3600)/60, (seconds % 60) );

        sdl2::texture_ptr pTimeTexture = pFontManager->createTextureWithText(strTime, COLOR_WHITE, 14);
        SDL_Rect drawLocation = calcAlignedDrawingRect(pTimeTexture.get(), HAlign::Left, VAlign::Bottom);
        drawLocation.y++;
        sdl3::renderTexture(renderer, pTimeTexture.get(), nullptr, &drawLocation);
    }

    if(finished) {
        std::string message;

        if(won) {
            message = _("You Have Completed Your Mission.");
        } else {
            message = _("You Have Failed Your Mission.");
        }

        sdl2::texture_ptr pFinishMessageTexture = pFontManager->createTextureWithText(message.c_str(), COLOR_WHITE, 28);
        SDL_Rect drawLocation = calcDrawingRect(pFinishMessageTexture.get(), sideBarPos.x/2, topBarPos.h + (getRendererHeight()-topBarPos.h)/2, HAlign::Center, VAlign::Center);
        sdl3::renderTexture(renderer, pFinishMessageTexture.get(), nullptr, &drawLocation);
    }

    if(pWaitingForOtherPlayers != nullptr) {
        pWaitingForOtherPlayers->draw();
    }

    if(pInGameMenu != nullptr) {
        pInGameMenu->draw();
    } else if(pInGameMentat != nullptr) {
        pInGameMentat->draw();
    }

    // Update cursor
    updateCursor();
}


void Game::doInput()
{
    SDL_Event event;
    while(SDL_PollEvent(&event)) {
        // SDL3 reports the mouse in window coordinates, the game works in logical coordinates
        SDL_ConvertEventToRenderCoordinates(renderer, &event);
        // check for a key press

        // first of all update mouse
        if(event.type == SDL_EVENT_MOUSE_MOTION) {
            SDL_MouseMotionEvent* mouse = &event.motion;
            drawnMouseX = std::max(0, std::min(static_cast<int>(mouse->x), settings.video.width-1));
            drawnMouseY = std::max(0, std::min(static_cast<int>(mouse->y), settings.video.height-1));
        }

        if(pInGameMenu != nullptr) {
            pInGameMenu->handleInput(event);

            if(bMenu == false) {
                pInGameMenu.reset();
            }

        } else if(pInGameMentat != nullptr) {
            pInGameMentat->doInput(event);

            if(bMenu == false) {
                pInGameMentat.reset();
            }

        } else if(pWaitingForOtherPlayers != nullptr) {
            pWaitingForOtherPlayers->handleInput(event);

            if(bMenu == false) {
                pWaitingForOtherPlayers.reset();
            }

        } else {
            /* Look for a keypress */
            switch (event.type) {

                case SDL_EVENT_KEY_DOWN: {
                    if(chatMode) {
                        handleChatInput(event.key);
                    } else {
                        handleKeyInput(event.key);
                    }
                } break;

                case SDL_EVENT_TEXT_INPUT: {
                    if(chatMode) {
                        std::string newText = event.text.text;
                        if(utf8Length(typingChatMessage) + utf8Length(newText) <= 60) {
                            typingChatMessage += newText;
                        }
                    }
                } break;

                case SDL_EVENT_MOUSE_WHEEL: {
                    if (event.wheel.integer_y != 0) {
                        const bool up = (event.wheel.integer_y > 0);
                        if(!pInterface->handleMouseWheel(drawnMouseX,drawnMouseY,up)) {
                            zoomWithMouseWheel(up);
                        }
                    }
                } break;

                case SDL_EVENT_MOUSE_BUTTON_DOWN: {
                    SDL_MouseButtonEvent* mouse = &event.button;

                    if(pInterface->isOnHDOverlay(static_cast<int>(mouse->x), static_cast<int>(mouse->y))) {
                        // HD overlays on the map (control group bar) take the click; it does not reach the map
                        if(mouse->button == SDL_BUTTON_LEFT) {
                            pInterface->handleMouseLeft(mouse->x, mouse->y, true);
                        }
                        break;
                    }

                    switch(mouse->button) {
                        case SDL_BUTTON_LEFT: {
                            pInterface->handleMouseLeft(mouse->x, mouse->y, true);
                        } break;

                        case SDL_BUTTON_RIGHT: {
                            pInterface->handleMouseRight(mouse->x, mouse->y, true);
                        } break;
                    }

                    switch(mouse->button) {

                        case SDL_BUTTON_LEFT: {

                            switch(currentCursorMode) {

                                case CursorMode_Placing: {
                                    if(screenborder->isScreenCoordInsideMap(mouse->x, mouse->y) == true) {
                                        handlePlacementClick(screenborder->screen2MapX(mouse->x), screenborder->screen2MapY(mouse->y));
                                    }
                                } break;

                                case CursorMode_Attack: {

                                    if(screenborder->isScreenCoordInsideMap(mouse->x, mouse->y) == true) {
                                        handleSelectedObjectsAttackClick(screenborder->screen2MapX(mouse->x), screenborder->screen2MapY(mouse->y));
                                    }

                                } break;

                                case CursorMode_Move: {

                                    if(screenborder->isScreenCoordInsideMap(mouse->x, mouse->y) == true) {
                                        handleSelectedObjectsMoveClick(screenborder->screen2MapX(mouse->x), screenborder->screen2MapY(mouse->y));
                                    }

                                } break;

                                case CursorMode_CarryallDrop: {

                                    if(screenborder->isScreenCoordInsideMap(mouse->x, mouse->y) == true) {
                                        handleSelectedObjectsRequestCarryallDropClick(screenborder->screen2MapX(mouse->x), screenborder->screen2MapY(mouse->y));
                                    }

                                } break;

                                case CursorMode_Capture: {

                                    if(screenborder->isScreenCoordInsideMap(mouse->x, mouse->y) == true) {
                                        handleSelectedObjectsCaptureClick(screenborder->screen2MapX(mouse->x), screenborder->screen2MapY(mouse->y));
                                    }

                                } break;

                                case CursorMode_Normal:
                                default: {

                                    if (mouse->x < sideBarPos.x && mouse->y >= topBarPos.h) {
                                        // it isn't on the gamebar

                                        // modern controls: a double click selects all units of that kind (at the release)
                                        bDoubleClickSelect = settings.general.modernControls && (mouse->clicks >= 2);

                                        if(!selectionMode) {
                                            // if we have started the selection rectangle
                                            // the starting point of the selection rectangele
                                            selectionRect.x = screenborder->screen2worldX(mouse->x);
                                            selectionRect.y = screenborder->screen2worldY(mouse->y);
                                        }
                                        selectionMode = true;

                                    }
                                } break;
                            }
                        } break;    //end of SDL_BUTTON_LEFT

                        case SDL_BUTTON_RIGHT: {
                            //if the right mouse button is pressed

                            if(currentCursorMode != CursorMode_Normal) {
                                //cancel special cursor mode
                                setCursorMode(CursorMode_Normal);
                            } else if((!selectedList.empty()
                                            && (((objectManager.getObject(*selectedList.begin()))->getOwner() == pLocalHouse))
                                            && (((objectManager.getObject(*selectedList.begin()))->isRespondable())) ) )
                            {
                                //if user has a controlable unit selected

                                if(screenborder->isScreenCoordInsideMap(mouse->x, mouse->y) == true) {
                                    if(handleSelectedObjectsActionClick(screenborder->screen2MapX(mouse->x), screenborder->screen2MapY(mouse->y))) {
                                        indicatorFrame = 0;
                                        indicatorPosition.x = screenborder->screen2worldX(mouse->x);
                                        indicatorPosition.y = screenborder->screen2worldY(mouse->y);
                                    }
                                }
                            }
                        } break;    //end of SDL_BUTTON_RIGHT
                    }
                } break;

                case SDL_EVENT_MOUSE_MOTION: {
                    SDL_MouseMotionEvent* mouse = &event.motion;

                    pInterface->handleMouseMovement(mouse->x,mouse->y);
                } break;

                case SDL_EVENT_MOUSE_BUTTON_UP: {
                    SDL_MouseButtonEvent* mouse = &event.button;

                    switch(mouse->button) {
                        case SDL_BUTTON_LEFT: {
                            pInterface->handleMouseLeft(mouse->x, mouse->y, false);
                        } break;

                        case SDL_BUTTON_RIGHT: {
                            pInterface->handleMouseRight(mouse->x, mouse->y, false);
                        } break;
                    }

                    if(selectionMode && (mouse->button == SDL_BUTTON_LEFT)) {
                        //this keeps the box on the map, and not over game bar
                        int finalMouseX = mouse->x;
                        int finalMouseY = mouse->y;

                        if(finalMouseX >= sideBarPos.x) {
                            finalMouseX = sideBarPos.x-1;
                        }

                        if(finalMouseY < topBarPos.y+topBarPos.h) {
                            finalMouseY = topBarPos.x+topBarPos.h;
                        }

                        int rectFinishX = screenborder->screen2MapX(finalMouseX);
                        if(rectFinishX > (currentGameMap->getSizeX()-1)) {
                            rectFinishX = currentGameMap->getSizeX()-1;
                        }

                        int rectFinishY = screenborder->screen2MapY(finalMouseY);

                        // convert start also to map coordinates
                        int rectStartX = selectionRect.x/TILESIZE;
                        int rectStartY = selectionRect.y/TILESIZE;

                        currentGameMap->selectObjects(  pLocalHouse,
                                                        rectStartX, rectStartY, rectFinishX, rectFinishY,
                                                        screenborder->screen2worldX(finalMouseX),
                                                        screenborder->screen2worldY(finalMouseY),
                                                        SDL_GetModState() & SDL_KMOD_SHIFT);

                        if(bDoubleClickSelect) {
                            bDoubleClickSelect = false;
                            if(selectedList.size() == 1) {
                                const ObjectBase* pClicked = objectManager.getObject(*selectedList.begin());
                                if((pClicked != nullptr) && pClicked->isAUnit() && (pClicked->getOwner() == pLocalHouse)) {
                                    selectSameKindOnScreen(pClicked->getItemID());
                                }
                            }
                        }

                        if(selectedList.size() == 1) {
                            ObjectBase* pObject = objectManager.getObject( *selectedList.begin());
                            if(pObject != nullptr && pObject->getOwner() == pLocalHouse && pObject->getItemID() == Unit_Harvester) {
                                Harvester* pHarvester = static_cast<Harvester*>(pObject);

                                std::string harvesterMessage = _("@DUNE.ENG|226#Harvester");

                                int percent = lround(100 * pHarvester->getAmountOfSpice() / HARVESTERMAXSPICE);
                                if(percent > 0) {
                                    if(pHarvester->isAwaitingPickup()) {
                                        harvesterMessage += fmt::sprintf(_("@DUNE.ENG|124#full and awaiting pickup"), percent);
                                    } else if(pHarvester->isReturning()) {
                                        harvesterMessage += fmt::sprintf(_("@DUNE.ENG|123#full and returning"), percent);
                                    } else if(pHarvester->isHarvesting()) {
                                        harvesterMessage += fmt::sprintf(_("@DUNE.ENG|122#full and harvesting"), percent);
                                    } else {
                                        harvesterMessage += fmt::sprintf(_("@DUNE.ENG|121#full"), percent);
                                    }

                                } else {
                                    if(pHarvester->isAwaitingPickup()) {
                                        harvesterMessage += _("@DUNE.ENG|128#empty and awaiting pickup");
                                    } else if(pHarvester->isReturning()) {
                                        harvesterMessage += _("@DUNE.ENG|127#empty and returning");
                                    } else if(pHarvester->isHarvesting()) {
                                        harvesterMessage += _("@DUNE.ENG|126#empty and harvesting");
                                    } else {
                                        harvesterMessage += _("@DUNE.ENG|125#empty");
                                    }
                                }

                                if(!pInterface->newsTickerHasMessage()) {
                                    pInterface->addToNewsTicker(harvesterMessage);
                                }
                            }
                        }
                    }

                    selectionMode = false;

                } break;

                case (SDL_EVENT_QUIT): {
                    bQuitGame = true;
                } break;

                default:
                    break;
            }
        }
    }

    if((pInGameMenu == nullptr) && (pInGameMentat == nullptr) && (pWaitingForOtherPlayers == nullptr) && (SDL_GetWindowFlags(window) & SDL_WINDOW_MOUSE_FOCUS)) {

        const bool *keystate = SDL_GetKeyboardState(nullptr);
        scrollDownMode =  (drawnMouseY >= getRendererHeight()-1-SCROLLBORDER) || keystate[SDL_SCANCODE_DOWN];
        scrollLeftMode = (drawnMouseX <= SCROLLBORDER) || keystate[SDL_SCANCODE_LEFT];
        scrollRightMode = (drawnMouseX >= getRendererWidth()-1-SCROLLBORDER) || keystate[SDL_SCANCODE_RIGHT];
        scrollUpMode = (drawnMouseY <= SCROLLBORDER) || keystate[SDL_SCANCODE_UP];

        if(settings.video.hdGraphics) {
            // updateCamera() moves the view in every frame, here we only find out where to
            scrollLeftMode = scrollLeftMode && screenborder->canScrollLeft();
            scrollRightMode = scrollRightMode && screenborder->canScrollRight();
        } else if(scrollLeftMode && scrollRightMode) {
            // do nothing
        } else if(scrollLeftMode) {
            scrollLeftMode = screenborder->scrollLeft();
        } else if(scrollRightMode) {
            scrollRightMode = screenborder->scrollRight();
        }

        if(settings.video.hdGraphics) {
            scrollDownMode = scrollDownMode && screenborder->canScrollDown();
            scrollUpMode = scrollUpMode && screenborder->canScrollUp();
        } else if(scrollDownMode && scrollUpMode) {
            // do nothing
        } else if(scrollDownMode) {
            scrollDownMode = screenborder->scrollDown();
        } else if(scrollUpMode) {
            scrollUpMode = screenborder->scrollUp();
        }
    } else {
        scrollDownMode = false;
        scrollLeftMode = false;
        scrollRightMode = false;
        scrollUpMode = false;
    }
}


void Game::updateCursor()
{
    if (cursorManager.isInitialized()) {
        cursorManager.setCursorMode(currentCursorMode);
    }
}

void Game::setCursorMode(int mode)
{
    if (cursorManager.canSetCursorMode(mode, std::vector<Uint32>(selectedList.begin(), selectedList.end()))) {
        currentCursorMode = mode;
        cursorManager.setCursorMode(mode);
    }
}

void Game::setupView()
{
    int i = 0;
    int j = 0;
    int count = 0;

    //setup start location/view
    i = j = count = 0;

    for(const UnitBase* pUnit : unitList) {
        if((pUnit->getOwner() == pLocalHouse) && (pUnit->getItemID() != Unit_Sandworm)) {
            i += pUnit->getX();
            j += pUnit->getY();
            count++;
        }
    }

    for(const StructureBase* pStructure : structureList) {
        if(pStructure->getOwner() == pLocalHouse) {
            i += pStructure->getX();
            j += pStructure->getY();
            count++;
        }
    }

    if(count == 0) {
        i = currentGameMap->getSizeX()*TILESIZE/2-1;
        j = currentGameMap->getSizeY()*TILESIZE/2-1;
    } else {
        i = i*TILESIZE/count;
        j = j*TILESIZE/count;
    }

    screenborder->setNewScreenCenter(Coord(i,j));
}


std::string Game::testSavegameEveryGame;
int Game::testSavegameSeconds = 0;

void Game::runMainLoop() {
    if(testSavegameFile.empty() && !testSavegameEveryGame.empty()) {
        testSavegameFile = testSavegameEveryGame;
        testScreenshotCycle = gameCycleCount + MILLI2CYCLES(testSavegameSeconds * 1000);
    }
    SDL_Log("Starting game...");
    initializeGameLoop();

    // "Grab Mouse": keep the mouse inside the window while playing, so edge scrolling works at every
    // border (in windowed mode on macOS the mouse would otherwise run into the Dock); not in the menus
    if(settings.video.grabMouse && window != nullptr) {
        SDL_SetWindowMouseGrab(window, true);
    }

    // load the HD graphics now, not when they are drawn for the first time
    MemoryLog::write("game starts");
    preloadHDGraphics();
    preloadTime = 0;
    MemoryLog::write("HD graphics loaded");
    const Uint64 memoryLogTime = SDL_GetTicks() + 3000;
    bool memoryLogged = false;

    int frameStart = SDL_GetTicks();
    int frameTime = 0;

    do {
        // Start timing this rendered frame
        const Uint64 frameStartPerf = SDL_GetPerformanceCounter();
        frameTiming.gameCyclesThisFrame = 0;
        frameTiming.totalPathsProcessedThisFrame = 0;
        
        // Reset per-frame accumulators
        frameTiming.aiMsThisFrame = 0.0;
        frameTiming.unitsMsThisFrame = 0.0;
        frameTiming.structuresMsThisFrame = 0.0;
        frameTiming.pathfindingMsThisFrame = 0.0;
        frameTiming.renderingMsThisFrame = 0.0;
        frameTiming.networkWaitMsThisFrame = 0.0;
        frameTiming.turretScanMsThisFrame = 0.0;
        frameTiming.turretScansThisFrame = 0;
        frameTiming.unitTargetingMsThisFrame = 0.0;
        frameTiming.unitNavigateMsThisFrame = 0.0;
        frameTiming.unitMoveMsThisFrame = 0.0;
        frameTiming.unitTurnMsThisFrame = 0.0;
        frameTiming.unitVisibilityMsThisFrame = 0.0;
        
        // MULTIPLAYER FIX (Issue #1): Removed time-based pathfinding budget
        // Token budget is now the only gate (deterministic)
        
        renderFrame();

        const int frameEnd = SDL_GetTicks();
        // the game does not have to catch up the time for loading the HD graphics after F8
        const int actualFrameTime = std::max(0, frameEnd - frameStart - preloadTime);  // Actual time for this frame
        preloadTime = 0;
        frameTime += actualFrameTime;
        frameStart = frameEnd;  // Reset for next frame's game logic timing

        if(!memoryLogged && (SDL_GetTicks() >= memoryLogTime)) {
            memoryLogged = true;
            MemoryLog::write("game running", true);
            pGFXManager->logSurfaceMemory();
        }

        if(bShowFPS) {
            // FPS display uses actual frame time
            averageFrameTime = 0.99f * averageFrameTime + 0.01f * actualFrameTime;
        }

        // MULTIPLAYER FIX (Issue #9): Removed duplicate finished level check
        // This is already handled in updateGameState() with cycle-based timing

        if(takePeriodicalScreenshots && ((gameCycleCount % (MILLI2CYCLES(10*1000))) == 0)) {
            takeScreenshot();
        }

        if(bReplay && !bPause) {
            skipToGameCycle = gameCycleCount + (10*1000)/GAMESPEED_DEFAULT;
        }

        // DIAGNOSTIC: Track loop iterations
        int loopIterations = 0;
        int cyclesExecuted = 0;
        
        // PHASE 1.3: CYCLE GUARDRAIL - Prevent renderer starvation
        static constexpr int kMaxCyclesPerFrame = 10;
        
        while(((frameTime > getGameSpeed()) || (!finished && (gameCycleCount < skipToGameCycle))) 
              && cyclesExecuted < kMaxCyclesPerFrame) {
            loopIterations++;
            
            Uint64 networkWaitStart = SDL_GetPerformanceCounter();
            bool bWaitForNetwork = false;
            if(pNetworkManager != nullptr) {
                bWaitForNetwork = handleNetworkUpdates();
            }

            processInput();

            if(pInGameMentat != nullptr) {
                pInGameMentat->update();
            }

            if(pWaitingForOtherPlayers != nullptr) {
                pWaitingForOtherPlayers->update();
            }

            cmdManager.update();

            if(!bWaitForNetwork && !bPause) {
                // Time the core simulation step for CPU load detection
                const Uint64 simStart = SDL_GetPerformanceCounter();
                updateGameState();
                const Uint64 simEnd = SDL_GetPerformanceCounter();
                const double simMs = getElapsedMs(simStart, simEnd);
                
                // Update exponential moving average (0.9/0.1 split ≈ 10-tick average)
                frameTiming.simMsAvg = 0.9 * frameTiming.simMsAvg + 0.1 * simMs;
                
                // Update lagging flag with hysteresis
                static constexpr double kSimThresholdHigh = 12.0;  // ms
                static constexpr double kSimThresholdLow = 10.0;   // ms
                
                if (frameTiming.simMsAvg > kSimThresholdHigh) {
                    frameTiming.simulationLagging = true;
                } else if (frameTiming.simMsAvg < kSimThresholdLow) {
                    frameTiming.simulationLagging = false;
                }
                
                frameTiming.gameCyclesThisFrame++;
                cyclesExecuted++;
                
                // Only decrement frameTime when we actually processed a cycle
                if(gameCycleCount <= skipToGameCycle) {
                    frameTime = 0;
                } else {
                    frameTime -= getGameSpeed();
                }
            } else if(bWaitForNetwork || bPause) {
                // When waiting for network or paused, measure the wait time
                if(bWaitForNetwork) {
                    Uint64 networkWaitEnd = SDL_GetPerformanceCounter();
                    const double networkWaitMs = getElapsedMs(networkWaitStart, networkWaitEnd);
                    frameTiming.networkWaitMs += networkWaitMs;
                    frameTiming.networkWaitMsThisFrame += networkWaitMs;
                    if(networkWaitMs > frameTiming.maxNetworkWaitMs) frameTiming.maxNetworkWaitMs = networkWaitMs;
                }
                else if (bPause){
                    // Pause in single player shouldn't jump after resuming
                    frameTime = 0;
                }
                // Break out of loop to avoid spinning - we'll try again next frame
                // Also add a small delay to avoid burning CPU
                SDL_Delay(1);
                break;
            }
        }
        
        // PHASE 1.3: DETECT GUARDRAIL TRIPS & REQUEST LOWER BUDGET
        if(cyclesExecuted >= kMaxCyclesPerFrame) {
            cycleGuardrailTrips++;
            
            // Log guardrail trip to performance file only at key thresholds
            if(cycleGuardrailTrips % 100 == 0) {
                logPerformance("[GUARDRAIL] Cycle %d: Hit limit %d times (10 cycles/frame) - queue=%zu, budget=%zu",
                        gameCycleCount, cycleGuardrailTrips, pathRequestQueue.size(), negotiatedBudget);
            }
            
            // Log to console periodically
            if((gameCycleCount % MILLI2CYCLES(5000)) == 0) {
                SDL_Log("[Guardrail] Hit cycle limit (%d cycles/frame), queue=%zu, trips=%d",
                        kMaxCyclesPerFrame, pathRequestQueue.size(), cycleGuardrailTrips);
            }
            
            // CHANGED: Only reduce budget after SUSTAINED poor performance
            // 300 guardrail trips = ~300 frames = ~5 seconds at 60 FPS
            // This prevents reacting to temporary spikes
            if(cycleGuardrailTrips >= 300) {
                SDL_Log("[PathBudget] Sustained poor performance detected (%d guardrail trips over ~300 frames)", cycleGuardrailTrips);
                requestLowerBudget();
                cycleGuardrailTrips = 0;  // Reset counter
            }
        } else if(cyclesExecuted < 5) {
            // Running smoothly - aggressively reset counter
            // Decay faster to forgive temporary spikes
            if(cycleGuardrailTrips > 0) {
                cycleGuardrailTrips -= 3;  // Decrease by 3 per smooth frame
                if(cycleGuardrailTrips < 0) {
                    cycleGuardrailTrips = 0;
                }
            }
        }
        
        // DIAGNOSTIC: Only log severe issues (removed frequent logging)
        // Severe frame issues are now captured in the 30-second [PathInstrumentation] report
        if(loopIterations > 20 || cyclesExecuted > 15) {
            logPerformance("[DIAGNOSTIC] Severe frame issue: %d loop iterations, %d cycles executed, gameCycle=%d", 
                loopIterations, cyclesExecuted, gameCycleCount);
        }
        
        // PERIODIC STATUS SNAPSHOT: Every 60 seconds of game time (reduced from 15s)
        if((gameCycleCount % MILLI2CYCLES(60000)) == 0 && gameCycleCount > 0) {
            const double avgFps = frameTiming.frameCount > 0 ? 
                (frameTiming.frameCount * 1000.0 / frameTiming.totalMs) : 0.0;
            const double tokensPerCycle = frameTiming.totalGameCycles > 0 ?
                static_cast<double>(frameTiming.totalPathTokens) / frameTiming.totalGameCycles : 0.0;
            
            const int mapSize = (currentGameMap != nullptr) ? currentGameMap->getSizeX() : 0;
            logPerformance("[STATUS] Cycle %d (%.1f min) - Map: %dx%d | FPS: %.1f | Budget: %zu | Queue: %zu | Tokens/cycle: %.0f",
                    gameCycleCount,
                    gameCycleCount / (60.0 * MILLI2CYCLES(1000)),
                    mapSize, mapSize,
                    avgFps,
                    negotiatedBudget,
                    pathRequestQueue.size(),
                    tokensPerCycle);
        }

        musicPlayer->musicCheck();

        // End timing this rendered frame
        const Uint64 frameEndPerf = SDL_GetPerformanceCounter();
        const double thisFrameMs = getElapsedMs(frameStartPerf, frameEndPerf);
        frameTiming.totalMs += thisFrameMs;
        frameTiming.totalGameCycles += frameTiming.gameCyclesThisFrame;
        frameTiming.totalTurretScans += frameTiming.turretScansThisFrame;
        frameTiming.turretScanMs += frameTiming.turretScanMsThisFrame;
        frameTiming.frameCount++;
        
        // Track max values
        if(thisFrameMs > frameTiming.maxTotalMs) frameTiming.maxTotalMs = thisFrameMs;
        if(frameTiming.gameCyclesThisFrame > frameTiming.maxGameCyclesPerFrame) {
            frameTiming.maxGameCyclesPerFrame = frameTiming.gameCyclesThisFrame;
        }
        if(frameTiming.totalPathsProcessedThisFrame > frameTiming.maxPathsPerFrame) {
            frameTiming.maxPathsPerFrame = frameTiming.totalPathsProcessedThisFrame;
        }
        
        // Track min values (per frame)
        if(frameTiming.gameCyclesThisFrame < frameTiming.minGameCyclesPerFrame) {
            frameTiming.minGameCyclesPerFrame = frameTiming.gameCyclesThisFrame;
        }
        if(frameTiming.aiMsThisFrame < frameTiming.minAiMs) frameTiming.minAiMs = frameTiming.aiMsThisFrame;
        if(frameTiming.unitsMsThisFrame < frameTiming.minUnitsMs) frameTiming.minUnitsMs = frameTiming.unitsMsThisFrame;
        if(frameTiming.structuresMsThisFrame < frameTiming.minStructuresMs) frameTiming.minStructuresMs = frameTiming.structuresMsThisFrame;
        if(frameTiming.pathfindingMsThisFrame < frameTiming.minPathfindingMs) frameTiming.minPathfindingMs = frameTiming.pathfindingMsThisFrame;
        if(frameTiming.renderingMsThisFrame < frameTiming.minRenderingMs) frameTiming.minRenderingMs = frameTiming.renderingMsThisFrame;
        if(frameTiming.networkWaitMsThisFrame < frameTiming.minNetworkWaitMs) frameTiming.minNetworkWaitMs = frameTiming.networkWaitMsThisFrame;
        
        // Track max values (per frame)
        if(frameTiming.aiMsThisFrame > frameTiming.maxAiMs) frameTiming.maxAiMs = frameTiming.aiMsThisFrame;
        if(frameTiming.unitsMsThisFrame > frameTiming.maxUnitsMs) frameTiming.maxUnitsMs = frameTiming.unitsMsThisFrame;
        if(frameTiming.structuresMsThisFrame > frameTiming.maxStructuresMs) frameTiming.maxStructuresMs = frameTiming.structuresMsThisFrame;
        if(frameTiming.pathfindingMsThisFrame > frameTiming.maxPathfindingMs) frameTiming.maxPathfindingMs = frameTiming.pathfindingMsThisFrame;
        if(frameTiming.renderingMsThisFrame > frameTiming.maxRenderingMs) frameTiming.maxRenderingMs = frameTiming.renderingMsThisFrame;
        if(frameTiming.networkWaitMsThisFrame > frameTiming.maxNetworkWaitMs) frameTiming.maxNetworkWaitMs = frameTiming.networkWaitMsThisFrame;
        if(frameTiming.turretScanMsThisFrame > frameTiming.maxTurretScanMs) frameTiming.maxTurretScanMs = frameTiming.turretScanMsThisFrame;
        if(frameTiming.turretScanMsThisFrame < frameTiming.minTurretScanMs && frameTiming.turretScansThisFrame > 0) frameTiming.minTurretScanMs = frameTiming.turretScanMsThisFrame;
        if(frameTiming.turretScansThisFrame > frameTiming.maxTurretScansPerFrame) frameTiming.maxTurretScansPerFrame = frameTiming.turretScansThisFrame;
        
        // Log every 2 minutes as backup (reduced from 30s; main logs happen on budget changes)
        const Uint32 now = SDL_GetTicks();
        if(now - lastTimingLogMs >= 120000) {
            logFrameTiming();
            lastTimingLogMs = now;
        }

    } while (!bQuitGame && !finishedLevel);

    if(window != nullptr) {
        SDL_SetWindowMouseGrab(window, false);
    }
}

void Game::initializeGameLoop() {
    if(pInterface == nullptr) {
        pInterface = std::make_unique<GameInterface>();
        if(gameState == GameState::Loading) {
            pInterface->getRadarView().setRadarMode(pLocalHouse->hasRadarOn());
        } else if(pLocalHouse->hasRadarOn()) {
            pInterface->getRadarView().switchRadarMode(true);
        }
    }

    // Configure hardware-accelerated rendering with pixel-perfect scaling
    // Note: Renderer driver is set in setVideoMode(), no need to override here
    
    // Enable hardware acceleration
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    
    if(screenTexture != nullptr) {
        SDL_SetTextureScaleMode(screenTexture, SDL_SCALEMODE_NEAREST);
    }

    gameState = GameState::Running;
    finishedLevel = false;
    bShowTime = winFlags & WINLOSEFLAGS_TIMEOUT;

    // Check if a player has lost
    for(int j = 0; j < NUM_HOUSES; j++) {
        if(house[j] != nullptr && !house[j]->isAlive()) {
            house[j]->lose(true);
        }
    }

    initializeReplay();
    initializeNetwork();
    musicPlayer->changeMusic(MUSIC_PEACE);
}

namespace {
    constexpr Uint32 HD_SWITCH_FADE_MS = 300;   ///< duration of the cross fade after the Classic/HD switch
}

void Game::copyScreen(SDL_Texture*& texture) {
    if(screenTexture == nullptr) {
        return;
    }

    int w = 0;
    int h = 0;
    sdl3::queryTexture(screenTexture, nullptr, nullptr, &w, &h);
    if(texture != nullptr) {
        int oldW = 0;
        int oldH = 0;
        sdl3::queryTexture(texture, nullptr, nullptr, &oldW, &oldH);
        if((oldW != w) || (oldH != h)) {
            SDL_DestroyTexture(texture);
            texture = nullptr;
        }
    }
    if(texture == nullptr) {
        texture = MemoryLog::track(MemoryLog::Category::Screen, SDL_CreateTexture(renderer, SCREEN_FORMAT, SDL_TEXTUREACCESS_TARGET, w, h));
    }
    if(texture == nullptr) {
        return;
    }

    SDL_Texture* pOldTarget = SDL_GetRenderTarget(renderer);
    SDL_SetRenderTarget(renderer, texture);
    SDL_SetRenderScale(renderer, 1.0f, 1.0f);
    // copy only the colors and keep the copy opaque: the HD terrain uses the alpha channel of the screen
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
    const SDL_BlendMode colorOnly = SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ZERO, SDL_BLENDOPERATION_ADD,
                                                               SDL_BLENDFACTOR_ZERO, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD);
    SDL_SetTextureBlendMode(screenTexture, colorOnly);
    sdl3::renderTexture(renderer, screenTexture, nullptr, nullptr);
    SDL_SetTextureBlendMode(screenTexture, SDL_BLENDMODE_NONE);
    setRenderTarget(pOldTarget);
}

void Game::preloadHDGraphics() {
    const int start = SDL_GetTicks();
    if(const HDTerrain* pHDTerrain = pGFXManager->getHDTerrain()) {
        pHDTerrain->preload(renderer);
        HDSpriteManager::finishUploads();
    }
    pGFXManager->preloadHDUnits();
    if(settings.video.hdGraphics && settings.video.hdEffects) {
        particleSystem.loadAnimations();
    }
    preloadTime += static_cast<int>(SDL_GetTicks()) - start;
}

void Game::toggleHDGraphics() {
    // keep the last frame to fade it out over the new look
    copyScreen(hdSwitchFadeTexture);
    if(hdSwitchFadeTexture != nullptr) {
        SDL_SetTextureBlendMode(hdSwitchFadeTexture, SDL_BLENDMODE_BLEND);
        hdSwitchFadeStart = std::max<Uint32>(SDL_GetTicks(), 1);
    }

    settings.video.hdGraphics = !settings.video.hdGraphics;

    preloadHDGraphics();
    if(hdSwitchFadeStart != 0) {
        hdSwitchFadeStart = std::max<Uint32>(SDL_GetTicks(), 1);     // the first time loading takes longer than the fade
    }

    INIFile myINIFile(getConfigFilepath());
    myINIFile.setBoolValue("Video", "HD Graphics", settings.video.hdGraphics);
    if(!myINIFile.saveChangesTo(getConfigFilepath())) {
        SDL_Log("Warning: Could not save the Classic/HD choice to the config file");
    }

    pInterface->getChatManager().addInfoMessage(settings.video.hdGraphics ? _("HD graphics (F8: classic)")
                                                                         : _("Classic graphics (F8: HD)"));
}

void Game::drawHDSwitchFade() {
    if((hdSwitchFadeStart == 0) || (hdSwitchFadeTexture == nullptr)) {
        return;
    }

    const Uint32 elapsed = SDL_GetTicks() - hdSwitchFadeStart;
    if(elapsed >= HD_SWITCH_FADE_MS) {
        hdSwitchFadeStart = 0;
        return;
    }

    const Uint8 alpha = static_cast<Uint8>(255 - (255 * elapsed) / HD_SWITCH_FADE_MS);
    SDL_SetTextureAlphaMod(hdSwitchFadeTexture, alpha);
    float scaleX = 1.0f;
    float scaleY = 1.0f;
    SDL_GetRenderScale(renderer, &scaleX, &scaleY);
    SDL_SetRenderScale(renderer, 1.0f, 1.0f);
    sdl3::renderTexture(renderer, hdSwitchFadeTexture, nullptr, nullptr);
    SDL_SetRenderScale(renderer, scaleX, scaleY);
}

void Game::renderFrame() {
    const Uint64 renderStart = SDL_GetPerformanceCounter();
    
    updateCamera();
    updateScreenTexture();   // follows fullscreen toggles / display changes
    setRenderTarget(screenTexture);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
    
    if(testReveal) {
        testReveal = false;
        debug = true;
    }

    if(testSelectAll) {
        testSelectAll = false;
        for(UnitBase* pUnit : unitList) {
            if(pUnit->getOwner() == pLocalHouse) {
                selectedList.insert(pUnit->getObjectID());
                pUnit->setSelected(true);
            }
        }
        // test mode: control groups for the HD control group bar (1 = all, 3, 4, ... = one per unit type)
        pLocalPlayer->setGroupList(0, selectedList);
        std::map<int, std::set<Uint32>> perType;
        for(Uint32 objectID : selectedList) {
            if(ObjectBase* pObject = objectManager.getObject(objectID)) {
                perType[pObject->getItemID()].insert(objectID);
            }
        }
        int group = 2;
        for(const auto& [itemID, ids] : perType) {
            if(group < NUMSELECTEDLISTS) {
                pLocalPlayer->setGroupList(group++, ids);
            }
        }
    }

    if(testSelectOne >= 0) {
        int index = testSelectOne;
        testSelectOne = -1;
        ObjectBase* pFound = nullptr;
        for(UnitBase* pUnit : unitList) {
            // carryalls and frigates come and go on their own
            if(pUnit->getOwner() == pLocalHouse && pUnit->getItemID() != Unit_Carryall && pUnit->getItemID() != Unit_Frigate && index-- == 0) {
                pFound = pUnit;
            }
        }
        for(StructureBase* pStructure : structureList) {
            if(pStructure->getOwner() == pLocalHouse && index-- == 0) {
                pFound = pStructure;
            }
        }
        if(pFound != nullptr) {
            selectedList.insert(pFound->getObjectID());
            pFound->setSelected(true);
            // the object interface follows in the next update (not while drawing into the screen texture)
        }
    }

    drawScreen();
    drawHDSwitchFade();

    if(testSettings && !testScreenshotFile.empty() && gameCycleCount >= testScreenshotCycle) {
        // the menu pauses the game: open it now, take the screenshot in the next frame
        testSettings = false;
        // the dialogs center themselves on the render target: the window, as when opened by a click
        SDL_Texture* pTarget = SDL_GetRenderTarget(renderer);
        SDL_SetRenderTarget(renderer, nullptr);
        onOptions();
        if(pInGameMenu != nullptr) {
            pInGameMenu->openWindow(InGameSettingsMenu::create());
        }
        SDL_SetRenderTarget(renderer, pTarget);
    } else if(!testScreenshotFile.empty() && gameCycleCount >= testScreenshotCycle) {
        // automated visual test: read back what was just drawn, save it and end the game
        sdl2::surface_ptr pScreen = renderReadSurface(renderer);
        SavePNG(pScreen.get(), testScreenshotFile.c_str());
        SDL_Log("Test screenshot saved to '%s' at game cycle %u", testScreenshotFile.c_str(), gameCycleCount);
        testScreenshotFile.clear();
        quitGame();
    }
    
    // Copy to main screen and present in one step
    SDL_SetRenderTarget(renderer, nullptr);
    sdl3::renderTexture(renderer, screenTexture, nullptr, nullptr);
    SDL_RenderPresent(renderer);
    
    const Uint64 renderEnd = SDL_GetPerformanceCounter();
    const double renderMs = getElapsedMs(renderStart, renderEnd);
    frameTiming.renderingMs += renderMs;
    frameTiming.renderingMsThisFrame += renderMs;
}

void Game::processInput() {
    // Process all input through doInput() which handles both menu and game input
    doInput();
    if(testAIDamage && (gameCycleCount >= 100)) {
        // automated test: every AI unit gets a target that no longer exists and is then hit by an enemy;
        // the campaign AI looked at the target of the target and crashed (Mac playtest, main cc4808d)
        testAIDamage = false;
        int hits = 0;
        std::vector<UnitBase*> units;
        for(UnitBase* pListed : unitList) {
            units.push_back(pListed);
        }
        for(UnitBase* pUnit : units) {
            if((pUnit->getOwner() == pLocalHouse) || !pUnit->isRespondable() || !pUnit->isActive()) {
                continue;
            }
            for(const UnitBase* pEnemy : units) {
                if(pEnemy->getOwner()->getTeamID() != pUnit->getOwner()->getTeamID()) {
                    pUnit->setTargetIDForTest(0x7FFFFFF0);
                    pUnit->getOwner()->noteDamageLocation(pUnit, 1, pEnemy->getObjectID());
                    hits++;
                    break;
                }
            }
        }
        SDL_Log("AI damage test: %d AI units hit with a vanished target at cycle %u", hits, gameCycleCount);
    }
    if((testStaleObjects == 1) && (gameCycleCount >= 100)) {
        // automated test, stage 1: a repair yard and a refinery think a unit is inside that does not exist anymore,
        // and a refinery without harvester is asked to hand one out (the old code crashed in all three cases)
        testStaleObjects = 2;
        RepairYard* pRepairYard = nullptr;
        std::vector<Refinery*> refineries;
        for(StructureBase* pStructure : structureList) {
            if(pStructure->getOwner() != pLocalHouse) {
                continue;
            }
            if((pStructure->getItemID() == Structure_RepairYard) && (pRepairYard == nullptr)) {
                pRepairYard = static_cast<RepairYard*>(pStructure);
            } else if(pStructure->getItemID() == Structure_Refinery) {
                refineries.push_back(static_cast<Refinery*>(pStructure));
            }
        }
        std::vector<UnitBase*> ownGroundUnits;
        Harvester* pHarvester = nullptr;
        for(UnitBase* pUnit : unitList) {
            if((pUnit->getOwner() != pLocalHouse) || !pUnit->isAGroundUnit() || !pUnit->isRespondable()) {
                continue;
            }
            if((pUnit->getItemID() == Unit_Harvester) && (pHarvester == nullptr)) {
                pHarvester = static_cast<Harvester*>(pUnit);
            } else if(pUnit->getItemID() != Unit_Harvester) {
                ownGroundUnits.push_back(pUnit);
            }
        }
        int cases = 0;
        if((pRepairYard != nullptr) && !ownGroundUnits.empty()) {
            UnitBase* pGone = ownGroundUnits.back();
            ownGroundUnits.pop_back();
            pRepairYard->book();
            pRepairYard->assignUnit(ObjectPointer(pGone->getObjectID()));
            pGone->destroy();
            cases++;
        }
        if(!refineries.empty() && (pHarvester != nullptr)) {
            refineries.front()->assignHarvester(pHarvester);
            pHarvester->destroy();
            cases++;
        }
        if(refineries.size() >= 2) {
            refineries.back()->book();
            refineries.back()->deployHarvester(nullptr);
            cases++;
        }
        SDL_Log("Stale object test, stage 1: %d cases at cycle %u", cases, gameCycleCount);
    } else if((testStaleObjects == 2) && (gameCycleCount >= 200)) {
        // stage 2: a unit drives to the repair yard, the yard is destroyed and the unit gets a new order in the same game cycle
        // (UnitBase::setTarget looked at the yard that was already gone)
        testStaleObjects = 0;
        RepairYard* pRepairYard = nullptr;
        for(StructureBase* pStructure : structureList) {
            if((pStructure->getOwner() == pLocalHouse) && (pStructure->getItemID() == Structure_RepairYard)) {
                pRepairYard = static_cast<RepairYard*>(pStructure);
                break;
            }
        }
        UnitBase* pDriver = nullptr;
        for(UnitBase* pUnit : unitList) {
            if((pUnit->getOwner() == pLocalHouse) && pUnit->isAGroundUnit() && pUnit->isRespondable() && (pUnit->getItemID() != Unit_Harvester)) {
                pDriver = pUnit;
                break;
            }
        }
        if((pRepairYard != nullptr) && (pDriver != nullptr)) {
            pDriver->doMove2Object(pRepairYard);
            pRepairYard->destroy();
            pDriver->doMove2Pos(pDriver->getLocation(), false);
            SDL_Log("Stale object test, stage 2: unit %u got a new order after its repair yard was destroyed at cycle %u", pDriver->getObjectID(), gameCycleCount);
        } else {
            SDL_Log("Stale object test, stage 2: no repair yard or ground unit of the local player on this map");
        }
    }
    if(testQueue && (gameCycleCount >= 100)) {
        // automated test: the first own ground unit walks a square by three queued orders
        testQueue = false;
        settings.general.modernControls = true;
        for(UnitBase* pUnit : unitList) {
            if((pUnit->getOwner() == pLocalHouse) && pUnit->isAGroundUnit() && pUnit->isRespondable() && (pUnit->getItemID() != Unit_Harvester)) {
                const Coord start = pUnit->getLocation();
                bForceQueueing = true;
                for(const Coord& step : { Coord(4, 0), Coord(4, 4), Coord(0, 4), Coord(0, 0) }) {
                    queueOrIssueOrder(pUnit, QueuedOrderKind::Move, start.x + step.x, start.y + step.y);
                }
                bForceQueueing = false;
                SDL_Log("Queue test: unit %u at %d,%d gets 4 orders at cycle %u", pUnit->getObjectID(), start.x, start.y, gameCycleCount);
                break;
            }
        }
    }
    updateQueuedOrders();
    
    // Handle menu state changes after input processing
    if(pInGameMenu != nullptr) {
        if(bMenu == false) {
            pInGameMenu.reset();
            resumeGame();
        }
        return;
    } else if(pInGameMentat != nullptr) {
        if(bMenu == false) {
            pInGameMentat.reset();
            resumeGame();
        }
        return;
    } else if(pWaitingForOtherPlayers != nullptr) {
        if(bMenu == false) {
            pWaitingForOtherPlayers.reset();
        }
        return;
    }

    // Only update interface and network if no menu is active
    pInterface->updateObjectInterface();

    if(pNetworkManager != nullptr && bSelectionChanged) {
        pNetworkManager->sendSelectedList(selectedList);
        bSelectionChanged = false;
    }
}

void Game::updateGameState() {
    if(bPause) {
        return;
    }

    pInterface->getRadarView().update();
    cmdManager.executeCommands(gameCycleCount);

    // Time AI/house updates (this is where QuantBot and other AI runs)
    Uint64 aiStart = SDL_GetPerformanceCounter();
    for(int i = 0; i < NUM_HOUSES; i++) {
        if(house[i] != nullptr) {
            house[i]->update();
        }
    }
    Uint64 aiEnd = SDL_GetPerformanceCounter();
    const double aiMs = getElapsedMs(aiStart, aiEnd);
    frameTiming.aiMs += aiMs;
    frameTiming.aiMsThisFrame += aiMs;

    screenborder->update();
    triggerManager.trigger(gameCycleCount);
    processObjects();

    if((indicatorFrame != NONE_ID) && (--indicatorTimer <= 0)) {
        indicatorTimer = indicatorTime;
        if(++indicatorFrame > 2) {
            indicatorFrame = NONE_ID;
        }
    }

    gameCycleCount++;

    if(!testSavegameFile.empty() && (gameCycleCount == testScreenshotCycle)) {
        saveGame(testSavegameFile);
        SDL_Log("Test savegame saved to '%s' at game cycle %u", testSavegameFile.c_str(), gameCycleCount);
        testSavegameFile.clear();
        quitGame();
    }
    
    // Apply any pending budget changes (deterministic, cycle-based)
    applyPendingBudgetChanges();
    
    // PHASE 1: Cycle-based budget adjustment (deterministic, every 375 cycles ~7.5s at 50Hz)
    checkBudgetAdjustment();
    
    // MULTIPLAYER FIX (Issue #8): Cycle-based combat stats dump (deterministic)
    // Combat stats logging disabled (broken anti-air analysis)
    /*if(combatStats.lastDumpCycle == 0) {
        combatStats.lastDumpCycle = gameCycleCount;
    } else if((gameCycleCount - combatStats.lastDumpCycle) >= MILLI2CYCLES(30000)) {
        dumpCombatStats();
        combatStats.lastDumpCycle = gameCycleCount;
    }*/
    
    // MULTIPLAYER FIX (Issue #9): Cycle-based finished level timer (deterministic)
    if(finished && (gameCycleCount - finishedLevelCycle > MILLI2CYCLES(END_WAIT_TIME))) {
        finishedLevel = true;
    }
    
    if(takePeriodicalScreenshots && ((gameCycleCount % (MILLI2CYCLES(10*1000))) == 0)) {
        takeScreenshot();
    }
    
    musicPlayer->musicCheck();
}

void Game::initializeReplay() {
    if(bReplay) {
        cmdManager.setReadOnly(true);
    } else {
        char tmp[FILENAME_MAX];
        fnkdat("replay/auto.rpl", tmp, FILENAME_MAX, FNKDAT_USER | FNKDAT_CREAT);
        const std::string replayname(tmp);
        
        auto pStream = std::make_unique<OFileStream>();
        if(pStream->open(replayname)) {
            pStream->writeString(getLocalPlayerName());
            gameInitSettings.save(*pStream);
            cmdManager.save(*pStream);
            pStream->flush();
            cmdManager.setStream(std::move(pStream));
        } else {
            quitGame();
        }
    }
}

void Game::initializeNetwork() {
    if(pNetworkManager != nullptr) {
        pNetworkManager->setOnReceiveChatMessage(
            std::bind(&ChatManager::addChatMessage, &(pInterface->getChatManager()), 
            std::placeholders::_1, std::placeholders::_2));
        pNetworkManager->setOnReceiveCommandList(
            std::bind(&CommandManager::addCommandList, &cmdManager, 
            std::placeholders::_1, std::placeholders::_2));
        pNetworkManager->setOnReceiveSelectionList(
            std::bind(&Game::onReceiveSelectionList, this, 
            std::placeholders::_1, std::placeholders::_2, std::placeholders::_3));
        pNetworkManager->setOnPeerDisconnected(
            std::bind(&Game::onPeerDisconnected, this, 
            std::placeholders::_1, std::placeholders::_2, std::placeholders::_3));
        
        // Multiplayer budget negotiation callbacks
        pNetworkManager->setOnReceiveClientStats(
            std::bind(&Game::handleClientStats, this,
            std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, 
            std::placeholders::_4, std::placeholders::_5, std::placeholders::_6));
        pNetworkManager->setOnReceiveSetPathBudget(
            std::bind(&Game::handleSetPathBudget, this,
            std::placeholders::_1, std::placeholders::_2));
        
        cmdManager.setNetworkCycleBuffer(MILLI2CYCLES(pNetworkManager->getMaxPeerRoundTripTime()) + 5);
    }
}


void Game::resumeGame()
{
    bMenu = false;
    bPause = false;
    
    // Notify other players in multiplayer that we resumed
    if(pNetworkManager != nullptr) {
        Player* pLocalPlayer = getPlayerByName(localPlayerName);
        if(pLocalPlayer != nullptr) {
            cmdManager.addCommand(Command(pLocalPlayer->getPlayerID(), CMD_PLAYER_RESUME));
            
            // Remove ourselves from paused players set
            pausedPlayers.erase(pLocalPlayer->getPlayerID());
        }
    }
}

void Game::pauseGame() {
    bPause = true;
    
    // Notify other players in multiplayer that we paused
    if(pNetworkManager != nullptr) {
        Player* pLocalPlayer = getPlayerByName(localPlayerName);
        if(pLocalPlayer != nullptr) {
            cmdManager.addCommand(Command(pLocalPlayer->getPlayerID(), CMD_PLAYER_PAUSE));
            
            // Add ourselves to paused players set
            pausedPlayers.insert(pLocalPlayer->getPlayerID());
        }
    }
}

void Game::logFrameTiming() {
    if(frameTiming.frameCount <= 0) {
        return;
    }
    if(bPause) {
        return;
    }

    const double avgAi = frameTiming.aiMs / frameTiming.frameCount;
    const double avgUnits = frameTiming.unitsMs / frameTiming.frameCount;
    const double avgStructures = frameTiming.structuresMs / frameTiming.frameCount;
    const double avgPathfinding = frameTiming.pathfindingMs / frameTiming.frameCount;
    const double avgNetworkWait = frameTiming.networkWaitMs / frameTiming.frameCount;
    const double avgRendering = frameTiming.renderingMs / frameTiming.frameCount;
    const double avgTotal = frameTiming.totalMs / frameTiming.frameCount;
    const double avgFps = avgTotal > 0.0 ? 1000.0 / avgTotal : 0.0;
    const double maxFps = frameTiming.maxTotalMs > 0.0 ? 1000.0 / frameTiming.maxTotalMs : 0.0;
    const double avgGameCycles = static_cast<double>(frameTiming.totalGameCycles) / frameTiming.frameCount;
    
    // Pathfinding detailed stats
    const double avgPathsPerFrame = static_cast<double>(frameTiming.totalPathsProcessed) / frameTiming.frameCount;
    const double avgPathsPerCycle = frameTiming.totalGameCycles > 0 ? 
        static_cast<double>(frameTiming.totalPathsProcessed) / frameTiming.totalGameCycles : 0.0;
    const double avgPathfindingPerCycle = frameTiming.totalGameCycles > 0 ? 
        avgPathfinding / avgGameCycles : 0.0;
    const double avgMsPerPath = frameTiming.totalPathsProcessed > 0 ? 
        avgPathfinding / avgPathsPerFrame : 0.0;

    const int mapSize = (currentGameMap != nullptr) ? currentGameMap->getSizeX() : 0;
    
    logPerformance("[Performance] === AVERAGES over %d frames ===", frameTiming.frameCount);
    logPerformance("[Performance] Map: %dx%d | Units: %d", mapSize, mapSize, frameTiming.unitCount);
    logPerformance("[Performance] FPS: %.1f | Frame: %.2fms",
        avgFps, avgTotal);
    logPerformance("[Performance] GameCycles/Frame: min=%d avg=%.1f max=%d",
        frameTiming.minGameCyclesPerFrame, avgGameCycles, frameTiming.maxGameCyclesPerFrame);
    logPerformance("[Performance] AI:         min=%.2fms avg=%.2fms max=%.2fms",
        frameTiming.minAiMs, avgAi, frameTiming.maxAiMs);
    logPerformance("[Performance] Units:      min=%.2fms avg=%.2fms max=%.2fms",
        frameTiming.minUnitsMs, avgUnits, frameTiming.maxUnitsMs);
    
    // Detailed unit breakdown
    const double avgTargeting = frameTiming.unitTargetingMs / frameTiming.frameCount;
    const double avgNavigate = frameTiming.unitNavigateMs / frameTiming.frameCount;
    const double avgMove = frameTiming.unitMoveMs / frameTiming.frameCount;
    const double avgTurn = frameTiming.unitTurnMs / frameTiming.frameCount;
    const double avgVisibility = frameTiming.unitVisibilityMs / frameTiming.frameCount;
    const double unitsTotal = avgTargeting + avgNavigate + avgMove + avgTurn + avgVisibility;
    logPerformance("[Performance]   ↳ Targeting:   %.2fms (%.1f%%)", avgTargeting, unitsTotal > 0 ? (avgTargeting/unitsTotal*100) : 0);
    logPerformance("[Performance]   ↳ Navigate:    %.2fms (%.1f%%)", avgNavigate, unitsTotal > 0 ? (avgNavigate/unitsTotal*100) : 0);
    logPerformance("[Performance]   ↳ Move:        %.2fms (%.1f%%)", avgMove, unitsTotal > 0 ? (avgMove/unitsTotal*100) : 0);
    logPerformance("[Performance]   ↳ Turn:        %.2fms (%.1f%%)", avgTurn, unitsTotal > 0 ? (avgTurn/unitsTotal*100) : 0);
    logPerformance("[Performance]   ↳ Visibility:  %.2fms (%.1f%%)", avgVisibility, unitsTotal > 0 ? (avgVisibility/unitsTotal*100) : 0);
    
    logPerformance("[Performance] Structures: min=%.2fms avg=%.2fms max=%.2fms",
        frameTiming.minStructuresMs, avgStructures, frameTiming.maxStructuresMs);
    logPerformance("[Performance] Pathfinding: min=%.2fms avg=%.2fms max=%.2fms",
        frameTiming.minPathfindingMs, avgPathfinding, frameTiming.maxPathfindingMs);
    logPerformance("[Performance] NetworkWait: min=%.2fms avg=%.2fms max=%.2fms",
        frameTiming.minNetworkWaitMs, avgNetworkWait, frameTiming.maxNetworkWaitMs);
    logPerformance("[Performance] Rendering:  min=%.2fms avg=%.2fms max=%.2fms",
        frameTiming.minRenderingMs, avgRendering, frameTiming.maxRenderingMs);
    logPerformance("[Performance] Pathfinding Detail: %.1f paths/frame | %.2f paths/cycle | %.2fms/cycle | %.2fms/path",
        avgPathsPerFrame, avgPathsPerCycle, avgPathfindingPerCycle, avgMsPerPath);
    
    // Turret scan detailed stats
    const double avgTurretScans = static_cast<double>(frameTiming.totalTurretScans) / frameTiming.frameCount;
    const double avgTurretScanMs = frameTiming.turretScanMs / frameTiming.frameCount;
    const double avgMsPerTurretScan = frameTiming.totalTurretScans > 0 ? 
        frameTiming.turretScanMs / frameTiming.totalTurretScans : 0.0;
    logPerformance("[Performance] Turret Scans: %.1f scans/frame | %.2fms total/frame | %.4fms/scan",
        avgTurretScans, avgTurretScanMs, avgMsPerTurretScan);
    logPerformance("[Performance] Turret Scan Range: min=%.2fms max=%.2fms | Peak: %d scans/frame",
        frameTiming.minTurretScanMs, frameTiming.maxTurretScanMs, frameTiming.maxTurretScansPerFrame);
    
    // Phase 1: Token/node statistics
    const double avgTokensPerFrame = frameTiming.frameCount > 0 ? 
        static_cast<double>(frameTiming.totalPathTokens) / frameTiming.frameCount : 0.0;
    logPerformance("[Performance] === TOKEN STATISTICS (Phase 1) ===");
    logPerformance("[Performance] Tokens/Frame: avg=%.1f max=%zu total=%zu",
        avgTokensPerFrame, frameTiming.maxPathTokensPerFrame, frameTiming.totalPathTokens);
    logPerformance("[Performance] Tokens/Cycle: avg=%.1f±%.1f max=%zu",
        frameTiming.pathTokensPerCycleStats.mean, 
        frameTiming.pathTokensPerCycleStats.ci95(),
        frameTiming.maxPathTokensPerCycle);
    logPerformance("[Performance] Paths/Cycle: avg=%.2f±%.2f",
        frameTiming.pathsPerCycleStats.mean,
        frameTiming.pathsPerCycleStats.ci95());
    
    // Token distribution per path
    if(frameTiming.tokensPerCompletedPathStats.sampleCount > 0) {
        logPerformance("[Performance] Tokens/CompletedPath: avg=%.1f±%.1f min=%zu max=%zu (n=%zu)",
            frameTiming.tokensPerCompletedPathStats.mean,
            frameTiming.tokensPerCompletedPathStats.ci95(),
            frameTiming.minTokensPerCompletedPath,
            frameTiming.maxTokensPerCompletedPath,
            frameTiming.tokensPerCompletedPathStats.sampleCount);
    }
    if(frameTiming.tokensPerFailedPathStats.sampleCount > 0) {
        logPerformance("[Performance] Tokens/FailedPath: avg=%.1f±%.1f min=%zu max=%zu (n=%zu)",
            frameTiming.tokensPerFailedPathStats.mean,
            frameTiming.tokensPerFailedPathStats.ci95(),
            frameTiming.minTokensPerFailedPath,
            frameTiming.maxTokensPerFailedPath,
            frameTiming.tokensPerFailedPathStats.sampleCount);
    }
    
    // Path completion rates
    const double pathCompletionRate = frameTiming.totalPathsProcessed > 0 ?
        (100.0 * (frameTiming.totalPathsProcessed - frameTiming.totalPathsFailed) / frameTiming.totalPathsProcessed) : 0.0;
    logPerformance("[Performance] Path Completion: %.1f%% (%d completed, %d failed)",
        pathCompletionRate,
        frameTiming.totalPathsProcessed - frameTiming.totalPathsFailed,
        frameTiming.totalPathsFailed);
    
    // Token histogram
    logPerformance("[Performance] Token Histogram: <512:%zu 512-1k:%zu 1k-2k:%zu 2k-4k:%zu 4k-8k:%zu 8k-16k:%zu 16k+:%zu",
        frameTiming.pathTokenHistogram[0],
        frameTiming.pathTokenHistogram[1],
        frameTiming.pathTokenHistogram[2],
        frameTiming.pathTokenHistogram[3],
        frameTiming.pathTokenHistogram[4],
        frameTiming.pathTokenHistogram[5],
        frameTiming.pathTokenHistogram[6]);
    
    // Queue and budget stats
    logPerformance("[Performance] Queue: maxDepth=%d | BudgetStarvedFrames=%d",
        frameTiming.maxPathQueueLength,
        frameTiming.pathBudgetStarvedFrames);
    
    // Phase 2: Token budget statistics
    const double tokensUsedPerCycle = frameTiming.totalGameCycles > 0 ?
        static_cast<double>(frameTiming.totalPathTokens) / frameTiming.totalGameCycles : 0.0;
    const double tokenBudgetUtilization = tokensUsedPerCycle / negotiatedBudget * 100.0;
    logPerformance("[Performance] === TOKEN BUDGET (Phase 1 - Negotiated) ===");
    logPerformance("[Performance] Budget: %zu tokens/cycle | Avg Used: %.0f (%.1f%% utilization) | Carry-Over: %zu",
        negotiatedBudget, tokensUsedPerCycle, tokenBudgetUtilization, carryOverTokens);
    logPerformance("[Performance] Token Budget Exhausted: %d times | Time Budget Exceeded: %d times (safety valve)",
        frameTiming.tokenBudgetExhaustedCount,
        frameTiming.timeBudgetExceededCount);
    
    // Token-to-time correlation
    const double tokensPerMs = avgPathfindingPerCycle > 0.0 ? 
        tokensUsedPerCycle / avgPathfindingPerCycle : 0.0;
    logPerformance("[Performance] Tokens/Ms: %.0f (measured correlation)", tokensPerMs);
    
    logPerformance("[Performance] === PEAKS (worst case) ===");
    logPerformance("[Performance] FPS: %.1f | Frame: %.2fms | AI: %.2fms | Units: %.2fms | Structures: %.2fms | Pathfinding: %.2fms | NetworkWait: %.2fms | Rendering: %.2fms",
        maxFps, frameTiming.maxTotalMs,
        frameTiming.maxAiMs, frameTiming.maxUnitsMs, frameTiming.maxStructuresMs, 
        frameTiming.maxPathfindingMs, frameTiming.maxNetworkWaitMs, frameTiming.maxRenderingMs);
    logPerformance("[Performance] Pathfinding Peaks: %d paths/frame | %d paths/cycle | %.2fms/cycle",
        frameTiming.maxPathsPerFrame, frameTiming.maxPathsPerCycle, frameTiming.maxPathfindingMsPerCycle);

    // Reset counters
    frameTiming.aiMs = 0.0;
    frameTiming.unitsMs = 0.0;
    frameTiming.structuresMs = 0.0;
    frameTiming.pathfindingMs = 0.0;
    frameTiming.networkWaitMs = 0.0;
    frameTiming.renderingMs = 0.0;
    frameTiming.totalMs = 0.0;
    frameTiming.totalGameCycles = 0;
    frameTiming.totalPathsProcessed = 0;
    frameTiming.totalTurretScans = 0;
    frameTiming.turretScanMs = 0.0;
    frameTiming.frameCount = 0;
    frameTiming.maxAiMs = 0.0;
    frameTiming.maxUnitsMs = 0.0;
    frameTiming.maxStructuresMs = 0.0;
    frameTiming.maxPathfindingMs = 0.0;
    frameTiming.maxPathfindingMsPerCycle = 0.0;
    frameTiming.maxNetworkWaitMs = 0.0;
    frameTiming.maxRenderingMs = 0.0;
    frameTiming.maxTotalMs = 0.0;
    frameTiming.maxTurretScanMs = 0.0;
    frameTiming.maxTurretScansPerFrame = 0;
    frameTiming.minTurretScanMs = 999999.0;
    frameTiming.maxGameCyclesPerFrame = 0;
    frameTiming.maxPathsPerCycle = 0;
    frameTiming.maxPathsPerFrame = 0;
    frameTiming.minGameCyclesPerFrame = 999999;
    frameTiming.minAiMs = 999999.0;
    frameTiming.minUnitsMs = 999999.0;
    frameTiming.minStructuresMs = 999999.0;
    frameTiming.minPathfindingMs = 999999.0;
    frameTiming.minNetworkWaitMs = 999999.0;
    frameTiming.minRenderingMs = 999999.0;
    
    // Reset unit breakdown
    frameTiming.unitTargetingMs = 0.0;
    frameTiming.unitNavigateMs = 0.0;
    frameTiming.unitMoveMs = 0.0;
    frameTiming.unitTurnMs = 0.0;
    frameTiming.unitVisibilityMs = 0.0;
    
    // Reset Phase 1 token stats
    frameTiming.totalPathTokens = 0;
    frameTiming.maxPathTokensPerCycle = 0;
    frameTiming.maxPathTokensPerFrame = 0;
    frameTiming.pathsPerCycleStats.reset();
    frameTiming.pathTokensPerCycleStats.reset();
    frameTiming.tokensPerCompletedPathStats.reset();
    frameTiming.tokensPerFailedPathStats.reset();
    frameTiming.minTokensPerCompletedPath = SIZE_MAX;
    frameTiming.maxTokensPerCompletedPath = 0;
    frameTiming.minTokensPerFailedPath = SIZE_MAX;
    frameTiming.maxTokensPerFailedPath = 0;
    
    // Reset Phase 2 token budget stats
    frameTiming.tokenBudgetExhaustedCount = 0;
    frameTiming.timeBudgetExceededCount = 0;
    frameTiming.pathTokenHistogram = {};
    frameTiming.maxPathQueueLength = 0;
    frameTiming.pathBudgetStarvedFrames = 0;
    frameTiming.totalPathsFailed = 0;
}

void Game::onOptions()
{
    if(bReplay == true) {
        // don't show menu
        quitGame();
    } else {
        Uint32 color = SDL2RGB(getHouseRampColor(houseToPaletteIndex[pLocalHouse->getHouseID()] + 3));
        pInGameMenu = std::make_unique<InGameMenu>((gameType == GameType::CustomMultiplayer), color);
        bMenu = true;
        pauseGame();
    }
}


void Game::onMentat()
{
    pInGameMentat = std::make_unique<MentatHelp>(pLocalHouse->getHouseID(), techLevel, gameInitSettings.getMission());
    bMenu = true;
    pauseGame();
}


GameInitSettings Game::getNextGameInitSettings()
{
    if(nextGameInitSettings.getGameType() != GameType::Invalid) {
        // return the prepared game init settings (load game or restart mission)
        return nextGameInitSettings;
    }

    switch(gameInitSettings.getGameType()) {
        case GameType::Campaign: {
            int currentMission = gameInitSettings.getMission();
            if(!won) {
                currentMission -= (currentMission >= 22) ? 1 : 3;
            }
            int nextMission = gameInitSettings.getMission();
            Uint32 alreadyPlayedRegions = gameInitSettings.getAlreadyPlayedRegions();
            if(currentMission >= -1) {
                // do map choice
                SDL_Log("Map Choice...");
                MapChoice mapChoice(gameInitSettings.getHouseID(), currentMission, alreadyPlayedRegions);
                mapChoice.showMenu();
                nextMission = mapChoice.getSelectedMission();
                alreadyPlayedRegions = mapChoice.getAlreadyPlayedRegions();
            }

            Uint32 alreadyShownTutorialHints = won ? pLocalPlayer->getAlreadyShownTutorialHints() : gameInitSettings.getAlreadyShownTutorialHints();
            return GameInitSettings(gameInitSettings, nextMission, alreadyPlayedRegions, alreadyShownTutorialHints);
        } break;

        default: {
            SDL_Log("Game::getNextGameInitClass(): Wrong gameType for next Game.");
            return GameInitSettings();
        } break;
    }
}


int Game::whatNext()
{
    if(whatNextParam != GAME_NOTHING) {
        int tmp = whatNextParam;
        whatNextParam = GAME_NOTHING;
        return tmp;
    }

    if(nextGameInitSettings.getGameType() != GameType::Invalid) {
        return GAME_LOAD;
    }

    switch(gameType) {
        case GameType::Campaign: {
            if(bQuitGame == true) {
                return GAME_RETURN_TO_MENU;
            } else if(won == true) {
                if(gameInitSettings.getMission() == 22) {
                    // there is no mission after this mission
                    whatNextParam = GAME_RETURN_TO_MENU;
                } else {
                    // there is a mission after this mission
                    whatNextParam = GAME_NEXTMISSION;
                }
                return GAME_DEBRIEFING_WIN;
            } else {
                // we need to play this mission again
                whatNextParam = GAME_NEXTMISSION;

                return GAME_DEBRIEFING_LOST;
            }
        } break;

        case GameType::Skirmish: {
            if(bQuitGame == true) {
                return GAME_RETURN_TO_MENU;
            } else if(won == true) {
                whatNextParam = GAME_RETURN_TO_MENU;
                return GAME_DEBRIEFING_WIN;
            } else {
                whatNextParam = GAME_RETURN_TO_MENU;
                return GAME_DEBRIEFING_LOST;
            }
        } break;

        case GameType::CustomGame:
        case GameType::CustomMultiplayer: {
            if(bQuitGame == true) {
                return GAME_RETURN_TO_MENU;
            } else {
                whatNextParam = GAME_RETURN_TO_MENU;
                return GAME_CUSTOM_GAME_STATS;
            }
        } break;

        default: {
            return GAME_RETURN_TO_MENU;
        } break;
    }
}


bool Game::loadSaveGame(const std::string& filename) {
    IFileStream fs;

    if(fs.open(filename) == false) {
        return false;
    }

    bool ret = loadSaveGame(fs);

    fs.close();

    return ret;
}

bool Game::loadSaveGame(InputStream& stream) {
    gameState = GameState::Loading;

    targetRequestQueue.clear();
    pendingTargetRequestIds.clear();
    pathRequestQueue.clear();
    pendingPathRequestIds.clear();

    Uint32 magicNum = stream.readUint32();
    if (magicNum != SAVEMAGIC) {
        SDL_Log("Game::loadSaveGame(): No valid savegame! Expected magic number %.8X, but got %.8X!", SAVEMAGIC, magicNum);
        return false;
    }

    Uint32 savegameVersion = stream.readUint32();
    
    // Support backward compatibility with version 9705 (pre-Original AI)
    constexpr Uint32 MINIMUM_SUPPORTED_VERSION = 9705;
    if (savegameVersion < MINIMUM_SUPPORTED_VERSION || savegameVersion > SAVEGAMEVERSION) {
        SDL_Log("Game::loadSaveGame(): No valid savegame! Expected savegame version %d-%d, but got %d!", 
                MINIMUM_SUPPORTED_VERSION, SAVEGAMEVERSION, savegameVersion);
        return false;
    }
    
    // Store version for backward-compatible loading
    this->loadedSavegameVersion = savegameVersion;

    std::string duneVersion = stream.readString();

    // Read mod info (version 9806+)
    std::string savedModName = "vanilla";
    std::string savedModChecksum = "";
    if (savegameVersion >= 9806) {
        savedModName = stream.readString();
        savedModChecksum = stream.readString();
        
        // Check if save was created with a different mod
        std::string currentModName = ModManager::instance().getActiveModName();
        std::string currentChecksum = ModManager::instance().getEffectiveChecksums().combined;
        
        if (savedModChecksum != currentChecksum) {
            SDL_Log("Game::loadSaveGame(): Save mod mismatch detected");
            SDL_Log("  Save mod: %s (checksum: %s)", savedModName.c_str(), savedModChecksum.c_str());
            SDL_Log("  Current mod: %s (checksum: %s)", currentModName.c_str(), currentChecksum.c_str());
            
            // Check if the required mod exists
            if (!ModManager::instance().modExists(savedModName)) {
                SDL_Log("Game::loadSaveGame(): Required mod '%s' not found!", savedModName.c_str());
                // For now, log warning and continue - full enforcement would require UI dialog
                SDL_Log("Game::loadSaveGame(): WARNING - Loading with different mod may cause issues");
            } else {
                SDL_Log("Game::loadSaveGame(): WARNING - Save uses mod '%s' but '%s' is active", 
                        savedModName.c_str(), currentModName.c_str());
            }
        }
    }

    // if this is a multiplayer load we need to save some information before we overwrite gameInitSettings with the settings saved in the savegame
    bool bMultiplayerLoad = (gameInitSettings.getGameType() == GameType::LoadMultiplayer);
    GameInitSettings::HouseInfoList oldHouseInfoList = gameInitSettings.getHouseInfoList();

    // read gameInitSettings
    gameInitSettings = GameInitSettings(stream);

    // read the actual house setup choosen at the beginning of the game
    Uint32 numHouseInfo = stream.readUint32();
    for(Uint32 i=0;i<numHouseInfo;i++) {
        houseInfoListSetup.push_back(GameInitSettings::HouseInfo(stream));
    }

    //read map size
    short mapSizeX = stream.readUint32();
    short mapSizeY = stream.readUint32();

    //create the new map
    currentGameMap = new Map(mapSizeX, mapSizeY);
    initializeSpatialGrid(mapSizeX, mapSizeY);

    //read GameCycleCount
    gameCycleCount = stream.readUint32();

    // read some settings
    gameType = static_cast<GameType>(stream.readSint8());
    techLevel = stream.readUint8();
    randomGen.setSeed(stream.readUint32());

    // read in the unit/structure data
    objectData.load(stream);

    //load the house(s) info
    for(int i=0; i<NUM_HOUSES; i++) {
        if (stream.readBool() == true) {
            //house in game
            house[i] = std::make_unique<House>(stream);
        }
    }

    // we have to set the local player
    if(bMultiplayerLoad) {
        // get it from the gameInitSettings that started the game (not the one saved in the savegame)
        for(const GameInitSettings::HouseInfo& houseInfo : oldHouseInfoList) {

            // find the right house
            for(int i=0;i<NUM_HOUSES;i++) {
                if((house[i] != nullptr) && (house[i]->getHouseID() == houseInfo.houseID)) {
                    // iterate over all players
                    auto& players = house[i]->getPlayerList();
                    auto playerIter = players.cbegin();
                    for(const auto& playerInfo : houseInfo.playerInfoList) {
                        if(playerInfo.playerClass == HUMANPLAYERCLASS) {
                            while(playerIter != players.cend()) {

                                const auto pHumanPlayer = dynamic_cast<HumanPlayer*>(playerIter->get());
                                if(pHumanPlayer) {
                                    // we have actually found a human player and now assign the first unused name to it
                                    unregisterPlayer(pHumanPlayer);
                                    pHumanPlayer->setPlayername(playerInfo.playerName);
                                    registerPlayer(pHumanPlayer);

                                    if(playerInfo.playerName == getLocalPlayerName()) {
                                        pLocalHouse = house[i].get();
                                        pLocalPlayer = pHumanPlayer;
                                    }

                                    ++playerIter;
                                    break;
                                } else {
                                    ++playerIter;
                                }
                            }
                        }
                    }
                }
            }
        }
    } else {
        // it is stored in the savegame, so set it up
        Uint8 localPlayerID = stream.readUint8();
        pLocalPlayer = dynamic_cast<HumanPlayer*>(getPlayerByID(localPlayerID));
        pLocalHouse = house[pLocalPlayer->getHouse()->getHouseID()].get();
    }

    debug = stream.readBool();
    bCheatsEnabled = stream.readBool();

    winFlags = stream.readUint32();
    loseFlags = stream.readUint32();

    currentGameMap->load(stream);

    //load the structures and units
    objectManager.load(stream);

    int numBullets = stream.readUint32();
    for(int i = 0; i < numBullets; i++) {
        bulletList.push_back(new Bullet(stream));
    }

    int numExplosions = stream.readUint32();
    for(int i = 0; i < numExplosions; i++) {
        explosionList.push_back(new Explosion(stream));
    }

    if(bMultiplayerLoad) {
        screenborder->adjustScreenBorderToMapsize(currentGameMap->getSizeX(), currentGameMap->getSizeY());

        screenborder->setNewScreenCenter(pLocalHouse->getCenterOfMainBase()*TILESIZE);

    } else {
        //load selection list
        selectedList = stream.readUint32Set();

        //load the screenborder info
        screenborder->adjustScreenBorderToMapsize(currentGameMap->getSizeX(), currentGameMap->getSizeY());
        screenborder->load(stream);
    }

    // load triggers
    triggerManager.load(stream);

    // CommandManager is at the very end of the file. DO NOT CHANGE THIS!
    cmdManager.load(stream);

    finished = false;

    return true;
}


bool Game::saveGame(const std::string& filename)
{
    OFileStream fs;

    if(fs.open(filename) == false) {
        SDL_Log("Game::saveGame(): %s", strerror(errno));
        currentGame->addToNewsTicker(std::string("Game NOT saved: Cannot open \"") + filename + "\".");
        return false;
    }

    fs.writeUint32(SAVEMAGIC);

    fs.writeUint32(SAVEGAMEVERSION);

    fs.writeString(VERSIONSTRING);

    // Write mod info for save compatibility (version 9806+)
    fs.writeString(ModManager::instance().getActiveModName());
    fs.writeString(ModManager::instance().getEffectiveChecksums().combined);

    // write gameInitSettings
    gameInitSettings.save(fs);

    fs.writeUint32(houseInfoListSetup.size());
    for(const GameInitSettings::HouseInfo& houseInfo : houseInfoListSetup) {
        houseInfo.save(fs);
    }

    //write the map size
    fs.writeUint32(currentGameMap->getSizeX());
    fs.writeUint32(currentGameMap->getSizeY());

    // write GameCycleCount
    fs.writeUint32(gameCycleCount);

    // write some settings
    fs.writeSint8(static_cast<Sint8>(gameType));
    fs.writeUint8(techLevel);
    fs.writeUint32(randomGen.getSeed());

    // write out the unit/structure data
    objectData.save(fs);

    //write the house(s) info
    for(int i=0; i<NUM_HOUSES; i++) {
        fs.writeBool(house[i] != nullptr);

        if(house[i] != nullptr) {
            house[i]->save(fs);
        }
    }

    if(gameInitSettings.getGameType() != GameType::CustomMultiplayer) {
        fs.writeUint8(pLocalPlayer->getPlayerID());
    }

    fs.writeBool(debug);
    fs.writeBool(bCheatsEnabled);

    fs.writeUint32(winFlags);
    fs.writeUint32(loseFlags);

    currentGameMap->save(fs);

    // save the structures and units
    objectManager.save(fs);

    fs.writeUint32(bulletList.size());
    for(const Bullet* pBullet : bulletList) {
        pBullet->save(fs);
    }

    fs.writeUint32(explosionList.size());
    for(const Explosion* pExplosion : explosionList) {
        pExplosion->save(fs);
    }

    if(gameInitSettings.getGameType() != GameType::CustomMultiplayer) {
        // save selection lists

        // write out selected units list
        fs.writeUint32Set(selectedList);

        // write the screenborder info
        screenborder->save(fs);
    }

    // save triggers
    triggerManager.save(fs);

    // CommandManager is at the very end of the file. DO NOT CHANGE THIS!
    cmdManager.save(fs);

    fs.close();

    return true;
}


void Game::saveObject(OutputStream& stream, ObjectBase* obj) const
{
    if(obj == nullptr)
        return;

    stream.writeUint32(obj->getItemID());
    obj->save(stream);
}


ObjectBase* Game::loadObject(InputStream& stream, Uint32 objectID)
{
    Uint32 itemID;

    itemID = stream.readUint32();

    ObjectBase* newObject = ObjectBase::loadObject(stream, itemID, objectID);
    if(newObject == nullptr) {
        THROW(std::runtime_error, "Error while loading an object!");
    }

    return newObject;
}


void Game::selectAll(const std::set<Uint32>& aList)
{
    for(Uint32 objectID : aList) {
        objectManager.getObject(objectID)->setSelected(true);
    }
}

void Game::setAttackModeOfSelection(ATTACKMODE newAttackMode) {
    clearQueuedOrdersOfSelection();
    UnitBase* pLastUnit = nullptr;
    for(Uint32 objectID : selectedList) {
        UnitBase* pUnit = dynamic_cast<UnitBase*>(objectManager.getObject(objectID));
        if((pUnit != nullptr) && (pUnit->getOwner() == pLocalHouse) && pUnit->isRespondable()) {
            pUnit->handleSetAttackModeClick(newAttackMode);
            pLastUnit = pUnit;
        }
    }
    if(pLastUnit != nullptr) {
        pLastUnit->playConfirmSound();
    }
}

void Game::deploySelectedMCVs() {
    for(Uint32 objectID : selectedList) {
        MCV* pMCV = dynamic_cast<MCV*>(objectManager.getObject(objectID));
        if((pMCV != nullptr) && (pMCV->getOwner() == pLocalHouse)) {
            pMCV->handleDeployClick();
        }
    }
}

void Game::destructSelectedDevastators() {
    for(Uint32 objectID : selectedList) {
        Devastator* pDevastator = dynamic_cast<Devastator*>(objectManager.getObject(objectID));
        if((pDevastator != nullptr) && (pDevastator->getOwner() == pLocalHouse)) {
            pDevastator->handleStartDevastateClick();
        }
    }
}

void Game::selectAllOrnithopters()
{
    std::set<Uint32> ornithopterIDs;
    Coord summedPosition;

    for(UnitBase* pUnit : unitList) {
        if((pUnit->getOwner() == pLocalHouse) &&
           (pUnit->getItemID() == Unit_Ornithopter) &&
           pUnit->isRespondable()) {
            ornithopterIDs.insert(pUnit->getObjectID());
            summedPosition += pUnit->getLocation();
        }
    }

    if(ornithopterIDs.empty()) {
        return;
    }

    unselectAll(selectedList);
    selectedList.clear();

    for(Uint32 objectID : ornithopterIDs) {
        ObjectBase* pObject = objectManager.getObject(objectID);
        if(pObject != nullptr) {
            pObject->setSelected(true);
            selectedList.insert(objectID);
        }
    }

    selectionChanged();
    currentCursorMode = CursorMode_Normal;

    Coord averagePosition = summedPosition / static_cast<int>(ornithopterIDs.size());
    screenborder->setNewScreenCenter(averagePosition * TILESIZE);
}


void Game::unselectAll(const std::set<Uint32>& aList)
{
    for(Uint32 objectID : aList) {
        objectManager.getObject(objectID)->setSelected(false);
    }
}

void Game::selectGroup(int selectListIndex, bool bAdd) {
    // select control group selectListIndex (0 = key 1); bAdd = add to the current selection (shift)
    if(selectListIndex < 0 || selectListIndex >= NUMSELECTEDLISTS) {
        return;
    }
    std::set<Uint32>& groupList = pLocalPlayer->getGroupList(selectListIndex);

    // find out if we are choosing a group with all items already selected
    bool bEverythingWasSelected = (selectedList.size() == groupList.size());
    Coord averagePosition;
    for(Uint32 objectID : groupList) {
        ObjectBase* pObject = objectManager.getObject(objectID);
        bEverythingWasSelected = bEverythingWasSelected && pObject->isSelected();
        averagePosition += pObject->getLocation();
    }

    if(groupList.empty() == false) {
        averagePosition /= groupList.size();
    }


    if(bAdd) {
        // we add the items from this list to the list of selected items
    } else {
        // we replace the list of the selected items with the items from this list
        unselectAll(selectedList);
        selectedList.clear();
        currentGame->selectionChanged();
    }

    // now we add the selected items
    for(Uint32 objectID : groupList) {
        ObjectBase* pObject = objectManager.getObject(objectID);
        if(pObject->getOwner() == pLocalHouse) {
            pObject->setSelected(true);
            selectedList.insert(pObject->getObjectID());
            currentGame->selectionChanged();
        }
    }

    if(bEverythingWasSelected && (groupList.empty() == false)) {
        // we center around the newly selected units/structures
        screenborder->setNewScreenCenter(averagePosition*TILESIZE);
    }

}

void Game::onReceiveSelectionList(const std::string& name, const std::set<Uint32>& newSelectionList, int groupListIndex)
{
    HumanPlayer* pHumanPlayer = dynamic_cast<HumanPlayer*>(getPlayerByName(name));

    if(pHumanPlayer == nullptr) {
        return;
    }

    if(groupListIndex == -1) {
        // the other player controlling the same house has selected some units

        if(pHumanPlayer->getHouse() != pLocalHouse) {
            return;
        }

        for(Uint32 objectID : selectedByOtherPlayerList) {
            ObjectBase* pObject = objectManager.getObject(objectID);
            if(pObject != nullptr) {
                pObject->setSelectedByOtherPlayer(false);
            }
        }

        selectedByOtherPlayerList = newSelectionList;

        for(Uint32 objectID : selectedByOtherPlayerList) {
            ObjectBase* pObject = objectManager.getObject(objectID);
            if(pObject != nullptr) {
                pObject->setSelectedByOtherPlayer(true);
            }
        }
    } else {
        // some other player has assigned a number to a list of units
        pHumanPlayer->setGroupList(groupListIndex, newSelectionList);
    }
}

void Game::onPeerDisconnected(const std::string& name, bool bHost, int cause) {
    pInterface->getChatManager().addInfoMessage(name + " disconnected!");
    
    // CRITICAL: Clear all client stats when ANY peer disconnects
    // Active clients will re-register at the next interval (< 375 cycles)
    // This is simpler and safer than trying to map player name → clientId
    if(pNetworkManager != nullptr && pNetworkManager->isServer()) {
        const size_t removedCount = clientStats.size();
        clientStats.clear();
        
        SDL_Log("[PathBudget HOST] Player '%s' disconnected - cleared all client stats (%zu entries)",
                name.c_str(), removedCount);
        SDL_Log("[PathBudget HOST] Active clients will re-register at next interval (< 375 cycles)");
        logPerformance("[PathBudget] Cycle %d: Cleared %zu client stats due to disconnect (%s) - active clients will re-register",
                gameCycleCount, removedCount, name.c_str());
    }
}

void Game::setGameWon() {
    if(!bQuitGame && !finished) {
        won = true;
        finished = true;
        finishedLevelCycle = gameCycleCount;  // MULTIPLAYER FIX (Issue #9): Use cycle count
        soundPlayer->playVoice(YourMissionIsComplete,pLocalHouse->getHouseID());
    }
}


void Game::setGameLost() {
    if(!bQuitGame && !finished) {
        won = false;
        finished = true;
        finishedLevelCycle = gameCycleCount;  // MULTIPLAYER FIX (Issue #9): Use cycle count
        soundPlayer->playVoice(YouHaveFailedYourMission,pLocalHouse->getHouseID());
    }
}


bool Game::onRadarClick(Coord worldPosition, bool bRightMouseButton, bool bDrag) {
    if(bRightMouseButton) {

        if(handleSelectedObjectsActionClick(worldPosition.x / TILESIZE, worldPosition.y / TILESIZE)) {
            indicatorFrame = 0;
            indicatorPosition = worldPosition;
        }

        return false;
    } else {

        if(bDrag) {
            screenborder->setNewScreenCenter(worldPosition);
            return true;
        } else {

            switch(currentCursorMode) {
                case CursorMode_Attack: {
                    handleSelectedObjectsAttackClick(worldPosition.x / TILESIZE, worldPosition.y / TILESIZE);
                    return false;
                } break;

                case CursorMode_Move: {
                    handleSelectedObjectsMoveClick(worldPosition.x / TILESIZE, worldPosition.y / TILESIZE);
                    return false;
                } break;

                case CursorMode_Capture: {
                    handleSelectedObjectsCaptureClick(worldPosition.x / TILESIZE, worldPosition.y / TILESIZE);
                    return false;
                } break;

                case CursorMode_CarryallDrop: {
                    handleSelectedObjectsRequestCarryallDropClick(worldPosition.x / TILESIZE, worldPosition.y / TILESIZE);
                    return false;
                } break;

                case CursorMode_Normal:
                default: {
                    screenborder->setNewScreenCenter(worldPosition);
                    return true;
                } break;
            }
        }
    }
}


bool Game::isOnRadarView(int mouseX, int mouseY) const {
    return pInterface->getRadarView().isOnRadar(mouseX - (sideBarPos.x + SIDEBAR_COLUMN_WIDTH), mouseY - sideBarPos.y);
}


void Game::handleChatInput(SDL_KeyboardEvent& keyboardEvent) {
    if(keyboardEvent.key == SDLK_ESCAPE) {
        chatMode = false;
    } else if(keyboardEvent.key == SDLK_RETURN) {
        if(typingChatMessage.length() > 0) {
            unsigned char md5sum[16];

            md5((const unsigned char*) typingChatMessage.c_str(), typingChatMessage.size(), md5sum);

            std::stringstream md5stream;
            md5stream << std::setfill('0') << std::hex << std::uppercase << "0x";
            for(int i=0;i<16;i++) {
                md5stream << std::setw(2) << (int) md5sum[i];
            }

            const std::string md5string = md5stream.str();

            if((bCheatsEnabled == false) && (md5string == "0xB8766C8EC7A61036B69893FC17AAF21E")) {
                bCheatsEnabled = true;
                pInterface->getChatManager().addInfoMessage("Cheat mode enabled");
            } else if((bCheatsEnabled == true) && (md5string == "0xB8766C8EC7A61036B69893FC17AAF21E")) {
                pInterface->getChatManager().addInfoMessage("Cheat mode already enabled");
            } else if((bCheatsEnabled == true) && (md5string == "0x57583291CB37F8167EDB0611D8D19E58")) {
                if (gameType != GameType::CustomMultiplayer) {
                    pInterface->getChatManager().addInfoMessage("You win this game");
                    setGameWon();
                }
            } else if((bCheatsEnabled == true) && (md5string == "0x1A12BE3DBE54C5A504CAA6EE9782C1C8")) {
                if(debug == true) {
                    pInterface->getChatManager().addInfoMessage("You are already in debug mode");
                } else if (gameType != GameType::CustomMultiplayer) {
                    pInterface->getChatManager().addInfoMessage("Debug mode enabled");
                    debug = true;
                }
            } else if((bCheatsEnabled == true) && (md5string == "0x54F68155FC64A5BC66DCD50C1E925C0B")) {
                if(debug == false) {
                    pInterface->getChatManager().addInfoMessage("You are not in debug mode");
                } else if (gameType != GameType::CustomMultiplayer) {
                    pInterface->getChatManager().addInfoMessage("Debug mode disabled");
                    debug = false;
                }
            } else if((bCheatsEnabled == true) && (md5string == "0xCEF1D26CE4B145DE985503CA35232ED8")) {
                if (gameType != GameType::CustomMultiplayer) {
                    pInterface->getChatManager().addInfoMessage("You got some credits");
                    pLocalHouse->returnCredits(10000);
                }
            } else if(md5string == "0x05362BF626E467A93FFE6FF0D8A899E3") {
                // Toggle immortality cheat (muaddib) - works in single-player only, no cheat mode required
                if (gameType != GameType::CustomMultiplayer && gameType != GameType::LoadMultiplayer) {
                    bool currentState = gameInitSettings.getGameOptions().immortalHumanPlayer;
                    gameInitSettings.setImmortalHumanPlayer(!currentState);
                    if(!currentState) {
                        pInterface->getChatManager().addInfoMessage("God mode: Immortality enabled");
                    } else {
                        pInterface->getChatManager().addInfoMessage("God mode: Immortality disabled");
                    }
                }
            } else {
                if(pNetworkManager != nullptr) {
                    pNetworkManager->sendChatMessage(typingChatMessage);
                }
                pInterface->getChatManager().addChatMessage(getLocalPlayerName(), typingChatMessage);
            }
        }

        chatMode = false;
    } else if(keyboardEvent.key == SDLK_BACKSPACE) {
        if(typingChatMessage.length() > 0) {
            typingChatMessage = utf8Substr(typingChatMessage, 0, utf8Length(typingChatMessage) - 1);
        }
    }
}


void Game::handleKeyInput(SDL_KeyboardEvent& keyboardEvent) {
    // with a builder selected, the left hand block of keys orders from its build grid (Shift = 5 at once like Shift+click)
    if(((keyboardEvent.mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI)) == 0) && (pInterface != nullptr)
        && pInterface->handleBuildHotkey(keyboardEvent.scancode)) {
        return;
    }

    switch(keyboardEvent.key) {

        case SDLK_0: {
            //if ctrl and 0 remove selected units from all groups
            if(SDL_GetModState() & SDL_KMOD_CTRL) {
                for(Uint32 objectID : selectedList) {
                    ObjectBase* pObject = objectManager.getObject(objectID);
                    pObject->setSelected(false);
                    pObject->removeFromSelectionLists();
                    for(int i=0; i < NUMSELECTEDLISTS; i++) {
                        pLocalPlayer->getGroupList(i).erase(objectID);
                    }
                }
                selectedList.clear();
                currentGame->selectionChanged();
                currentCursorMode = CursorMode_Normal;
            } else {
                for(Uint32 objectID : selectedList) {
                    objectManager.getObject(objectID)->setSelected(false);
                }
                selectedList.clear();
                currentGame->selectionChanged();
                currentCursorMode = CursorMode_Normal;
            }
        } break;

        case SDLK_1:
        case SDLK_2:
        case SDLK_3:
        case SDLK_4:
        case SDLK_5:
        case SDLK_6:
        case SDLK_7:
        case SDLK_8:
        case SDLK_9: {
            //for SDLK_1 to SDLK_9 select group with that number, if ctrl create group from selected obj
            int selectListIndex = keyboardEvent.key - SDLK_1;

            if(SDL_GetModState() & SDL_KMOD_CTRL) {
                pLocalPlayer->setGroupList(selectListIndex, selectedList);

                pInterface->updateObjectInterface();
            } else {
                selectGroup(selectListIndex, (SDL_GetModState() & SDL_KMOD_SHIFT) != 0);
            }
            currentCursorMode = CursorMode_Normal;
        } break;

        case SDLK_KP_MINUS:
        case SDLK_MINUS: {
            if(gameType != GameType::CustomMultiplayer) {
                settings.gameOptions.gameSpeed = std::min(settings.gameOptions.gameSpeed+1,GAMESPEED_MAX);
                INIFile myINIFile(getConfigFilepath());
                myINIFile.setIntValue("Game Options","Game Speed", settings.gameOptions.gameSpeed);
                myINIFile.saveChangesTo(getConfigFilepath());
                currentGame->addToNewsTicker(fmt::sprintf(_("Game speed") + ": %d", settings.gameOptions.gameSpeed));
            }
        } break;

        case SDLK_KP_PLUS:
        case SDLK_PLUS:
        case SDLK_EQUALS: {
            if(gameType != GameType::CustomMultiplayer) {
                settings.gameOptions.gameSpeed = std::max(settings.gameOptions.gameSpeed-1,GAMESPEED_MIN);
                INIFile myINIFile(getConfigFilepath());
                myINIFile.setIntValue("Game Options","Game Speed", settings.gameOptions.gameSpeed);
                myINIFile.saveChangesTo(getConfigFilepath());
                currentGame->addToNewsTicker(fmt::sprintf(_("Game speed") + ": %d", settings.gameOptions.gameSpeed));
            }
        } break;

        case SDLK_C: {
            //set object to capture
            setCursorMode(CursorMode_Capture);
        } break;

        case SDLK_A: {
            //set object to attack
            setCursorMode(CursorMode_Attack);
        } break;

        case SDLK_T: {
            bShowTime = !bShowTime;
        } break;

        // unit modes and commands of the HD command grid (HUD variant A); they work in the classic look too
        case SDLK_W: {
            setAttackModeOfSelection(GUARD);
        } break;

        case SDLK_E: {
            setAttackModeOfSelection(AREAGUARD);
        } break;

        case SDLK_S: {
            setAttackModeOfSelection(STOP);
        } break;

        case SDLK_B: {
            setAttackModeOfSelection(AMBUSH);
        } break;

        case SDLK_J: {
            setAttackModeOfSelection(HUNT);
        } break;

        case SDLK_V: {
            setAttackModeOfSelection(RETREAT);
        } break;

        case SDLK_Q: {
            deploySelectedMCVs();
        } break;

        case SDLK_K: {
            if(SDL_GetModState() & SDL_KMOD_CTRL) {
                destructSelectedDevastators();
            }
        } break;

        case SDLK_ESCAPE: {
            onOptions();
        } break;

        case SDLK_F1: {
            setZoomLevel(0);
        } break;

        case SDLK_F2: {
            setZoomLevel(1);
        } break;

        case SDLK_F3: {
            setZoomLevel(2);
        } break;

        case SDLK_F4: {
            // skip a 30 seconds
            if(gameType != GameType::CustomMultiplayer || bReplay) {
                skipToGameCycle = gameCycleCount + (10*1000)/GAMESPEED_DEFAULT;
            }
        } break;

        case SDLK_F5: {
            // skip a 30 seconds
            if(gameType != GameType::CustomMultiplayer || bReplay) {
                skipToGameCycle = gameCycleCount + (30*1000)/GAMESPEED_DEFAULT;
            }
        } break;

        case SDLK_F6: {
            // skip 2 minutes
            if(gameType != GameType::CustomMultiplayer || bReplay) {
                skipToGameCycle = gameCycleCount + (120*1000)/GAMESPEED_DEFAULT;
            }
        } break;

        case SDLK_F8: {
            // a held key must not switch back and forth (and rewrite the config file every time)
            if(keyboardEvent.repeat == 0) {
                toggleHDGraphics();
            }
        } break;

        case SDLK_F9: {
            // HD look: overview of all hotkeys (labelled after the keyboard layout)
            if(HDUI::get() != nullptr) {
                bShowHotkeys = !bShowHotkeys;
            }
        } break;

        case SDLK_F10: {
            soundPlayer->toggleSound();
        } break;

        case SDLK_F11: {
            musicPlayer->toggleSound();
        } break;

        case SDLK_F12: {
            bShowFPS = !bShowFPS;
        } break;

        case SDLK_O: {
            if((SDL_GetModState() & (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI)) == 0) {
                selectAllOrnithopters();
            }
        } break;

        case SDLK_M: {
            //set object to move
            setCursorMode(CursorMode_Move);
        } break;

        case SDLK_G: {
            // select next construction yard
            std::set<Uint32> itemIDs;
            itemIDs.insert(Structure_ConstructionYard);
            selectNextStructureOfType(itemIDs);
        } break;

        case SDLK_F: {
            // select next factory
            std::set<Uint32> itemIDs;
            itemIDs.insert(Structure_Barracks);
            itemIDs.insert(Structure_WOR);
            itemIDs.insert(Structure_LightFactory);
            itemIDs.insert(Structure_HeavyFactory);
            itemIDs.insert(Structure_HighTechFactory);
            itemIDs.insert(Structure_StarPort);
            selectNextStructureOfType(itemIDs);
        } break;

        case SDLK_P: {
            if(SDL_GetModState() & SDL_KMOD_CTRL) {
                // fall through to SDLK_PRINT
            } else {
                // Place structure
                if(selectedList.size() == 1) {
                    ConstructionYard* pConstructionYard = dynamic_cast<ConstructionYard*>(objectManager.getObject(*selectedList.begin()));
                    if(pConstructionYard != nullptr) {
                        if(currentCursorMode == CursorMode_Placing) {
                            setCursorMode(CursorMode_Normal);
                        } else if(pConstructionYard->isWaitingToPlace()) {
                            setCursorMode(CursorMode_Placing);
                        }
                    }
                }

                break;  // do not fall through
            }

        } // fall through

        case SDLK_PRINTSCREEN:
        case SDLK_SYSREQ: {
            if(SDL_GetModState() & SDL_KMOD_SHIFT) {
                takePeriodicalScreenshots = !takePeriodicalScreenshots;
            } else {
                takeScreenshot();
            }
        } break;

        case SDLK_H: {
            clearQueuedOrdersOfSelection();
            for(Uint32 objectID : selectedList) {
                ObjectBase* pObject = objectManager.getObject(objectID);
                if(pObject->getItemID() == Unit_Harvester) {
                    static_cast<Harvester*>(pObject)->handleReturnClick();
                }
            }
        } break;


        case SDLK_R: {
            clearQueuedOrdersOfSelection();
            for(Uint32 objectID : selectedList) {
                ObjectBase* pObject = objectManager.getObject(objectID);
                if(pObject->isAStructure()) {
                    static_cast<StructureBase*>(pObject)->handleRepairClick();
                } else if(pObject->isAGroundUnit() && pObject->getHealth() < pObject->getMaxHealth()) {
                    static_cast<GroundUnit*>(pObject)->handleSendToRepairClick();
                }
            }
        } break;


        case SDLK_D: {
            setCursorMode(CursorMode_CarryallDrop);
        } break;

        case SDLK_U: {
            for(Uint32 objectID : selectedList) {
                ObjectBase* pObject = objectManager.getObject(objectID);
                if(pObject->isABuilder()) {
                    BuilderBase* pBuilder = static_cast<BuilderBase*>(pObject);
                    if(pBuilder->getHealth() >= pBuilder->getMaxHealth() && pBuilder->isAllowedToUpgrade()) {
                        pBuilder->handleUpgradeClick();
                    }
                }
            }
        } break;

        case SDLK_RETURN: {
            if(SDL_GetModState() & FULLSCREEN_KEY_MODS) {
                toogleFullscreen();
            } else {
                typingChatMessage = "";
                chatMode = true;
            }
        } break;

        case SDLK_TAB: {
            if(SDL_GetModState() & SDL_KMOD_ALT) {
                SDL_MinimizeWindow(window);
            }
        } break;

        case SDLK_SPACE: {
            bool isMultiplayer = (gameType == GameType::CustomMultiplayer);

            if(bPause) {
                resumeGame();
                const std::string message = _("Game resumed!");
                pInterface->getChatManager().addInfoMessage(message);
                if(isMultiplayer && pNetworkManager != nullptr) {
                    pNetworkManager->sendChatMessage(message);
                }
            } else {
                pauseGame();
                const std::string message = _("Game paused!");
                pInterface->getChatManager().addInfoMessage(message);
                if(isMultiplayer && pNetworkManager != nullptr) {
                    pNetworkManager->sendChatMessage(message);
                }
            }
        } break;

        default: {
        } break;
    }
}


bool Game::handlePlacementClick(int xPos, int yPos) {
    BuilderBase* pBuilder = nullptr;

    if(selectedList.size() == 1) {
        pBuilder = dynamic_cast<BuilderBase*>(objectManager.getObject(*selectedList.begin()));
    }

    if(!pBuilder) {
        return false;
    }

    int placeItem = pBuilder->getCurrentProducedItem();
    Coord structuresize = getStructureSize(placeItem);

            if(placeItem == Structure_Slab1) {
            if((currentGameMap->isWithinBuildRange(xPos, yPos, pBuilder->getOwner()))
                && (currentGameMap->okayToPlaceStructure(xPos, yPos, 1, 1, false, pBuilder->getOwner()))
                && (currentGameMap->getTile(xPos, yPos)->isConcrete() == false)) {
                getCommandManager().addCommand(Command(pLocalPlayer->getPlayerID(), CMD_PLACE_STRUCTURE,pBuilder->getObjectID(), xPos, yPos));
                //the user has tried to place and has been successful
                soundPlayer->playSound(Sound_PlaceStructure);
                setCursorMode(CursorMode_Normal);
                return true;
        } else {
            //the user has tried to place but clicked on impossible point
            currentGame->addToNewsTicker(_("@DUNE.ENG|135#Cannot place slab here."));
            soundPlayer->playSound(Sound_InvalidAction);    //can't place noise
            return false;
        }
    } else if(placeItem == Structure_Slab4) {
        if( (currentGameMap->isWithinBuildRange(xPos, yPos, pBuilder->getOwner()) || currentGameMap->isWithinBuildRange(xPos+1, yPos, pBuilder->getOwner())
                || currentGameMap->isWithinBuildRange(xPos+1, yPos+1, pBuilder->getOwner()) || currentGameMap->isWithinBuildRange(xPos, yPos+1, pBuilder->getOwner()))
            && ((currentGameMap->okayToPlaceStructure(xPos, yPos, 1, 1, false, pBuilder->getOwner())
                || currentGameMap->okayToPlaceStructure(xPos+1, yPos, 1, 1, false, pBuilder->getOwner())
                || currentGameMap->okayToPlaceStructure(xPos+1, yPos+1, 1, 1, false, pBuilder->getOwner())
                || currentGameMap->okayToPlaceStructure(xPos, yPos, 1, 1+1, false, pBuilder->getOwner())))
            && ((currentGameMap->getTile(xPos, yPos)->isConcrete() == false) || (currentGameMap->getTile(xPos+1, yPos)->isConcrete() == false)
                || (currentGameMap->getTile(xPos, yPos+1)->isConcrete() == false) || (currentGameMap->getTile(xPos+1, yPos+1)->isConcrete() == false)) ) {

            getCommandManager().addCommand(Command(pLocalPlayer->getPlayerID(), CMD_PLACE_STRUCTURE,pBuilder->getObjectID(), xPos, yPos));
            //the user has tried to place and has been successful
            soundPlayer->playSound(Sound_PlaceStructure);
            setCursorMode(CursorMode_Normal);
            return true;
        } else {
            //the user has tried to place but clicked on impossible point
            currentGame->addToNewsTicker(_("@DUNE.ENG|135#Cannot place slab here."));
            soundPlayer->playSound(Sound_InvalidAction);    //can't place noise
            return false;
        }
    } else {
        if(currentGameMap->okayToPlaceStructure(xPos, yPos, structuresize.x, structuresize.y, false, pBuilder->getOwner())) {
            getCommandManager().addCommand(Command(pLocalPlayer->getPlayerID(), CMD_PLACE_STRUCTURE,pBuilder->getObjectID(), xPos, yPos));
            //the user has tried to place and has been successful
            soundPlayer->playSound(Sound_PlaceStructure);
            setCursorMode(CursorMode_Normal);
            return true;
        } else {
            //the user has tried to place but clicked on impossible point
            currentGame->addToNewsTicker(fmt::sprintf(_("@DUNE.ENG|134#Cannot place %%s here."), resolveItemName(placeItem)));
            soundPlayer->playSound(Sound_InvalidAction);    //can't place noise

            // is this building area only blocked by units?
            if(currentGameMap->okayToPlaceStructure(xPos, yPos, structuresize.x, structuresize.y, false, pBuilder->getOwner(), true)) {
                // then we try to move all units outside the building area

                // generate a independent temporal random number generator as we are in input handling code (and outside game logic code)
                Random tempRandomGen(getGameCycleCount());

                for(int y = yPos; y < yPos + structuresize.y; y++) {
                    for(int x = xPos; x < xPos + structuresize.x; x++) {
                        Tile* pTile = currentGameMap->getTile(x,y);
                        if(pTile->hasANonInfantryGroundObject()) {
                            ObjectBase* pObject = pTile->getNonInfantryGroundObject();
                            if(pObject->isAUnit() && pObject->getOwner() == pBuilder->getOwner()) {
                                UnitBase* pUnit = static_cast<UnitBase*>(pObject);
                                Coord newDestination = currentGameMap->findDeploySpot(pUnit, Coord(xPos, yPos), tempRandomGen, pUnit->getLocation(), structuresize);
                                pUnit->handleMoveClick(newDestination.x, newDestination.y);
                            }
                        } else if(pTile->hasInfantry()) {
                            for(Uint32 objectID : pTile->getInfantryList()) {
                                InfantryBase* pInfantry = dynamic_cast<InfantryBase*>(getObjectManager().getObject(objectID));
                                if((pInfantry != nullptr) && (pInfantry->getOwner() == pBuilder->getOwner())) {
                                    Coord newDestination = currentGameMap->findDeploySpot(pInfantry, Coord(xPos, yPos), tempRandomGen, pInfantry->getLocation(), structuresize);
                                    pInfantry->handleMoveClick(newDestination.x, newDestination.y);
                                }
                            }
                        }
                    }
                }
            }

            return false;
        }
    }
}


bool Game::handleSelectedObjectsAttackClick(int xPos, int yPos) {
    UnitBase* pResponder = nullptr;
    for(Uint32 objectID : selectedList) {
        ObjectBase* pObject = objectManager.getObject(objectID);
        House* pOwner = pObject->getOwner();
        if(pObject->isAUnit() && (pOwner == pLocalHouse) && pObject->isRespondable()) {
            pResponder = static_cast<UnitBase*>(pObject);
            queueOrIssueOrder(pResponder, QueuedOrderKind::Attack, xPos, yPos);
        } else if((pObject->getItemID() == Structure_Palace) && ((pOwner->getHouseID() == HOUSE_HARKONNEN) || (pOwner->getHouseID() == HOUSE_SARDAUKAR))) {
            Palace* pPalace = static_cast<Palace*>(pObject);
            if(pPalace->isSpecialWeaponReady()) {
                pPalace->handleDeathhandClick(xPos, yPos);
            }
        }
    }

    setCursorMode(CursorMode_Normal);
    if(pResponder) {
        pResponder->playConfirmSound();
        return true;
    } else {
        return false;
    }
}

bool Game::handleSelectedObjectsMoveClick(int xPos, int yPos) {
    UnitBase* pResponder = nullptr;

    for(Uint32 objectID : selectedList) {
        ObjectBase* pObject = objectManager.getObject(objectID);
        if (pObject->isAUnit() && (pObject->getOwner() == pLocalHouse) && pObject->isRespondable()) {
            pResponder = static_cast<UnitBase*>(pObject);
            queueOrIssueOrder(pResponder, QueuedOrderKind::Move, xPos, yPos);
        }
    }

    setCursorMode(CursorMode_Normal);
    if(pResponder) {
        pResponder->playConfirmSound();
        return true;
    } else {
        return false;
    }
}

/**
    New method for transporting units quickly using carryalls
**/
bool Game::handleSelectedObjectsRequestCarryallDropClick(int xPos, int yPos) {

    UnitBase* pResponder = nullptr;

    /*
        If manual carryall mode isn't enabled then turn this off...
    */
    if(!getGameInitSettings().getGameOptions().manualCarryallDrops) {
        setCursorMode(CursorMode_Normal);
        return false;
    }

    for(Uint32 objectID : selectedList) {
        ObjectBase* pObject = objectManager.getObject(objectID);
        if (pObject->isAGroundUnit() && (pObject->getOwner() == pLocalHouse) && pObject->isRespondable()) {
            pResponder = static_cast<UnitBase*>(pObject);
            unitOrderQueues.erase(objectID);
            pResponder->handleRequestCarryallDropClick(xPos,yPos);
        }
    }

    setCursorMode(CursorMode_Normal);
    if(pResponder) {
        pResponder->playConfirmSound();
        return true;
    } else {
        return false;
    }
}



bool Game::handleSelectedObjectsCaptureClick(int xPos, int yPos) {
    Tile* pTile = currentGameMap->getTile(xPos, yPos);

    if(pTile == nullptr) {
        return false;
    }

    StructureBase* pStructure = dynamic_cast<StructureBase*>(pTile->getGroundObject());
    if((pStructure != nullptr) && (pStructure->canBeCaptured()) && (pStructure->getOwner()->getTeamID() != pLocalHouse->getTeamID())) {
        InfantryBase* pResponder = nullptr;

        for(Uint32 objectID : selectedList) {
            ObjectBase* pObject = objectManager.getObject(objectID);
            if (pObject->isInfantry() && (pObject->getOwner() == pLocalHouse) && pObject->isRespondable()) {
                pResponder = static_cast<InfantryBase*>(pObject);
                unitOrderQueues.erase(objectID);
                pResponder->handleCaptureClick(xPos,yPos);
            }
        }

        setCursorMode(CursorMode_Normal);
        if(pResponder) {
            pResponder->playConfirmSound();
            return true;
        } else {
            return false;
        }
    }

    return false;
}


bool Game::handleSelectedObjectsActionClick(int xPos, int yPos) {
    //let unit handle right click on map or target
    ObjectBase  *pResponder = nullptr;
    for(Uint32 objectID : selectedList) {
        ObjectBase* pObject = objectManager.getObject(objectID);
        if(pObject->getOwner() == pLocalHouse && pObject->isRespondable()) {
            if(pObject->isAUnit()) {
                queueOrIssueOrder(static_cast<UnitBase*>(pObject), QueuedOrderKind::Action, xPos, yPos);
            } else {
                pObject->handleActionClick(xPos, yPos);
            }

            //if this object obey the command
            if((pResponder == nullptr) && pObject->isRespondable())
                pResponder = pObject;
        }
    }

    if(pResponder) {
        pResponder->playConfirmSound();
        return true;
    } else {
        return false;
    }
}


void Game::takeScreenshot() const {
    std::string screenshotFilename;
    int i = 1;
    do {
        screenshotFilename = "Screenshot" + std::to_string(i) + ".png";
        i++;
    } while(existsFile(screenshotFilename) == true);

    sdl2::surface_ptr pCurrentScreen = renderReadSurface(renderer);
    SavePNG(pCurrentScreen.get(), screenshotFilename.c_str());
    currentGame->addToNewsTicker(_("Screenshot saved") + ": '" + screenshotFilename + "'");
}


void Game::selectNextStructureOfType(const std::set<Uint32>& itemIDs) {
    bool bSelectNext = true;

    if(selectedList.size() == 1) {
        ObjectBase* pObject = getObjectManager().getObject(*selectedList.begin());
        if((pObject != nullptr) && (itemIDs.count(pObject->getItemID()) == 1)) {
            bSelectNext = false;
        }
    }

    StructureBase* pStructure2Select = nullptr;

    for(StructureBase* pStructure : structureList) {
        if(bSelectNext) {
            if( (itemIDs.count(pStructure->getItemID()) == 1) && (pStructure->getOwner() == pLocalHouse) ) {
                pStructure2Select = pStructure;
                break;
            }
        } else {
            if(selectedList.size() == 1 && pStructure->isSelected()) {
                bSelectNext = true;
            }
        }
    }

    if(pStructure2Select == nullptr) {
        // start over at the beginning
        for(StructureBase* pStructure : structureList) {
            if( (itemIDs.count(pStructure->getItemID()) == 1) && (pStructure->getOwner() == pLocalHouse) && !pStructure->isSelected() ) {
                pStructure2Select = pStructure;
                break;
            }
        }
    }

    if(pStructure2Select != nullptr) {
        unselectAll(selectedList);
        selectedList.clear();

        pStructure2Select->setSelected(true);
        selectedList.insert(pStructure2Select->getObjectID());
        currentGame->selectionChanged();

        // we center around the newly selected construction yard
        screenborder->setNewScreenCenter(pStructure2Select->getLocation()*TILESIZE);
    }
}

int Game::getGameSpeed() const {
    if(gameType == GameType::CustomMultiplayer) {
        return gameInitSettings.getGameOptions().gameSpeed;
    } else {
        return settings.gameOptions.gameSpeed;
    }
}

bool Game::handleNetworkUpdates() {
    if(pNetworkManager == nullptr) {
        return false;
    }
    
    pNetworkManager->update();
    bool bWaitForNetwork = false;
    
    // Check for network delays
    for(const std::string& playername : pNetworkManager->getConnectedPeers()) {
        HumanPlayer* pPlayer = dynamic_cast<HumanPlayer*>(getPlayerByName(playername));
        if(pPlayer != nullptr && pPlayer->nextExpectedCommandsCycle <= gameCycleCount) {
            bWaitForNetwork = true;
            break;
        }
    }
    
    if(bWaitForNetwork) {
        if(startWaitingForOtherPlayersTime == 0) {
            startWaitingForOtherPlayersTime = SDL_GetTicks();
        } else if(SDL_GetTicks() - startWaitingForOtherPlayersTime > 1000) {
            if(pWaitingForOtherPlayers == nullptr) {
                pWaitingForOtherPlayers = std::make_unique<WaitingForOtherPlayers>();
                bMenu = true;
            }
        }
        SDL_Delay(1);  // Reduced from 10ms to 1ms to improve host performance
    } else {
        startWaitingForOtherPlayersTime = 0;
        if(pWaitingForOtherPlayers != nullptr) {
            pWaitingForOtherPlayers.reset();
            if(pInGameMenu == nullptr && pInGameMentat == nullptr) {
                bMenu = false;
            }
        }
    }
    
    return bWaitForNetwork;
}

void Game::dumpCombatStats() {
    SDL_Log("[Combat Stats] ==================== 30-SECOND ANTI-AIR ANALYSIS ====================");
    
    // ===== ROCKET TURRETS =====
    SDL_Log("[Combat Stats] ");
    SDL_Log("[Combat Stats] === ROCKET TURRETS vs ORNITHOPTERS ===");
    SDL_Log("[Combat Stats] TARGETING:");
    SDL_Log("[Combat Stats]   Ornithopters Acquired as Target:  %d", combatStats.rocketTurretTargetsOrni);
    SDL_Log("[Combat Stats]   Target Lost (out of range/dead):  %d", combatStats.rocketTurretLosesOrniTarget);
    
    SDL_Log("[Combat Stats] FIRING OPPORTUNITIES:");
    const int totalOpportunities = combatStats.orniInRangeCorrectAngle;
    SDL_Log("[Combat Stats]   Ornithopter in Range + Correct Angle: %d", combatStats.orniInRangeCorrectAngle);
    SDL_Log("[Combat Stats]   Ornithopter in Range BUT Wrong Angle: %d", combatStats.orniInRangeButWrongAngle);
    SDL_Log("[Combat Stats]   Actually Fired:                       %d", combatStats.rocketTurretFiresOnOrni);
    SDL_Log("[Combat Stats]   Blocked by Weapon Timer:              %d", combatStats.rocketTurretFireBlocked);
    
    if(totalOpportunities > 0) {
        const double fireRate = static_cast<double>(combatStats.rocketTurretFiresOnOrni) / totalOpportunities * 100.0;
        SDL_Log("[Combat Stats]   Fire Success Rate: %.1f%% (%d fired / %d opportunities)", 
                fireRate, combatStats.rocketTurretFiresOnOrni, totalOpportunities);
    }
    
    SDL_Log("[Combat Stats] ROCKET PERFORMANCE:");
    SDL_Log("[Combat Stats]   Rockets Spawned:          %d", combatStats.turretRocketsSpawned);
    SDL_Log("[Combat Stats]   Proximity Detonations:    %d", combatStats.turretRocketsProximityDetonated);
    SDL_Log("[Combat Stats]   Timer Expirations:        %d", combatStats.turretRocketsExpired);
    SDL_Log("[Combat Stats]   Rockets Hit Ornithopter:  %d", combatStats.turretRocketsHitOrni);
    SDL_Log("[Combat Stats]   Rockets Killed Ornithopter: %d", combatStats.turretRocketsKillOrni);
    
    if(combatStats.turretRocketsSpawned > 0) {
        const double hitRate = static_cast<double>(combatStats.turretRocketsHitOrni) / combatStats.turretRocketsSpawned * 100.0;
        const double killRate = static_cast<double>(combatStats.turretRocketsKillOrni) / combatStats.turretRocketsSpawned * 100.0;
        SDL_Log("[Combat Stats]   Hit Rate:  %.1f%% (%d hits / %d rockets)", 
                hitRate, combatStats.turretRocketsHitOrni, combatStats.turretRocketsSpawned);
        SDL_Log("[Combat Stats]   Kill Rate: %.1f%% (%d kills / %d rockets)", 
                killRate, combatStats.turretRocketsKillOrni, combatStats.turretRocketsSpawned);
    }
    
    // ===== LAUNCHER UNITS =====
    SDL_Log("[Combat Stats] ");
    SDL_Log("[Combat Stats] === LAUNCHER/DEVIATOR UNITS vs ORNITHOPTERS ===");
    SDL_Log("[Combat Stats] TARGETING:");
    SDL_Log("[Combat Stats]   Ornithopters Acquired as Target:  %d", combatStats.launcherTargetsOrni);
    SDL_Log("[Combat Stats]   Shots Fired at Ornithopters:      %d", combatStats.launcherFiresOnOrni);
    
    SDL_Log("[Combat Stats] ROCKET PERFORMANCE:");
    SDL_Log("[Combat Stats]   Rockets Spawned:          %d", combatStats.launcherRocketsSpawned);
    SDL_Log("[Combat Stats]   Timer Expirations:        %d", combatStats.launcherRocketsExpired);
    SDL_Log("[Combat Stats]   Rockets Hit Ornithopter:  %d", combatStats.launcherRocketsHitOrni);
    SDL_Log("[Combat Stats]   Rockets Killed Ornithopter: %d", combatStats.launcherRocketsKillOrni);
    
    if(combatStats.launcherRocketsSpawned > 0) {
        const double hitRate = static_cast<double>(combatStats.launcherRocketsHitOrni) / combatStats.launcherRocketsSpawned * 100.0;
        const double killRate = static_cast<double>(combatStats.launcherRocketsKillOrni) / combatStats.launcherRocketsSpawned * 100.0;
        SDL_Log("[Combat Stats]   Hit Rate:  %.1f%% (%d hits / %d rockets)", 
                hitRate, combatStats.launcherRocketsHitOrni, combatStats.launcherRocketsSpawned);
        SDL_Log("[Combat Stats]   Kill Rate: %.1f%% (%d kills / %d rockets)", 
                killRate, combatStats.launcherRocketsKillOrni, combatStats.launcherRocketsSpawned);
    }
    
    // Reset stats
    combatStats.rocketTurretTargetsOrni = 0;
    combatStats.rocketTurretLosesOrniTarget = 0;
    combatStats.orniInRangeButWrongAngle = 0;
    combatStats.orniInRangeCorrectAngle = 0;
    combatStats.rocketTurretFiresOnOrni = 0;
    combatStats.rocketTurretFireBlocked = 0;
    combatStats.turretRocketsSpawned = 0;
    combatStats.turretRocketsHitOrni = 0;
    combatStats.turretRocketsKillOrni = 0;
    combatStats.turretRocketsExpired = 0;
    combatStats.turretRocketsProximityDetonated = 0;
    combatStats.launcherTargetsOrni = 0;
    combatStats.launcherFiresOnOrni = 0;
    combatStats.launcherRocketsSpawned = 0;
    combatStats.launcherRocketsHitOrni = 0;
    combatStats.launcherRocketsKillOrni = 0;
    combatStats.launcherRocketsExpired = 0;
    SDL_Log("[Combat Stats] ================================================================================");
}

bool Game::isQueueingOrders() const {
    return settings.general.modernControls && (bForceQueueing || ((SDL_GetModState() & SDL_KMOD_SHIFT) != 0)) && !bReplay;
}

bool Game::queueOrIssueOrder(UnitBase* pUnit, QueuedOrderKind kind, int xPos, int yPos) {
    const auto issue = [&]() {
        switch(kind) {
            case QueuedOrderKind::Move:     pUnit->handleMoveClick(xPos, yPos);     break;
            case QueuedOrderKind::Attack:   pUnit->handleAttackClick(xPos, yPos);   break;
            case QueuedOrderKind::Action:
            default:                        pUnit->handleActionClick(xPos, yPos);   break;
        }
    };

    if(!isQueueingOrders()) {
        // an order without Shift replaces everything that was queued
        unitOrderQueues.erase(pUnit->getObjectID());
        issue();
        return true;
    }

    UnitOrderQueue& queue = unitOrderQueues[pUnit->getObjectID()];
    const bool busy = queue.waiting || !queue.orders.empty() || pUnit->wasForced() || pUnit->isMoving();
    if(busy) {
        if(!queue.current.isValid()) {
            queue.current = pUnit->getDestination();
        }
        queue.orders.push_back({ kind, Coord(xPos, yPos) });
    } else {
        issue();
        queue.issuedCycle = gameCycleCount;
        queue.waiting = true;
        queue.lastLocation = pUnit->getLocation();
        queue.stillSince = gameCycleCount;
        queue.current = Coord(xPos, yPos);
    }
    return true;
}

void Game::clearQueuedOrdersOfSelection() {
    for(Uint32 objectID : selectedList) {
        unitOrderQueues.erase(objectID);
    }
}

void Game::updateQueuedOrders() {
    if(unitOrderQueues.empty()) {
        return;
    }
    if(!settings.general.modernControls || bReplay || bPause) {
        if(!settings.general.modernControls || bReplay) {
            unitOrderQueues.clear();
        }
        return;
    }

    const Uint32 ORDER_DELAY = MILLI2CYCLES(1000);  // a sent order reaches every computer within this time
    const Uint32 STUCK_TIME = MILLI2CYCLES(3000);   // a unit that stands this long without its order being done gave up

    for(auto it = unitOrderQueues.begin(); it != unitOrderQueues.end();) {
        UnitBase* pUnit = dynamic_cast<UnitBase*>(objectManager.getObject(it->first));
        UnitOrderQueue& queue = it->second;
        if((pUnit == nullptr) || (pUnit->getOwner() != pLocalHouse) || !pUnit->isActive()) {
            it = unitOrderQueues.erase(it);
            continue;
        }

        if(pUnit->isMoving() || (pUnit->getLocation() != queue.lastLocation)) {
            queue.lastLocation = pUnit->getLocation();
            queue.stillSince = gameCycleCount;
        }

        if(queue.waiting) {
            if(gameCycleCount - queue.issuedCycle < ORDER_DELAY) {
                ++it;
                continue;
            }
            queue.waiting = false;
        }

        const bool arrived = !pUnit->wasForced() || (!pUnit->isMoving() && (gameCycleCount - queue.stillSince >= STUCK_TIME));
        if(!arrived) {
            ++it;
            continue;
        }

        if(queue.orders.empty()) {
            it = unitOrderQueues.erase(it);
            continue;
        }

        const QueuedOrder order = queue.orders.front();
        queue.orders.pop_front();
        SDL_Log("Queued order: unit %u at %d,%d goes on to %d,%d at cycle %u", it->first, pUnit->getLocation().x, pUnit->getLocation().y, order.pos.x, order.pos.y, gameCycleCount);
        if(pUnit->isRespondable()) {
            switch(order.kind) {
                case QueuedOrderKind::Move:     pUnit->handleMoveClick(order.pos.x, order.pos.y);     break;
                case QueuedOrderKind::Attack:   pUnit->handleAttackClick(order.pos.x, order.pos.y);   break;
                case QueuedOrderKind::Action:
                default:                        pUnit->handleActionClick(order.pos.x, order.pos.y);   break;
            }
        }
        queue.issuedCycle = gameCycleCount;
        queue.waiting = true;
        queue.stillSince = gameCycleCount;
        queue.current = order.pos;
        ++it;
    }
}

void Game::drawQueuedOrders() {
    if(unitOrderQueues.empty()) {
        return;
    }
    for(Uint32 objectID : selectedList) {
        const auto it = unitOrderQueues.find(objectID);
        const ObjectBase* pUnit = objectManager.getObject(objectID);
        if((it == unitOrderQueues.end()) || (pUnit == nullptr) || it->second.orders.empty()) {
            continue;
        }
        const Coord center = pUnit->getCenterPoint();
        int lastX = screenborder->world2screenX(center.x);
        int lastY = screenborder->world2screenY(center.y);
        std::vector<Coord> points;
        if(it->second.current.isValid()) {
            points.push_back(it->second.current);
        }
        for(const QueuedOrder& order : it->second.orders) {
            points.push_back(order.pos);
        }
        for(size_t i = 0; i < points.size(); i++) {
            const Coord world = points[i] * TILESIZE + Coord(TILESIZE/2, TILESIZE/2);
            const int x = screenborder->world2screenX(world.x);
            const int y = screenborder->world2screenY(world.y);
            renderDrawLine(renderer, lastX, lastY, x, y, COLOR_HALF_TRANSPARENT);
            const int r = 2 + currentZoomlevel;
            const SDL_FRect dot = { static_cast<float>(x - r), static_cast<float>(y - r), static_cast<float>(2*r + 1), static_cast<float>(2*r + 1) };
            SDL_SetRenderDrawColor(renderer, 255, 255, 255, (i == 0) ? 110 : 200);
            SDL_RenderFillRect(renderer, &dot);
            lastX = x;
            lastY = y;
        }
    }
}

void Game::selectSameKindOnScreen(Uint32 itemID) {
    std::set<Uint32> sameKind;
    for(UnitBase* pUnit : unitList) {
        if((pUnit->getOwner() == pLocalHouse) && (pUnit->getItemID() == itemID) && pUnit->isRespondable() && pUnit->isVisible(pLocalHouse->getTeamID())) {
            const Coord center = pUnit->getCenterPoint();
            if(screenborder->isInsideScreen(center, Coord(TILESIZE, TILESIZE))) {
                sameKind.insert(pUnit->getObjectID());
            }
        }
    }
    if(sameKind.size() <= 1) {
        return;
    }
    unselectAll(selectedList);
    selectedList.clear();
    for(Uint32 objectID : sameKind) {
        objectManager.getObject(objectID)->setSelected(true);
        selectedList.insert(objectID);
    }
    selectionChanged();
}
