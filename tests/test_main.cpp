// SPDX-License-Identifier: GPL-3.0-or-later
// deck-tests [ui_dir]: rasterizer coverage, incremental redraw against full redraw, and no work while nothing changes.
#include "platform/FlatFiles.h"
#include "app/DeckApp.h"
#include "app/DemoFeed.h"
#include "platform/CrashGuard.h"
#include "platform/SystemInterface.h"
#include "render/ImageIO.h"
#include "render/Raster.h"
#include "render/SoftRenderer.h"
#include <RmlUi/Core.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>

using namespace deck;

static int g_fail = 0;
#define CHECK(cond, ...)                                \
    do {                                                \
        if (!(cond)) {                                  \
            g_fail++;                                   \
            printf("FAIL %s:%d: ", __FILE__, __LINE__); \
            printf(__VA_ARGS__);                        \
            printf("\n");                               \
        }                                               \
    } while (0)

// Two triangles sharing a diagonal cover every pixel of their quad exactly once (top-left rule): 50 % alpha over
// black gives one uniform value, no seam and no hole.
static void TestCoverage() {
    std::mt19937 rng(7);
    int bad = 0;
    for (int iter = 0; iter < 400; iter++) {
        Framebuffer fb;
        fb.Resize(64, 64);
        const float x0 = 2 + (rng() % 2000) / 100.f, y0 = 2 + (rng() % 2000) / 100.f;
        const float x1 = x0 + 5 + (rng() % 3000) / 100.f, y1 = y0 + 5 + (rng() % 3000) / 100.f;
        const uint32_t c = PackPremul(64, 64, 64, 128);
        RVertex v[4] = {{x0, y0, c, 0, 0}, {x1, y0, c, 0, 0}, {x0, y1, c, 0, 0}, {x1, y1, c, 0, 0}};
        static const int diagA[6] = {0, 1, 3, 0, 3, 2}, diagB[6] = {0, 1, 2, 1, 3, 2};
        DrawParams p;
        p.clip = fb.Bounds();
        DrawTriangles(fb, v, (iter & 1) ? diagA : diagB, 6, p);
        // Reference: pixel centres inside [x0,x1) x [y0,y1) on the same 1/16 grid.
        auto snap = [](float f) {
            return std::round(f * 16) / 16;
        };
        const uint32_t once = c + 0; // over opaque black: src + 0
        for (int y = 0; y < 64; y++)
            for (int x = 0; x < 64; x++) {
                const bool in =
                    x + 0.5f >= snap(x0) && x + 0.5f < snap(x1) && y + 0.5f >= snap(y0) && y + 0.5f < snap(y1);
                const uint32_t want = in ? (once | 0xff000000u) : 0xff000000u;
                if (fb.px[y * 64 + x] != want)
                    bad++;
            }
    }
    CHECK(bad == 0, "coverage: %d pixels covered zero or two times", bad);
    printf("coverage: 400 split quads, %d bad pixels\n", bad);
}

static bool SameFb(const Framebuffer& a, const Framebuffer& b, int& diff) {
    diff = 0;
    for (size_t i = 0; i < a.px.size(); i++)
        diff += a.px[i] != b.px[i];
    return diff == 0;
}

int main(int argc, char** argv) {
    InstallCrashGuard();
    const std::string ui = argc > 1 ? argv[1] : "ui-px";
    TestCoverage();

    SystemInterface sys;
    const int W = DeckApp::kDesignWidth, H = DeckApp::kDesignHeight;
    printf("layout %dx%d\n", W, H);
    SoftRenderer renderer(W, H);
    FlatFileInterface files;
    if (!ui.empty() && ui.back() == '_') {
        FlatPrefix() = ui;
        Rml::SetFileInterface(&files);
    }
    Rml::SetSystemInterface(&sys);
    Rml::SetRenderInterface(&renderer);
    Rml::Initialise();
    DeckApp app;
    if (!app.Init(renderer, W, H, ui)) {
        printf("FAIL: UI init (%s)\n", ui.c_str());
        return 1;
    }
    double now = 1000.0;
    app.Frame(now);

    // 1. Nothing changed -> no damage, nothing presented, no wake-up scheduled.
    {
        const auto& d = app.Frame(now);
        CHECK(d.empty(), "idle frame produced %zu damage rects", d.size());
        CHECK(std::isinf(app.NextWake(now)), "no data: NextWake should be +inf, got %f", app.NextWake(now));
    }

    // 2. Incremental rendering equals a full redraw after every step of a random session.
    std::mt19937 rng(42);
    int steps_with_damage = 0, mismatches = 0;
    long long px_incremental = 0;
    for (int step = 0; step < 300; step++) {
        now += 0.2;
        const int r = rng() % 10;
        if (r < 6) {
            deck_frame f;
            FillDemoFrame(f, now * (0.5 + (rng() % 100) / 100.0), (uint64_t)(now * 1000),
                          (rng() % 4) == 0 ? DemoMode::Cold : DemoMode::Drive, step);
            app.ApplyFrame(f, now);
        } else if (r < 9) {
            static const Cmd cmds[] = {Cmd::RotateLeft, Cmd::RotateRight, Cmd::RotateRight,
                                       Cmd::Press,      Cmd::Back,        Cmd::Option};
            app.Command(cmds[rng() % 6]);
        } else
            app.ClearValue(rng() % kSignalCount);
        const auto& d = app.Frame(now);
        if (!d.empty())
            steps_with_damage++;
        px_incremental += renderer.GetStats().damage_px;
        const Framebuffer inc = renderer.GetFramebuffer();
        renderer.InvalidateAll();
        app.Frame(now);
        int diff;
        if (!SameFb(inc, renderer.GetFramebuffer(), diff)) {
            mismatches++;
            if (mismatches <= 3) {
                printf("step %d: %d pixels differ from a full redraw\n", step, diff);
                char name[64];
                snprintf(name, sizeof name, "build/mismatch-%d-inc.png", step);
                WritePng(name, inc.px.data(), inc.width, inc.height, inc.width);
                snprintf(name, sizeof name, "build/mismatch-%d-full.png", step);
                const Framebuffer& f = renderer.GetFramebuffer();
                WritePng(name, f.px.data(), f.width, f.height, f.width);
            }
        }
    }
    CHECK(mismatches == 0, "%d of 300 incremental frames differ from a full redraw", mismatches);
    printf("damage: 300 random steps, %d redrew something, avg %.1f%% of the screen, %d mismatches\n",
           steps_with_damage, 100.0 * px_incremental / (300.0 * W * H), mismatches);

    // 3. The same values with new sample stamps -> the app is not even dirty: no Update, no Render.
    {
        // Back to the overview, first tab focused.
        for (int i = 0; i < 4; i++)
            app.Command(Cmd::Back);
        if (app.Focus() >= 5)
            app.Command(Cmd::Back);
        app.SetPage(0);
        app.SetFocus(0);
        app.Frame(now);
        deck_frame f;
        FillDemoFrame(f, 0, (uint64_t)(now * 1000), DemoMode::Static, 1);
        app.ApplyFrame(f, now);
        app.Frame(now);
        now += 0.1;
        FillDemoFrame(f, 0, (uint64_t)(now * 1000), DemoMode::Static, 2);
        const bool dirty = app.ApplyFrame(f, now);
        CHECK(!dirty, "identical values marked the UI dirty");
        // Let the random session's samples leave the 30 s peak window, then feed the same values again.
        for (int k = 0; k < 40; k++) {
            now += 1.0;
            FillDemoFrame(f, 0, (uint64_t)(now * 1000), DemoMode::Static, 10 + k);
            app.ApplyFrame(f, now);
            app.Tick(now);
            app.Frame(now);
        }
        now += 0.1;
        FillDemoFrame(f, 0, (uint64_t)(now * 1000), DemoMode::Static, 60);
        CHECK(!app.ApplyFrame(f, now), "identical values (steady state) marked the UI dirty");
        const double w = app.NextWake(now);
        CHECK(w > 14 && w < 16, "steady data: the next deadline should be staleness (~15 s), got %f", w);
        // One value moves by less than its displayed precision -> still nothing to draw.
        f.value[DECK_S_oilT] += 0.04; // < 1 px on the 150 px bar, rounds to the same text
        now += 0.1;
        f.sampled_ms[DECK_S_oilT] = (uint64_t)(now * 1000);
        app.ApplyFrame(f, now);
        const auto& d = app.Frame(now);
        CHECK(d.empty(), "sub-precision change redrew %zu rects", d.size());
    }

    // 4. A single digit change redraws a small area only.
    {
        deck_frame f;
        FillDemoFrame(f, 0, (uint64_t)(now * 1000), DemoMode::Static, 3);
        f.value[DECK_S_rpm] = 735;
        app.ApplyFrame(f, now);
        const auto& d = app.Frame(now);
        const long long px = renderer.GetStats().damage_px;
        CHECK(!d.empty() && px < W * H / 20, "rpm change damaged %lld px", px);
        printf("one readout change: %zu rect(s), %lld px (%.2f%% of the screen), raster %.3f ms\n", d.size(), px,
               100.0 * px / (W * H), renderer.GetStats().raster_ms);
    }

    app.Shutdown();
    Rml::Shutdown();
    printf(g_fail ? "%d FAILED\n" : "all tests passed\n", g_fail);
    return g_fail ? 1 : 0;
}
