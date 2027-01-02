#pragma once

// The score's colour modes. The mapping is a pure function so the palette can
// be checked headlessly; the view supplies the event fields.

#include <JuceHeader.h>
#include <cstdint>

namespace compositionlab {

enum class ScoreColourMode
{
    Material = 0,
    Pitch,
    Voice,
    Dynamics,
    Duration,
    DynamicsMono,
    Instrument,
    Flavour
};

constexpr int kScoreColourModeCount = 8;

constexpr bool usesDynamicsColour (ScoreColourMode mode) noexcept
{
    return mode == ScoreColourMode::Dynamics || mode == ScoreColourMode::DynamicsMono;
}

// Numbered swatches shared by the score, generators and station.
constexpr int kCamposMaterialCount = 127;
juce::Colour materialColour (int material);
juce::Colour instrumentColour (std::uint32_t instrument);
juce::Colour dynamicsColour (double level);
juce::Colour flavourColour (std::uint8_t flavour);

juce::String scoreColourModeName (ScoreColourMode mode);

// pitch < 0 means a rest. `fallback` is used by the material mode when the
// materials layer is switched off (the roll and staff use different neutrals).
juce::Colour scoreEventColour (ScoreColourMode mode, int materialId, int pitch,
                               int voiceId, double dynamics, double duration,
                               bool showMaterials, juce::Colour fallback,
                               std::uint32_t instrumentId = 0, std::uint8_t flavour = 0);

} // namespace compositionlab
