#pragma once

// The CompositionLab starter: a named empty V8 composition with a tempo and a
// meter, optionally seeded with a small two-voice study. JUCE-free so the
// headless new-document check uses the same code as the start screen.

#include "guerrero/core/Types.h"

#include <string>

namespace compositionlab {

struct StarterOptions {
    std::string name = "Untitled";
    double bpm = 120.0;
    int numerator = 4;
    int denominator = 4;
    bool twoVoiceStudy = false;
};

// Checks the fields the dialog exposes; the name may be empty (it becomes
// "Untitled").
bool validateStarterOptions (const StarterOptions& options, std::string& error);

guerrero::Composition makeStarterComposition (const StarterOptions& options);

} // namespace compositionlab