// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform/SystemInterface.h"
#include <time.h>

namespace deck {

double MonotonicSeconds() {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

double SystemInterface::GetElapsedTime() {
    static const double t0 = MonotonicSeconds();
    return MonotonicSeconds() - t0;
}

bool SystemInterface::LogMessage(Rml::Log::Type type, const Rml::String& message) {
    const char* tag = type == Rml::Log::LT_ERROR     ? "E"
                      : type == Rml::Log::LT_WARNING ? "W"
                      : type == Rml::Log::LT_ASSERT  ? "A"
                                                     : "I";
    FILE* out = log_ ? log_ : stderr;
    fprintf(out, "[rml %s] %s\n", tag, message.c_str());
    fflush(out);
    return true;
}

} // namespace deck
