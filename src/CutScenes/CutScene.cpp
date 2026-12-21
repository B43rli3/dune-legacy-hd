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

#include <CutScenes/CutScene.h>

#include <FileClasses/Palfile.h>
#include <FileClasses/FileManager.h>
#include <FileClasses/music/MusicPlayer.h>
#include <misc/SDL2pp.h>

#include <CutScenes/HDCutscene.h>
#include <FileClasses/INIFile.h>
#include <main.h>

#include <globals.h>
#include <sand.h>

CutScene::CutScene()
{
    quiting = false;
}

CutScene::~CutScene()
{
    HDCutscene::clear();

    // Fixes some flickering
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
    SDL_RenderPresent(renderer);
}

void CutScene::run()
{
    SDL_Event event;

    while (!quiting)
    {
        const int frameStart = SDL_GetTicks();

        const int nextFrameTime = draw();

        while(SDL_PollEvent(&event)) {
        // SDL3 reports the mouse in window coordinates, the game works in logical coordinates
        SDL_ConvertEventToRenderCoordinates(renderer, &event);

            //check the events
            switch (event.type)
            {
                case (SDL_EVENT_KEY_DOWN): // Look for a keypress
                {
                    if((event.key.key == SDLK_SPACE) || (event.key.key == SDLK_ESCAPE)) {
                        // Fixes some flickering
                        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
                        SDL_RenderClear(renderer);
                        SDL_RenderPresent(renderer);
                        quiting = true;
                    } else if(event.key.key == SDLK_F8) {
                        // Classic/HD switch, also during cut scenes
                        settings.video.hdGraphics = !settings.video.hdGraphics;
                        INIFile myINIFile(getConfigFilepath());
                        myINIFile.setBoolValue("Video", "HD Graphics", settings.video.hdGraphics);
                        if(!myINIFile.saveChangesTo(getConfigFilepath())) {
                            SDL_Log("Warning: Could not save the Classic/HD choice to the config file");
                        }
                    }
                }
            }
        }

        const int frameTime = SDL_GetTicks() - frameStart;
        if(frameTime < nextFrameTime) {
            SDL_Delay(nextFrameTime - frameTime);
        }
    }
}

void CutScene::startNewScene() {
    scenes.push(std::make_unique<Scene>());
}

void CutScene::addVideoEvent(std::unique_ptr<VideoEvent> newVideoEvent)
{
    if(scenes.empty()) {
        scenes.push(std::make_unique<Scene>());
    }

    scenes.back()->addVideoEvent(std::move(newVideoEvent));
}

void CutScene::addTextEvent(std::unique_ptr<TextEvent> newTextEvent)
{
    if(scenes.empty()) {
        scenes.push(std::make_unique<Scene>());
    }

    scenes.back()->addTextEvent(std::move(newTextEvent));
}

void CutScene::addTrigger(std::unique_ptr<CutSceneTrigger> newTrigger)
{
    if(scenes.empty()) {
        scenes.push(std::make_unique<Scene>());
    }

    scenes.back()->addTrigger(std::move(newTrigger));
}

int CutScene::draw()
{
    int nextFrameTime = 0;

    while(scenes.empty() == false) {
        if(scenes.front()->isFinished() == true) {
            scenes.pop();
            continue;
        } else {
            nextFrameTime = scenes.front()->draw();
            break;
        }
    }

    if(scenes.empty() == true) {
        // after the last picture only the music may still end; never wait for it longer than MAX_MUSIC_WAIT_MS
        const Uint64 now = SDL_GetTicks();
        if(scenesDoneTime == 0) {
            scenesDoneTime = now;
        }
        if(!musicPlayer->isMusicPlaying()) {
            quit();
        } else if(now - scenesDoneTime > MAX_MUSIC_WAIT_MS) {
            SDL_Log("Cut scene: music still playing %d s after the last scene, ending the cut scene", static_cast<int>(MAX_MUSIC_WAIT_MS / 1000));
            quit();
        }
    }

    return nextFrameTime;
}

std::unique_ptr<Wsafile> CutScene::create_wsafile(const char* name1)
{
    auto pWsafile = std::make_unique<Wsafile>(pFileManager->openFile(name1).get());
    HDCutscene::registerWsa(pWsafile.get(), name1);
    return pWsafile;
}

std::unique_ptr<Wsafile> CutScene::create_wsafile(const char* name1, const char* name2)
{
    auto pWsafile = std::make_unique<Wsafile>(pFileManager->openFile(name1).get(), pFileManager->openFile(name2).get());
    HDCutscene::registerWsa(pWsafile.get(), name1);
    return pWsafile;
}

std::unique_ptr<Wsafile> CutScene::create_wsafile(const char* name1, const char* name2, const char* name3)
{
    auto pWsafile = std::make_unique<Wsafile>(pFileManager->openFile(name1).get(), pFileManager->openFile(name2).get(), pFileManager->openFile(name3).get());
    HDCutscene::registerWsa(pWsafile.get(), name1);
    return pWsafile;
}
