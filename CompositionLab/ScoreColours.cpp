#include "ScoreColours.h"

#include <algorithm>
#include <cmath>

namespace compositionlab {

juce::Colour materialColour (int material)
{
    // Approximate RGB from the numbered swatches in tutorial frame 162603.
    // Use the unshaded grid. The L-system editor casts a shadow in 181359.
    static constexpr std::uint32_t campos[] {
        0xfffe0000u, 0xffeef92cu, 0xfffeb7b0u, 0xff01fd00u, 0xfffd5d00u, 0xffb1f0d2u, 0xffe0a4e8u, 0xfffc00feu,
        0xffac4f7cu, 0xff0c0fe1u, 0xffeb0000u, 0xffdcf92cu, 0xffeab7b0u, 0xff00eb00u, 0xfff25d00u, 0xff9af0d4u,
        0xffcea4e8u, 0xfffd00fdu, 0xff9c507au, 0xff1a0edeu, 0xffdd0000u, 0xffc5fb2au, 0xffdcb6aeu, 0xff00d600u,
        0xffe05e00u, 0xff85f2d2u, 0xffbca6eau, 0xffef00feu, 0xff8a527eu, 0xff230ee2u, 0xffcc0000u, 0xffb0fc2cu,
        0xffc6b7aeu, 0xff00c000u, 0xffd06100u, 0xff6ff1d2u, 0xffaba4e9u, 0xffde00ffu, 0xff79537du, 0xff330ee0u,
        0xffba000bu, 0xff9dfb2du, 0xffb4b7b3u, 0xff00ac00u, 0xffbe6201u, 0xff5cf1d6u, 0xff9ba6ebu, 0xffcd11ffu,
        0xff6b527cu, 0xff400bdfu, 0xffac000eu, 0xff86fc30u, 0xffa2bab3u, 0xff019600u, 0xffae6301u, 0xff3ff2d4u,
        0xff8aa6ecu, 0xffbc15feu, 0xff5a547cu, 0xff4e07e4u, 0xff9a000eu, 0xff74fb30u, 0xff8db9b2u, 0xff008100u,
        0xff9c6300u, 0xff1af2d6u, 0xff73a8e6u, 0xffac19feu, 0xff4a547eu, 0xff5a00e0u, 0xff880011u, 0xff5afa2fu,
        0xff7bbab0u, 0xff006e00u, 0xff8b6600u, 0xff00f2d4u, 0xff60a9e7u, 0xff9d1cfdu, 0xff39537cu, 0xff6a00deu,
        0xff7c0013u, 0xff41fc30u, 0xff68bbb1u, 0xff015700u, 0xff7a6501u, 0xff00f4d6u, 0xff50a8ebu, 0xff8c1effu,
        0xff29547cu, 0xff7800deu, 0xff6a0117u, 0xff18fc33u, 0xff53bcb3u, 0xff024602u, 0xff6b6702u, 0xff00f4d2u,
        0xff3aa7e8u, 0xff7c21fcu, 0xff16547du, 0xff8601dcu, 0xff5d0016u, 0xff00fc32u, 0xff38baafu, 0xff003400u,
        0xff5b6800u, 0xff00f2d4u, 0xff18a6e4u, 0xff6d21fau, 0xff00547cu, 0xff9500dfu, 0xff4e0018u, 0xff00e5aeu,
        0xffe4ae80u, 0xff65c200u, 0xffc784a1u, 0xffa09872u, 0xff7e8fa6u, 0xff4ac8a8u, 0xff00d2a8u, 0xff73dce0u,
        0xffaa9fbau, 0xff3e91abu, 0xff6c525eu, 0xff46cca8u, 0xffbe988cu, 0xff2deecbu, 0xffe9cc83u,
    };
    static_assert (std::size (campos) == kCamposMaterialCount);
    if (material >= 1 && material <= kCamposMaterialCount)
        return juce::Colour (campos[material - 1]);

    // Preserve the Lab colours for IDs outside the reference grid.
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

juce::Colour flavourColour (std::uint8_t flavour)
{
    return flavour == 0 ? juce::Colours::white : instrumentColour (flavour);
}

juce::Colour dynamicsColour (double dynamics)
{
    const float level = juce::jlimit (0.0f, 1.0f, (float) dynamics);
    return juce::Colour (0xff2f4f7f).interpolatedWith (
        juce::Colour (0xfff0c070), level);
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
            return flavourColour (flavour);
    }
    return fallback;
}

} // namespace compositionlab
