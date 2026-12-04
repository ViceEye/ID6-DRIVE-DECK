// SPDX-License-Identifier: GPL-3.0-or-later
// Output for finished frames: a QNX Screen window on the car; an SDL window or PNG files on the desktop.
#pragma once
#include "render/Raster.h"
#include <cmath>
#include <vector>

namespace deck {
class Sink {
public:
    virtual ~Sink() {}
    // fb is the renderer's retained framebuffer; only the damage rects changed since the last Present().
    virtual bool Present(const Framebuffer& fb, const std::vector<IRect>& damage) = 0;
    virtual void SetVisible(bool) {}
    // Seconds from now until Tick() has work to do; INFINITY: none.
    virtual double NextWake(double /*now*/) const { return INFINITY; }
    virtual void Tick(double /*now*/) {}
};

class NullSink : public Sink {
public:
    bool Present(const Framebuffer&, const std::vector<IRect>& d) override {
        presents++;
        rects += (long)d.size();
        return true;
    }
    long presents = 0, rects = 0;
};

#ifdef __QNX__
struct ScreenOptions {
    int x = 0, y = 0, w = 1280, h = 480;
    int zorder = 2000;
    const char* id_string = "1290";
};
Sink* CreateQnxScreenSink(const ScreenOptions& o);
#endif
} // namespace deck
