#pragma once

// The multi-layer score view: a read-only coded score over one composition.
// Layers are switchable: pitch, dynamics, materials, measures, masses,
// sections and a derived density map. The structural view (pitch off) uses one
// lane per voice.

#include "guerrero/core/Types.h"

#include <JuceHeader.h>

#include <vector>

class ScoreView : public juce::Component
{
public:
    ScoreView() = default;

    void setComposition (const guerrero::Composition* newComposition);

    void setShowPitch (bool on)      { showPitch = on; repaint(); }
    void setShowDynamics (bool on)   { showDynamics = on; repaint(); }
    void setShowMaterials (bool on)  { showMaterials = on; repaint(); }
    void setShowMeasures (bool on)   { showMeasures = on; repaint(); }
    void setShowMasses (bool on)     { showMasses = on; repaint(); }
    void setShowSections (bool on)   { showSections = on; repaint(); }
    void setShowDensity (bool on)    { showDensity = on; repaint(); }
    void setShowPhrases (bool on)    { showPhrases = on; repaint(); }

    // -1 = all voices.
    void setVoiceFilter (int voice)  { voiceFilter = voice; repaint(); }

    void paint (juce::Graphics& g) override;
    void mouseMove (const juce::MouseEvent& e) override;
    void mouseExit (const juce::MouseEvent& e) override;

private:
    juce::Rectangle<float> plotArea() const;
    float xForTime (double beats) const;
    float yForPitch (int quarterTone) const;
    int voiceIndex (int voice) const;
    juce::Rectangle<float> eventRect (const guerrero::MusicalEvent& event) const;
    juce::Colour materialColour (int material) const;
    juce::String eventText (const guerrero::MusicalEvent& event) const;
    void computeExtents();

    const guerrero::Composition* composition = nullptr;

    bool showPitch = true;
    bool showDynamics = true;
    bool showMaterials = true;
    bool showMeasures = true;
    bool showMasses = true;
    bool showSections = true;
    bool showDensity = false;
    bool showPhrases = true;

    int voiceFilter = -1;
    int hoveredEvent = -1;

    double timeEnd = 4.0;
    int pitchLo = 0;
    int pitchHi = 127;
    std::vector<int> voices;
    std::vector<double> measureStarts;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ScoreView)
};
