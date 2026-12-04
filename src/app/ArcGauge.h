// SPDX-License-Identifier: GPL-3.0-or-later
// <arcgauge value="0..1" peak="0..1|-1" warn="0..1|-1" tone="0..4"/>: the 270° gauge as one anti-aliased mesh.
// Drawn in a 416 x 268 design box (centre 208,146), scaled with the element's width.
// tone: 0 grey, 1 amber (cold), 2/3 red (warning / critical), 4 green (a temperature in range).
// Both elements rebuild their mesh only when an attribute or the size changes, and otherwise re-submit the same
// geometry, so the renderer's draw-list diff sees no change.
#pragma once
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/Geometry.h>

namespace deck {

struct ArcLayout {
    float cx, cy, r_in, r_out;
    static constexpr float kStartDeg = 135.f, kSweepDeg = 270.f;
    // Screen-space point at fraction t of the sweep, at radius r (relative to the element's content box).
    void Point(float t, float r, float& x, float& y) const;
};

class ArcGauge : public Rml::Element {
public:
    explicit ArcGauge(const Rml::String& tag);
    static void Register();

protected:
    void OnRender() override;
    void OnResize() override;
    void OnAttributeChange(const Rml::ElementAttributes& changed) override;

private:
    void Build();
    float value_ = 0, peak_ = -1, warn_ = -1;
    int tone_ = 0;
    bool dirty_ = true;
    Rml::Geometry geometry_;
};

// <gball lat="g" lon="g" dot="0|1" peak="right,up,left,down|''"/>: the dynamics page's G ball.
// Drawn in a 412 x 332 design box (centre 206,194, 1 g = r 116). Lateral: right +; longitudinal: acceleration up;
// clamped to 1.1 g. A dashed line joins the trip's furthest point in each direction.
class GBall : public Rml::Element {
public:
    explicit GBall(const Rml::String& tag);

protected:
    void OnRender() override;
    void OnResize() override;
    void OnAttributeChange(const Rml::ElementAttributes& changed) override;

private:
    void Build();
    float lat_ = 0, lon_ = 0;
    bool dot_ = false;
    Rml::String peak_;
    bool dirty_ = true;
    Rml::Geometry geometry_;
};

} // namespace deck
