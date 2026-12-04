// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/DeckApp.h"
#include "app/ArcGauge.h"
#include <RmlUi/Core.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>

namespace deck {

namespace {
const double kStaleSeconds = 15.0;
const double kPeakSeconds = 30.0;
const int kHistory = 30; // readings in the detail chart
// Bar lengths in dp.
struct Geo {
    int vbar, mini, read, tile, card, chart, chart_min, warm, detail, dyn;
};
const Geo kGeo = {300, 182, 182, 251, 384, 98, 6, 200, 760, 348};
const double kInf = std::numeric_limits<double>::infinity();
const int kDefaultSlots[10] = {DECK_S_oilT, DECK_S_coolant, DECK_S_iat,    DECK_S_boost,  DECK_S_pedal,
                               DECK_S_load, DECK_S_rpm,     DECK_S_lambda, DECK_S_timing, DECK_S_oilP};
const char* kSlotNames[10] = {"左列 1", "左列 2", "左列 3", "大环",   "小格 1",
                              "小格 2", "小格 3", "小格 4", "小格 5", "小格 6"};

// First n characters of UTF-8 text.
std::string Head(const std::string& s, int n) {
    size_t i = 0;
    for (int k = 0; k < n && i < s.size(); k++) {
        i++;
        while (i < s.size() && ((unsigned char)s[i] & 0xC0) == 0x80)
            i++;
    }
    return s.substr(0, i);
}

std::string ScaleLabel(const SignalInfo& s, double v) {
    SignalInfo t = s;
    t.dec = (std::fabs(v - std::round(v)) < 1e-9) ? 0 : 1;
    t.sign = false;
    return FormatValue(t, v);
}

int Px(double norm, int len) {
    return (int)std::lround(norm * len);
}

std::string Fixed3(double x) {
    return (x < 0 ? "-" : "") + FormatFixed(x, 3);
}

template <class T> bool Assign(T& dst, const T& src) {
    if (dst == src)
        return false;
    dst = src;
    return true;
}
} // namespace

const std::vector<int>& PageSignals(int page) {
    static const std::vector<int> engine = {DECK_S_rpm,  DECK_S_power,  DECK_S_torque, DECK_S_boost,
                                            DECK_S_load, DECK_S_timing, DECK_S_iat,    DECK_S_oilP};
    static const std::vector<int> fuel = {DECK_S_rail,  DECK_S_lambda,  DECK_S_stft,  DECK_S_ltft,
                                          DECK_S_frate, DECK_S_avgCons, DECK_S_range, DECK_S_fuelL};
    static const std::vector<int> dyn = {DECK_S_speed, DECK_S_gear, DECK_S_gLat, DECK_S_gLong,
                                         DECK_S_steer, DECK_S_yaw,  DECK_S_pedal};
    static const std::vector<int> diag = {DECK_S_volt, DECK_S_transT};
    static const std::vector<int> none;
    switch (page) {
    case DeckApp::kEngine:
        return engine;
    case DeckApp::kFuel:
        return fuel;
    case DeckApp::kDynamics:
        return dyn;
    case DeckApp::kDiagnostics:
        return diag;
    default:
        return none;
    }
}

const std::vector<int>& SlotChoices() {
    static const std::vector<int> v = {DECK_S_oilT,   DECK_S_coolant, DECK_S_iat,    DECK_S_transT, DECK_S_boost,
                                       DECK_S_rpm,    DECK_S_power,   DECK_S_torque, DECK_S_load,   DECK_S_pedal,
                                       DECK_S_timing, DECK_S_oilP,    DECK_S_rail,   DECK_S_lambda, DECK_S_stft,
                                       DECK_S_ltft,   DECK_S_volt,    DECK_S_speed};
    return v;
}

bool DeckApp::Init(SoftRenderer& renderer, int width, int height, const std::string& ui_dir) {
    renderer_ = &renderer;
    std::copy(kDefaultSlots, kDefaultSlots + 10, slots_);
    ArcGauge::Register();
    if (!Rml::LoadFontFace(ui_dir + "/fonts/" + FontFile()))
        return false;
    context_ = Rml::CreateContext("deck", Rml::Vector2i(width, height), &renderer);
    if (!context_)
        return false;
    context_->SetDensityIndependentPixelRatio((float)width / kDesignWidth);

    Rml::DataModelConstructor c = context_->CreateDataModel("deck");
    if (!c)
        return false;
    if (auto h = c.RegisterStruct<SlotView>()) {
        h.RegisterMember("zh", &SlotView::zh);
        h.RegisterMember("en", &SlotView::en);
        h.RegisterMember("text", &SlotView::text);
        h.RegisterMember("unit", &SlotView::unit);
        h.RegisterMember("maxl", &SlotView::maxl);
        h.RegisterMember("midl", &SlotView::midl);
        h.RegisterMember("minl", &SlotView::minl);
        h.RegisterMember("peakl", &SlotView::peakl);
        h.RegisterMember("pend", &SlotView::pend);
        h.RegisterMember("st", &SlotView::st);
        h.RegisterMember("bar_a", &SlotView::bar_a);
        h.RegisterMember("bar_b", &SlotView::bar_b);
        h.RegisterMember("warn", &SlotView::warn);
        h.RegisterMember("peak", &SlotView::peak);
        h.RegisterMember("temp", &SlotView::temp);
    }
    if (auto h = c.RegisterStruct<ArcView>()) {
        h.RegisterMember("zh", &ArcView::zh);
        h.RegisterMember("en", &ArcView::en);
        h.RegisterMember("text", &ArcView::text);
        h.RegisterMember("unit", &ArcView::unit);
        h.RegisterMember("peak_text", &ArcView::peak_text);
        h.RegisterMember("minl", &ArcView::minl);
        h.RegisterMember("maxl", &ArcView::maxl);
        h.RegisterMember("norm", &ArcView::norm);
        h.RegisterMember("peak", &ArcView::peak);
        h.RegisterMember("warn", &ArcView::warn);
        h.RegisterMember("tone", &ArcView::tone);
        h.RegisterMember("st", &ArcView::st);
        h.RegisterMember("long_text", &ArcView::long_text);
    }
    if (auto h = c.RegisterStruct<TabView>()) {
        h.RegisterMember("zh", &TabView::zh);
        h.RegisterMember("en", &TabView::en);
    }
    if (auto h = c.RegisterStruct<PairView>()) {
        h.RegisterMember("k", &PairView::k);
        h.RegisterMember("v", &PairView::v);
        h.RegisterMember("u", &PairView::u);
    }
    if (auto h = c.RegisterStruct<CodeView>()) {
        h.RegisterMember("code", &CodeView::code);
        h.RegisterMember("status", &CodeView::status);
        h.RegisterMember("desc", &CodeView::desc);
    }
    if (auto h = c.RegisterStruct<CardView>()) {
        h.RegisterMember("label", &CardView::label);
        h.RegisterMember("note", &CardView::note);
        h.RegisterMember("text", &CardView::text);
        h.RegisterMember("unit", &CardView::unit);
        h.RegisterMember("fill", &CardView::fill);
        h.RegisterMember("temp", &CardView::temp);
    }
    if (auto h = c.RegisterStruct<ColView>()) {
        h.RegisterMember("h", &ColView::h);
        h.RegisterMember("cls", &ColView::cls);
    }
    if (auto h = c.RegisterStruct<RowView>()) {
        h.RegisterMember("mark", &RowView::mark);
        h.RegisterMember("label", &RowView::label);
        h.RegisterMember("value", &RowView::value);
        h.RegisterMember("on", &RowView::on);
        h.RegisterMember("cur", &RowView::cur);
    }
    if (auto h = c.RegisterStruct<PvView>()) {
        h.RegisterMember("label", &PvView::label);
        h.RegisterMember("x", &PvView::x);
        h.RegisterMember("y", &PvView::y);
        h.RegisterMember("w", &PvView::w);
        h.RegisterMember("h", &PvView::h);
        h.RegisterMember("on", &PvView::on);
    }
    c.RegisterArray<std::vector<SlotView>>();
    c.RegisterArray<std::vector<TabView>>();
    c.RegisterArray<std::vector<PairView>>();
    c.RegisterArray<std::vector<CodeView>>();
    c.RegisterArray<std::vector<CardView>>();
    c.RegisterArray<std::vector<ColView>>();
    c.RegisterArray<std::vector<RowView>>();
    c.RegisterArray<std::vector<PvView>>();
    c.Bind("tabs", &tabs_);
    c.Bind("page", &page_);
    c.Bind("focus", &focus_);
    c.Bind("detail", &detail_);
    c.Bind("view", &view_);
    c.Bind("vbars", &vbars_);
    c.Bind("arc", &arc_);
    c.Bind("minis", &minis_);
    c.Bind("reads", &reads_);
    c.Bind("warm_px", &warm_px_);
    c.Bind("warm_ready", &warm_ready_);
    c.Bind("warm_text", &warm_text_);
    c.Bind("trips", &trips_);
    c.Bind("tiles", &tiles_);
    c.Bind("codes", &codes_);
    c.Bind("cards", &cards_);
    c.Bind("dyn_speed", &dyn_speed_);
    c.Bind("dyn_bar", &dyn_bar_);
    c.Bind("dyn_rows", &dyn_rows_);
    c.Bind("gear_on", &gear_on_);
    c.Bind("gear_d", &gear_d_);
    c.Bind("g_lat", &g_lat_);
    c.Bind("g_lon", &g_lon_);
    c.Bind("g_x", &g_x_);
    c.Bind("g_y", &g_y_);
    c.Bind("g_pk", &g_pk_);
    c.Bind("g_dot", &g_dot_);
    c.Bind("dv", &dv_);
    c.Bind("dstats", &dstats_);
    c.Bind("dcols", &dcols_);
    c.Bind("dwarn", &dwarn_);
    c.Bind("set_title", &set_title_);
    c.Bind("set_pos", &set_pos_);
    c.Bind("set_hint", &set_hint_);
    c.Bind("set_rows", &set_rows_);
    c.Bind("spd_unit", &spd_unit_);
    c.Bind("preview", &preview_);
    model_ = c.GetModelHandle();

    tabs_ = {
        {"概览", "OVERVIEW"}, {"发动机", "ENGINE"}, {"燃油", "FUEL"}, {"动态", "DYNAMICS"}, {"诊断", "DIAGNOSTICS"}};
    vbars_.resize(3);
    minis_.resize(2);
    reads_.resize(4);
    trips_.resize(4);

    doc_ = context_->LoadDocument(ui_dir + "/deck.rml");
    if (!doc_)
        return false;
    doc_->Show();
    Rebuild(0);
    context_->Update();
    dirty_ = true;
    return true;
}

void DeckApp::Shutdown() {
    if (context_)
        Rml::RemoveContext(context_->GetName());
    context_ = nullptr;
    doc_ = nullptr;
}

void DeckApp::Note(int sig, double v, double t) {
    if (sig == DECK_S_speed && SpeedMph())
        v *= kMphPerKmh;
    SigState& s = sig_[sig];
    s.have = true;
    s.v = v;
    s.t = t;
    s.trip_max = std::max(s.trip_max, v);
    s.trip_min = std::min(s.trip_min, v);
    s.history.push_back(v);
    while ((int)s.history.size() > kHistory)
        s.history.pop_front();
    s.window.push_back({t, v});
    while (!s.window.empty() && s.window.front().t < t - kPeakSeconds)
        s.window.pop_front();
}

void DeckApp::SetSpeedUnit(bool mph) {
    if (mph != SpeedMph()) {
        const double k = mph ? kMphPerKmh : 1 / kMphPerKmh;
        SigState& s = sig_[DECK_S_speed];
        s.v *= k;
        if (s.trip_max > -1e299 && s.trip_max < 1e299)
            s.trip_max *= k;
        if (s.trip_min > -1e299 && s.trip_min < 1e299)
            s.trip_min *= k;
        for (double& h : s.history)
            h *= k;
        for (auto& w : s.window)
            w.v *= k;
        SetSpeedMph(mph);
    }
    spd_unit_ = Signal(DECK_S_speed).unit;
    model_.DirtyVariable("spd_unit");
    dirty_ = true;
}

void DeckApp::SetValue(int sig, double v, double now) {
    Note(sig, v, now);
    Rebuild(now);
}

void DeckApp::ClearValue(int sig) {
    sig_[sig] = SigState{};
    Rebuild(last_now_);
}

void DeckApp::SetSlot(int slot, int sig) {
    slots_[slot] = sig;
    Rebuild(last_now_);
}

bool DeckApp::Fresh(int sig, double now) const {
    return sig_[sig].have && now - sig_[sig].t <= kStaleSeconds;
}

double DeckApp::Peak(int sig) const {
    double m = -1e300;
    for (const Sample& s : sig_[sig].window)
        m = std::max(m, s.v);
    return m;
}

int DeckApp::State(int sig, double now) const {
    if (!Fresh(sig, now))
        return 4;
    const SignalInfo& s = Signal(sig);
    const double v = sig_[sig].v;
    if (!std::isnan(s.crit) && v >= s.crit)
        return 3;
    if ((!std::isnan(s.warn) && (s.centered ? std::fabs(v) >= s.warn : v >= s.warn)) ||
        (!std::isnan(s.low) && v <= s.low))
        return 2;
    if (!std::isnan(s.cold) && v < s.cold)
        return 1;
    return 0;
}

std::string DeckApp::Fmt(int sig, double v) const {
    if (sig == DECK_S_rpm)
        v = std::round(v / 10) * 10;
    return Txt(FormatValue(Signal(sig), v));
}

std::string DeckApp::Txt(std::string s) const {
    for (size_t i; (i = s.find("\xE2\x88\x92")) != std::string::npos;)
        s.replace(i, 3, "-");
    return s;
}

SlotView DeckApp::PxBar(SlotView o) const {
    o.temp = std::strcmp(o.unit.c_str(), "°C") == 0;
    if (o.st == 4)
        o.bar_a = o.bar_b = 0;
    else if (o.bar_b < 8 && o.bar_a > 0) {
        o.bar_a -= (8 - o.bar_b) / 2;
        o.bar_b = 8;
    } else if (o.bar_b < 8 && o.bar_a == 0)
        o.bar_b = 0;
    return o;
}

SlotView DeckApp::MakeHBar(int sig, double now, int width) const {
    const SignalInfo& s = Signal(sig);
    SlotView o;
    o.zh = s.zh;
    o.en = s.en;
    o.unit = s.unit;
    o.maxl = Txt(ScaleLabel(s, s.max));
    o.minl = Txt(ScaleLabel(s, s.min));
    o.st = State(sig, now);
    if (o.st == 4) {
        o.text = "--";
        o.pend = s.pend ? s.pend : "";
        return o;
    }
    o.text = Fmt(sig, sig_[sig].v);
    const int pos = Px(Normalize(s, sig_[sig].v), width);
    if (s.centered) {
        const int zero = Px(Normalize(s, 0), width);
        o.bar_a = std::min(pos, zero);
        o.bar_b = std::abs(pos - zero);
    } else {
        o.bar_a = 0;
        o.bar_b = pos;
        const double pk = Peak(sig);
        if (pk > -1e299 && sig_[sig].window.size() > 1) {
            o.peak = std::min(width - 2, Px(Normalize(s, pk), width));
            o.peakl = "峰值 " + Fmt(sig, pk);
        }
    }
    return o;
}

ArcView DeckApp::MakeArc(int sig, double now) const {
    const SignalInfo& s = Signal(sig);
    ArcView a;
    a.zh = s.zh;
    a.en = s.en;
    a.unit = s.unit;
    a.st = State(sig, now);
    a.warn = (std::isnan(s.warn) || s.centered) ? "-1" : Fixed3(Normalize(s, s.warn));
    a.minl = Txt(ScaleLabel(s, s.min));
    a.maxl = Txt(ScaleLabel(s, s.max));
    if (a.st == 4) {
        a.text = "--";
        a.peak_text = "--";
        return a;
    }
    const double v = sig_[sig].v;
    a.text = Fmt(sig, v);
    a.long_text = a.text.size() > 5;
    // Quantised to the displayed digits, so the arc moves exactly when the number does.
    static const double kStep[4] = {1, 0.1, 0.01, 0.001}; // not pow(): libm differs in the last bit between platforms
    const double step = kStep[s.dec < 0 ? 0 : (s.dec > 3 ? 3 : s.dec)];
    a.norm = Fixed3(Normalize(s, std::round(v / step) * step));
    a.tone = a.st >= 2 ? 2 : a.st == 1 ? 1 : std::strcmp(s.unit, "°C") == 0 ? 4 : 0;
    const double pk = Peak(sig);
    a.peak = Fixed3(Normalize(s, pk));
    a.peak_text = Fmt(sig, pk);
    return a;
}

const std::vector<int>& DeckApp::Items() const {
    static std::vector<int> ov(8), none, diag = {-1, -1, -1};
    static const std::vector<int> dyn = {DECK_S_speed, DECK_S_steer, DECK_S_yaw, DECK_S_pedal};
    switch (page_) {
    case kOverview: {
        const int idx[8] = {0, 1, 2, 3, 6, 7, 8, 9};
        for (int i = 0; i < 8; i++)
            ov[i] = slots_[idx[i]];
        return ov;
    }
    case kEngine:
    case kFuel:
        return PageSignals(page_);
    case kDiagnostics:
        return diag;
    case kDynamics:
        return dyn;
    default:
        return none;
    }
}

void DeckApp::Rebuild(double now) {
    last_now_ = now;
    const Geo& G = kGeo;
    auto mark = [&](bool changed, const char* name) {
        if (changed) {
            model_.DirtyVariable(name);
            dirty_ = true;
        }
    };

    if (page_ == kOverview && view_ == kNone && detail_ < 0) {
        std::vector<SlotView> v, mi, rd;
        // slots: 0..2 left column, 3 arc, 4..9 small cells
        for (int k = 0; k < 3; k++)
            v.push_back(PxBar(MakeHBar(slots_[k], now, G.vbar)));
        for (int k = 4; k < 6; k++)
            mi.push_back(PxBar(MakeHBar(slots_[k], now, G.mini)));
        for (int k = 6; k < 10; k++)
            rd.push_back(PxBar(MakeHBar(slots_[k], now, G.read)));
        mark(Assign(vbars_, v), "vbars");
        mark(Assign(minis_, mi), "minis");
        mark(Assign(reads_, rd), "reads");
        mark(Assign(arc_, MakeArc(slots_[3], now)), "arc");

        // Warm-up: oil temperature 40 -> 90 °C (coolant while there is no oil reading), about 4 °C a minute.
        const int warm_sig = Fresh(DECK_S_oilT, now) ? DECK_S_oilT : DECK_S_coolant;
        int wpx = 0;
        bool ready = false;
        Rml::String wtext = "--";
        if (Fresh(warm_sig, now)) {
            const double t = sig_[warm_sig].v;
            const double frac = std::min(1.0, std::max(0.0, (t - 40.0) / 50.0));
            wpx = Px(frac, G.warm);
            wpx = frac <= 0.04 ? 0 : std::max(8, wpx);
            ready = t >= 90;
            char b[32];
            snprintf(b, sizeof b, "约 %d 分钟", std::max(1, (int)std::lround((90 - t) / 4)));
            wtext = ready ? Rml::String("已热车") : Rml::String(b);
        }
        mark(Assign(warm_px_, wpx), "warm_px");
        mark(Assign(warm_ready_, ready), "warm_ready");
        mark(Assign(warm_text_, wtext), "warm_text");

        std::vector<PairView> trips;
        for (int k : {3, 0, 1, 2}) {
            const int sig = slots_[k];
            trips.push_back({Head(Signal(sig).zh, 2),
                             sig_[sig].have ? Rml::String(Fmt(sig, sig_[sig].trip_max)) : Rml::String("--"),
                             Signal(sig).unit});
        }
        mark(Assign(trips_, trips), "trips");
    }
    if ((page_ == kEngine || page_ == kFuel) && view_ == kNone && detail_ < 0) {
        std::vector<SlotView> t;
        for (int sig : PageSignals(page_))
            t.push_back(PxBar(MakeHBar(sig, now, G.tile)));
        mark(Assign(tiles_, t), "tiles");
    }
    if (page_ == kDynamics) {
        mark(Assign(dyn_speed_, Rml::String(Fresh(DECK_S_speed, now) ? Fmt(DECK_S_speed, sig_[DECK_S_speed].v) : "--")),
             "dyn_speed");
        const int bar = Fresh(DECK_S_speed, now) ? Px(Normalize(Signal(DECK_S_speed), sig_[DECK_S_speed].v), G.dyn) : 0;
        mark(Assign(dyn_bar_, bar < 8 ? 0 : bar), "dyn_bar");
        std::vector<SlotView> rows;
        for (int sig : {DECK_S_steer, DECK_S_yaw, DECK_S_pedal})
            rows.push_back(PxBar(MakeHBar(sig, now, 360)));
        mark(Assign(dyn_rows_, rows), "dyn_rows");
        // gear: 0 P, -1 R, 0.5 N, 1..9 in D, 11..19 in M (reader/deck_most.c)
        int on = -1;
        Rml::String d = "D";
        if (Fresh(DECK_S_gear, now)) {
            const double g = sig_[DECK_S_gear].v;
            char b[8];
            if (g == 0)
                on = 0;
            else if (g == -1)
                on = 1;
            else if (g == 0.5)
                on = 2;
            else if (g >= 1 && g <= 19) {
                on = 3;
                snprintf(b, sizeof b, "%s%d", g > 10 ? "M" : "D", (int)g % 10);
                d = b;
            }
        }
        mark(Assign(gear_on_, on), "gear_on");
        mark(Assign(gear_d_, d), "gear_d");
        const bool lat = Fresh(DECK_S_gLat, now), lon = Fresh(DECK_S_gLong, now);
        mark(Assign(g_lat_, Rml::String(lat ? Fmt(DECK_S_gLat, sig_[DECK_S_gLat].v) : "--")), "g_lat");
        mark(Assign(g_lon_, Rml::String(lon ? Fmt(DECK_S_gLong, sig_[DECK_S_gLong].v) : "--")), "g_lon");
        mark(Assign(g_dot_, lat && lon), "g_dot");
        // The dot moves only when the shown number does.
        auto step = [](double x) {
            return std::round(x * 100) / 100;
        };
        mark(Assign(g_x_, Rml::String(lat ? Fixed3(step(sig_[DECK_S_gLat].v)) : "0")), "g_x");
        mark(Assign(g_y_, Rml::String(lon ? Fixed3(step(sig_[DECK_S_gLong].v)) : "0")), "g_y");
        Rml::String pk;
        if (sig_[DECK_S_gLat].have && sig_[DECK_S_gLong].have)
            pk = Fixed3(std::max(0.0, step(sig_[DECK_S_gLat].trip_max))) + "," +
                 Fixed3(std::max(0.0, step(sig_[DECK_S_gLong].trip_max))) + "," +
                 Fixed3(std::min(0.0, step(sig_[DECK_S_gLat].trip_min))) + "," +
                 Fixed3(std::min(0.0, step(sig_[DECK_S_gLong].trip_min)));
        mark(Assign(g_pk_, pk), "g_pk");
    }
    if (page_ == kDiagnostics && view_ == kNone) {
        std::vector<CodeView> rows;
        if (!have_codes_)
            rows.push_back({"未读取", "", "按下「重新读取」"});
        else if (codes_state_ == DECK_CODES_BUSY)
            rows.push_back({"读取中", "", "约 2 秒"});
        else if (codes_state_ == DECK_CODES_FAILED)
            rows.push_back({"读取失败", "", "再按一次重新读取"});
        else if (codes_state_ == 0)
            rows.push_back({"无故障码", "", ""});
        else
            for (int i = 0; i < codes_state_ && i < 2; i++) {
                char c[16], st[24];
                snprintf(c, sizeof c, "%02X%02X%02X", code_[i][0], code_[i][1], code_[i][2]);
                snprintf(st, sizeof st, "状态 %02X", code_status_[i]);
                rows.push_back({c, st, "说明待解读"});
            }
        while (rows.size() < 2)
            rows.push_back({"", "", ""});
        rows.push_back({"重新读取", "", "约 2 秒，只读不清除"});
        mark(Assign(codes_, rows), "codes");

        auto card = [&](const char* label, const char* note, int sig) {
            CardView c;
            c.label = label;
            (void)note;
            c.unit = Signal(sig).unit;
            c.temp = std::strcmp(c.unit.c_str(), "°C") == 0;
            if (Fresh(sig, now)) {
                c.text = Fmt(sig, sig_[sig].v);
                c.fill = Px(Normalize(Signal(sig), sig_[sig].v), G.card);
                if (c.fill < 8)
                    c.fill = -1;
            } else
                c.text = "--";
            return c;
        };
        std::vector<CardView> cards = {card("电瓶", "DME", DECK_S_volt), card("变速箱油温", "EGS · 新", DECK_S_transT)};
        CardView pending;
        pending.label = "机油液位";
        pending.note = "待找 DID";
        pending.text = "--";
        cards.push_back(pending);
        mark(Assign(cards_, cards), "cards");
    }

    if (detail_ >= 0) {
        const SignalInfo& s = Signal(detail_);
        SlotView d = PxBar(MakeHBar(detail_, now, G.detail));
        d.peak = -1;
        mark(Assign(dv_, d), "dv");
        const auto& h = sig_[detail_].history;
        std::vector<PairView> stats;
        std::vector<ColView> cols;
        if (h.empty())
            stats = {{"最低", "--", ""}, {"平均", "--", ""}, {"最高", "--", ""}};
        else {
            double mn = 1e300, mx = -1e300, sum = 0;
            for (double x : h) {
                mn = std::min(mn, x);
                mx = std::max(mx, x);
                sum += x;
            }
            stats = {{"最低", Fmt(detail_, mn), ""},
                     {"平均", Fmt(detail_, sum / h.size()), ""},
                     {"最高", Fmt(detail_, mx), ""}};
            for (size_t i = 0; i < h.size(); i++) {
                ColView c;
                c.h = std::max(G.chart_min, Px(Normalize(s, h[i]), G.chart));
                const bool w = !std::isnan(s.warn) && (s.centered ? std::fabs(h[i]) >= s.warn : h[i] >= s.warn);
                c.cls = i + 1 == h.size()                         ? 5
                        : (!std::isnan(s.crit) && h[i] >= s.crit) ? 3
                        : w                                       ? 2
                        : (!std::isnan(s.cold) && h[i] < s.cold)  ? 1
                                                                  : 0;
                cols.push_back(c);
            }
        }
        mark(Assign(dstats_, stats), "dstats");
        mark(Assign(dcols_, cols), "dcols");
        const double lim = !std::isnan(s.warn) && !s.centered ? s.warn : s.low;
        mark(Assign(dwarn_, std::isnan(lim) ? -1 : Px(Normalize(s, lim), G.chart)), "dwarn");
    }

    if (view_ != kNone) {
        std::vector<RowView> rows;
        const auto& ch = SlotChoices();
        auto window = [](std::vector<RowView>& all, int f) {
            const int n = (int)all.size(), st = std::max(0, std::min(n - 5, f - 2));
            return std::vector<RowView>(all.begin() + st, all.begin() + std::min(n, st + 5));
        };
        char pos[32];
        const char* const* names = kSlotNames;
        if (view_ == kSettings) {
            for (int k = 0; k < 10; k++)
                rows.push_back({"", names[k], Signal(slots_[k]).zh, k == s_focus_, false});
            rows.push_back({"", "车速单位", Signal(DECK_S_speed).unit, s_focus_ == 10, false});
            rows.push_back({"", "恢复默认", "", s_focus_ == 11, false});
            snprintf(pos, sizeof pos, "%d / 12", s_focus_ + 1);
            mark(Assign(set_title_, Rml::String("设置")), "set_title");
            mark(Assign(set_hint_, Rml::String(s_focus_ == 10   ? "按下：km/h 和 mph 切换"
                                               : s_focus_ == 11 ? "按下：概览恢复默认数据"
                                                                : "按下：换这个位置的数据")),
                 "set_hint");
            rows = window(rows, s_focus_);
        } else {
            for (size_t i = 0; i < ch.size(); i++) {
                const bool cur = slots_[pick_slot_] == ch[i];
                rows.push_back({cur ? "●" : "○", Signal(ch[i]).zh, Signal(ch[i]).unit, (int)i == p_focus_, cur});
            }
            snprintf(pos, sizeof pos, "%d / %d", p_focus_ + 1, (int)ch.size());
            mark(Assign(set_title_, Rml::String(std::string("选数据 · ") + names[pick_slot_])), "set_title");
            mark(Assign(set_hint_, Rml::String("按下：选用。BACK：不改")), "set_hint");
            rows = window(rows, p_focus_);
        }
        mark(Assign(set_pos_, Rml::String(pos)), "set_pos");
        mark(Assign(set_rows_, rows), "set_rows");
        static const int PV[10][4] = {{0, 0, 104, 58},    {0, 62, 104, 58},  {0, 124, 104, 58}, {110, 0, 116, 182},
                                      {232, 0, 70, 58},   {306, 0, 70, 58},  {232, 62, 70, 58}, {306, 62, 70, 58},
                                      {232, 124, 70, 58}, {306, 124, 70, 58}};
        const int editing = view_ == kPick ? pick_slot_ : (s_focus_ < 10 ? s_focus_ : -1);
        std::vector<PvView> pv;
        for (int k = 0; k < 10; k++) {
            std::string zh = Signal(slots_[k]).zh;
            // Up to two CJK characters fit in a slot (3 UTF-8 bytes each).
            const size_t chars = PV[k][2] < 26 ? 1 : 2;
            pv.push_back({zh.substr(0, std::min<size_t>(zh.size(), 3 * chars)), PV[k][0], PV[k][1], PV[k][2], PV[k][3],
                          k == editing});
        }
        mark(Assign(preview_, pv), "preview");
    }
}

void DeckApp::SetPage(int p) {
    if (p == page_)
        return;
    page_ = p;
    model_.DirtyVariable("page");
    dirty_ = true;
    Rebuild(last_now_);
}

void DeckApp::SetFocus(int f) {
    const int n = FocusCount();
    focus_ = ((f % n) + n) % n;
    model_.DirtyVariable("focus");
    dirty_ = true;
}

bool DeckApp::ApplyFrame(const deck_frame& f, double now) {
    for (int i = 0; i < DECK_SIGNAL_COUNT; i++)
        if (f.valid & (1u << i)) {
            const double t = f.sampled_ms[i] / 1000.0;
            if (!sig_[i].have || t != sig_[i].t)
                Note(i, f.value[i], t);
        }
    link_ = (int)f.link;
    if (f.codes != DECK_CODES_NONE) {
        have_codes_ = true;
        codes_state_ = f.codes;
        memcpy(code_, f.code, sizeof code_);
        memcpy(code_status_, f.code_status, sizeof code_status_);
    }
    Rebuild(now);
    return dirty_;
}

bool DeckApp::Tick(double now) {
    for (SigState& s : sig_)
        while (!s.window.empty() && s.window.front().t < now - kPeakSeconds)
            s.window.pop_front();
    Rebuild(now);
    return dirty_;
}

bool DeckApp::Command(Cmd c) {
    const auto& ch = SlotChoices();
    const auto& items = Items();
    auto wrap = [](int n, int f) {
        return ((f % n) + n) % n;
    };
    switch (c) {
    case Cmd::RotateLeft:
    case Cmd::RotateRight: {
        const int d = c == Cmd::RotateRight ? 1 : -1;
        if (view_ == kSettings)
            s_focus_ = wrap(12, s_focus_ + d);
        else if (view_ == kPick)
            p_focus_ = wrap((int)ch.size(), p_focus_ + d);
        else if (detail_ >= 0) {
            const int n = (int)items.size();
            const int k = wrap(n, focus_ - 5 + d);
            focus_ = 5 + k;
            detail_ = items[k];
            model_.DirtyVariable("detail");
            model_.DirtyVariable("focus");
        } else
            SetFocus(focus_ + d);
        break;
    }
    case Cmd::Press:
        if (view_ == kSettings) {
            if (s_focus_ < 10) {
                view_ = kPick;
                pick_slot_ = s_focus_;
                const auto it = std::find(ch.begin(), ch.end(), slots_[s_focus_]);
                p_focus_ = it == ch.end() ? 0 : (int)(it - ch.begin());
                model_.DirtyVariable("view");
            } else if (s_focus_ == 10)
                SetSpeedUnit(!SpeedMph());
            else
                std::copy(kDefaultSlots, kDefaultSlots + 10, slots_);
        } else if (view_ == kPick) {
            slots_[pick_slot_] = ch[p_focus_];
            view_ = kSettings;
            model_.DirtyVariable("view");
        } else if (detail_ >= 0)
            return false;
        else if (focus_ < 5)
            SetPage(focus_);
        else if (page_ == kDiagnostics) {
            if (focus_ == 7)
                codes_serial_++; // the re-read row: ask the reader for one fault-code read
        } else if (focus_ - 5 < (int)items.size()) {
            detail_ = items[focus_ - 5];
            model_.DirtyVariable("detail");
        }
        break;
    case Cmd::Back:
        if (view_ == kPick)
            view_ = kSettings;
        else if (view_ == kSettings)
            view_ = kNone;
        else if (detail_ >= 0)
            detail_ = -1;
        else
            return false; // nothing open: iDrive handles BACK itself
        model_.DirtyVariable("view");
        model_.DirtyVariable("detail");
        model_.DirtyVariable("focus");
        break;
    case Cmd::Settings: // the deck's entry in iDrive's OPTION menu: only opens the settings
        if (view_ != kNone)
            return false;
        // fall through
    case Cmd::Option:
        view_ = view_ == kNone ? kSettings : kNone;
        s_focus_ = 0;
        detail_ = -1;
        model_.DirtyVariable("view");
        model_.DirtyVariable("detail");
        break;
    case Cmd::Show:
        if (visible_)
            return false;
        visible_ = true;
        renderer_->InvalidateAll();
        break;
    case Cmd::Hide:
        visible_ = false;
        return false;
    default:
        return false;
    }
    dirty_ = true;
    Rebuild(last_now_);
    return true;
}

uint32_t DeckApp::WantedSignals() const {
    if (!visible_)
        return 0;
    uint64_t m = 0;
    if (page_ == kOverview) {
        for (int s : slots_)
            m |= 1ull << s;
        m |= (1ull << DECK_S_oilT) | (1ull << DECK_S_coolant);
    } else
        for (int s : PageSignals(page_))
            m |= 1ull << s;
    if (detail_ >= 0)
        m |= 1ull << detail_;
    return (uint32_t)m;
}

double DeckApp::NextWake(double now) const {
    if (!visible_)
        return kInf;
    if (dirty_)
        return 0;
    double w = context_->GetNextUpdateDelay();
    const uint32_t shown = WantedSignals();
    for (int i = 0; i < DECK_SIGNAL_COUNT; i++) {
        if (!(shown & (1u << i)))
            continue;
        const SigState& s = sig_[i];
        if (s.have && now - s.t <= kStaleSeconds)
            w = std::min(w, s.t + kStaleSeconds - now + 0.001);
        // The peak line moves only when the newest sample holding the maximum leaves the window.
        if (!s.window.empty()) {
            double mx = -1e300, t_mx = 0;
            for (const Sample& x : s.window)
                if (x.v >= mx) {
                    mx = x.v;
                    t_mx = x.t;
                }
            w = std::min(w, t_mx + kPeakSeconds - now + 0.001);
        }
    }
    return std::max(0.0, w);
}

const std::vector<IRect>& DeckApp::Frame(double now) {
    static const std::vector<IRect> kNoDamage;
    last_now_ = now;
    if (!visible_)
        return kNoDamage;
    context_->Update();
    renderer_->BeginFrame();
    context_->Render();
    dirty_ = false;
    return renderer_->EndFrame();
}

} // namespace deck
