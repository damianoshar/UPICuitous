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
    void refreshMeasureBoxes();
    void refreshSegments();
    int selectedSegmentIndex() const;
    void addSegmentFromSelection();
    void checkSelectedSegment();

    juce::Label title;
    juce::TextButton loadButton {"Load document..."};
    juce::TextButton scaffoldButton {"Run scaffold generator"};
    juce::TextButton exportButton {"Export MusicXML..."};
    juce::TextButton saveButton {"Save document..."};
    juce::TextButton addSegmentButton {"Add segment"};
    juce::TextButton embedSegmentButton {"Embed / expand"};
    juce::TextButton removeSegmentButton {"Remove"};
    juce::ComboBox startMeasureBox;
    juce::ComboBox endMeasureBox;
    juce::ComboBox slotBox;
    juce::ComboBox segmentsBox;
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
    std::vector<guerrero::RationalBeatTime> measureBeatStarts;
    std::unique_ptr<juce::FileChooser> fileChooser;
    std::unique_ptr<juce::FileChooser> exportChooser;
    std::unique_ptr<juce::FileChooser> saveChooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CompositionLabComponent)
};
