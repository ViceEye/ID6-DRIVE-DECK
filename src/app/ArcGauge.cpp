// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/ArcGauge.h"
#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/Factory.h>
#include <RmlUi/Core/Mesh.h>
#include <RmlUi/Core/RenderManager.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace deck {

namespace {
const float kPi = 3.14159265358979f;

// sin/cos from + and * only (no libm; built with -ffp-contract=off), so meshes are bit-identical on macOS and QNX,
// whose libm results differ in the last bit. Range-reduced to [-pi/4, pi/4], Taylor to x^13, error < 1e-15.
void DetSinCos(double a, double& s, double& c) {
    const double pi = 3.14159265358979323846, half_pi = pi / 2;
    double k = a / half_pi;
    k = k >= 0 ? (double)(long long)(k + 0.5) : -(double)(long long)(-k + 0.5);
    const double x = a - k * half_pi, x2 = x * x;
    const double sn =
        x * (1 - x2 / 6 * (1 - x2 / 20 * (1 - x2 / 42 * (1 - x2 / 72 * (1 - x2 / 110 * (1 - x2 / 156))))));
    const double cs = 1 - x2 / 2 * (1 - x2 / 12 * (1 - x2 / 30 * (1 - x2 / 56 * (1 - x2 / 90 * (1 - x2 / 132)))));
    switch (((long long)k % 4 + 4) % 4) {
    case 0:
        s = sn;
        c = cs;
        break;
    case 1:
        s = cs;
        c = -sn;
        break;
    case 2:
        s = -sn;
        c = -cs;
        break;
    default:
        s = -cs;
        c = sn;
        break;
    }
}

Rml::ColourbPremultiplied Col(uint32_t rgb, float alpha = 1.f) {
    return Rml::Colourb(Rml::byte(rgb >> 16), Rml::byte(rgb >> 8), Rml::byte(rgb), 255).ToPremultiplied(alpha);
}

// Annular band from fraction t0 to t1 with a 1 px alpha ramp on the inner and outer edge.
void Band(Rml::Mesh& m, const ArcLayout& L, float r0, float r1, float t0, float t1, uint32_t rgb) {
    if (t1 <= t0)
        return;
    const float sweep = (t1 - t0) * ArcLayout::kSweepDeg;
    const int steps = std::max(2, (int)std::ceil(sweep / 1.5f));
    const float radii[4] = {r0 - 0.5f, r0 + 0.5f, r1 - 0.5f, r1 + 0.5f};
    const float alpha[4] = {0.f, 1.f, 1.f, 0.f};
    const int base = (int)m.vertices.size();
    for (int i = 0; i <= steps; i++) {
        const float t = t0 + (t1 - t0) * i / steps;
        for (int k = 0; k < 4; k++) {
            Rml::Vertex v;
            L.Point(t, radii[k], v.position.x, v.position.y);
            v.colour = Col(rgb, alpha[k]);
            v.tex_coord = {0, 0};
            m.vertices.push_back(v);
        }
    }
    for (int i = 0; i < steps; i++)
        for (int k = 0; k < 3; k++) {
            const int a = base + i * 4 + k, b = a + 1, c = a + 4, d = a + 5;
            m.indices.insert(m.indices.end(), {a, c, b, b, c, d});
        }
}

// Radial tick across [r0, r1] at fraction t, `width` px wide, with 1 px soft sides.
void Tick(Rml::Mesh& m, const ArcLayout& L, float t, float r0, float r1, float width, uint32_t rgb) {
    float cx, cy, ox, oy;
    L.Point(t, r0, cx, cy);
    L.Point(t, r1, ox, oy);
    const float dx = ox - cx, dy = oy - cy, len = std::sqrt(dx * dx + dy * dy);
    const float nx = -dy / len, ny = dx / len;
    const float offs[4] = {-width / 2 - 0.5f, -width / 2 + 0.5f, width / 2 - 0.5f, width / 2 + 0.5f};
    const float alpha[4] = {0.f, 1.f, 1.f, 0.f};
    const int base = (int)m.vertices.size();
    for (int end = 0; end < 2; end++)
        for (int k = 0; k < 4; k++) {
            Rml::Vertex v;
            v.position = {(end ? ox : cx) + nx * offs[k], (end ? oy : cy) + ny * offs[k]};
            v.colour = Col(rgb, alpha[k]);
            v.tex_coord = {0, 0};
            m.vertices.push_back(v);
        }
    for (int k = 0; k < 3; k++) {
        const int a = base + k, b = a + 1, c = base + 4 + k, d = c + 1;
        m.indices.insert(m.indices.end(), {a, c, b, b, c, d});
    }
}

// Filled disc (the round end of a band), 1 px soft edge.
void Disc(Rml::Mesh& m, float x, float y, float r, uint32_t rgb) {
    const int steps = 24, base = (int)m.vertices.size();
    Rml::Vertex c;
    c.position = {x, y};
    c.colour = Col(rgb);
    c.tex_coord = {0, 0};
    m.vertices.push_back(c);
    for (int i = 0; i <= steps; i++) {
        double sn, cs;
        DetSinCos(2 * 3.14159265358979323846 * i / steps, sn, cs);
        for (int k = 0; k < 2; k++) {
            Rml::Vertex v;
            const float rr = r + (k ? 0.5f : -0.5f);
            v.position = {x + rr * (float)cs, y + rr * (float)sn};
            v.colour = Col(rgb, k ? 0.f : 1.f);
            v.tex_coord = {0, 0};
            m.vertices.push_back(v);
        }
    }
    for (int i = 0; i < steps; i++) {
        const int a = base + 1 + i * 2, b = a + 2; // inner ring points a, b; outer a+1, b+1
        m.indices.insert(m.indices.end(), {base, a, b, a, a + 1, b, b, a + 1, b + 1});
    }
}

void RoundBand(Rml::Mesh& m, const ArcLayout& L, float r0, float r1, float t0, float t1, uint32_t rgb) {
    if (t1 - t0 < 0.002f)
        return;
    Band(m, L, r0, r1, t0, t1, rgb);
    const float rm = (r0 + r1) / 2, half = (r1 - r0) / 2;
    for (float t : {t0, t1}) {
        float x, y;
        L.Point(t, rm, x, y);
        Disc(m, x, y, half, rgb);
    }
}

// Straight line (x0,y0)-(x1,y1), `width` px, 1 px soft sides, flat ends.
void Seg(Rml::Mesh& m, float x0, float y0, float x1, float y1, float width, uint32_t rgb) {
    const float dx = x1 - x0, dy = y1 - y0, len = std::sqrt(dx * dx + dy * dy);
    if (len < 0.01f)
        return;
    const float nx = -dy / len, ny = dx / len;
    const float offs[4] = {-width / 2 - 0.5f, -width / 2 + 0.5f, width / 2 - 0.5f, width / 2 + 0.5f};
    const float alpha[4] = {0.f, 1.f, 1.f, 0.f};
    const int base = (int)m.vertices.size();
    for (int end = 0; end < 2; end++)
        for (int k = 0; k < 4; k++) {
            Rml::Vertex v;
            v.position = {(end ? x1 : x0) + nx * offs[k], (end ? y1 : y0) + ny * offs[k]};
            v.colour = Col(rgb, alpha[k]);
            v.tex_coord = {0, 0};
            m.vertices.push_back(v);
        }
    for (int k = 0; k < 3; k++) {
        const int a = base + k, b = a + 1, c = base + 4 + k, d = c + 1;
        m.indices.insert(m.indices.end(), {a, c, b, b, c, d});
    }
}

float Attr(Rml::Element* e, const char* name, float def) {
    return e->GetAttribute<float>(name, def);
}
} // namespace

void ArcLayout::Point(float t, float r, float& x, float& y) const {
    double sn, cs;
    DetSinCos((kStartDeg + kSweepDeg * (double)t) * 3.14159265358979323846 / 180.0, sn, cs);
    x = cx + r * (float)cs;
    y = cy + r * (float)sn;
}

ArcGauge::ArcGauge(const Rml::String& tag) : Rml::Element(tag) {}

void ArcGauge::Register() {
    static Rml::ElementInstancerGeneric<ArcGauge> instancer;
    Rml::Factory::RegisterElementInstancer("arcgauge", &instancer);
    static Rml::ElementInstancerGeneric<GBall> gball;
    Rml::Factory::RegisterElementInstancer("gball", &gball);
}

void ArcGauge::OnResize() {
    dirty_ = true;
}

void ArcGauge::OnAttributeChange(const Rml::ElementAttributes& changed) {
    Rml::Element::OnAttributeChange(changed);
    const float v = Attr(this, "value", 0), p = Attr(this, "peak", -1), w = Attr(this, "warn", -1);
    const int t = GetAttribute<int>("tone", 0);
    if (v != value_ || p != peak_ || w != warn_ || t != tone_) {
        value_ = v;
        peak_ = p;
        warn_ = w;
        tone_ = t;
        dirty_ = true;
    }
}

void ArcGauge::Build() {
    const Rml::Vector2f size = GetBox().GetSize(Rml::BoxArea::Content);
    const float k = size.x / 416.f;
    ArcLayout L;
    L.cx = 208 * k;
    L.cy = 146 * k;
    L.r_in = 104 * k;
    L.r_out = 120 * k;
    Rml::Mesh m;
    const float v = std::min(1.f, std::max(0.f, value_));
    static const uint32_t kTonePx[5] = {0xb7c7d3, 0xfcbe59, 0xff6b5c, 0xff6b5c, 0x6fe9a0};
    RoundBand(m, L, L.r_in, L.r_out, 0.f, 1.f, 0x243140);
    if (warn_ >= 0 && warn_ < 1)
        RoundBand(m, L, 125 * k, 129 * k, warn_, 1.f, 0xff6b5c);
    if (v > 0.f)
        RoundBand(m, L, L.r_in, L.r_out, 0.f, v, kTonePx[tone_ >= 0 && tone_ < 5 ? tone_ : 0]);
    if (peak_ >= 0) {
        const float t = std::min(1.f, peak_);
        Tick(m, L, t, 104 * k, 120 * k, 4 * k, 0xfcfdfc);
        for (float r : {104 * k, 120 * k}) // round ends of the 4 px line
        {
            float x, y;
            L.Point(t, r, x, y);
            Disc(m, x, y, 2 * k, 0xfcfdfc);
        }
    }
    geometry_ = GetRenderManager()->MakeGeometry(std::move(m));
}

GBall::GBall(const Rml::String& tag) : Rml::Element(tag) {}

void GBall::OnResize() {
    dirty_ = true;
}

void GBall::OnAttributeChange(const Rml::ElementAttributes& changed) {
    Rml::Element::OnAttributeChange(changed);
    const float x = Attr(this, "lat", 0), y = Attr(this, "lon", 0);
    const bool d = GetAttribute<int>("dot", 0) != 0;
    const Rml::String p = GetAttribute<Rml::String>("peak", "");
    if (x != lat_ || y != lon_ || d != dot_ || p != peak_) {
        lat_ = x;
        lon_ = y;
        dot_ = d;
        peak_ = p;
        dirty_ = true;
    }
}

void GBall::Build() {
    const Rml::Vector2f size = GetBox().GetSize(Rml::BoxArea::Content);
    const float k = size.x / 412.f, cx = 206 * k, cy = 194 * k, R = 116 * k;
    auto clamp = [](float g) {
        return std::min(1.1f, std::max(-1.1f, g));
    };
    Rml::Mesh m;
    ArcLayout L; // full circles: 4/3 of the gauge's 270 degree sweep
    L.cx = cx;
    L.cy = cy;
    L.r_in = L.r_out = 0;
    for (float r : {R, R / 2})
        Band(m, L, r - 2 * k, r + 2 * k, 0.f, 4.f / 3.f, 0x243140);
    Seg(m, 78 * k, cy, 334 * k, cy, 2 * k, 0x243140);
    Seg(m, cx, 66 * k, cx, 322 * k, 2 * k, 0x243140);
    float p[4];
    if (!peak_.empty() && sscanf(peak_.c_str(), "%f,%f,%f,%f", &p[0], &p[1], &p[2], &p[3]) == 4) {
        const float px[4] = {cx + clamp(p[0]) * R, cx, cx + clamp(p[2]) * R, cx};
        const float py[4] = {cy, cy - clamp(p[1]) * R, cy, cy - clamp(p[3]) * R};
        const float on = 6 * k, period = 12 * k;
        for (int i = 0; i < 4; i++) {
            const float x0 = px[i], y0 = py[i], x1 = px[(i + 1) % 4], y1 = py[(i + 1) % 4];
            const float dx = x1 - x0, dy = y1 - y0, len = std::sqrt(dx * dx + dy * dy);
            for (float s = 0; s < len; s += period) {
                const float e = std::min(len, s + on);
                Seg(m, x0 + dx * s / len, y0 + dy * s / len, x0 + dx * e / len, y0 + dy * e / len, 2 * k, 0x5d6d7b);
            }
        }
    }
    if (dot_)
        Disc(m, cx + clamp(lat_) * R, cy - clamp(lon_) * R, 12 * k, 0xfcfdfc);
    geometry_ = GetRenderManager()->MakeGeometry(std::move(m));
}

void GBall::OnRender() {
    if (dirty_ && GetRenderManager()) {
        Build();
        dirty_ = false;
    }
    geometry_.Render(GetAbsoluteOffset(Rml::BoxArea::Content));
}

void ArcGauge::OnRender() {
    if (dirty_ && GetRenderManager()) {
        Build();
        dirty_ = false;
    }
    geometry_.Render(GetAbsoluteOffset(Rml::BoxArea::Content));
}

} // namespace deck
