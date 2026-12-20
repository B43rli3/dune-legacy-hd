#ifndef MACFUNCTIONS_H
#define MACFUNCTIONS_H

#if __cplusplus
extern "C" {
#endif

const char* getMacLanguage();

void getMacApplicationSupportFolder(char* buffer, int len);

/// bytes, for misc/MemoryLog.cpp
typedef struct MacMemory {
    double footprint;       ///< what the activity monitor shows, with the graphics memory
    double peakFootprint;
    double graphics;        ///< part of the footprint
    double metal;           ///< everything allocated with the Metal device
    double mallocUsed;
    double mallocHeld;      ///< with freed memory that malloc keeps
} MacMemory;
void getMacMemory(MacMemory* memory);

#if __cplusplus
}
#endif

#endif //MACFUNCTIONS_H 