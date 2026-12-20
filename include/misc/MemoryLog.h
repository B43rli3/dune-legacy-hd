/*
 *  This file is part of Dune Legacy.
 *
 *  Dune Legacy is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 of the License, or
 *  (at your option) any later version.
 */

#ifndef MEMORYLOG_H
#define MEMORYLOG_H

#include <SDL3/SDL.h>

#include <array>
#include <atomic>

/*
    Where does the memory go? Every texture the game creates is counted in a category until it is destroyed, and
    MemoryLog::write() prints these sums together with the numbers of the operating system. Header only except for
    write(), because the small tools (hdsprite_preview, shader_test) use the same drawing code.
*/
namespace MemoryLog {

    enum class Category {
        SpriteColor,
        SpritePaint,
        SpriteAccent,
        SpriteEmissive,
        SpriteNormal,
        SpriteShadow,
        Terrain,
        ClassicPictures,
        UserInterface,
        Screen,             ///< pictures of the size of the screen: the screen itself, light, postprocessing, fog
        Other,
        Count
    };

    inline std::array<std::atomic<Sint64>, static_cast<size_t>(Category::Count)> textureBytes{};
    inline std::array<std::atomic<int>, static_cast<size_t>(Category::Count)> textureCount{};

    /// counts a new texture until it is destroyed; returns the texture, nullptr is fine
    inline SDL_Texture* track(Category category, SDL_Texture* texture) {
        if(texture == nullptr) {
            return nullptr;
        }
        struct Entry {
            size_t category;
            Sint64 bytes;
        };
        const auto index = static_cast<size_t>(category);
        auto* pEntry = new Entry{ index, static_cast<Sint64>(texture->w) * texture->h * SDL_BYTESPERPIXEL(texture->format) };
        textureBytes[index] += pEntry->bytes;
        textureCount[index]++;
        // SDL calls the function when the texture is destroyed, and also if the property cannot be set
        SDL_SetPointerPropertyWithCleanup(SDL_GetTextureProperties(texture), "dunelegacy.memory", pEntry, [](void*, void* value) {
            auto* pOld = static_cast<Entry*>(value);
            textureBytes[pOld->category] -= pOld->bytes;
            textureCount[pOld->category]--;
            delete pOld;
        }, nullptr);
        return texture;
    }

    /// writes the memory of the process to the log, with withTextures also all categories
    void write(const char* moment, bool withTextures = false);
}

#endif // MEMORYLOG_H
