// SPDX-License-Identifier: GPL-3.0-or-later
// CPU rasterizer for RmlUi geometry. Pixels are premultiplied 0xAARRGGBB, which on little-endian CPUs is the memory
// layout of QNX SCREEN_FORMAT_RGBA8888 and SDL_PIXELFORMAT_ARGB8888.
#pragma once
#include <cstdint>
#include <vector>

namespace deck {

struct IRect {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0; // half-open [x0,x1) x [y0,y1)
    bool Empty() const { return x1 <= x0 || y1 <= y0; }
    long long Area() const { return Empty() ? 0 : (long long)(x1 - x0) * (y1 - y0); }
    bool operator==(const IRect& o) const { return x0 == o.x0 && y0 == o.y0 && x1 == o.x1 && y1 == o.y1; }
};
IRect Intersect(const IRect& a, const IRect& b);
IRect Union(const IRect& a, const IRect& b);
inline bool Overlaps(const IRect& a, const IRect& b) {
    return !Intersect(a, b).Empty();
}

struct Framebuffer {
    int width = 0, height = 0;
    std::vector<uint32_t> px; // stride == width
    void Resize(int w, int h) {
        width = w;
        height = h;
        px.assign((size_t)w * h, 0xff000000u);
    }
    IRect Bounds() const { return {0, 0, width, height}; }
};

struct Texture {
    uint64_t id = 0;
    int w = 0, h = 0;
    std::vector<uint32_t> px; // premultiplied
};

// RmlUi "linear-gradient" decorator, evaluated per pixel from the interpolated tex_coord.
struct GradientShader {
    uint64_t id = 0, hash = 0;
    float px = 0, py = 0, vx = 0, vy = 0, inv_len2 = 0;
    bool repeating = false;
    static constexpr int kLut = 1024;
    uint32_t lut[kLut]; // premultiplied colour for t in [0,1]
};

struct RVertex {
    float x, y; // screen position (translation/transform already applied)
    uint32_t c; // premultiplied 0xAARRGGBB
    float u, v;
};

// Axis-aligned quad that RmlUi emitted as two triangles, filled span by span instead.
struct RQuad {
    float x0, y0, x1, y1;        // local coordinates (before translation)
    uint32_t c00, c10, c01, c11; // TL, TR, BL, BR colours
    float u0, v0, u1, v1;        // tex_coord at TL and BR
    uint8_t color_mode;          // 0 constant, 1 vertical, 2 horizontal
};

struct DrawParams {
    const Texture* tex = nullptr;
    const GradientShader* shader = nullptr;
    IRect clip;
};

void FillRect(Framebuffer& fb, const IRect& r, uint32_t argb);
void DrawTriangles(Framebuffer& fb, const RVertex* v, const int* idx, int n_idx, const DrawParams& p);
void DrawQuad(Framebuffer& fb, const RQuad& q, float tx, float ty, const DrawParams& p);

uint32_t PackPremul(uint8_t r, uint8_t g, uint8_t b, uint8_t a);

} // namespace deck
