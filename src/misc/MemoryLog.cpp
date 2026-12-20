/*
 *  This file is part of Dune Legacy.
 *
 *  Dune Legacy is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 of the License, or
 *  (at your option) any later version.
 */

#include <misc/MemoryLog.h>

#if defined(_WIN32)
    #include <windows.h>
    #include <psapi.h>
    #include <dxgi1_4.h>
#elif defined(__APPLE__)
    #include <misc/MacFunctions.h>
#else
    #include <cstdio>
    #include <cstring>
#endif

namespace {
    constexpr double MB = 1000.0 * 1000.0;

#if defined(_WIN32)
    /// graphics memory of this process on all graphics cards
    double graphicsMemory() {
        double sum = 0.0;
        IDXGIFactory1* pFactory = nullptr;
        if(FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&pFactory)))) {
            return sum;
        }
        IDXGIAdapter1* pAdapter = nullptr;
        for(UINT i = 0; pFactory->EnumAdapters1(i, &pAdapter) == S_OK; i++) {
            IDXGIAdapter3* pAdapter3 = nullptr;
            if(SUCCEEDED(pAdapter->QueryInterface(__uuidof(IDXGIAdapter3), reinterpret_cast<void**>(&pAdapter3)))) {
                for(const DXGI_MEMORY_SEGMENT_GROUP group : { DXGI_MEMORY_SEGMENT_GROUP_LOCAL, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL }) {
                    DXGI_QUERY_VIDEO_MEMORY_INFO info{};
                    if(SUCCEEDED(pAdapter3->QueryVideoMemoryInfo(0, group, &info))) {
                        sum += static_cast<double>(info.CurrentUsage);
                    }
                }
                pAdapter3->Release();
            }
            pAdapter->Release();
        }
        pFactory->Release();
        return sum;
    }
#endif

    void writeProcess(const char* moment) {
#if defined(_WIN32)
        PROCESS_MEMORY_COUNTERS_EX counters{};
        counters.cb = sizeof(counters);
        K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters));
        SDL_Log("Memory (%s): %.0f MB in the process (peak %.0f), %.0f MB on the graphics card", moment,
                counters.PrivateUsage / MB, counters.PeakPagefileUsage / MB, graphicsMemory() / MB);
#elif defined(__APPLE__)
        MacMemory memory;
        getMacMemory(&memory);
        // one memory for everything: the footprint contains the graphics memory
        SDL_Log("Memory (%s): footprint %.0f MB (peak %.0f), in it graphics %.0f; Metal counts %.0f; malloc uses %.0f of %.0f", moment,
                memory.footprint / MB, memory.peakFootprint / MB, memory.graphics / MB, memory.metal / MB,
                memory.mallocUsed / MB, memory.mallocHeld / MB);
#else
        long rss = 0;
        if(FILE* pFile = std::fopen("/proc/self/status", "r")) {
            char line[256];
            while(std::fgets(line, sizeof(line), pFile) != nullptr) {
                if(std::strncmp(line, "VmRSS:", 6) == 0) {
                    std::sscanf(line + 6, "%ld", &rss);
                }
            }
            std::fclose(pFile);
        }
        SDL_Log("Memory (%s): %.0f MB in the process", moment, rss * 1024.0 / MB);
#endif
    }
}

void MemoryLog::write(const char* moment, bool withTextures) {
    writeProcess(moment);
    if(!withTextures) {
        return;
    }
    static constexpr const char* names[] = { "HD sprites: color", "HD sprites: paint", "HD sprites: accent", "HD sprites: emissive", "HD sprites: normal", "HD sprites: shadow",
                                             "HD terrain", "classic pictures", "user interface", "size of the screen", "other" };
    static_assert(SDL_arraysize(names) == static_cast<size_t>(Category::Count), "one name for each category");
    double sum = 0.0;
    for(size_t i = 0; i < SDL_arraysize(names); i++) {
        const double bytes = static_cast<double>(textureBytes[i].load());
        sum += bytes;
        SDL_Log("Memory:   %7.1f MB in %4d textures, %s", bytes / MB, textureCount[i].load(), names[i]);
    }
    SDL_Log("Memory:   %7.1f MB in all textures", sum / MB);
}
