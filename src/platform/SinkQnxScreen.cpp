// SPDX-License-Identifier: GPL-3.0-or-later
// QNX Screen output for the NBT Evo head unit.
//
// The SDP 6.5 sysroot has no <screen/screen.h> or libscreen: the entry points are resolved with dlopen and the
// property numbers (those of stock QNX Screen) are declared here. Visibility and stacking are set through
// LayerManagerControl (platform/LayerOrder.h), not Screen properties.
// LayerManager scales any window to the whole panel, so the window is panel-sized, our picture is written at (x, y)
// inside it, and source = destination = the panel.
// A second render buffer comes back NULL on these units: one buffer is used and each post carries the damaged rects.
#include "platform/LayerOrder.h"
#include "platform/Sink.h"
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

extern char** environ;

namespace deck {

namespace {
typedef void* ctx_t;
typedef void* win_t;
typedef void* buf_t;
enum {
    P_BUFFER_SIZE = 5,
    P_FORMAT = 14,
    P_ID_STRING = 20,
    P_POINTER = 34,
    P_POSITION = 35,
    P_RENDER_BUFFERS = 37,
    P_SIZE = 40,
    P_SOURCE_POSITION = 41,
    P_SOURCE_SIZE = 42,
    P_USAGE = 48
};
enum { FORMAT_RGBA8888 = 8, USAGE_NATIVE = 1, USAGE_WRITE = 4 };

struct Api {
    int (*create_context)(ctx_t*, int);
    int (*destroy_context)(ctx_t);
    int (*create_window_type)(win_t*, ctx_t, int);
    int (*destroy_window)(win_t);
    int (*create_window_buffers)(win_t, int);
    int (*set_window_iv)(win_t, int, const int*);
    int (*set_window_cv)(win_t, int, int, const char*);
    int (*get_window_iv)(win_t, int, int*);
    int (*get_window_pv)(win_t, int, void**);
    int (*get_buffer_pv)(buf_t, int, void**);
    int (*get_buffer_iv)(buf_t, int, int*);
    int (*post_window)(win_t, buf_t, int, const int*, int);
    bool Load() {
        void* h = dlopen("libscreen.so.1", RTLD_NOW);
        if (!h)
            h = dlopen("libscreen.so", RTLD_NOW);
        if (!h) {
            fprintf(stderr, "[screen] dlopen libscreen failed: %s\n", dlerror());
            return false;
        }
        bool ok = true;
        auto sym = [&](void* fp, const char* name) {
            void* s = dlsym(h, name);
            if (!s) {
                fprintf(stderr, "[screen] missing %s\n", name);
                ok = false;
            }
            memcpy(fp, &s, sizeof s);
        };
        sym(&create_context, "screen_create_context");
        sym(&destroy_context, "screen_destroy_context");
        sym(&create_window_type, "screen_create_window_type");
        sym(&destroy_window, "screen_destroy_window");
        sym(&create_window_buffers, "screen_create_window_buffers");
        sym(&set_window_iv, "screen_set_window_property_iv");
        sym(&set_window_cv, "screen_set_window_property_cv");
        sym(&get_window_iv, "screen_get_window_property_iv");
        sym(&get_window_pv, "screen_get_window_property_pv");
        sym(&get_buffer_pv, "screen_get_buffer_property_pv");
        sym(&get_buffer_iv, "screen_get_buffer_property_iv");
        sym(&post_window, "screen_post_window");
        return ok;
    }
};

class QnxScreenSink : public Sink {
public:
    ~QnxScreenSink() override {
        if (id_) {
            std::string what;
            layer::TakeOff(layer::kLmc, id_, what);
            fprintf(stderr, "[layer] leaving: %s\n", what.c_str());
        }
        if (win_)
            api_.destroy_window(win_);
        if (ctx_)
            api_.destroy_context(ctx_);
    }

    bool Init(const ScreenOptions& o) {
        o_ = o;
        if (!api_.Load())
            return false;
        if (api_.create_context(&ctx_, 0) || api_.create_window_type(&win_, ctx_, 0)) {
            fprintf(stderr, "[screen] context/window failed errno=%d\n", errno);
            return false;
        }
        pw_ = 1280;
        ph_ = 480;
        const bool asked = layer::PanelSize(layer::kLmc, pw_, ph_);
        if (o.x < 0 || o.y < 0 || o.x + o.w > pw_ || o.y + o.h > ph_) {
            fprintf(stderr, "[screen] %dx%d at %d,%d does not fit the %dx%d panel%s\n", o.w, o.h, o.x, o.y, pw_, ph_,
                    asked ? "" : " (not read from surface 256: assumed)");
            return false;
        }
        api_.set_window_cv(win_, P_ID_STRING, (int)strlen(o.id_string), o.id_string);
        const int usage = USAGE_NATIVE | USAGE_WRITE, format = FORMAT_RGBA8888;
        const int size[2] = {pw_, ph_}, zero[2] = {0, 0}, pos[2] = {0, 0};
        api_.set_window_iv(win_, P_USAGE, &usage);
        api_.set_window_iv(win_, P_FORMAT, &format);
        if (api_.set_window_iv(win_, P_BUFFER_SIZE, size) || api_.set_window_iv(win_, P_SIZE, size) ||
            api_.set_window_iv(win_, P_SOURCE_SIZE, size) || api_.set_window_iv(win_, P_SOURCE_POSITION, zero)) {
            fprintf(stderr, "[screen] size setup failed errno=%d\n", errno);
            return false;
        }
        api_.set_window_iv(win_, P_POSITION, pos);
        if (api_.create_window_buffers(win_, 1)) {
            fprintf(stderr, "[screen] buffers failed errno=%d\n", errno);
            return false;
        }
        void* bufs[2] = {nullptr, nullptr};
        api_.get_window_pv(win_, P_RENDER_BUFFERS, bufs);
        buf_ = bufs[0];
        if (!buf_ || api_.get_buffer_pv(buf_, P_POINTER, &pixels_) || !pixels_) {
            fprintf(stderr, "[screen] no buffer pointer\n");
            return false;
        }
        stride_ = pw_ * 4; // not queried: the stride property number is unverified
        int bs[2] = {0, 0};
        const int br = api_.get_buffer_iv(buf_, P_BUFFER_SIZE, bs);
        fprintf(
            stderr, "[screen] window id=%s panel %dx%d (%s), picture %dx%d at %d,%d, buffer=%dx%d (rc %d) pointer=%p\n",
            o.id_string, pw_, ph_, asked ? "surface 256" : "assumed", o.w, o.h, o.x, o.y, bs[0], bs[1], br, pixels_);
        if (br != 0 || bs[0] != pw_ || bs[1] != ph_) {
            fprintf(stderr, "[screen] buffer size does not match the window: not writing to it\n");
            return false;
        }
        memset(pixels_, 0, (size_t)stride_ * (size_t)ph_); // transparent outside our picture, so iDrive shows through
        LayerManager(o.zorder);
        return true;
    }

    void LayerManager(int zorder) {
        (void)zorder; // stacking is the render order of layer 0x80000000, not the Screen z-order
        id_ = (unsigned)strtoul(o_.id_string, nullptr, 10);
        std::string what;
        layer::TakeOff(layer::kLmc, id_, what); // a deck that died while shown may have left it on the layer
        fprintf(stderr, "[layer] surface %u at start: %s\n", id_, what.c_str());
    }

    bool Present(const Framebuffer& fb, const std::vector<IRect>& damage) override {
        std::vector<int> rects;
        if (!posted_)
            rects.insert(rects.end(), {0, 0, pw_, ph_}); // the first post carries the transparent rest of the panel too
        char* const origin = (char*)pixels_ + (size_t)o_.y * stride_ + (size_t)o_.x * 4;
        for (const IRect& r0 : damage) {
            const IRect r = Intersect(r0, IRect{0, 0, o_.w, o_.h});
            if (r.Empty())
                continue;
            for (int y = r.y0; y < r.y1; y++)
                memcpy(origin + (size_t)y * stride_ + r.x0 * 4, &fb.px[(size_t)y * fb.width + r.x0],
                       (size_t)(r.x1 - r.x0) * 4);
            if (posted_)
                rects.insert(rects.end(), {o_.x + r.x0, o_.y + r.y0, r.x1 - r.x0, r.y1 - r.y0});
        }
        if (rects.empty())
            return true;
        const bool ok = api_.post_window(win_, buf_, (int)rects.size() / 4, rects.data(), 0) == 0;
        posted_ = posted_ || ok;
        return ok;
    }

    void SetVisible(bool v) override {
        want_ = v && id_ != 0;
        tries_ = 0;
        if (!id_)
            return;
        if (v) {
            on_ = false;
            retry_at_ = 0;
            return;
        }
        std::string what;
        const bool ok = layer::TakeOff(layer::kLmc, id_, what);
        on_ = false;
        fprintf(stderr, "[layer] hide: %s%s\n", what.c_str(), ok ? "" : " (tried again at the next hide)");
    }

    double NextWake(double now) const override {
        if (!want_)
            return INFINITY;
        const double at = on_ ? check_at_ : retry_at_;
        return at <= now ? 0.0 : at - now;
    }

    // While shown: retries PutOn until it takes, then checks every 5 s that we are still first (iDrive may reorder).
    void Tick(double now) override {
        if (!want_)
            return;
        if (!on_ && now >= retry_at_) {
            std::string what;
            if (!posted_)
                what = "nothing posted yet";
            else if (layer::PutOn(layer::kLmc, id_, 0, 0, pw_, ph_, what)) {
                on_ = true;
                check_at_ = now + 5.0;
                fprintf(stderr, "[layer] shown after %d tries: %s\n", tries_ + 1, what.c_str());
                return;
            }
            tries_++;
            if (tries_ <= 3 || tries_ % 20 == 0)
                fprintf(stderr, "[layer] show try %d: %s\n", tries_, what.c_str());
            retry_at_ = now + (tries_ < 40 ? 0.25 : 5.0);
        } else if (on_ && now >= check_at_) {
            std::vector<unsigned> order;
            check_at_ = now + 5.0;
            if (layer::ReadOrder(layer::kLmc, order) && (order.empty() || order[0] != id_)) {
                fprintf(stderr, "[layer] no longer first on layer 0x80000000 (order %s): putting it back\n",
                        layer::Format(order).c_str());
                on_ = false;
                retry_at_ = now;
                tries_ = 0;
            }
        }
    }

private:
    Api api_{};
    ScreenOptions o_;
    ctx_t ctx_ = nullptr;
    win_t win_ = nullptr;
    buf_t buf_ = nullptr;
    void* pixels_ = nullptr;
    int stride_ = 0;
    int pw_ = 0, ph_ = 0; // panel = window = buffer size; our picture is o_.w x o_.h at (o_.x, o_.y)
    unsigned id_ = 0;     // LayerManager surface number (= the window's id string)
    bool posted_ = false; // LayerManager creates the surface on the first post
    bool want_ = false, on_ = false;
    int tries_ = 0;
    double retry_at_ = 0, check_at_ = 0;
};
} // namespace

Sink* CreateQnxScreenSink(const ScreenOptions& o) {
    auto* s = new QnxScreenSink;
    if (!s->Init(o)) {
        delete s;
        return nullptr;
    }
    return s;
}

} // namespace deck
