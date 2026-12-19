/*
 *  This file is part of Dune Legacy.
 *
 *  Dune Legacy is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 of the License, or
 *  (at your option) any later version.
 */

#ifndef MIXCOMPAT_H
#define MIXCOMPAT_H

/*
    The small part of the SDL2_mixer API that Dune Legacy uses, built on SDL3_mixer 3.
    SDL3_mixer has a completely new API (mixers, tracks, tags); this layer keeps the game's sound code unchanged:
    numbered channels with groups, raw PCM chunks, one music track that plays a file or a hook function.
*/

#include <SDL3/SDL.h>
#include <SDL3_mixer/SDL_mixer.h>

/// a sound in the mixer's output format (same layout as SDL2_mixer's Mix_Chunk plus a cache)
struct Mix_Chunk {
    int         allocated;      ///< free abuf in Mix_FreeChunk?
    Uint8*      abuf;           ///< PCM data in the mixer format (see Mix_QuerySpec)
    Uint32      alen;           ///< length of abuf in bytes
    Uint8       volume;         ///< 0..MIX_MAX_VOLUME
    MIX_Audio*  pAudio;         ///< SDL3_mixer copy of abuf, made on first play (create chunks with SDL_calloc)
};

typedef MIX_Audio Mix_Music;

#define MIX_MAX_VOLUME 128
#define MIX_INIT_FLAC       0x00000001
#define MIX_INIT_MOD        0x00000002
#define MIX_INIT_MP3        0x00000008
#define MIX_INIT_OGG        0x00000010
#define MIX_INIT_MID        0x00000020
#define MIX_INIT_OPUS       0x00000040
#define MIX_INIT_FLUIDSYNTH MIX_INIT_MID

int  Mix_Init(int flags);
void Mix_Quit();
int  Mix_OpenAudio(int frequency, SDL_AudioFormat format, int channels, int chunksize);
void Mix_CloseAudio();
int  Mix_QuerySpec(int* frequency, SDL_AudioFormat* format, int* channels);
const char* Mix_GetError();

int  Mix_AllocateChannels(int numchans);
int  Mix_ReserveChannels(int num);
int  Mix_GroupChannels(int from, int to, int tag);
int  Mix_GroupAvailable(int tag);
int  Mix_Volume(int channel, int volume);
int  Mix_PlayChannel(int channel, Mix_Chunk* chunk, int loops);
void Mix_FreeChunk(Mix_Chunk* chunk);

Mix_Music* Mix_LoadMUS(const char* file);
void Mix_FreeMusic(Mix_Music* music);
int  Mix_PlayMusic(Mix_Music* music, int loops);
int  Mix_HaltMusic();
int  Mix_PlayingMusic();
int  Mix_VolumeMusic(int volume);
void Mix_HookMusic(void (*mix_func)(void* udata, Uint8* stream, int len), void* arg);

#endif // MIXCOMPAT_H
