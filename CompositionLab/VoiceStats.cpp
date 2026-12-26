#include "VoiceStats.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <utility>

namespace compositionlab {
namespace {

juce::String noteName (int quarterTone)
{
    static const char* const names[] = {
        "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
    };
    const double midi = 60.0 + (quarterTone - 72) / 2.0;
    const int note = static_cast<int> (std::floor (midi));
    const double fraction = midi - static_cast<double> (note);
    const int pitchClass = ((note % 12) + 12) % 12;
    juce::String name = names[pitchClass];
    if (fraction >= 0.25)
        name << "+";
    name << juce::String (note / 12 - 1);
    return name;
}

struct Accumulator
{
    VoiceStat stat;
    std::set<int> materials;
    double dynamicsSum = 0.0;
    std::vector<std::pair<double, int>> edges;
};

} // anonymous namespace

double VoiceStat::spanBeats() const
{
    return std::max (0.0, endBeat - startBeat);
}

double VoiceStat::density() const
{
    const double span = spanBeats();
    return span > 0.0 ? (double) events / span : 0.0;
}

std::vector<VoiceStat> computeVoiceStats (
    const guerrero::Composition& composition)
{
    std::map<int, Accumulator> byVoice;
    for (const auto& event : composition.events)
    {
        auto& acc = byVoice[(int) event.voiceId];
        acc.stat.voice = (int) event.voiceId;
        ++acc.stat.events;

        const double start = event.startTime.toDouble();
        const double end = start + std::max (0.0, event.duration.toDouble());
        if (acc.stat.events == 1)
        {
            acc.stat.startBeat = start;
            acc.stat.endBeat = end;
        }
        else
        {
            acc.stat.startBeat = std::min (acc.stat.startBeat, start);
            acc.stat.endBeat = std::max (acc.stat.endBeat, end);
        }

        acc.dynamicsSum += event.dynamics;
        acc.materials.insert ((int) event.materialId);
        if (! event.isGraceNote())
        {
            acc.edges.emplace_back (start, +1);
            acc.edges.emplace_back (end, -1);
        }

        if (! event.pitch.has_value())
        {
            ++acc.stat.rests;
            continue;
        }

        const int primary = (int) event.pitch->value;
        if (! acc.stat.hasPitch)
        {
            acc.stat.hasPitch = true;
            acc.stat.lowestPitch = primary;
            acc.stat.highestPitch = primary;
        }
        else
        {
            acc.stat.lowestPitch = std::min (acc.stat.lowestPitch, primary);
            acc.stat.highestPitch = std::max (acc.stat.highestPitch, primary);
        }

        if (! event.chord.empty())
        {
            ++acc.stat.chords;
            acc.stat.chordPitches += (int) event.chord.size();
            for (const auto& chordPitch : event.chord)
            {
                const int value = (int) chordPitch.value;
                acc.stat.lowestPitch = std::min (acc.stat.lowestPitch, value);
                acc.stat.highestPitch = std::max (acc.stat.highestPitch, value);
            }
        }
    }

    std::vector<VoiceStat> stats;
    stats.reserve (byVoice.size());
    for (auto& [voice, acc] : byVoice)
    {
        juce::ignoreUnused (voice);
        acc.stat.meanDynamics = acc.stat.events > 0
            ? acc.dynamicsSum / (double) acc.stat.events
            : 0.0;

        std::sort (acc.edges.begin(), acc.edges.end(),
                   [] (const auto& a, const auto& b)
                   {
                       if (a.first != b.first)
                           return a.first < b.first;
                       return a.second < b.second;  // ends before starts
                   });
        int active = 0;
        for (const auto& edge : acc.edges)
        {
            active += edge.second;
            acc.stat.peakOverlap = std::max (acc.stat.peakOverlap, active);
        }

        acc.stat.materials.assign (acc.materials.begin(), acc.materials.end());
        stats.push_back (std::move (acc.stat));
    }

    std::sort (stats.begin(), stats.end(),
               [] (const VoiceStat& a, const VoiceStat& b)
               { return a.voice < b.voice; });
    return stats;
}

juce::String voiceRangeText (const VoiceStat& stat)
{
    if (! stat.hasPitch)
        return "no pitch";
    return noteName (stat.lowestPitch) + "-" + noteName (stat.highestPitch)
           + " (" + juce::String (stat.lowestPitch) + "-"
           + juce::String (stat.highestPitch) + ")";
}

juce::String describeVoiceStat (const VoiceStat& stat)
{
    return "Voice " + juce::String (stat.voice) + ": "
           + juce::String (stat.events) + " events, "
           + juce::String (stat.rests) + " rests, "
           + juce::String (stat.chords) + " chords, "
           + juce::String (stat.spanBeats(), 2) + " beats, peak "
           + juce::String (stat.peakOverlap);
}

juce::String describeVoiceStats (const std::vector<VoiceStat>& stats)
{
    int events = 0, materialCount = 0;
    double start = 0.0, end = 0.0;
    for (size_t i = 0; i < stats.size(); ++i)
    {
        events += stats[i].events;
        materialCount += (int) stats[i].materials.size();
        if (i == 0)
        {
            start = stats[i].startBeat;
            end = stats[i].endBeat;
        }
        else
        {
            start = std::min (start, stats[i].startBeat);
            end = std::max (end, stats[i].endBeat);
        }
    }
    auto count = [] (int value, const juce::String& singular,
                     const juce::String& plural)
    {
        return juce::String (value) + " " + (value == 1 ? singular : plural);
    };
    return count ((int) stats.size(), "voice", "voices") + ", "
           + count (events, "event", "events") + ", "
           + count (materialCount, "voice-material pair", "voice-material pairs")
           + ", " + juce::String (std::max (0.0, end - start), 2) + " beats";
}

} // namespace compositionlab
