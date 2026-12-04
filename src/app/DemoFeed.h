// SPDX-License-Identifier: GPL-3.0-or-later
// Simulated reader frames (deck_frame) for testing without live data.
#pragma once
#include "app/wire/deck_frame.h"
#include <cmath>
#include <cstring>

namespace deck {

enum class DemoMode { Drive, Idle, Cold, Static };

// t: seconds since start; now_ms: CLOCK_MONOTONIC ms stamped as sample time.
inline void FillDemoFrame(deck_frame& f, double t, uint64_t now_ms, DemoMode mode, uint32_t seq) {
    memset(&f, 0, sizeof f);
    f.magic = DECK_FRAME_MAGIC;
    f.seq = seq;
    f.sent_ms = now_ms;
    f.link = DECK_LINK_UP;
    f.codes = 2;
    const unsigned char c0[3] = {0x13, 0x37, 0x10}, c1[3] = {0x1C, 0x40, 0x02};
    memcpy(f.code[0], c0, 3);
    memcpy(f.code[1], c1, 3);
    f.code_status[0] = 0x65;
    f.code_status[1] = 0x24;
    const double s = mode == DemoMode::Static ? 0.0 : t;
    const double pull = mode == DemoMode::Drive ? 0.5 + 0.5 * std::sin(s * 0.7) : 0.0; // 0..1 throttle wave
    double v[DECK_SIGNAL_COUNT] = {};
    const bool cold = mode == DemoMode::Cold;
    v[DECK_S_oilT] = cold ? 31 + s * 0.05 : 96 + 2 * std::sin(s * 0.05);
    v[DECK_S_coolant] = cold ? 28 + s * 0.06 : 91 + std::sin(s * 0.04);
    v[DECK_S_iat] = cold ? 12 : 38 + 6 * pull;
    v[DECK_S_boost] = mode == DemoMode::Drive ? -0.65 + 1.9 * pull : -0.62;
    v[DECK_S_rpm] = mode == DemoMode::Drive ? 1500 + 3600 * pull : 720 + 15 * std::sin(s * 3);
    v[DECK_S_load] = mode == DemoMode::Drive ? 18 + 72 * pull : 17;
    v[DECK_S_torque] = mode == DemoMode::Drive ? 40 + 300 * pull : 28;
    v[DECK_S_power] = v[DECK_S_torque] * v[DECK_S_rpm] / 9549.0;
    v[DECK_S_timing] = mode == DemoMode::Drive ? 18 - 14 * pull : (cold ? -25.5 : -6.1);
    v[DECK_S_rail] = mode == DemoMode::Drive ? 120 + 110 * pull : 170;
    v[DECK_S_lambda] = mode == DemoMode::Drive ? 1.0 - 0.18 * pull * pull : 1.0;
    v[DECK_S_stft] = 1.6 * std::sin(s * 0.9);
    v[DECK_S_ltft] = 0.8;
    v[DECK_S_volt] = 14.1 + 0.1 * std::sin(s * 0.3);
    v[DECK_S_speed] = mode == DemoMode::Drive ? 62 + 40 * pull : 0;
    v[DECK_S_pedal] = mode == DemoMode::Drive ? 6 + 80 * pull : 0;
    v[DECK_S_oilP] = mode == DemoMode::Drive ? 1.8 + 2.4 * pull : (cold ? 2.4 : 1.6);
    v[DECK_S_transT] = 78;
    v[DECK_S_fuelL] = 31;
    const bool drive = mode == DemoMode::Drive;
    const double turn = drive ? std::sin(s * 0.5) : 0.0; // -1..1, a slow left-right sweep
    v[DECK_S_frate] = drive ? 3 + 14 * pull : 0.9;
    v[DECK_S_avgCons] = 9.4;
    v[DECK_S_range] = 412;
    v[DECK_S_steer] = 24 * turn;
    v[DECK_S_yaw] = 6 * turn;
    v[DECK_S_gLat] = 0.32 * turn;
    v[DECK_S_gLong] = drive ? 0.3 * (pull - 0.5) : 0;
    v[DECK_S_gear] = drive ? 5 : 0; // D5 / P
    const int have[] = {DECK_S_oilT,   DECK_S_coolant, DECK_S_iat,     DECK_S_boost, DECK_S_rpm,    DECK_S_load,
                        DECK_S_torque, DECK_S_power,   DECK_S_timing,  DECK_S_rail,  DECK_S_lambda, DECK_S_stft,
                        DECK_S_ltft,   DECK_S_volt,    DECK_S_speed,   DECK_S_pedal, DECK_S_oilP,   DECK_S_transT,
                        DECK_S_fuelL,  DECK_S_frate,   DECK_S_avgCons, DECK_S_range, DECK_S_steer,  DECK_S_yaw,
                        DECK_S_gLat,   DECK_S_gLong,   DECK_S_gear};
    for (int i : have) {
        f.valid |= 1u << i;
        f.value[i] = v[i];
        f.sampled_ms[i] = now_ms;
    }
}

} // namespace deck
