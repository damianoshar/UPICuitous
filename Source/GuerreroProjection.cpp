#include "GuerreroProjection.h"

#if GUERRERO_INTEGRATION

#include "UpicConstants.h"

#include "guerrero/core/ThreadTransforms.h"

#include <algorithm>
#include <cmath>

namespace upic
{
namespace
{
    bool beatsToSeconds (double beat,
                         const guerrero::Composition& composition,
                         std::optional<double> fallbackBpm,
                         double& seconds,
                         std::string& error)
    {
        if (! std::isfinite (beat) || beat < 0.0)
        {
            error = "a thread has an invalid beat position";
            return false;
        }

        if (composition.tempoMap.empty())
        {
            if (! fallbackBpm.has_value()
                || ! (*fallbackBpm > 0.0)
                || ! std::isfinite (*fallbackBpm))
            {
                error = "the composition has no tempo map and no fallback BPM";
                return false;
            }

            seconds = beat * 60.0 / *fallbackBpm;
            return true;
        }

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

        const long double target = (long double) beat;
        long double elapsed = 0.0L;
        long double previous = 0.0L;
        long double bpm = composition.tempoMap.front().bpm;

        for (const auto& entry : composition.tempoMap)
        {
            const auto marker = entry.beatPosition.canonical();
            const long double position = (long double) marker.numerator
                                       / (long double) marker.denominator;

            if (position > target)
                break;

            elapsed += (position - previous) * 60.0L / bpm;
            previous = position;
            bpm = entry.bpm;
        }

        elapsed += (target - previous) * 60.0L / bpm;
        seconds = (double) elapsed;
        return true;
    }
}

GuerreroProjectionResult projectCompositionThreads (
    const guerrero::Composition& composition,
    double pageSeconds,
    std::optional<double> fallbackBpm)
{
    GuerreroProjectionResult result;

    if (! (pageSeconds > 0.0) || ! std::isfinite (pageSeconds))
    {
        result.error = "the current page has no valid duration";
        return result;
    }

    double furthest = 0.0;
    std::string conversionError;

    for (const auto& thread : composition.threads)
    {
        const guerrero::Curve* source = &thread;
        guerrero::Thread replayed;

        if (thread.transformMode == guerrero::ThreadTransformMode::Live)
        {
            const auto replay = guerrero::replayLiveThread (composition, thread.id);
            if (! replay.success)
            {
                ++result.skipped;
                continue;
            }

            replayed = replay.thread;
            source = &replayed;
        }

        if (source->knots.size() < 2)
        {
            ++result.skipped;
            continue;
        }

        GuerreroImportArc arc;
        double amplitudeSum = 0.0;
        bool bad = false;

        for (const auto& knot : source->knots)
        {
            double seconds = 0.0;
            if (! beatsToSeconds (knot.time, composition, fallbackBpm,
                                  seconds, conversionError))
            {
                bad = true;
                break;
            }

            const double frequency = std::exp2 (knot.log2Hz);
            furthest = std::max (furthest, seconds);

            if (! std::isfinite (seconds) || seconds < 0.0
                || seconds > pageSeconds
                || ! std::isfinite (frequency)
                || frequency < kMinFreq || frequency > kMaxFreq)
            {
                bad = true;
                break;
            }

            const float pressure = (float) std::clamp (knot.amplitude, 0.0, 1.0);
            arc.points.push_back ({ seconds, frequency, pressure });
            amplitudeSum += pressure;
        }

        if (bad || arc.points.size() < 2)
        {
            ++result.skipped;
            continue;
        }

        arc.intensity = (float) std::clamp (
            amplitudeSum / (double) arc.points.size(), 0.0, 1.0);
        result.arcs.push_back (std::move (arc));
    }

    if (result.arcs.empty())
    {
        if (! conversionError.empty())
            result.error = conversionError;
        else if (composition.threads.empty())
            result.error = "the composition has no threads";
        else
            result.error = "no thread fits the current page (the piece reaches "
                         + std::to_string ((int) std::ceil (furthest)) + " s)";
        return result;
    }

    result.success = true;
    return result;
}

} // namespace upic

#endif // GUERRERO_INTEGRATION
