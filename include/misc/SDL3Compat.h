/*
 *  This file is part of Dune Legacy.
 *
 *  Dune Legacy is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 of the License, or
 *  (at your option) any later version.
 */

#ifndef SDL3COMPAT_H
#define SDL3COMPAT_H

/*
    Small helpers for the move from SDL2 to SDL3. Dune Legacy works with integer rectangles everywhere; SDL3's
    renderer takes float rectangles and its I/O functions count bytes instead of objects. These helpers keep the
    game code readable without changing its behaviour.
*/

#include <SDL3/SDL.h>

#include <cstddef>

namespace sdl3 {

    inline SDL_FRect toFRect(const SDL_Rect& r) {
        return SDL_FRect{ static_cast<float>(r.x), static_cast<float>(r.y), static_cast<float>(r.w), static_cast<float>(r.h) };
    }

    /// SDL2's SDL_RenderCopy with integer rectangles; returns 0 on success like SDL2
    inline int renderTexture(SDL_Renderer* renderer, SDL_Texture* texture, const SDL_Rect* src, const SDL_Rect* dst) {
        SDL_FRect fsrc;
        SDL_FRect fdst;
        if(src != nullptr) fsrc = toFRect(*src);
        if(dst != nullptr) fdst = toFRect(*dst);
        return SDL_RenderTexture(renderer, texture, src ? &fsrc : nullptr, dst ? &fdst : nullptr) ? 0 : -1;
    }

    inline int renderTexture(SDL_Renderer* renderer, SDL_Texture* texture, const SDL_Rect* src, std::nullptr_t) {
        return renderTexture(renderer, texture, src, static_cast<const SDL_Rect*>(nullptr));
    }

    /// SDL2's SDL_RenderCopyF: integer source, float destination
    inline int renderTexture(SDL_Renderer* renderer, SDL_Texture* texture, const SDL_Rect* src, const SDL_FRect* dst) {
        SDL_FRect fsrc;
        if(src != nullptr) fsrc = toFRect(*src);
        return SDL_RenderTexture(renderer, texture, src ? &fsrc : nullptr, dst) ? 0 : -1;
    }

    /// SDL2's SDL_RenderCopyExF: integer source, float destination
    inline int renderTextureRotated(SDL_Renderer* renderer, SDL_Texture* texture, const SDL_Rect* src, const SDL_FRect* dst,
                                    double angle, const SDL_FPoint* center, SDL_FlipMode flip) {
        SDL_FRect fsrc;
        if(src != nullptr) fsrc = toFRect(*src);
        return SDL_RenderTextureRotated(renderer, texture, src ? &fsrc : nullptr, dst, angle, center, flip) ? 0 : -1;
    }

    /// SDL2's SDL_RenderCopyEx with integer rectangles; returns 0 on success like SDL2
    inline int renderTextureRotated(SDL_Renderer* renderer, SDL_Texture* texture, const SDL_Rect* src, const SDL_Rect* dst,
                                    double angle, const SDL_Point* center, SDL_FlipMode flip) {
        SDL_FRect fsrc;
        SDL_FRect fdst;
        SDL_FPoint fcenter;
        if(src != nullptr) fsrc = toFRect(*src);
        if(dst != nullptr) fdst = toFRect(*dst);
        if(center != nullptr) fcenter = SDL_FPoint{ static_cast<float>(center->x), static_cast<float>(center->y) };
        return SDL_RenderTextureRotated(renderer, texture, src ? &fsrc : nullptr, dst ? &fdst : nullptr, angle,
                                        center ? &fcenter : nullptr, flip) ? 0 : -1;
    }

    inline int renderFillRect(SDL_Renderer* renderer, const SDL_Rect* rect) {
        SDL_FRect f;
        if(rect != nullptr) f = toFRect(*rect);
        return SDL_RenderFillRect(renderer, rect ? &f : nullptr) ? 0 : -1;
    }

    inline int renderRect(SDL_Renderer* renderer, const SDL_Rect* rect) {
        SDL_FRect f;
        if(rect != nullptr) f = toFRect(*rect);
        return SDL_RenderRect(renderer, rect ? &f : nullptr) ? 0 : -1;
    }

    /// SDL2's SDL_QueryTexture; returns 0 on success like SDL2
    inline int queryTexture(SDL_Texture* texture, Uint32* format, int* access, int* w, int* h) {
        if(texture == nullptr) {
            if(format != nullptr) *format = 0;
            if(access != nullptr) *access = 0;
            if(w != nullptr) *w = 0;
            if(h != nullptr) *h = 0;
            return -1;
        }
        if(format != nullptr) *format = static_cast<Uint32>(texture->format);
        if(access != nullptr) *access = static_cast<int>(SDL_GetNumberProperty(SDL_GetTextureProperties(texture), SDL_PROP_TEXTURE_ACCESS_NUMBER, 0));
        if(w != nullptr) *w = texture->w;
        if(h != nullptr) *h = texture->h;
        return 0;
    }

    /// SDL2's SDL_RWread: reads maxnum objects of the given size, returns the number of whole objects read
    inline size_t readIO(SDL_IOStream* io, void* ptr, size_t size, size_t maxnum) {
        if(size == 0) {
            return 0;
        }
        return SDL_ReadIO(io, ptr, size * maxnum) / size;
    }

    /// SDL2's SDL_RWwrite: writes num objects of the given size, returns the number of whole objects written
    inline size_t writeIO(SDL_IOStream* io, const void* ptr, size_t size, size_t num) {
        if(size == 0) {
            return 0;
        }
        return SDL_WriteIO(io, ptr, size * num) / size;
    }

    /// SDL2's SDL_CreateRGBSurface
    inline SDL_Surface* createRGBSurface(Uint32 /*flags*/, int width, int height, int depth, Uint32 Rmask, Uint32 Gmask, Uint32 Bmask, Uint32 Amask) {
        const SDL_PixelFormat format = SDL_GetPixelFormatForMasks(depth, Rmask, Gmask, Bmask, Amask);
        if(format == SDL_PIXELFORMAT_UNKNOWN) {
            return nullptr;
        }
        SDL_Surface* pSurface = SDL_CreateSurface(width, height, format);
        if(pSurface != nullptr && SDL_ISPIXELFORMAT_INDEXED(format)) {
            SDL_CreateSurfacePalette(pSurface);
        }
        return pSurface;
    }

    /// SDL2's SDL_CreateRGBSurfaceWithFormat
    inline SDL_Surface* createRGBSurfaceWithFormat(Uint32 /*flags*/, int width, int height, int /*depth*/, Uint32 format) {
        SDL_Surface* pSurface = SDL_CreateSurface(width, height, static_cast<SDL_PixelFormat>(format));
        if(pSurface != nullptr && SDL_ISPIXELFORMAT_INDEXED(static_cast<SDL_PixelFormat>(format))) {
            SDL_CreateSurfacePalette(pSurface);
        }
        return pSurface;
    }

    /// SDL2's SDL_RenderSetLogicalSize: letterboxed, 0x0 switches it off
    inline int setLogicalSize(SDL_Renderer* renderer, int w, int h) {
        const SDL_RendererLogicalPresentation mode = (w > 0 && h > 0) ? SDL_LOGICAL_PRESENTATION_LETTERBOX : SDL_LOGICAL_PRESENTATION_DISABLED;
        return SDL_SetRenderLogicalPresentation(renderer, w, h, mode) ? 0 : -1;
    }

    /// SDL2's SDL_RenderGetLogicalSize: 0x0 if no logical size is set
    inline void getLogicalSize(SDL_Renderer* renderer, int* w, int* h) {
        int lw = 0;
        int lh = 0;
        SDL_RendererLogicalPresentation mode = SDL_LOGICAL_PRESENTATION_DISABLED;
        SDL_GetRenderLogicalPresentation(renderer, &lw, &lh, &mode);
        if(mode == SDL_LOGICAL_PRESENTATION_DISABLED) {
            lw = 0;
            lh = 0;
        }
        if(w != nullptr) *w = lw;
        if(h != nullptr) *h = lh;
    }

    /// SDL2's SDL_MapRGBA(surface->format, ...), for raw and smart surface pointers
    template<typename SurfacePtr>
    inline Uint32 mapRGBA(const SurfacePtr& surface, Uint8 r, Uint8 g, Uint8 b, Uint8 a) {
        SDL_Surface* p = &*surface;
        return SDL_MapSurfaceRGBA(p, r, g, b, a);
    }

    template<typename SurfacePtr>
    inline Uint32 mapRGB(const SurfacePtr& surface, Uint8 r, Uint8 g, Uint8 b) {
        SDL_Surface* p = &*surface;
        return SDL_MapSurfaceRGB(p, r, g, b);
    }

    /// SDL2's SDL_GetRGBA(pixel, surface->format, ...)
    template<typename SurfacePtr>
    inline void getRGBA(Uint32 pixel, const SurfacePtr& surface, Uint8* r, Uint8* g, Uint8* b, Uint8* a) {
        SDL_Surface* p = &*surface;
        SDL_GetRGBA(pixel, SDL_GetPixelFormatDetails(p->format), SDL_GetSurfacePalette(p), r, g, b, a);
    }

    template<typename SurfacePtr>
    inline void getRGB(Uint32 pixel, const SurfacePtr& surface, Uint8* r, Uint8* g, Uint8* b) {
        SDL_Surface* p = &*surface;
        SDL_GetRGB(pixel, SDL_GetPixelFormatDetails(p->format), SDL_GetSurfacePalette(p), r, g, b);
    }

    /// SDL2's SDL_ConvertSurface(src, src->format, flags): a copy with palette and color key
    inline SDL_Surface* copySurface(SDL_Surface* src) {
        return SDL_DuplicateSurface(src);
    }

    /// palette of a raw or smart surface pointer
    template<typename SurfacePtr>
    inline SDL_Palette* palette(const SurfacePtr& surface) {
        return SDL_GetSurfacePalette(&*surface);
    }

    inline int bytesPerPixel(const SDL_Surface* pSurface) {
        return SDL_BYTESPERPIXEL(pSurface->format);
    }
}

#endif // SDL3COMPAT_H
