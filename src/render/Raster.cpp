// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/Raster.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace deck {

IRect Intersect(const IRect& a, const IRect& b) {
    IRect r{std::max(a.x0, b.x0), std::max(a.y0, b.y0), std::min(a.x1, b.x1), std::min(a.y1, b.y1)};
    if (r.Empty())
        return {};
    return r;
}

IRect Union(const IRect& a, const IRect& b) {
    if (a.Empty())
        return b;
    if (b.Empty())
        return a;
    return {std::min(a.x0, b.x0), std::min(a.y0, b.y0), std::max(a.x1, b.x1), std::max(a.y1, b.y1)};
}

uint32_t PackPremul(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    return (uint32_t(a) << 24) | (uint32_t(r) << 16) | (uint32_t(g) << 8) | uint32_t(b);
}

namespace {

// Every channel of c times s/255 (s in 0..255), rounded. Two channels per 32-bit multiply.
inline uint32_t Scale(uint32_t c, uint32_t s) {
    uint32_t rb = (c & 0x00FF00FFu) * s + 0x00800080u;
    rb = ((rb + ((rb >> 8) & 0x00FF00FFu)) >> 8) & 0x00FF00FFu;
    uint32_t ag = ((c >> 8) & 0x00FF00FFu) * s + 0x00800080u;
    ag = (ag + ((ag >> 8) & 0x00FF00FFu)) & 0xFF00FF00u;
    return rb | ag;
}

// Premultiplied source-over.
inline uint32_t Blend(uint32_t dst, uint32_t src) {
    const uint32_t a = src >> 24;
    if (a == 255)
        return src;
    if (a == 0)
        return dst;
    return src + Scale(dst, 255 - a);
}

inline uint32_t Mul8(uint32_t x, uint32_t y) {
    uint32_t t = x * y + 128;
    return (t + (t >> 8)) >> 8;
}

inline uint32_t Modulate(uint32_t t, uint32_t c) {
    if (c == 0xFFFFFFFFu)
        return t;
    const uint32_t ta = t >> 24;
    if (t == ta * 0x01010101u) // white premultiplied texel (font atlas): colour times coverage
        return Scale(c, ta);
    if ((c >> 24) * 0x01010101u == c) // grey premultiplied colour (opacity only)
        return Scale(t, c >> 24);
    return (Mul8(t >> 24, c >> 24) << 24) | (Mul8((t >> 16) & 255, (c >> 16) & 255) << 16) |
           (Mul8((t >> 8) & 255, (c >> 8) & 255) << 8) | Mul8(t & 255, c & 255);
}

inline uint32_t Lerp8(uint32_t a, uint32_t b, uint32_t f /*0..256*/) {
    // per channel a + (b-a)*f/256
    uint32_t rb_a = a & 0x00FF00FFu, rb_b = b & 0x00FF00FFu;
    uint32_t ag_a = (a >> 8) & 0x00FF00FFu, ag_b = (b >> 8) & 0x00FF00FFu;
    uint32_t rb = (rb_a * (256 - f) + rb_b * f) >> 8;
    uint32_t ag = (ag_a * (256 - f) + ag_b * f) >> 8;
    return (rb & 0x00FF00FFu) | ((ag & 0x00FF00FFu) << 8);
}

inline uint32_t SampleNearest(const Texture* t, float u, float v) {
    int x = (int)std::floor(u * t->w);
    int y = (int)std::floor(v * t->h);
    x = x < 0 ? 0 : (x >= t->w ? t->w - 1 : x);
    y = y < 0 ? 0 : (y >= t->h ? t->h - 1 : y);
    return t->px[(size_t)y * t->w + x];
}

inline uint32_t SampleBilinear(const Texture* t, float u, float v) {
    float fx = u * t->w - 0.5f, fy = v * t->h - 0.5f;
    int x0 = (int)std::floor(fx), y0 = (int)std::floor(fy);
    uint32_t ax = (uint32_t)((fx - x0) * 256.f), ay = (uint32_t)((fy - y0) * 256.f);
    int x1 = x0 + 1, y1 = y0 + 1;
    auto cx = [&](int x) {
        return x < 0 ? 0 : (x >= t->w ? t->w - 1 : x);
    };
    auto cy = [&](int y) {
        return y < 0 ? 0 : (y >= t->h ? t->h - 1 : y);
    };
    x0 = cx(x0);
    x1 = cx(x1);
    y0 = cy(y0);
    y1 = cy(y1);
    const uint32_t* r0 = &t->px[(size_t)y0 * t->w];
    const uint32_t* r1 = &t->px[(size_t)y1 * t->w];
    return Lerp8(Lerp8(r0[x0], r0[x1], ax), Lerp8(r1[x0], r1[x1], ax), ay);
}

inline uint32_t ShadeGradient(const GradientShader* s, float u, float v) {
    float t = ((u - s->px) * s->vx + (v - s->py) * s->vy) * s->inv_len2;
    if (s->repeating)
        t -= std::floor(t);
    else
        t = t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
    return s->lut[(int)(t * (GradientShader::kLut - 1) + 0.5f)];
}

struct Rgba {
    float r, g, b, a;
};
inline Rgba Unpack(uint32_t c) {
    return {float((c >> 16) & 255), float((c >> 8) & 255), float(c & 255), float(c >> 24)};
}
inline uint32_t PackF(float r, float g, float b, float a) {
    auto q = [](float x) -> uint32_t {
        int i = (int)(x + 0.5f);
        return (uint32_t)(i < 0 ? 0 : (i > 255 ? 255 : i));
    };
    return (q(a) << 24) | (q(r) << 16) | (q(g) << 8) | q(b);
}

inline void SpanSolid(uint32_t* row, int n, uint32_t c) {
    if ((c >> 24) == 255)
        std::fill(row, row + n, c);
    else if ((c >> 24) != 0)
        for (int i = 0; i < n; i++)
            row[i] = Blend(row[i], c);
}

} // namespace

void FillRect(Framebuffer& fb, const IRect& r0, uint32_t argb) {
    IRect r = Intersect(r0, fb.Bounds());
    for (int y = r.y0; y < r.y1; y++)
        std::fill(&fb.px[(size_t)y * fb.width + r.x0], &fb.px[(size_t)y * fb.width + r.x1], argb);
}

void DrawQuad(Framebuffer& fb, const RQuad& q, float tx, float ty, const DrawParams& p) {
    // Same 1/16 px snapping as the triangle path.
    const float X0 = std::round((q.x0 + tx) * 16.f) / 16.f, X1 = std::round((q.x1 + tx) * 16.f) / 16.f;
    const float Y0 = std::round((q.y0 + ty) * 16.f) / 16.f, Y1 = std::round((q.y1 + ty) * 16.f) / 16.f;
    IRect r{(int)std::ceil(X0 - 0.5f), (int)std::ceil(Y0 - 0.5f), (int)std::ceil(X1 - 0.5f), (int)std::ceil(Y1 - 0.5f)};
    r = Intersect(r, p.clip);
    if (r.Empty())
        return;

    const float inv_w = 1.f / (X1 - X0), inv_h = 1.f / (Y1 - Y0);
    const bool sampled = p.tex || p.shader;
    const float dudx = (q.u1 - q.u0) * inv_w, dvdy = (q.v1 - q.v0) * inv_h;

    bool nearest = true;
    if (p.tex)
        nearest = std::fabs(dudx * p.tex->w - 1.f) < 0.01f && std::fabs(dvdy * p.tex->h - 1.f) < 0.01f;

    const Rgba c00 = Unpack(q.c00), c10 = Unpack(q.c10), c01 = Unpack(q.c01);

    for (int y = r.y0; y < r.y1; y++) {
        uint32_t* row = &fb.px[(size_t)y * fb.width];
        const float fy = ((y + 0.5f) - Y0) * inv_h;
        uint32_t row_col = q.c00;
        if (q.color_mode == 1)
            row_col = PackF(c00.r + (c01.r - c00.r) * fy, c00.g + (c01.g - c00.g) * fy, c00.b + (c01.b - c00.b) * fy,
                            c00.a + (c01.a - c00.a) * fy);

        if (!sampled && q.color_mode != 2) {
            SpanSolid(row + r.x0, r.x1 - r.x0, row_col);
            continue;
        }
        const float v = q.v0 + ((y + 0.5f) - Y0) * dvdy;
        for (int x = r.x0; x < r.x1; x++) {
            const float fx = ((x + 0.5f) - X0) * inv_w;
            uint32_t col = row_col;
            if (q.color_mode == 2)
                col = PackF(c00.r + (c10.r - c00.r) * fx, c00.g + (c10.g - c00.g) * fx, c00.b + (c10.b - c00.b) * fx,
                            c00.a + (c10.a - c00.a) * fx);
            uint32_t src = col;
            if (sampled) {
                const float u = q.u0 + ((x + 0.5f) - X0) * dudx;
                uint32_t s;
                if (p.shader)
                    s = ShadeGradient(p.shader, u, v);
                else
                    s = nearest ? SampleNearest(p.tex, u, v) : SampleBilinear(p.tex, u, v);
                src = Modulate(s, col);
            }
            row[x] = Blend(row[x], src);
        }
    }
}

namespace {

struct Plane {
    float a = 0, b = 0, c = 0; // value = a*x + b*y + c
    void Setup(const RVertex& v0, const RVertex& v1, const RVertex& v2, float a0, float a1, float a2, float inv_det) {
        a = ((a1 - a0) * (v2.y - v0.y) - (a2 - a0) * (v1.y - v0.y)) * inv_det;
        b = ((a2 - a0) * (v1.x - v0.x) - (a1 - a0) * (v2.x - v0.x)) * inv_det;
        c = a0 - a * v0.x - b * v0.y;
    }
    float At(float x, float y) const { return a * x + b * y + c; }
};

inline bool TopLeft(int64_t ax, int64_t ay, int64_t bx, int64_t by) {
    return (ay == by && bx > ax) || (by < ay);
}

void DrawTri(Framebuffer& fb, RVertex A, RVertex B, RVertex C, const DrawParams& p) {
    const int SUB = 16;
    int64_t ax = std::llround(A.x * SUB), ay = std::llround(A.y * SUB);
    int64_t bx = std::llround(B.x * SUB), by = std::llround(B.y * SUB);
    int64_t cx = std::llround(C.x * SUB), cy = std::llround(C.y * SUB);
    int64_t area = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
    if (area == 0)
        return;
    if (area < 0) {
        std::swap(B, C);
        std::swap(bx, cx);
        std::swap(by, cy);
        area = -area;
    }

    IRect r{(int)std::floor(std::min({ax, bx, cx}) / (double)SUB),
            (int)std::floor(std::min({ay, by, cy}) / (double)SUB),
            (int)std::ceil(std::max({ax, bx, cx}) / (double)SUB) + 1,
            (int)std::ceil(std::max({ay, by, cy}) / (double)SUB) + 1};
    r = Intersect(r, p.clip);
    if (r.Empty())
        return;

    // Edge functions E(p) = (b-a) x (p-a), inside when >= 0 (strict on non top-left edges).
    struct Edge {
        int64_t dx, dy, w0;
    };
    auto setup = [&](int64_t x0, int64_t y0, int64_t x1, int64_t y1) {
        Edge e;
        const int64_t px = (int64_t)r.x0 * SUB + SUB / 2, py = (int64_t)r.y0 * SUB + SUB / 2;
        e.w0 = (x1 - x0) * (py - y0) - (y1 - y0) * (px - x0) + (TopLeft(x0, y0, x1, y1) ? 0 : -1);
        e.dx = -(y1 - y0) * SUB; // per +1 px in x
        e.dy = (x1 - x0) * SUB;  // per +1 px in y
        return e;
    };
    const Edge e0 = setup(bx, by, cx, cy), e1 = setup(cx, cy, ax, ay), e2 = setup(ax, ay, bx, by);

    const float det = (B.x - A.x) * (C.y - A.y) - (C.x - A.x) * (B.y - A.y);
    if (det == 0.f)
        return;
    const float inv_det = 1.f / det;

    const bool constant = A.c == B.c && A.c == C.c;
    Plane pr, pg, pb, pa, pu, pv;
    if (!constant) {
        const Rgba ca = Unpack(A.c), cb = Unpack(B.c), cc = Unpack(C.c);
        pr.Setup(A, B, C, ca.r, cb.r, cc.r, inv_det);
        pg.Setup(A, B, C, ca.g, cb.g, cc.g, inv_det);
        pb.Setup(A, B, C, ca.b, cb.b, cc.b, inv_det);
        pa.Setup(A, B, C, ca.a, cb.a, cc.a, inv_det);
    }
    const bool sampled = p.tex || p.shader;
    bool nearest = true;
    if (sampled) {
        pu.Setup(A, B, C, A.u, B.u, C.u, inv_det);
        pv.Setup(A, B, C, A.v, B.v, C.v, inv_det);
        if (p.tex)
            nearest = std::fabs(pu.a * p.tex->w - 1.f) < 0.01f && std::fabs(pv.b * p.tex->h - 1.f) < 0.01f &&
                      std::fabs(pu.b) < 1e-6f && std::fabs(pv.a) < 1e-6f;
    }

    int64_t w0r = e0.w0, w1r = e1.w0, w2r = e2.w0;
    for (int y = r.y0; y < r.y1; y++, w0r += e0.dy, w1r += e1.dy, w2r += e2.dy) {
        uint32_t* row = &fb.px[(size_t)y * fb.width];
        int64_t w0 = w0r, w1 = w1r, w2 = w2r;
        bool entered = false;
        const float fy = y + 0.5f;
        for (int x = r.x0; x < r.x1; x++, w0 += e0.dx, w1 += e1.dx, w2 += e2.dx) {
            if ((w0 | w1 | w2) < 0) {
                if (entered)
                    break; // convex: left the triangle on this row
                continue;
            }
            entered = true;
            const float fx = x + 0.5f;
            uint32_t col = constant ? A.c : PackF(pr.At(fx, fy), pg.At(fx, fy), pb.At(fx, fy), pa.At(fx, fy));
            uint32_t src = col;
            if (sampled) {
                const float u = pu.At(fx, fy), v = pv.At(fx, fy);
                uint32_t s;
                if (p.shader)
                    s = ShadeGradient(p.shader, u, v);
                else
                    s = nearest ? SampleNearest(p.tex, u, v) : SampleBilinear(p.tex, u, v);
                src = Modulate(s, col);
            }
            row[x] = Blend(row[x], src);
        }
    }
}

} // namespace

void DrawTriangles(Framebuffer& fb, const RVertex* v, const int* idx, int n_idx, const DrawParams& p) {
    for (int i = 0; i + 2 < n_idx; i += 3)
        DrawTri(fb, v[idx[i]], v[idx[i + 1]], v[idx[i + 2]], p);
}

} // namespace deck
