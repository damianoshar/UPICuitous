#pragma once

// The voice dashboard: one row per voice with its event/rest/chord counts,
// pitch range, mean dynamics, materials, span, overlap peak and density.
// Clicking a row filters the score to that voice.

#include "VoiceStats.h"

#include <JuceHeader.h>

#include <functional>
#include <vector>

class VoiceDashboardPanel : public juce::Component
{
public:
    VoiceDashboardPanel();

    void setComposition (const guerrero::Composition* composition);
    void setSelectedVoice (int voice);

    std::function<void (int)> onVoiceSelected;

    void resized() override;
    void paint (juce::Graphics& g) override;

private:
    void rebuild();

    const guerrero::Composition* composition = nullptr;
    std::vector<compositionlab::VoiceStat> stats;
    int selectedVoice = -1;

    juce::Label summary;
    juce::Label detail;
    juce::Viewport viewport;
    juce::TextButton allButton {"Show all voices"};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VoiceDashboardPanel)
};
