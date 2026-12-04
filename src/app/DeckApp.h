// SPDX-License-Identifier: GPL-3.0-or-later
// Dashboard UI state: RmlUi context and data model, fed by reader frames and knob commands.
//
// Nothing here runs on a timer. A frame is due only when a reader frame changes something displayed (formatted text,
// bar pixels, arc steps), a command arrives, or a deadline passes (RmlUi animation, a reading going stale, a 30 s peak
// expiring). NextWake() says how long the loop may sleep; +inf = until the next datagram.
#pragma once
#include "app/DataSource.h"
#include "app/Signals.h"
#include "app/wire/deck_frame.h"
#include "render/SoftRenderer.h"
#include <RmlUi/Core/DataModelHandle.h>
#include <RmlUi/Core/Types.h>
#include <deque>
#include <string>
#include <vector>

namespace Rml {
class Context;
class ElementDocument;
} // namespace Rml

namespace deck {

struct SlotView {
    Rml::String zh, en, text, unit, maxl, midl, minl, peakl, pend;
    int st = 4;        // 0 normal, 1 cold, 2 warn, 3 critical, 4 no data
    int bar_a = 0;     // start of the fill (dp from the left)
    int bar_b = 0;     // length of the fill (dp)
    int warn = -1;     // dp position of the warning line, -1 none
    int peak = -1;     // dp position of the 30 s peak, -1 none
    bool temp = false; // a temperature (shown green when normal)
    bool operator==(const SlotView& o) const {
        return zh == o.zh && en == o.en && text == o.text && unit == o.unit && maxl == o.maxl && midl == o.midl &&
               minl == o.minl && peakl == o.peakl && pend == o.pend && st == o.st && bar_a == o.bar_a &&
               bar_b == o.bar_b && warn == o.warn && peak == o.peak && temp == o.temp;
    }
};

struct ArcView {
    Rml::String zh, en, text, unit, peak_text, minl, maxl;
    Rml::String norm = "0", peak = "-1", warn = "-1";
    int tone = 0, st = 4;
    bool long_text = false;
    bool operator==(const ArcView& o) const {
        return zh == o.zh && en == o.en && text == o.text && unit == o.unit && peak_text == o.peak_text &&
               minl == o.minl && maxl == o.maxl && norm == o.norm && peak == o.peak && warn == o.warn &&
               tone == o.tone && st == o.st && long_text == o.long_text;
    }
};

struct TabView {
    Rml::String zh, en;
};
struct PairView { // label, value, unit: trip maxima, detail statistics
    Rml::String k, v, u;
    bool operator==(const PairView& o) const { return k == o.k && v == o.v && u == o.u; }
};
struct CodeView {
    Rml::String code, status, desc;
    bool operator==(const CodeView& o) const { return code == o.code && status == o.status && desc == o.desc; }
};
struct CardView {
    Rml::String label, note, text, unit;
    int fill = -1; // dp, -1 no bar
    bool temp = false;
    bool operator==(const CardView& o) const {
        return label == o.label && note == o.note && text == o.text && unit == o.unit && fill == o.fill &&
               temp == o.temp;
    }
};
struct ColView { // one bar of the detail history
    int h = 0;   // dp
    int cls = 0; // 0 normal, 1 cold, 2 warn, 3 critical, 5 newest
    bool operator==(const ColView& o) const { return h == o.h && cls == o.cls; }
};
struct RowView { // settings / pick list row
    Rml::String mark, label, value;
    bool on = false, cur = false;
    bool operator==(const RowView& o) const {
        return mark == o.mark && label == o.label && value == o.value && on == o.on && cur == o.cur;
    }
};
struct PvView { // settings: one slot in the overview layout preview
    Rml::String label;
    int x = 0, y = 0, w = 0, h = 0;
    bool on = false;
    bool operator==(const PvView& o) const {
        return label == o.label && x == o.x && y == o.y && w == o.w && h == o.h && on == o.on;
    }
};

class DeckApp {
public:
    enum Page { kOverview = 0, kEngine, kFuel, kDynamics, kDiagnostics, kPageCount };
    enum View { kNone = 0, kSettings = 1, kPick = 2 };
    static const int kDesignWidth = 1280, kDesignHeight = 424; // dp; density = window width / kDesignWidth
    static const char* FontFile() { return "FusionPixel-Deck.ttf"; }

    bool Init(SoftRenderer& renderer, int width, int height, const std::string& ui_dir);
    void Shutdown();

    // Inputs. Each returns true if the screen may have changed.
    bool ApplyFrame(const deck_frame& f, double now);
    bool Command(Cmd c);
    bool Tick(double now); // deadlines (staleness, peak expiry)

    bool Visible() const { return visible_; }
    int Level() const { return view_ != kNone || detail_ >= 0 ? 1 : 0; } // 1 while BACK has something to close
    bool Dirty() const { return dirty_; }
    double NextWake(double now) const;
    const std::vector<IRect>& Frame(double now);

    uint32_t WantedSignals() const;
    uint32_t CodesSerial() const { return codes_serial_; }
    Rml::Context* Context() { return context_; }
    int Page() const { return page_; }
    void SetPage(int p);
    int Focus() const { return focus_; }
    void SetFocus(int f);

    void SetValue(int sig, double v, double now);
    // Also converts the stored speed values (current, history, peaks, trip).
    void SetSpeedUnit(bool mph);
    void ClearValue(int sig);
    void SetSlot(int slot, int sig);

private:
    struct Sample {
        double t, v;
    };
    struct SigState {
        bool have = false;
        double v = 0, t = 0, trip_max = -1e300, trip_min = 1e300;
        std::deque<Sample> window;  // last 30 s, for the peak line
        std::deque<double> history; // last readings by count, not time, for the detail chart
    };

    void Rebuild(double now); // recompute the visible views; marks dirty only what changed
    SlotView MakeHBar(int sig, double now, int width) const;
    ArcView MakeArc(int sig, double now) const;
    std::string Fmt(int sig, double v) const;
    std::string Txt(std::string s) const; // ASCII '-' (the pixel font has no U+2212)
    SlotView PxBar(SlotView o) const;     // a fill shorter than its 8 dp round end is dropped, or widened when centred
    int State(int sig, double now) const;
    bool Fresh(int sig, double now) const;
    double Peak(int sig) const;
    void Note(int sig, double v, double t);
    const std::vector<int>& Items() const; // focusable items of the current page (signals; diag rows are -1)
    int FocusCount() const { return 5 + (int)Items().size(); }

    Rml::Context* context_ = nullptr;
    Rml::ElementDocument* doc_ = nullptr;
    SoftRenderer* renderer_ = nullptr;
    Rml::DataModelHandle model_;

    SigState sig_[kSignalCount];
    int slots_[10];

    std::vector<TabView> tabs_;
    int page_ = kOverview, focus_ = 0, detail_ = -1, view_ = kNone;
    std::vector<SlotView> vbars_, minis_, reads_, tiles_;
    ArcView arc_;
    int warm_px_ = 0;
    bool warm_ready_ = false;
    Rml::String warm_text_ = "--";
    std::vector<PairView> trips_;
    std::vector<CodeView> codes_;
    std::vector<CardView> cards_;
    Rml::String dyn_speed_ = "--";
    int dyn_bar_ = 0;
    std::vector<SlotView> dyn_rows_;
    int gear_on_ = -1; // 0 P, 1 R, 2 N, 3 D/M, -1 no reading
    Rml::String gear_d_ = "D", g_lat_ = "--", g_lon_ = "--", g_x_ = "0", g_y_ = "0", g_pk_;
    bool g_dot_ = false;
    SlotView dv_;
    std::vector<PairView> dstats_;
    std::vector<ColView> dcols_;
    int dwarn_ = -1;
    Rml::String set_title_, set_pos_, set_hint_;
    std::vector<RowView> set_rows_;
    std::vector<PvView> preview_;
    int s_focus_ = 0, p_focus_ = 0, pick_slot_ = 0; // settings rows: 0..9 overview slots, 10 speed unit, 11 defaults
    Rml::String spd_unit_ = "km/h";

    int link_ = -1;
    int codes_state_ = 0; // last deck_frame.codes
    uint8_t code_[2][3] = {{0}}, code_status_[2] = {0};
    bool have_codes_ = false;
    bool visible_ = true;
    bool dirty_ = true;
    uint32_t codes_serial_ = 0;
    double last_now_ = 0;
};

// Signals listed on the grid pages / offered for the overview slots.
const std::vector<int>& PageSignals(int page);
const std::vector<int>& SlotChoices();

} // namespace deck
