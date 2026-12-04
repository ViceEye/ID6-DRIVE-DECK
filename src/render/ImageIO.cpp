// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/ImageIO.h"
#include "render/Raster.h"
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_TGA
#define STBI_NO_STDIO_OVERRIDE
#include "stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

namespace deck {

bool LoadImagePremultiplied(const std::string& path, int& w, int& h, std::vector<uint32_t>& px) {
    int n = 0;
    unsigned char* d = stbi_load(path.c_str(), &w, &h, &n, 4);
    if (!d)
        return false;
    px.resize((size_t)w * h);
    for (size_t i = 0; i < px.size(); i++) {
        const unsigned a = d[i * 4 + 3];
        auto pm = [a](unsigned c) {
            return (uint8_t)((c * a + 127) / 255);
        };
        px[i] = PackPremul(pm(d[i * 4]), pm(d[i * 4 + 1]), pm(d[i * 4 + 2]), (uint8_t)a);
    }
    stbi_image_free(d);
    return true;
}

bool WritePng(const std::string& path, const uint32_t* px, int w, int h, int stride) {
    std::vector<unsigned char> rgba((size_t)w * h * 4);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const uint32_t c = px[(size_t)y * stride + x];
            const unsigned a = c >> 24;
            unsigned char* o = &rgba[((size_t)y * w + x) * 4];
            auto un = [a](unsigned v) {
                return (unsigned char)(a ? (v * 255 + a / 2) / a : 0);
            };
            o[0] = un((c >> 16) & 255);
            o[1] = un((c >> 8) & 255);
            o[2] = un(c & 255);
            o[3] = (unsigned char)a;
        }
    return stbi_write_png(path.c_str(), w, h, 4, rgba.data(), w * 4) != 0;
}

} // namespace deck
