/*
 *  This file is part of Dune Legacy.
 *
 *  Dune Legacy is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 of the License, or
 *  (at your option) any later version.
 */

// JPEG decoder for HD pictures (briefing scenes), from stb_image (public domain / MIT, see the header)
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#include <FileClasses/stb_image.h>

#include <FileClasses/HDSprite.h>

#include <stdexcept>
#include <string>

namespace HDSpriteUtil {

HDImage decodeJPEG(const ByteBuffer& fileData) {
    int w = 0;
    int h = 0;
    int channels = 0;
    unsigned char* out = stbi_load_from_memory(fileData.data(), static_cast<int>(fileData.size()), &w, &h, &channels, 4);
    if(out == nullptr) {
        throw std::runtime_error(std::string("JPEG decoding failed: ") + stbi_failure_reason());
    }
    HDImage img;
    img.width = w;
    img.height = h;
    img.pixels.assign(out, out + static_cast<size_t>(w) * h * 4);
    stbi_image_free(out);
    return img;
}

}
