// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/Signals.h"
#include <cmath>
#include <cstdio>
#include <cstring>

namespace deck {

namespace {
const double N = NAN;
// steer is the EPS pinion angle, not the steering-wheel angle.
// clang-format off
const SignalInfo kSignals[kSignalCount] = {
    {DECK_S_oilT, "oilT", "机油温度", "OIL TEMP", "°C", 40, 150, 125, 135, N, 75, 0, false, false, 'v', nullptr},
    {DECK_S_coolant, "coolant", "冷却液", "COOLANT", "°C", 40, 130, 110, 118, N, 70, 0, false, false, 'v', nullptr},
    {DECK_S_iat, "iat", "进气温度", "INTAKE AIR", "°C", -20, 100, 60, N, N, N, 0, false, false, 'v', nullptr},
    {DECK_S_boost, "boost", "增压", "BOOST", "bar", -1, 1.5, 1.2, N, N, N, 2, true, false, 'v', nullptr},
    {DECK_S_rpm, "rpm", "转速", "ENGINE SPEED", "rpm", 0, 7000, 6000, 6500, N, N, 0, false, false, 'v', nullptr},
    {DECK_S_power, "power", "功率", "POWER", "kW", 0, 150, N, N, N, N, 0, false, false, 'v', nullptr},
    {DECK_S_torque, "torque", "扭矩", "TORQUE", "Nm", 0, 350, N, N, N, N, 0, false, false, 'v', nullptr},
    {DECK_S_load, "load", "负荷", "ENGINE LOAD", "%", 0, 100, N, N, N, N, 0, false, false, 'v', nullptr},
    {DECK_S_pedal, "pedal", "油门", "PEDAL", "%", 0, 100, N, N, N, N, 0, false, false, 'v', nullptr},
    {DECK_S_timing, "timing", "点火正时", "IGN. TIMING", "°", -40, 50, N, N, N, N, 1, false, false, 'v', nullptr},
    {DECK_S_oilP, "oilP", "机油压力", "OIL PRESSURE", "bar", 0, 8, N, N, 1, N, 1, false, false, 'v', nullptr},
    {DECK_S_rail, "rail", "高压油轨", "RAIL PRESSURE", "bar", 0, 250, N, N, N, N, 0, false, false, 'v', nullptr},
    {DECK_S_lambda, "lambda", "空燃比 λ", "LAMBDA", "", 0.7, 1.3, N, N, N, N, 2, false, false, 'v', nullptr},
    {DECK_S_stft, "stft", "短期燃油修正", "SHORT TRIM", "%", -25, 25, 10, N, N, N, 1, true, true, 'v', nullptr},
    {DECK_S_ltft, "ltft", "长期燃油修正", "LONG TRIM", "%", -25, 25, 10, N, N, N, 1, true, true, 'v', nullptr},
    {DECK_S_frate, "frate", "瞬时油耗", "FUEL RATE", "L/h", 0, 30, N, N, N, N, 1, false, false, 'v', nullptr},
    {DECK_S_avgCons, "avgCons", "平均油耗", "AVG. ECONOMY", "L/100km", 0, 20, N, N, N, N, 1, false, false, 'v', nullptr},
    {DECK_S_range, "range", "续航", "RANGE", "km", 0, 800, N, N, 60, N, 0, false, false, 'v', nullptr},
    {DECK_S_fuelL, "fuelL", "油箱", "FUEL TANK", "L", 0, 60, N, N, 8, N, 0, false, false, 'v', nullptr},
    {DECK_S_speed, "speed", "车速", "SPEED", "km/h", 0, 240, N, N, N, N, 0, false, false, 'v', nullptr},
    {DECK_S_volt, "volt", "电瓶电压", "BATTERY", "V", 11, 15.5, N, N, 12.2, N, 1, false, false, 'v', nullptr},
    {DECK_S_steer, "steer", "方向盘", "STEERING", "°", -180, 180, N, N, N, N, 0, true, true, 'v', nullptr},
    {DECK_S_yaw, "yaw", "横摆", "YAW RATE", "°/s", -40, 40, N, N, N, N, 1, true, true, 'v', nullptr},
    {DECK_S_gLong, "gLong", "纵向 G", "LONG. G", "g", -1.2, 1.2, N, N, N, N, 2, true, true, 'v', nullptr},
    {DECK_S_gLat, "gLat", "横向 G", "LAT. G", "g", -1.2, 1.2, N, N, N, N, 2, true, true, 'v', nullptr},
    {DECK_S_gear, "gear", "挡位", "GEAR", "", -1, 19, N, N, N, N, 0, false, false, 'v', nullptr},
    {DECK_S_transT, "transT", "变速箱油温", "GEARBOX OIL", "°C", 20, 140, 120, N, N, N, 0, false, false, 'v', nullptr},
};
// clang-format on
} // namespace

bool g_mph = false;
// clang-format off
const SignalInfo kSpeedMph = {DECK_S_speed, "speed", "车速", "SPEED", "mph", 0, 150, N, N, N, N, 0, false, false, 'v', nullptr};
// clang-format on

const SignalInfo& Signal(int id) {
    return id == DECK_S_speed && g_mph ? kSpeedMph : kSignals[id];
}

void SetSpeedMph(bool mph) {
    g_mph = mph;
}

bool SpeedMph() {
    return g_mph;
}

int SignalByKey(const char* key) {
    for (int i = 0; i < kSignalCount; i++)
        if (!strcmp(kSignals[i].key, key))
            return i;
    return -1;
}

std::string FormatFixed(double v, int dec) {
    // Not printf: QNX and macOS libc round values on .5 differently.
    long long p = 1;
    for (int i = 0; i < dec; i++)
        p *= 10;
    const long long n = std::llround(std::fabs(v) * (double)p);
    std::string out = std::to_string(n / p);
    if (dec > 0) {
        std::string frac = std::to_string(n % p);
        out += "." + std::string(dec - frac.size(), '0') + frac;
    }
    return out;
}

std::string FormatValue(const SignalInfo& s, double v) {
    const std::string digits = FormatFixed(v, s.dec);
    bool nonzero = false;
    for (char c : digits)
        nonzero |= (c >= '1' && c <= '9');
    if (v < 0 && nonzero)
        return "\xE2\x88\x92" + digits; // U+2212 minus
    if (s.sign && v > 0 && nonzero)
        return "+" + digits;
    return digits;
}

double Normalize(const SignalInfo& s, double v) {
    double t = (v - s.min) / (s.max - s.min);
    return t < 0 ? 0 : (t > 1 ? 1 : t);
}

} // namespace deck
