#pragma once

#include <JuceHeader.h>

#include "CompositionLabDocument.h"
#include "ScoreView.h"

// The composition laboratory shell: load a document, show the multi-layer
// score, and run the scaffold generator.
class CompositionLabComponent : public juce::Component
{
public:
    CompositionLabComponent();

    void loadDocument (const juce::File& file);

    void resized() override;
    void paint (juce::Graphics& g) override;

private:
    void runScaffold();
    void refreshVoiceFilter();

    juce::Label title;
    juce::TextButton loadButton {"Load document..."};
    juce::TextButton scaffoldButton {"Run scaffold generator"};
    juce::TextButton exportButton {"Export MusicXML..."};
    juce::ToggleButton pitchBtn {"Pitch"};
    juce::ToggleButton dynamicsBtn {"Dynamics"};
    juce::ToggleButton materialsBtn {"Materials"};
    juce::ToggleButton measuresBtn {"Measures"};
    juce::ToggleButton massesBtn {"Masses"};
    juce::ToggleButton sectionsBtn {"Sections"};
    juce::ToggleButton densityBtn {"Density"};
    juce::ToggleButton phrasesBtn {"Phrases"};
    juce::ToggleButton noteNamesBtn {"Note names"};
    juce::ToggleButton techniquesBtn {"Techniques"};
    juce::ToggleButton tupletsBtn {"Tuplets"};
    juce::ToggleButton staffBtn {"Staff"};
    juce::ComboBox voiceFilterBox;
    juce::Label status;
    ScoreView scoreView;

    guerrero::Composition composition;
    bool hasComposition = false;
    std::vector<int> filterVoices;
    std::unique_ptr<juce::FileChooser> fileChooser;
    std::unique_ptr<juce::FileChooser> exportChooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CompositionLabComponent)
};
