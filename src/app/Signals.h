// SPDX-License-Identifier: GPL-3.0-or-later
// Signal table for the UI: names, units, ranges, limits. The values are read in reader/deck_most.c;
// the DECK_S_* numbering is part of the wire format.
#pragma once
#include "app/gen/deck_signals.h"
#include <string>

namespace deck {

enum { kSignalCount = DECK_SIGNAL_COUNT };

struct SignalInfo {
    int id;
    const char* key;
    const char* zh;
    const char* en;
    const char* unit;
    double min, max;
    double warn, crit, low, cold; // NaN = none
    int dec;
    bool sign;
    bool centered;
    char src;         // v verified, c channel works but value untested, o other cars only, n name only
    const char* pend; // note shown while there is no reading (nullptr = none)
};

const SignalInfo& Signal(int id);
// The reader always sends km/h. In mph mode DeckApp converts speed values as it stores them, and
// Signal(DECK_S_speed) returns the mph unit and scale.
const double kMphPerKmh = 0.621371;
void SetSpeedMph(bool mph);
bool SpeedMph();
int SignalByKey(const char* key);
// |v| with exactly `dec` decimals, rounded half away from zero, the same on every platform.
std::string FormatFixed(double v, int dec);
// Display text of a value: fixed decimals, U+2212 minus, '+' for signed signals.
std::string FormatValue(const SignalInfo& s, double v);
// 0..1 position of v on the signal's scale (clamped).
double Normalize(const SignalInfo& s, double v);

} // namespace deck
