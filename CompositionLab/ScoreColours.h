#pragma once

// The score's colour modes. The mapping is a pure function so the palette can
// be checked headlessly; the view supplies the event fields.

#include <JuceHeader.h>

namespace compositionlab {

enum class ScoreColourMode
{
    Material = 0,
    Pitch,
    Voice,
    Dynamics,
    Duration
};

constexpr int kScoreColourModeCount = 5;

juce::String scoreColourModeName (ScoreColourMode mode);

// pitch < 0 means a rest. `fallback` is used by the material mode when the
// materials layer is switched off (the roll and staff use different neutrals).
juce::Colour scoreEventColour (ScoreColourMode mode, int materialId, int pitch,
                               int voiceId, double dynamics, double duration,
                               bool showMaterials, juce::Colour fallback);

} // namespace compositionlab
