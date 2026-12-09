#pragma once

// Per-voice statistics for the lab's voice dashboard. Pure functions over a
// V8 composition so the numbers can be checked headlessly.

#include "guerrero/core/Types.h"

#include <JuceHeader.h>

#include <vector>

namespace compositionlab {

struct VoiceStat
{
    int voice = 0;
    int events = 0;
    int rests = 0;
    int chords = 0;
    int chordPitches = 0;

    bool hasPitch = false;
    int lowestPitch = 0;   // quarter tones
    int highestPitch = 0;
    double meanDynamics = 0.0;

    double startBeat = 0.0;
    double endBeat = 0.0;

    int peakOverlap = 0;
    std::vector<int> materials;

    double spanBeats() const;
    double density() const;  // events per beat
};

// One entry per voice that appears in composition.events, sorted by voice id.
std::vector<VoiceStat> computeVoiceStats (const guerrero::Composition& composition);

// "C4-B4 (60-71)" or "no pitch", plus a dynamics/span description.
juce::String voiceRangeText (const VoiceStat& stat);
juce::String describeVoiceStat (const VoiceStat& stat);
juce::String describeVoiceStats (const std::vector<VoiceStat>& stats);

} // namespace compositionlab
