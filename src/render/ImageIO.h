// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace deck {
// Decodes PNG or TGA into premultiplied 0xAARRGGBB.
bool LoadImagePremultiplied(const std::string& path, int& w, int& h, std::vector<uint32_t>& px);
// Writes premultiplied 0xAARRGGBB (stride in pixels) as a straight-alpha RGBA PNG.
bool WritePng(const std::string& path, const uint32_t* px, int w, int h, int stride);
} // namespace deck
