// SPDX-License-Identifier: GPL-3.0-or-later
// RmlUi render interface that rasterizes on the CPU into a retained framebuffer and redraws only what changed.
//
// RenderGeometry() does not draw: it records a draw item with a content key (geometry hash, translation, texture,
// shader, scissor, transform) and a screen bounding box. EndFrame() diffs the items against the previous frame:
// the boxes of items that appeared or disappeared are the damage; each damage rect is cleared and every item
// touching it is redrawn in order, clipped to it. An unchanged item list draws nothing.
#pragma once
#include "render/Raster.h"
#include <RmlUi/Core/RenderInterface.h>
#include <memory>
#include <unordered_map>
#include <vector>

namespace deck {

struct FrameStats {
    int items = 0;
    int damage_rects = 0;
    long long damage_px = 0;
    bool full = false;
    double raster_ms = 0;
};

class SoftRenderer : public Rml::RenderInterface {
public:
    SoftRenderer(int width, int height);
    ~SoftRenderer() override;

    void SetClearColor(uint32_t argb) {
        clear_ = argb;
        InvalidateAll();
    }
    void InvalidateAll() { full_ = true; }

    void BeginFrame();
    // Damage of this frame, in framebuffer pixels. Empty: the screen is already correct, present nothing.
    const std::vector<IRect>& EndFrame();

    const Framebuffer& GetFramebuffer() const { return fb_; }
    const FrameStats& GetStats() const { return stats_; }
    size_t TextureCount() const { return textures_.size(); }
    uint64_t TexturesCreated() const { return next_texture_id_ - 1; }
    bool UsedUnsupportedFeature() const { return unsupported_; }

    Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex> vertices,
                                                Rml::Span<const int> indices) override;
    void RenderGeometry(Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation,
                        Rml::TextureHandle texture) override;
    void ReleaseGeometry(Rml::CompiledGeometryHandle geometry) override;
    Rml::TextureHandle LoadTexture(Rml::Vector2i& dimensions, const Rml::String& source) override;
    Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i dimensions) override;
    void ReleaseTexture(Rml::TextureHandle texture) override;
    void EnableScissorRegion(bool enable) override;
    void SetScissorRegion(Rml::Rectanglei region) override;
    void SetTransform(const Rml::Matrix4f* transform) override;
    Rml::CompiledShaderHandle CompileShader(const Rml::String& name, const Rml::Dictionary& parameters) override;
    void RenderShader(Rml::CompiledShaderHandle shader, Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation,
                      Rml::TextureHandle texture) override;
    void ReleaseShader(Rml::CompiledShaderHandle shader) override;
    void EnableClipMask(bool enable) override;
    Rml::LayerHandle PushLayer() override;

private:
    struct Geometry;
    struct Item {
        const Geometry* geom;
        Rml::Vector2f translation;
        const Texture* tex;
        const GradientShader* shader;
        int transform; // index into transforms_, -1 = none
        IRect scissor; // empty + !scissor_on = none
        bool scissor_on;
        uint64_t key;
        IRect bbox;
    };
    struct Prev {
        uint64_t key;
        IRect bbox;
    };

    void Record(Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation, Rml::TextureHandle texture,
                const GradientShader* shader);
    void Draw(const Item& it, const IRect& clip);
    void ComputeDamage();
    void FreeReleased();

    Framebuffer fb_;
    uint32_t clear_ = 0xff000000u;
    bool full_ = true;
    bool unsupported_ = false;

    bool scissor_on_ = false;
    IRect scissor_;
    int transform_ = -1;
    std::vector<Rml::Matrix4f> transforms_;
    std::vector<uint64_t> transform_hashes_;

    std::vector<Item> items_;
    std::vector<Prev> prev_;
    std::vector<IRect> damage_;
    FrameStats stats_;

    std::unordered_map<uint64_t, std::unique_ptr<Texture>> textures_;
    uint64_t next_texture_id_ = 1;
    std::vector<Geometry*> released_geometry_;
    std::vector<uint64_t> released_textures_;
    std::vector<GradientShader*> released_shaders_;
    uint64_t next_shader_id_ = 1;
    std::vector<RVertex> scratch_;
};

} // namespace deck
