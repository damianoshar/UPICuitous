#include "ScoreColours.h"

#include <algorithm>
#include <cmath>

namespace compositionlab {

juce::Colour materialColour (int material)
{
    static const juce::Colour palette[6] = {
        juce::Colour (0xff8fd0a0), juce::Colour (0xff7fb0d0),
        juce::Colour (0xffd0b080), juce::Colour (0xffd080b0),
        juce::Colour (0xffb0d080), juce::Colour (0xffc090d0)
    };
    return palette[((material % 6) + 6) % 6];
}

juce::Colour instrumentColour (std::uint32_t instrument)
{
    const auto hue = (float) ((double) (instrument * std::uint32_t {2654435769u}) / 4294967296.0);
    return juce::Colour::fromHSV (hue, 0.62f, 0.92f, 1.0f);
}

namespace {

juce::Colour pitchColour (int quarterTone)
{
    // One hue per pitch class (24 quarter tones), brighter in higher octaves.
    const float hue = std::fmod ((float) quarterTone / 24.0f, 1.0f);
    const float value = 0.55f + 0.4f * juce::jlimit (0.0f, 1.0f,
                                                     (float) quarterTone / 127.0f);
    return juce::Colour::fromHSV (hue < 0.0f ? hue + 1.0f : hue, 0.62f, value,
                                  1.0f);
}

juce::Colour voiceColour (int voice)
{
    const float hue = std::fmod ((float) voice * 0.13f, 1.0f);
    return juce::Colour::fromHSV (hue, 0.55f, 0.95f, 1.0f);
}

juce::Colour dynamicsColour (double dynamics)
{
    const float level = juce::jlimit (0.0f, 1.0f, (float) dynamics);
    return juce::Colour (0xff2f4f7f).interpolatedWith (
        juce::Colour (0xfff0c070), level);
}

juce::Colour durationColour (double duration)
{
    const float t = static_cast<float> (juce::jlimit (
        0.0, 1.0, std::sqrt (juce::jmax (0.0, duration) / 8.0)));
    return juce::Colour (0xff3f9fb0).interpolatedWith (
        juce::Colour (0xffe08a4a), t);
}

} // anonymous namespace

juce::String scoreColourModeName (ScoreColourMode mode)
{
    switch (mode)
    {
        case ScoreColourMode::Material: return "Material";
        case ScoreColourMode::Pitch:    return "Pitch";
        case ScoreColourMode::Voice:    return "Voice";
        case ScoreColourMode::Dynamics: return "Dynamics (poly)";
        case ScoreColourMode::DynamicsMono: return "Dynamics (mono)";
        case ScoreColourMode::Duration: return "Duration";
        case ScoreColourMode::Instrument: return "Instrument";
        case ScoreColourMode::Flavour: return "Flavour";
    }
    return "Material";
}

juce::Colour scoreEventColour (ScoreColourMode mode, int materialId, int pitch,
                               int voiceId, double dynamics, double duration,
                               bool showMaterials, juce::Colour fallback, std::uint32_t instrumentId,
                               std::uint8_t flavour)
{
    switch (mode)
    {
        case ScoreColourMode::Material:
            return showMaterials ? materialColour (materialId) : fallback;
        case ScoreColourMode::Pitch:
            return pitch < 0 ? juce::Colour (0xff6b707c) : pitchColour (pitch);
        case ScoreColourMode::Voice:
            return voiceColour (voiceId);
        case ScoreColourMode::Dynamics:
        case ScoreColourMode::DynamicsMono:
            return dynamicsColour (dynamics);
        case ScoreColourMode::Duration:
            return durationColour (duration);
        case ScoreColourMode::Instrument:
            return instrumentId == 0 ? fallback : instrumentColour (instrumentId);
        case ScoreColourMode::Flavour:
            return flavour == 0 ? juce::Colours::white : instrumentColour (flavour);
    }
    return fallback;
}

} // namespace compositionlab
