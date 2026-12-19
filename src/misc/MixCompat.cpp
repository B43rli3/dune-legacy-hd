/*
 *  This file is part of Dune Legacy.
 *
 *  Dune Legacy is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 of the License, or
 *  (at your option) any later version.
 */

#include <misc/MixCompat.h>

#include <vector>

namespace {
    struct Channel {
        MIX_Track*  pTrack = nullptr;
        int         group = -1;
        int         volume = MIX_MAX_VOLUME;
    };

    MIX_Mixer*              pMixer = nullptr;
    SDL_AudioSpec           mixerSpec{};
    std::vector<Channel>    channels;
    int                     reservedChannels = 0;

    MIX_Track*              pMusicTrack = nullptr;
    int                     musicVolume = MIX_MAX_VOLUME;
    SDL_AudioStream*        pHookStream = nullptr;
    void                  (*pHookFunc)(void*, Uint8*, int) = nullptr;
    void*                   pHookArg = nullptr;
    std::vector<Uint8>      hookBuffer;

    void SDLCALL hookStreamCallback(void* /*userdata*/, SDL_AudioStream* stream, int additional_amount, int /*total_amount*/) {
        if(additional_amount <= 0 || pHookFunc == nullptr) {
            return;
        }
        hookBuffer.assign(static_cast<size_t>(additional_amount), 0);
        pHookFunc(pHookArg, hookBuffer.data(), additional_amount);
        SDL_PutAudioStreamData(stream, hookBuffer.data(), additional_amount);
    }

    bool isChannelPlaying(int i) {
        return (i >= 0) && (i < static_cast<int>(channels.size())) && MIX_TrackPlaying(channels[i].pTrack);
    }

    float gainOf(int volume) {
        return static_cast<float>(SDL_clamp(volume, 0, MIX_MAX_VOLUME)) / static_cast<float>(MIX_MAX_VOLUME);
    }
}

int Mix_Init(int flags) {
    return MIX_Init() ? flags : 0;
}

void Mix_Quit() {
    // SDL2_mixer only unloaded decoders here; the mixer stays open until Mix_CloseAudio
}

int Mix_OpenAudio(int frequency, SDL_AudioFormat format, int numChannels, int /*chunksize*/) {
    if(pMixer != nullptr) {
        return 0;
    }
    // SDL2_mixer started the audio subsystem itself
    if(!SDL_WasInit(SDL_INIT_AUDIO) && !SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        return -1;
    }
    if(!MIX_Init()) {
        return -1;
    }
    SDL_AudioSpec spec{ format, numChannels, frequency };
    pMixer = MIX_CreateMixerDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec);
    if(pMixer == nullptr) {
        return -1;
    }
    if(!MIX_GetMixerFormat(pMixer, &mixerSpec)) {
        mixerSpec = spec;
    }
    // the game's PCM data is made for the requested format; SDL3_mixer converts where the device differs
    mixerSpec = spec;
    pMusicTrack = MIX_CreateTrack(pMixer);
    Mix_AllocateChannels(8);
    return 0;
}

void Mix_CloseAudio() {
    if(pMixer == nullptr) {
        return;
    }
    Mix_HookMusic(nullptr, nullptr);
    MIX_DestroyMixer(pMixer);   // also destroys all tracks
    pMixer = nullptr;
    pMusicTrack = nullptr;
    channels.clear();
    MIX_Quit();
}

int Mix_QuerySpec(int* frequency, SDL_AudioFormat* format, int* numChannels) {
    if(pMixer == nullptr) {
        return 0;
    }
    if(frequency != nullptr)    *frequency = mixerSpec.freq;
    if(format != nullptr)       *format = mixerSpec.format;
    if(numChannels != nullptr)  *numChannels = mixerSpec.channels;
    return 1;
}

const char* Mix_GetError() {
    return SDL_GetError();
}

int Mix_AllocateChannels(int numchans) {
    if(pMixer == nullptr || numchans < 0) {
        return static_cast<int>(channels.size());
    }
    while(static_cast<int>(channels.size()) > numchans) {
        MIX_DestroyTrack(channels.back().pTrack);
        channels.pop_back();
    }
    while(static_cast<int>(channels.size()) < numchans) {
        Channel channel;
        channel.pTrack = MIX_CreateTrack(pMixer);
        if(channel.pTrack == nullptr) {
            break;
        }
        channels.push_back(channel);
    }
    return static_cast<int>(channels.size());
}

int Mix_ReserveChannels(int num) {
    reservedChannels = SDL_clamp(num, 0, static_cast<int>(channels.size()));
    return reservedChannels;
}

int Mix_GroupChannels(int from, int to, int tag) {
    int count = 0;
    for(int i = from; i <= to; i++) {
        if(i >= 0 && i < static_cast<int>(channels.size())) {
            channels[i].group = tag;
            count++;
        }
    }
    return count;
}

int Mix_GroupAvailable(int tag) {
    for(int i = 0; i < static_cast<int>(channels.size()); i++) {
        if(((tag == -1) || (channels[i].group == tag)) && !isChannelPlaying(i)) {
            return i;
        }
    }
    return -1;
}

int Mix_Volume(int channel, int volume) {
    if(channel < 0) {
        int sum = 0;
        for(int i = 0; i < static_cast<int>(channels.size()); i++) {
            sum += Mix_Volume(i, volume);
        }
        return channels.empty() ? 0 : sum / static_cast<int>(channels.size());
    }
    if(channel >= static_cast<int>(channels.size())) {
        return 0;
    }
    const int old = channels[channel].volume;
    if(volume >= 0) {
        channels[channel].volume = SDL_min(volume, MIX_MAX_VOLUME);
        MIX_SetTrackGain(channels[channel].pTrack, gainOf(channels[channel].volume));
    }
    return old;
}

int Mix_PlayChannel(int channel, Mix_Chunk* chunk, int loops) {
    if(pMixer == nullptr || chunk == nullptr || chunk->abuf == nullptr) {
        return -1;
    }
    if(channel < 0) {
        channel = -1;
        for(int i = reservedChannels; i < static_cast<int>(channels.size()); i++) {
            if(!isChannelPlaying(i)) {
                channel = i;
                break;
            }
        }
        if(channel < 0) {
            SDL_SetError("No free channels available");
            return -1;
        }
    }
    if(channel >= static_cast<int>(channels.size())) {
        return -1;
    }

    if(chunk->pAudio == nullptr) {
        chunk->pAudio = MIX_LoadRawAudio(pMixer, chunk->abuf, chunk->alen, &mixerSpec);
        if(chunk->pAudio == nullptr) {
            return -1;
        }
    }

    MIX_Track* pTrack = channels[channel].pTrack;
    MIX_StopTrack(pTrack, 0);
    if(!MIX_SetTrackAudio(pTrack, chunk->pAudio)) {
        return -1;
    }
    const int chunkVolume = (chunk->volume == 0) ? MIX_MAX_VOLUME : chunk->volume;
    MIX_SetTrackGain(pTrack, gainOf(channels[channel].volume) * gainOf(chunkVolume));

    SDL_PropertiesID options = SDL_CreateProperties();
    SDL_SetNumberProperty(options, MIX_PROP_PLAY_LOOPS_NUMBER, loops);
    const bool ok = MIX_PlayTrack(pTrack, options);
    SDL_DestroyProperties(options);
    return ok ? channel : -1;
}

void Mix_FreeChunk(Mix_Chunk* chunk) {
    if(chunk == nullptr) {
        return;
    }
    if(chunk->pAudio != nullptr) {
        // tracks keep their own reference while they play
        MIX_DestroyAudio(chunk->pAudio);
    }
    if(chunk->allocated) {
        SDL_free(chunk->abuf);
    }
    SDL_free(chunk);
}

Mix_Music* Mix_LoadMUS(const char* file) {
    if(pMixer == nullptr) {
        SDL_SetError("Audio not opened");
        return nullptr;
    }
    return MIX_LoadAudio(pMixer, file, false);
}

void Mix_FreeMusic(Mix_Music* music) {
    if(music == nullptr) {
        return;
    }
    if(pMusicTrack != nullptr && MIX_GetTrackAudio(pMusicTrack) == music) {
        MIX_StopTrack(pMusicTrack, 0);
        MIX_SetTrackAudio(pMusicTrack, nullptr);
    }
    MIX_DestroyAudio(music);
}

int Mix_PlayMusic(Mix_Music* music, int loops) {
    if(pMusicTrack == nullptr || music == nullptr) {
        return -1;
    }
    Mix_HookMusic(nullptr, nullptr);
    MIX_StopTrack(pMusicTrack, 0);
    if(!MIX_SetTrackAudio(pMusicTrack, music)) {
        return -1;
    }
    MIX_SetTrackGain(pMusicTrack, gainOf(musicVolume));
    SDL_PropertiesID options = SDL_CreateProperties();
    SDL_SetNumberProperty(options, MIX_PROP_PLAY_LOOPS_NUMBER, loops);
    const bool ok = MIX_PlayTrack(pMusicTrack, options);
    SDL_DestroyProperties(options);
    return ok ? 0 : -1;
}

int Mix_HaltMusic() {
    if(pMusicTrack != nullptr && pHookFunc == nullptr) {
        MIX_StopTrack(pMusicTrack, 0);
    }
    return 0;
}

int Mix_PlayingMusic() {
    return (pMusicTrack != nullptr && pHookFunc == nullptr && MIX_TrackPlaying(pMusicTrack)) ? 1 : 0;
}

int Mix_VolumeMusic(int volume) {
    const int old = musicVolume;
    if(volume >= 0) {
        musicVolume = SDL_min(volume, MIX_MAX_VOLUME);
        if(pMusicTrack != nullptr) {
            MIX_SetTrackGain(pMusicTrack, gainOf(musicVolume));
        }
    }
    return old;
}

void Mix_HookMusic(void (*mix_func)(void* udata, Uint8* stream, int len), void* arg) {
    if(pMusicTrack == nullptr) {
        return;
    }

    if(pHookStream != nullptr) {
        MIX_StopTrack(pMusicTrack, 0);
        MIX_SetTrackAudioStream(pMusicTrack, nullptr);
        SDL_DestroyAudioStream(pHookStream);
        pHookStream = nullptr;
    }

    MIX_LockMixer(pMixer);
    pHookFunc = mix_func;
    pHookArg = arg;
    MIX_UnlockMixer(pMixer);

    if(mix_func == nullptr) {
        return;
    }

    MIX_StopTrack(pMusicTrack, 0);
    pHookStream = SDL_CreateAudioStream(&mixerSpec, &mixerSpec);
    if(pHookStream == nullptr) {
        pHookFunc = nullptr;
        return;
    }
    SDL_SetAudioStreamGetCallback(pHookStream, hookStreamCallback, nullptr);
    MIX_SetTrackAudioStream(pMusicTrack, pHookStream);
    // the hook's output already has the music volume applied by the game, as with SDL2_mixer
    MIX_SetTrackGain(pMusicTrack, 1.0f);
    MIX_PlayTrack(pMusicTrack, 0);
}
