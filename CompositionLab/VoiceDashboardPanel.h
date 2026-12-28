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
    void setHostMaterials (std::function<juce::String (int)> describe,
                           std::function<juce::String (int, bool)> edit);
    void refreshHostMaterial();

    // Delete the selected voice: every event of that voice, its second-layer
    // copies and its rhythm grids are removed from the document.
    bool selectVoiceRowForTest (int row);
    int voiceCountForTest() const noexcept { return (int) stats.size(); }
    int selectedVoiceForTest() const noexcept { return selectedVoice; }
    int rowForVoiceForTest (int voice) const noexcept;
    bool deleteSelectedVoiceForTest();
    void deleteSelectedVoice();

    std::function<void (int)> onVoiceSelected;
    std::function<void (int)> onDeleteVoice;

    void resized() override;
    void paint (juce::Graphics& g) override;

private:
    void rebuild();
    void updateDeleteButton();

    const guerrero::Composition* composition = nullptr;
    std::vector<compositionlab::VoiceStat> stats;
    int selectedVoice = -1;

    juce::Label summary;
    juce::Label detail;
    juce::Viewport viewport;
    juce::TextButton allButton {"Show all voices"};
    juce::TextButton deleteButton {"Delete voice"};
    juce::Label hostMaterial;
    juce::TextButton assignHostMaterial {"Use draw material"};
    juce::TextButton clearHostMaterial {"Use default"};
    std::function<juce::String (int)> describeHostMaterial;
    std::function<juce::String (int, bool)> editHostMaterial;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VoiceDashboardPanel)
};
