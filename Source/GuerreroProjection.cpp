#include "GuerreroProjection.h"

#if GUERRERO_INTEGRATION

#include "UpicConstants.h"

#include "guerrero/core/FormalSection.h"
#include "guerrero/core/SoundMassRealization.h"
#include "guerrero/core/ThreadTransforms.h"

#include <algorithm>
#include <cmath>
#include <unordered_set>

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
            error = "a projected curve has an invalid beat position";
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

    bool knotsToArc (const std::vector<guerrero::CurveKnot>& knots,
                     const guerrero::Composition& composition,
                     double pageSeconds,
                     std::optional<double> fallbackBpm,
                     GuerreroImportArc& arc,
                     double& furthest,
                     std::string& error)
    {
        if (knots.size() < 2)
        {
            error = "a projected curve has fewer than two points";
            return false;
        }

        arc = {};
        double amplitudeSum = 0.0;

        for (const auto& knot : knots)
        {
            double seconds = 0.0;
            if (! beatsToSeconds (knot.time, composition, fallbackBpm,
                                  seconds, error))
                return false;

            const double frequency = std::exp2 (knot.log2Hz);
            furthest = std::max (furthest, seconds);

            if (! std::isfinite (seconds) || seconds < 0.0
                || seconds > pageSeconds
                || ! std::isfinite (frequency)
                || frequency < kMinFreq || frequency > kMaxFreq)
            {
                error = "a projected point lies outside the page or host range";
                return false;
            }

            const float pressure = (float) std::clamp (knot.amplitude, 0.0, 1.0);
            arc.points.push_back ({ seconds, frequency, pressure });
            amplitudeSum += pressure;
        }

        arc.intensity = (float) std::clamp (
            amplitudeSum / (double) arc.points.size(), 0.0, 1.0);
        return true;
    }

    void setNoFitError (GuerreroProjectionResult& result,
                        const guerrero::Composition& composition,
                        double furthest,
                        const std::string& conversionError,
                        const std::string& realizationError)
    {
        if (! conversionError.empty())
            result.error = conversionError;
        else if (! realizationError.empty())
            result.error = realizationError;
        else if (composition.threads.empty()
                 && composition.masses.empty()
                 && composition.sections.empty())
            result.error = "the composition has no threads, masses or sections";
        else
            result.error = "no realized curve fits the current page (the piece reaches "
                         + std::to_string ((int) std::ceil (furthest)) + " s)";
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

        GuerreroImportArc arc;
        if (! knotsToArc (source->knots, composition, pageSeconds, fallbackBpm,
                          arc, furthest, conversionError))
        {
            ++result.skipped;
            continue;
        }

        result.arcs.push_back (std::move (arc));
    }

    if (result.arcs.empty())
    {
        setNoFitError (result, composition, furthest, conversionError, {});
        return result;
    }

    result.success = true;
    return result;
}

GuerreroProjectionResult projectCompositionForm (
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
    std::string realizationError;

    auto addGeometry = [&] (const std::vector<guerrero::CurveKnot>& knots)
    {
        GuerreroImportArc arc;
        if (! knotsToArc (knots, composition, pageSeconds, fallbackBpm,
                          arc, furthest, conversionError))
        {
            ++result.skipped;
            return;
        }

        result.arcs.push_back (std::move (arc));
    };

    if (! composition.sections.empty())
    {
        for (const auto& section : composition.sections)
        {
            const auto realized = guerrero::realizeFormalSection (section,
                                                                  composition);
            if (! realized.success)
            {
                ++result.skipped;
                realizationError = realized.message;
                continue;
            }

            for (const auto& mass : realized.masses)
                for (const auto& instance : mass.realization.instances)
                    addGeometry (instance.geometry.knots);
        }
    }
    else if (! composition.masses.empty())
    {
        for (const auto& mass : composition.masses)
        {
            const auto realized = guerrero::realizeSoundMass (mass, composition);
            if (! realized.success)
            {
                ++result.skipped;
                realizationError = realized.message;
                continue;
            }

            for (const auto& instance : realized.instances)
                addGeometry (instance.geometry.knots);
        }
    }
    else
    {
        result.error = "the composition has no masses or sections";
        return result;
    }

    if (result.arcs.empty())
    {
        setNoFitError (result, composition, furthest,
                       conversionError, realizationError);
        return result;
    }

    result.success = true;
    return result;
}

GuerreroProjectionResult projectCompositionEvents (
    const guerrero::Composition& composition,
    double pageSeconds,
    std::optional<double> fallbackBpm,
    std::size_t maxArcs)
{
    GuerreroProjectionResult result;

    if (! (pageSeconds > 0.0) || ! std::isfinite (pageSeconds))
    {
        result.error = "the current page has no valid duration";
        return result;
    }
    if (composition.events.empty() && composition.secondLayer.empty())
    {
        result.error = "the composition has no events";
        return result;
    }

    // Score events only store a fixed dynamic level. A linked curve can
    // retain a changing amplitude profile that the event arc does not carry.
    std::unordered_set<guerrero::CurveId> changingAmplitude;
    auto collectContours = [&changingAmplitude] (const auto& curves)
    {
        for (const auto& curve : curves)
            if (curve.knots.size() >= 2
                && std::any_of (curve.knots.begin() + 1, curve.knots.end(), [&curve] (const auto& knot)
                {
                    return std::abs (knot.amplitude - curve.knots.front().amplitude) > 1e-9;
                }))
                changingAmplitude.insert (curve.id);
    };
    collectContours (composition.envelopes);
    collectContours (composition.seeds);
    collectContours (composition.threads);

    double furthest = 0.0;
    std::string conversionError;

    auto projectEvent = [&] (const guerrero::MusicalEvent& event, bool secondLayer)
    {
        auto report = [&] (const char* kind, std::string detail)
        {
            result.lossItems.push_back ({ event.id, secondLayer, kind, std::move (detail) });
        };

        if (event.isGraceNote())
        {
            report ("grace", "Grace note omitted");
            return;
        }
        if (! event.pitch.has_value())
        {
            ++result.rests;
            report ("rest", "Rest omitted");
            return;
        }

        const auto toneCount = 1 + event.chord.size();
        auto skip = [&] (const char* kind, const std::string& reason)
        {
            result.skipped += toneCount;
            report (kind, std::to_string (toneCount) + " tone(s) omitted: " + reason);
        };

        if (! event.startTime.isValid()
            || ! event.duration.isValid()
            || ! (event.duration > guerrero::RationalBeatTime (0, 1)))
        {
            skip ("time", "Invalid start or duration");
            return;
        }

        const auto end = event.startTime + event.duration;
        if (! end.isValid() || ! (end > event.startTime))
        {
            skip ("time", "Unrepresentable end time");
            return;
        }

        double startSeconds = 0.0;
        double endSeconds = 0.0;
        if (! beatsToSeconds (event.startTime.toDouble(), composition,
                              fallbackBpm, startSeconds, conversionError)
            || ! beatsToSeconds (end.toDouble(), composition,
                                 fallbackBpm, endSeconds, conversionError))
        {
            skip ("time", conversionError);
            return;
        }

        furthest = std::max (furthest, endSeconds);
        if (startSeconds < 0.0 || endSeconds > pageSeconds || endSeconds <= startSeconds)
        {
            skip ("time", "Outside the page time range");
            return;
        }

        auto pitchFits = [] (const guerrero::QuarterTonePitch& pitch)
        {
            const double frequency = pitch.toHz (440.0);
            return std::isfinite (frequency) && frequency >= kMinFreq && frequency <= kMaxFreq;
        };
        if (! pitchFits (*event.pitch)
            || ! std::all_of (event.chord.begin(), event.chord.end(), pitchFits))
        {
            skip ("frequency", "A pitch is outside the UPIC frequency range");
            return;
        }

        if (toneCount > maxArcs - result.arcs.size())
        {
            result.capacitySkipped += toneCount;
            skip ("capacity", "Page arc limit");
            return;
        }

        if (event.articulation != 0)
            report ("articulation", "Articulation omitted");
        if (event.flags != 0)
            report ("flags", "Event flags omitted");
        if (event.notationFlags != 0)
            report ("notation", "Written notation flags omitted");
        if (event.sourceCurveId != guerrero::kInvalidId
            && changingAmplitude.count (event.sourceCurveId) != 0)
            report ("contour", "Linked source curve amplitude contour omitted");

        const float pressure = (float) std::clamp (event.dynamics, 0.0, 1.0);
        std::array<double, 4> boundaries {};
        const auto count = event.sustain.changes();
        boundaries[count] = endSeconds;
        for (size_t i = 0; i < count; ++i)
            if (! beatsToSeconds (event.sustainBeat (i), composition, fallbackBpm, boundaries[i], conversionError))
            {
                skip ("time", conversionError);
                return;
            }
        auto projectTone = [&] (const guerrero::QuarterTonePitch& pitch)
        {
            const double frequency = pitch.toHz (440.0);
            GuerreroImportArc arc;
            arc.points.push_back ({ startSeconds, frequency, pressure });
            auto level = pressure;
            for (size_t i = 0; i < count; ++i)
            {
                const double at = std::clamp (boundaries[i], arc.points.back().t, endSeconds);
                const double next = std::clamp (boundaries[i + 1], at, endSeconds);
                arc.points.push_back ({ at, frequency, level });
                level = event.sustain.level (i) / 127.0f;
                arc.points.push_back ({ std::min (at + 0.005, next), frequency, level });
            }
            arc.points.push_back ({ endSeconds, frequency, level });
            arc.intensity = count ? 1.0f : pressure;
            arc.documentBinding.sourceEventId = event.id;
            arc.documentBinding.sourceIsSecondLayer = secondLayer;
            result.arcs.push_back (std::move (arc));
        };

        projectTone (*event.pitch);
        for (const auto& pitch : event.chord)
            projectTone (pitch);
        result.projectedNotes += toneCount;
    };

    // M42: the lab's second layer is part of the document, so it is projected
    // alongside the main events (same page, same identities/undo transaction).
    for (const auto& event : composition.events)
        projectEvent (event, false);
    for (const auto& event : composition.secondLayer)
        projectEvent (event, true);

    if (result.arcs.empty())
    {
        if (result.capacitySkipped > 0)
            result.error = std::to_string (result.capacitySkipped)
                         + " tone(s) did not fit under the page arc limit";
        else if (! conversionError.empty())
            result.error = conversionError;
        else if (result.rests > 0)
            result.error = "the composition has no pitched events to project";
        else
            result.error = "no event fits the current page (the piece reaches "
                         + std::to_string ((int) std::ceil (furthest)) + " s)";
        return result;
    }

    result.success = true;
    return result;
}

} // namespace upic

#endif // GUERRERO_INTEGRATION
