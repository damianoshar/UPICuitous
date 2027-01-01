#include "GuerreroSchedule.h"

#if GUERRERO_INTEGRATION

#include <algorithm>
#include <cmath>
#include <limits>

namespace upic
{
namespace
{
    bool beatToSeconds (const guerrero::RationalBeatTime& beat,
                        const guerrero::Composition& composition,
                        const GuerreroScheduleOptions& options,
                        long double& seconds,
                        std::string& error)
    {
        const auto canonical = beat.canonical();
        if (! canonical.isValid()
            || canonical < guerrero::RationalBeatTime (0, 1))
        {
            error = "an event has an invalid beat position";
            return false;
        }

        const long double b = (long double) canonical.numerator
                            / (long double) canonical.denominator;

        if (composition.tempoMap.empty())
        {
            if (! options.fallbackBpm.has_value()
                || ! (*options.fallbackBpm > 0.0)
                || ! std::isfinite (*options.fallbackBpm))
            {
                error = "the composition has no tempo map and no fallback BPM";
                return false;
            }

            seconds = b * 60.0L / (long double) *options.fallbackBpm;
            return true;
        }

        // Validate the map before using it: every marker is representable and
        // non-negative, the first covers beat zero, order is chronological and
        // every tempo is finite and positive.
        long double previousBeat = 0.0L;
        for (std::size_t i = 0; i < composition.tempoMap.size(); ++i)
        {
            const auto& entry = composition.tempoMap[i];
            const auto marker = entry.beatPosition.canonical();

            if (! marker.isValid()
                || marker < guerrero::RationalBeatTime (0, 1))
            {
                error = "the tempo map contains an invalid beat position";
                return false;
            }

            const long double position = (long double) marker.numerator
                                       / (long double) marker.denominator;

            if (i == 0 && marker > guerrero::RationalBeatTime (0, 1))
            {
                error = "the tempo map does not start at beat zero";
                return false;
            }
            if (i > 0 && position < previousBeat)
            {
                error = "the tempo map is not chronological";
                return false;
            }
            if (! (entry.bpm > 0.0) || ! std::isfinite (entry.bpm))
            {
                error = "the tempo map contains an invalid tempo";
                return false;
            }

            previousBeat = position;
        }

        long double elapsed = 0.0L;
        long double previous = 0.0L;
        long double bpm = composition.tempoMap.front().bpm;

        for (const auto& entry : composition.tempoMap)
        {
            const auto marker = entry.beatPosition.canonical();
            const long double position = (long double) marker.numerator
                                       / (long double) marker.denominator;

            if (position > b)
                break;

            elapsed += (position - previous) * 60.0L / bpm;
            previous = position;
            bpm = entry.bpm;
        }

        elapsed += (b - previous) * 60.0L / bpm;
        seconds = elapsed;
        return true;
    }

    bool toSample (long double seconds, double sampleRate,
                   std::uint64_t& sample, std::string& error)
    {
        const long double raw = seconds * (long double) sampleRate;

        if (! (raw >= 0.0L) || ! std::isfinite (raw))
        {
            error = "an event time is not representable in samples";
            return false;
        }

        const long double rounded = std::floor (raw + 0.5L);
        if (rounded > (long double) std::numeric_limits<std::uint64_t>::max())
        {
            error = "an event time exceeds the sample range";
            return false;
        }

        sample = (std::uint64_t) rounded;
        return true;
    }
}

GuerreroScheduleResult buildGuerreroSchedule (
    const guerrero::Composition& composition,
    const GuerreroScheduleOptions& options)
{
    GuerreroScheduleResult result;

    if (! (options.sampleRate > 0.0) || ! std::isfinite (options.sampleRate))
    {
        result.error = "the sample rate must be finite and positive";
        return result;
    }
    if (! (options.a4Hz > 0.0) || ! std::isfinite (options.a4Hz))
    {
        result.error = "the A4 reference must be finite and positive";
        return result;
    }
    if (options.maxCommands == 0)
    {
        result.error = "the command limit is zero";
        return result;
    }
    if (! composition.validate())
    {
        result.error = "the composition is not valid";
        return result;
    }

    std::vector<GuerreroCommand> commands;
    commands.reserve (std::min (composition.events.size()
                                    + composition.secondLayer.size(),
                                options.maxCommands / 2) * 2);

    std::size_t rests = 0;

    auto addEvent = [&] (const guerrero::MusicalEvent& event, bool secondLayer) -> bool
    {
        if (event.isGraceNote())
            return true;
        if (! event.startTime.isValid()
            || ! event.duration.isValid()
            || ! (event.duration > guerrero::RationalBeatTime (0, 1)))
        {
            result.error = "an event has an invalid start or duration";
            return false;
        }

        const auto end = event.startTime + event.duration;
        if (! end.isValid() || ! (end > event.startTime))
        {
            result.error = "an event end is not representable";
            return false;
        }

        long double startSeconds = 0.0L;
        long double endSeconds = 0.0L;
        if (! beatToSeconds (event.startTime, composition, options,
                             startSeconds, result.error)
            || ! beatToSeconds (end, composition, options,
                                endSeconds, result.error))
            return false;

        std::uint64_t on = 0;
        std::uint64_t off = 0;
        if (! toSample (startSeconds, options.sampleRate, on, result.error)
            || ! toSample (endSeconds, options.sampleRate, off, result.error))
            return false;

        // A duration shorter than one sample still needs a release after its
        // attack; do not emit a zero-length note.
        if (off <= on)
        {
            if (on == std::numeric_limits<std::uint64_t>::max())
            {
                result.error = "an event cannot be placed at the last sample";
                return false;
            }
            off = on + 1;
        }

        if (! event.pitch.has_value())
        {
            ++rests;
            return true;
        }

        const auto toneCount = 1 + event.chord.size();
        if (toneCount > (options.maxCommands - commands.size()) / 2)
        {
            result.error = "the schedule exceeds the command limit at event "
                         + std::to_string (event.id);
            return false;
        }

        guerrero::SustainPlayback sustain;
        for (size_t i = 0; i < event.sustain.changes(); ++i)
        {
            const auto beat = event.startTime + event.duration * event.sustain.boundary (i);
            long double seconds = 0;
            if (! beatToSeconds (beat, composition, options, seconds, result.error)
                || ! toSample (seconds, options.sampleRate, sustain.starts[i], result.error))
                return false;
        }
        sustain.prepare (event.sustain, off, options.sampleRate);
        const float velocity = (float) std::clamp (event.dynamics, 0.0, 1.0);
        auto addTone = [&] (const guerrero::QuarterTonePitch& pitch)
        {
            const double frequency = pitch.toHz (options.a4Hz);
            if (! (frequency > 0.0) || ! std::isfinite (frequency))
            {
                result.error = "invalid pitch in event " + std::to_string (event.id);
                return false;
            }

            commands.push_back ({ on, off - on, GuerreroCommandKind::NoteOn,
                                  (std::int64_t) event.voiceId, (std::int64_t) event.id,
                                  frequency, velocity, secondLayer, sustain });
            commands.push_back ({ off, 0, GuerreroCommandKind::NoteOff,
                                  (std::int64_t) event.voiceId, (std::int64_t) event.id,
                                  frequency, velocity, secondLayer });
            return true;
        };

        if (! addTone (*event.pitch))
            return false;
        for (const auto& pitch : event.chord)
            if (! addTone (pitch))
                return false;
        return true;
    };

    // M42: the second layer sounds with the main layer.
    for (const auto& event : composition.events)
        if (! addEvent (event, false)) return result;
    for (const auto& event : composition.secondLayer)
        if (! addEvent (event, true)) return result;

    std::stable_sort (commands.begin(), commands.end(),
                      [] (const GuerreroCommand& a, const GuerreroCommand& b)
                      {
                          if (a.sample != b.sample)
                              return a.sample < b.sample;
                          if (a.kind != b.kind)
                              return a.kind == GuerreroCommandKind::NoteOff;
                          if (a.voiceId != b.voiceId)
                              return a.voiceId < b.voiceId;
                          return a.eventId < b.eventId;
                      });

    result.success = true;
    result.rests = rests;
    result.commands = std::move (commands);
    return result;
}

void GuerreroScheduleCursor::reset (std::uint64_t fromSample)
{
    next_ = (std::size_t) (std::lower_bound (
        commands_.begin(), commands_.end(), fromSample,
        [] (const GuerreroCommand& command, std::uint64_t sample)
        {
            return command.sample < sample;
        }) - commands_.begin());
}

} // namespace upic

#endif // GUERRERO_INTEGRATION
