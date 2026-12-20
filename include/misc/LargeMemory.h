/*
 *  This file is part of Dune Legacy.
 *
 *  Dune Legacy is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 of the License, or
 *  (at your option) any later version.
 */

#ifndef LARGEMEMORY_H
#define LARGEMEMORY_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <new>
#include <vector>

#if defined(__APPLE__) || defined(LARGEMEMORY_USE_MMAP)
    #include <sys/mman.h>
    #ifndef LARGEMEMORY_USE_MMAP
        #define LARGEMEMORY_USE_MMAP
    #endif
#endif

/*
    Memory for decoded pictures. Loading the HD graphics needs some hundred large buffers for a short time. malloc of
    macOS keeps such buffers after free(): 0.75 GB that the game never uses again still counted as its memory. Large
    buffers therefore come directly from the system on the Mac, and go back to it at once. Elsewhere this is malloc.
*/
namespace LargeMemory {

#ifdef LARGEMEMORY_USE_MMAP
    constexpr size_t HEADER_SIZE = 16;                  ///< in front of every buffer: its size; keeps the alignment of malloc
    constexpr size_t MIN_MAPPED_SIZE = 32 * 1024;       ///< smaller buffers come from malloc

    inline size_t sizeOf(const void* memory) {
        size_t size;
        std::memcpy(&size, static_cast<const char*>(memory) - HEADER_SIZE, sizeof(size));
        return size;
    }

    /// nullptr if there is no memory
    inline void* allocate(size_t size) {
        if(size > SIZE_MAX - HEADER_SIZE) {
            return nullptr;
        }
        void* block;
        if(size >= MIN_MAPPED_SIZE) {
            block = mmap(nullptr, size + HEADER_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
            if(block == MAP_FAILED) {
                return nullptr;
            }
        } else {
            block = std::malloc(size + HEADER_SIZE);
            if(block == nullptr) {
                return nullptr;
            }
        }
        std::memcpy(block, &size, sizeof(size));
        return static_cast<char*>(block) + HEADER_SIZE;
    }

    inline void release(void* memory) {
        if(memory == nullptr) {
            return;
        }
        const size_t size = sizeOf(memory);
        void* block = static_cast<char*>(memory) - HEADER_SIZE;
        if(size >= MIN_MAPPED_SIZE) {
            munmap(block, size + HEADER_SIZE);
        } else {
            std::free(block);
        }
    }

    /// like realloc: if there is no memory, the old buffer stays valid
    inline void* reallocate(void* memory, size_t size) {
        void* newMemory = allocate(size);
        if((newMemory != nullptr) && (memory != nullptr)) {
            std::memcpy(newMemory, memory, std::min(size, sizeOf(memory)));
            release(memory);
        }
        return newMemory;
    }
#else
    inline void* allocate(size_t size)                  { return std::malloc(size); }
    inline void  release(void* memory)                  { std::free(memory); }
    inline void* reallocate(void* memory, size_t size)  { return std::realloc(memory, size); }
#endif

    /// for std::vector
    template<typename T>
    struct Allocator {
        using value_type = T;

        Allocator() = default;
        template<typename U> Allocator(const Allocator<U>&) {}

        T* allocate(size_t n) {
            if(n > SIZE_MAX / sizeof(T)) {
                throw std::bad_alloc();
            }
            void* memory = LargeMemory::allocate(n * sizeof(T));
            if(memory == nullptr) {
                throw std::bad_alloc();
            }
            return static_cast<T*>(memory);
        }
        void deallocate(T* memory, size_t) { LargeMemory::release(memory); }

        template<typename U> bool operator==(const Allocator<U>&) const { return true; }
        template<typename U> bool operator!=(const Allocator<U>&) const { return false; }
    };
}

/// bytes of files and pictures
using ByteBuffer = std::vector<uint8_t, LargeMemory::Allocator<uint8_t>>;

#endif // LARGEMEMORY_H
