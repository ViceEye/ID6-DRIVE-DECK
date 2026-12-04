// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <RmlUi/Core/SystemInterface.h>
#include <cstdio>

namespace deck {
class SystemInterface : public Rml::SystemInterface {
public:
    double GetElapsedTime() override;
    bool LogMessage(Rml::Log::Type type, const Rml::String& message) override;
    void SetLogFile(FILE* f) { log_ = f; }

private:
    FILE* log_ = nullptr;
};
double MonotonicSeconds();
} // namespace deck
