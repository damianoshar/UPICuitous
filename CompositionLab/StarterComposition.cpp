#include "StarterComposition.h"

#include "guerrero/core/CompositionIO.h"

#include <cmath>
#include <cstdint>

namespace compositionlab {
namespace {

guerrero::MusicalEvent note (guerrero::EventId id, guerrero::VoiceId voice,
                             std::int64_t startN, std::int64_t startD,
                             std::int64_t durationN, std::int64_t durationD,
                             int pitch)
{
    guerrero::MusicalEvent event;
    event.id = id;
    event.voiceId = voice;
    event.startTime = guerrero::RationalBeatTime (startN, startD).canonical();
    event.duration = guerrero::RationalBeatTime (durationN, durationD).canonical();
    event.pitch = guerrero::QuarterTonePitch{pitch};
    event.dynamics = 0.8;
    return event;
}

} // anonymous namespace

bool validateStarterOptions (const StarterOptions& options, std::string& error)
{
    error.clear();
    if (! std::isfinite (options.bpm) || options.bpm < 20.0
        || options.bpm > 400.0)
    {
        error = "the tempo must be 20..400 bpm";
        return false;
    }
    if (options.numerator < 1 || options.numerator > 64)
    {
        error = "the meter numerator must be 1..64";
        return false;
    }
    if (options.denominator < 1 || options.denominator > 64
        || (options.denominator & (options.denominator - 1)) != 0)
    {
        error = "the meter denominator must be a power of two (1..64)";
        return false;
    }
    return true;
}

guerrero::Composition makeStarterComposition (const StarterOptions& options)
{
    guerrero::Composition composition;
    composition.version = guerrero::kCompositionFormatVersion;
    composition.name = options.name.empty() ? "Untitled" : options.name;
    composition.tempoMap = {
        { guerrero::RationalBeatTime (0, 1), options.bpm }
    };
    composition.meters = {
        { 0, (std::uint32_t) options.numerator,
          (std::uint32_t) options.denominator }
    };

    if (options.twoVoiceStudy)
    {
        static const int upper[4] = {60, 64, 67, 72};
        static const int lower[4] = {48, 52, 55, 60};
        guerrero::EventId id = 1;
        for (int i = 0; i < 4; ++i)
        {
            composition.events.push_back (
                note (id++, 1, i, 1, 1, 1, upper[i]));
            composition.events.push_back (
                note (id++, 2, 2 * i + 1, 2, 1, 2, lower[i]));
        }
    }

    return composition;
}

} // namespace compositionlab