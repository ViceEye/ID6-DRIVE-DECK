// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform/FlatFiles.h"
#include "render/SoftRenderer.h"
#include "render/ImageIO.h"
#include <RmlUi/Core/DecorationTypes.h>
#include <RmlUi/Core/Dictionary.h>
#include <RmlUi/Core/Log.h>
#include <RmlUi/Core/Variant.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

namespace deck {

namespace {

uint64_t Fnv(const void* data, size_t n, uint64_t h = 1469598103934665603ull) {
    const unsigned char* p = (const unsigned char*)data;
    for (size_t i = 0; i < n; i++)
        h = (h ^ p[i]) * 1099511628211ull;
    return h;
}

uint64_t Mix(uint64_t h, uint64_t v) {
    h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
    h ^= h >> 31;
    h *= 0xbf58476d1ce4e5b9ull;
    return h ^ (h >> 29);
}

uint64_t FloatBits(float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}

uint32_t ToArgb(Rml::ColourbPremultiplied c) {
    return PackPremul(c.red, c.green, c.blue, c.alpha);
}

} // namespace

struct SoftRenderer::Geometry {
    std::vector<Rml::Vertex> vertices;
    std::vector<int> tri_indices; // triangles that are not axis-aligned quads
    std::vector<RQuad> quads;
    uint64_t hash = 0;
    float minx = 0, miny = 0, maxx = 0, maxy = 0;
};

SoftRenderer::SoftRenderer(int width, int height) {
    fb_.Resize(width, height);
}

SoftRenderer::~SoftRenderer() {
    FreeReleased();
}

static bool TryQuad(const Rml::Vertex* v, const int* id, RQuad& q) {
    int u[6], n = 0;
    for (int i = 0; i < 6; i++) {
        bool seen = false;
        for (int j = 0; j < n; j++)
            seen |= (u[j] == id[i]);
        if (!seen)
            u[n++] = id[i];
    }
    if (n != 4)
        return false;
    float xs[2] = {v[u[0]].position.x, 0}, ys[2] = {v[u[0]].position.y, 0};
    int nx = 1, ny = 1;
    for (int i = 1; i < 4; i++) {
        const float x = v[u[i]].position.x, y = v[u[i]].position.y;
        if (x != xs[0]) {
            if (nx == 2 && x != xs[1])
                return false;
            xs[1] = x;
            nx = 2;
        }
        if (y != ys[0]) {
            if (ny == 2 && y != ys[1])
                return false;
            ys[1] = y;
            ny = 2;
        }
    }
    if (nx != 2 || ny != 2)
        return false;
    const float x0 = std::min(xs[0], xs[1]), x1 = std::max(xs[0], xs[1]);
    const float y0 = std::min(ys[0], ys[1]), y1 = std::max(ys[0], ys[1]);
    const Rml::Vertex* corner[4] = {nullptr, nullptr, nullptr, nullptr}; // TL TR BL BR
    for (int i = 0; i < 4; i++) {
        const Rml::Vertex& vv = v[u[i]];
        const int k = (vv.position.x == x0 ? 0 : 1) + (vv.position.y == y0 ? 0 : 2);
        if (corner[k])
            return false;
        corner[k] = &vv;
    }
    // The two triangles must share a diagonal: the corner each one leaves out must be opposite.
    auto missing = [&](const int* t) {
        for (int k = 0; k < 4; k++) {
            bool used = false;
            for (int i = 0; i < 3; i++)
                used |= (&v[t[i]] == corner[k]);
            if (!used)
                return k;
        }
        return -1;
    };
    const int m0 = missing(id), m1 = missing(id + 3);
    if (m0 < 0 || m1 < 0 || m0 + m1 != 3)
        return false;
    const Rml::Vertex &TL = *corner[0], &TR = *corner[1], &BL = *corner[2], &BR = *corner[3];
    // Texture coordinates must be separable (u by x, v by y) for the span filler.
    if (TL.tex_coord.x != BL.tex_coord.x || TR.tex_coord.x != BR.tex_coord.x || TL.tex_coord.y != TR.tex_coord.y ||
        BL.tex_coord.y != BR.tex_coord.y)
        return false;
    q.x0 = x0;
    q.y0 = y0;
    q.x1 = x1;
    q.y1 = y1;
    q.c00 = ToArgb(TL.colour);
    q.c10 = ToArgb(TR.colour);
    q.c01 = ToArgb(BL.colour);
    q.c11 = ToArgb(BR.colour);
    q.u0 = TL.tex_coord.x;
    q.v0 = TL.tex_coord.y;
    q.u1 = BR.tex_coord.x;
    q.v1 = BR.tex_coord.y;
    if (q.c00 == q.c10 && q.c00 == q.c01 && q.c00 == q.c11)
        q.color_mode = 0;
    else if (q.c00 == q.c10 && q.c01 == q.c11)
        q.color_mode = 1;
    else if (q.c00 == q.c01 && q.c10 == q.c11)
        q.color_mode = 2;
    else
        return false; // bilinear colour: let the triangle path interpolate it exactly
    return true;
}

Rml::CompiledGeometryHandle SoftRenderer::CompileGeometry(Rml::Span<const Rml::Vertex> vertices,
                                                          Rml::Span<const int> indices) {
    auto* g = new Geometry;
    g->vertices.assign(vertices.begin(), vertices.end());
    g->hash = Fnv(vertices.data(), vertices.size() * sizeof(Rml::Vertex));
    g->hash = Fnv(indices.data(), indices.size() * sizeof(int), g->hash);
    if (!vertices.empty()) {
        g->minx = g->maxx = vertices[0].position.x;
        g->miny = g->maxy = vertices[0].position.y;
        for (const auto& v : vertices) {
            g->minx = std::min(g->minx, v.position.x);
            g->maxx = std::max(g->maxx, v.position.x);
            g->miny = std::min(g->miny, v.position.y);
            g->maxy = std::max(g->maxy, v.position.y);
        }
    }
    size_t i = 0;
    for (; i + 6 <= indices.size(); i += 6) {
        RQuad q;
        if (TryQuad(g->vertices.data(), indices.data() + i, q))
            g->quads.push_back(q);
        else
            g->tri_indices.insert(g->tri_indices.end(), indices.begin() + i, indices.begin() + i + 6);
    }
    g->tri_indices.insert(g->tri_indices.end(), indices.begin() + i, indices.end());
    return reinterpret_cast<Rml::CompiledGeometryHandle>(g);
}

void SoftRenderer::ReleaseGeometry(Rml::CompiledGeometryHandle geometry) {
    // Deferred: the current frame's item list may still point at it.
    released_geometry_.push_back(reinterpret_cast<Geometry*>(geometry));
}

Rml::TextureHandle SoftRenderer::LoadTexture(Rml::Vector2i& dimensions, const Rml::String& source) {
    auto t = std::make_unique<Texture>();
    if (!LoadImagePremultiplied(ResolveUiPath(source), t->w, t->h, t->px)) {
        Rml::Log::Message(Rml::Log::LT_WARNING, "Could not load image %s", source.c_str());
        return 0;
    }
    dimensions = {t->w, t->h};
    t->id = next_texture_id_++;
    const uint64_t id = t->id;
    textures_[id] = std::move(t);
    return (Rml::TextureHandle)id;
}

Rml::TextureHandle SoftRenderer::GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i dimensions) {
    auto t = std::make_unique<Texture>();
    t->w = dimensions.x;
    t->h = dimensions.y;
    t->px.resize((size_t)t->w * t->h);
    for (size_t i = 0; i < t->px.size(); i++)
        t->px[i] = PackPremul(source[i * 4], source[i * 4 + 1], source[i * 4 + 2], source[i * 4 + 3]);
    t->id = next_texture_id_++;
    const uint64_t id = t->id;
    textures_[id] = std::move(t);
    return (Rml::TextureHandle)id;
}

void SoftRenderer::ReleaseTexture(Rml::TextureHandle texture) {
    released_textures_.push_back((uint64_t)texture);
}

void SoftRenderer::EnableScissorRegion(bool enable) {
    scissor_on_ = enable;
}

void SoftRenderer::SetScissorRegion(Rml::Rectanglei region) {
    scissor_ = {region.Left(), region.Top(), region.Right(), region.Bottom()};
}

void SoftRenderer::SetTransform(const Rml::Matrix4f* transform) {
    if (!transform) {
        transform_ = -1;
        return;
    }
    transforms_.push_back(*transform);
    transform_hashes_.push_back(Fnv(transform->data(), sizeof(float) * 16));
    transform_ = (int)transforms_.size() - 1;
}

void SoftRenderer::EnableClipMask(bool enable) {
    if (enable && !unsupported_)
        Rml::Log::Message(Rml::Log::LT_WARNING,
                          "SoftRenderer: clip masks (rounded overflow clipping) are not supported");
    unsupported_ |= enable;
}

Rml::LayerHandle SoftRenderer::PushLayer() {
    if (!unsupported_)
        Rml::Log::Message(Rml::Log::LT_WARNING, "SoftRenderer: layers/filters are not supported, drawing in place");
    unsupported_ = true;
    return {};
}

Rml::CompiledShaderHandle SoftRenderer::CompileShader(const Rml::String& name, const Rml::Dictionary& parameters) {
    if (name != "linear-gradient") {
        Rml::Log::Message(Rml::Log::LT_WARNING, "SoftRenderer: shader '%s' not supported", name.c_str());
        return {};
    }
    auto* s = new GradientShader;
    s->id = next_shader_id_++;
    const Rml::Vector2f p0 = Rml::Get(parameters, "p0", Rml::Vector2f(0.f));
    const Rml::Vector2f p1 = Rml::Get(parameters, "p1", Rml::Vector2f(0.f));
    s->repeating = Rml::Get(parameters, "repeating", false);
    s->px = p0.x;
    s->py = p0.y;
    s->vx = p1.x - p0.x;
    s->vy = p1.y - p0.y;
    const float len2 = s->vx * s->vx + s->vy * s->vy;
    s->inv_len2 = len2 > 0 ? 1.f / len2 : 0.f;

    std::vector<float> pos;
    std::vector<Rml::ColourbPremultiplied> col;
    auto it = parameters.find("color_stop_list");
    if (it != parameters.end() && it->second.GetType() == Rml::Variant::COLORSTOPLIST)
        for (const Rml::ColorStop& stop : it->second.GetReference<Rml::ColorStopList>()) {
            pos.push_back(stop.position.number);
            col.push_back(stop.color);
        }
    if (pos.empty()) {
        pos = {0.f};
        col = {Rml::ColourbPremultiplied(0, 0)};
    }
    // Same evaluation as RmlUi's GL3 shader: start at stop 0, smoothstep towards each next stop.
    for (int i = 0; i < GradientShader::kLut; i++) {
        const float t = float(i) / (GradientShader::kLut - 1);
        float r = col[0].red, g = col[0].green, b = col[0].blue, a = col[0].alpha;
        for (size_t k = 1; k < pos.size(); k++) {
            const float e0 = pos[k - 1], e1 = pos[k];
            float x = e1 > e0 ? (t - e0) / (e1 - e0) : (t >= e1 ? 1.f : 0.f);
            x = std::min(1.f, std::max(0.f, x));
            const float f = x * x * (3.f - 2.f * x);
            r += (col[k].red - r) * f;
            g += (col[k].green - g) * f;
            b += (col[k].blue - b) * f;
            a += (col[k].alpha - a) * f;
        }
        auto q = [](float v) {
            return (uint8_t)std::min(255.f, std::max(0.f, v + 0.5f));
        };
        s->lut[i] = PackPremul(q(r), q(g), q(b), q(a));
    }
    uint64_t h = Fnv(s->lut, sizeof(s->lut));
    h = Mix(h, FloatBits(s->px));
    h = Mix(h, FloatBits(s->py));
    h = Mix(h, FloatBits(s->vx));
    h = Mix(h, FloatBits(s->vy));
    h = Mix(h, s->repeating);
    s->hash = h;
    return reinterpret_cast<Rml::CompiledShaderHandle>(s);
}

void SoftRenderer::RenderShader(Rml::CompiledShaderHandle shader, Rml::CompiledGeometryHandle geometry,
                                Rml::Vector2f translation, Rml::TextureHandle texture) {
    Record(geometry, translation, texture, reinterpret_cast<const GradientShader*>(shader));
}

void SoftRenderer::ReleaseShader(Rml::CompiledShaderHandle shader) {
    released_shaders_.push_back(reinterpret_cast<GradientShader*>(shader));
}

void SoftRenderer::BeginFrame() {
    items_.clear();
    // Keep the transform that is currently set (if any) valid in this frame's table.
    if (transform_ >= 0) {
        Rml::Matrix4f m = transforms_[transform_];
        uint64_t h = transform_hashes_[transform_];
        transforms_.assign(1, m);
        transform_hashes_.assign(1, h);
        transform_ = 0;
    } else {
        transforms_.clear();
        transform_hashes_.clear();
    }
}

void SoftRenderer::RenderGeometry(Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation,
                                  Rml::TextureHandle texture) {
    Record(geometry, translation, texture, nullptr);
}

void SoftRenderer::Record(Rml::CompiledGeometryHandle handle, Rml::Vector2f translation, Rml::TextureHandle texture,
                          const GradientShader* shader) {
    const Geometry* g = reinterpret_cast<const Geometry*>(handle);
    if (!g || g->vertices.empty())
        return;
    Item it;
    it.geom = g;
    it.translation = translation;
    it.tex = nullptr;
    if (texture) {
        auto f = textures_.find((uint64_t)texture);
        if (f == textures_.end())
            return;
        it.tex = f->second.get();
    }
    it.shader = shader;
    it.transform = transform_;
    it.scissor_on = scissor_on_;
    it.scissor = scissor_on_ ? scissor_ : IRect{};

    IRect bb;
    if (transform_ < 0) {
        bb = {(int)std::floor(g->minx + translation.x), (int)std::floor(g->miny + translation.y),
              (int)std::ceil(g->maxx + translation.x) + 1, (int)std::ceil(g->maxy + translation.y) + 1};
    } else {
        const Rml::Matrix4f& m = transforms_[transform_];
        float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
        bool behind = false;
        for (const auto& v : g->vertices) {
            Rml::Vector4f p = m * Rml::Vector4f(v.position.x + translation.x, v.position.y + translation.y, 0, 1);
            if (p.w <= 0) {
                behind = true;
                break;
            }
            x0 = std::min(x0, p.x / p.w);
            x1 = std::max(x1, p.x / p.w);
            y0 = std::min(y0, p.y / p.w);
            y1 = std::max(y1, p.y / p.w);
        }
        bb = behind ? fb_.Bounds()
                    : IRect{(int)std::floor(x0) - 1, (int)std::floor(y0) - 1, (int)std::ceil(x1) + 2,
                            (int)std::ceil(y1) + 2};
    }
    bb = Intersect(bb, fb_.Bounds());
    if (scissor_on_)
        bb = Intersect(bb, scissor_);
    it.bbox = bb;

    uint64_t k = g->hash;
    k = Mix(k, FloatBits(translation.x));
    k = Mix(k, FloatBits(translation.y));
    k = Mix(k, it.tex ? it.tex->id : 0);
    k = Mix(k, shader ? shader->hash : 0);
    k = Mix(k, transform_ >= 0 ? transform_hashes_[transform_] : 0);
    if (scissor_on_)
        k = Mix(Mix(Mix(Mix(k, (uint64_t)scissor_.x0), (uint64_t)scissor_.y0), (uint64_t)scissor_.x1),
                (uint64_t)scissor_.y1);
    it.key = k;
    items_.push_back(it);
}

void SoftRenderer::Draw(const Item& it, const IRect& damage) {
    DrawParams p;
    p.tex = it.tex;
    p.shader = it.shader;
    p.clip = it.scissor_on ? Intersect(damage, it.scissor) : damage;
    if (p.clip.Empty())
        return;
    const Geometry* g = it.geom;
    const float tx = it.translation.x, ty = it.translation.y;

    if (it.transform < 0) {
        for (const RQuad& q : g->quads)
            DrawQuad(fb_, q, tx, ty, p);
        if (!g->tri_indices.empty()) {
            scratch_.resize(g->vertices.size());
            for (size_t i = 0; i < g->vertices.size(); i++) {
                const Rml::Vertex& v = g->vertices[i];
                scratch_[i] = {v.position.x + tx, v.position.y + ty, ToArgb(v.colour), v.tex_coord.x, v.tex_coord.y};
            }
            DrawTriangles(fb_, scratch_.data(), g->tri_indices.data(), (int)g->tri_indices.size(), p);
        }
        return;
    }

    // Transformed: everything takes the triangle path, quads split back into two triangles.
    const Rml::Matrix4f& m = transforms_[it.transform];
    scratch_.resize(g->vertices.size());
    for (size_t i = 0; i < g->vertices.size(); i++) {
        const Rml::Vertex& v = g->vertices[i];
        Rml::Vector4f q = m * Rml::Vector4f(v.position.x + tx, v.position.y + ty, 0, 1);
        const float w = q.w > 1e-6f ? q.w : 1e-6f;
        scratch_[i] = {q.x / w, q.y / w, ToArgb(v.colour), v.tex_coord.x, v.tex_coord.y};
    }
    DrawTriangles(fb_, scratch_.data(), g->tri_indices.data(), (int)g->tri_indices.size(), p);
    for (const RQuad& q : g->quads) {
        auto P = [&](float x, float y, uint32_t c, float u, float v) {
            Rml::Vector4f r = m * Rml::Vector4f(x + tx, y + ty, 0, 1);
            const float w = r.w > 1e-6f ? r.w : 1e-6f;
            return RVertex{r.x / w, r.y / w, c, u, v};
        };
        RVertex quad[4] = {P(q.x0, q.y0, q.c00, q.u0, q.v0), P(q.x1, q.y0, q.c10, q.u1, q.v0),
                           P(q.x0, q.y1, q.c01, q.u0, q.v1), P(q.x1, q.y1, q.c11, q.u1, q.v1)};
        static const int idx[6] = {0, 1, 3, 0, 3, 2};
        DrawTriangles(fb_, quad, idx, 6, p);
    }
}

void SoftRenderer::ComputeDamage() {
    if (items_.size() == prev_.size()) {
        bool same = true;
        for (size_t i = 0; i < items_.size() && same; i++)
            same = items_[i].key == prev_[i].key;
        if (same)
            return;
    }

    std::unordered_map<uint64_t, int> cnt_new, cnt_old;
    cnt_new.reserve(items_.size() * 2);
    cnt_old.reserve(prev_.size() * 2);
    for (const Item& it : items_)
        cnt_new[it.key]++;
    for (const Prev& p : prev_)
        cnt_old[p.key]++;

    std::vector<uint64_t> old_seq, new_seq;
    for (const Prev& p : prev_) {
        auto f = cnt_new.find(p.key);
        if (f != cnt_new.end() && f->second > 0) {
            f->second--;
            old_seq.push_back(p.key);
        } else
            damage_.push_back(p.bbox); // disappeared
    }
    for (const Item& it : items_) {
        auto f = cnt_old.find(it.key);
        if (f != cnt_old.end() && f->second > 0) {
            f->second--;
            new_seq.push_back(it.key);
        } else
            damage_.push_back(it.bbox); // appeared
    }
    // Items that survived must keep their relative order, or overlaps outside the damage would be wrong.
    if (old_seq != new_seq) {
        damage_.assign(1, fb_.Bounds());
        stats_.full = true;
    }
}

static void MergeRects(std::vector<IRect>& rs, const IRect& bounds) {
    std::vector<IRect> out;
    for (const IRect& r0 : rs) {
        IRect r = Intersect(r0, bounds);
        if (!r.Empty())
            out.push_back(r);
    }
    const int kGap = 8;
    bool merged = true;
    while (merged) {
        merged = false;
        for (size_t i = 0; i < out.size() && !merged; i++)
            for (size_t j = i + 1; j < out.size() && !merged; j++) {
                const IRect a{out[i].x0 - kGap, out[i].y0 - kGap, out[i].x1 + kGap, out[i].y1 + kGap};
                if (Overlaps(a, out[j])) {
                    out[i] = Union(out[i], out[j]);
                    out.erase(out.begin() + j);
                    merged = true;
                }
            }
    }
    long long area = 0;
    IRect all;
    for (const IRect& r : out) {
        area += r.Area();
        all = Union(all, r);
    }
    if (out.size() > 12 || area * 10 > bounds.Area() * 6)
        out.assign(1, all.Area() * 10 > bounds.Area() * 6 ? bounds : all);
    rs.swap(out);
}

const std::vector<IRect>& SoftRenderer::EndFrame() {
    stats_ = FrameStats{};
    stats_.items = (int)items_.size();
    damage_.clear();
    if (full_) {
        damage_.push_back(fb_.Bounds());
        stats_.full = true;
    } else
        ComputeDamage();
    MergeRects(damage_, fb_.Bounds());

    if (!damage_.empty()) {
        const auto t0 = std::chrono::steady_clock::now();
        for (const IRect& d : damage_) {
            FillRect(fb_, d, clear_);
            for (const Item& it : items_)
                if (Overlaps(it.bbox, d))
                    Draw(it, d);
            stats_.damage_px += d.Area();
        }
        stats_.raster_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    }
    stats_.damage_rects = (int)damage_.size();

    prev_.resize(items_.size());
    for (size_t i = 0; i < items_.size(); i++)
        prev_[i] = {items_[i].key, items_[i].bbox};
    items_.clear();
    full_ = false;
    FreeReleased();
    return damage_;
}

void SoftRenderer::FreeReleased() {
    for (Geometry* g : released_geometry_)
        delete g;
    released_geometry_.clear();
    for (uint64_t id : released_textures_)
        textures_.erase(id);
    released_textures_.clear();
    for (GradientShader* s : released_shaders_)
        delete s;
    released_shaders_.clear();
}

} // namespace deck
