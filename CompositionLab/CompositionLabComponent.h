#pragma once

#include <JuceHeader.h>

#include "CompositionLabDocument.h"
#include "DocumentHistory.h"
#include "ExportPanel.h"
#include "GeneratorLabPanel.h"
#include "ModulationPanel.h"
#include "PlaybackEngine.h"
#include "ReductionPanel.h"
#include "ScoreView.h"
#include "StartScreen.h"
#include "VoiceDashboardPanel.h"
#include "Station3DPanel.h"

// P7: the laboratory is part of the UPICuitous application now, so it wears
// the application's look and feel and reads the application's token table.
// The rules live in Source/; the include path is set by the root CMake file.
#include "ControlTheme.h"
#include "UiMetrics.h"
#include "UpicButtonIcons.h"
#include "UpicCaptionTooltips.h"
#include "UpicLookAndFeel.h"

#include <utility>
#include <vector>

// The composition laboratory shell: load a document, show the multi-layer
// score, and run the second-layer workstation and the lab tabs.
class CompositionLabComponent : public juce::Component,
                                private juce::Timer
{
public:
    CompositionLabComponent();

    void loadDocument (const juce::File& file);
    void showStartScreen();
    void hideStartScreen();
    void createStarter (const compositionlab::StarterOptions& options);
    void chooseDocument();
    void importMidi();
    void togglePlayback();
    void stopPlayback();
    void updatePlayheadUi();
    void rememberRecent (const juce::File& file);
    void loadRecentList();
    void saveRecentList();
    void clearRecent();
    void removeMissingRecent();
    void refreshRecentCombo();
    void selectTab (int index);
    void selectGenerator (const juce::String& id);
    void setScoreColourMode (int mode);
    void applyStationExtra (const juce::String& name);
    void importStationPassage();
    void undoDocument();
    void redoDocument();
    void clearHistory();

    bool keyPressed (const juce::KeyPress& key) override;

    void resized() override;
    void paint (juce::Graphics& g) override;
    void timerCallback() override;

private:
    void refreshVoiceFilter();
    void refreshMeasureBoxes();
    void refreshSegments();
    int selectedSegmentIndex() const;
    void takeSample();
    void dumpSample();
    void undoPoured();
    void previewSample();
    void removeSelectedSegment();
    bool makeSample (guerrero::Segmentation& sample);
    void recordDocumentChange (const juce::String& label);
    void refreshAfterHistory (const juce::String& message);
    void syncHistoryButtons();

    juce::Label title;
    juce::TextButton newButton {"New composition"};
    juce::TextButton loadButton {"Load document..."};
    juce::TextButton importMidiButton {"Import MIDI..."};
    juce::TextButton exportButton {"Export MusicXML..."};
    juce::TextButton saveButton {"Save document..."};
    juce::TextButton playButton {"Play"};
    juce::Slider playheadSlider;
    juce::Label playheadLabel;
    juce::TextButton undoButton {"Undo"};
    juce::TextButton redoButton {"Redo"};
    juce::TextButton takeSampleButton {"Take sample"};
    juce::TextButton dumpButton {"Dump to second layer"};
    juce::TextButton undoPouredButton {"Undo poured"};
    juce::TextButton previewButton {"Preview"};
    juce::TextButton removeSegmentButton {"Remove"};
    juce::ComboBox startMeasureBox;
    juce::ComboBox endMeasureBox;
    juce::ComboBox slotBox;
    juce::ComboBox relationshipBox;
    juce::TextEditor sampleVoicesEditor;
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
    juce::ToggleButton secondLayerBtn {"2nd layer"};
    juce::ComboBox voiceFilterBox;
    juce::ComboBox colourBox;
    juce::ComboBox recentBox;
    juce::Label status;
    ScoreView scoreView;
    GeneratorLabPanel generatorPanel;
    ModulationPanel modulationPanel;
    ReductionPanel reductionPanel;
    Station3DPanel stationPanel;
    VoiceDashboardPanel voicePanel;
    ExportPanel exportPanel;
    StartScreen startScreen;
    juce::TabbedComponent tabs { juce::TabbedButtonBar::TabsAtTop };

    guerrero::Composition composition;
    // The state as of the last recorded change, so a panel can mutate the
    // document first and the shell still knows what to snapshot.
    guerrero::Composition lastCommitted;
    compositionlab::DocumentHistory history;
    bool hasComposition = false;
    std::vector<int> filterVoices;
    std::vector<guerrero::RationalBeatTime> measureBeatStarts;
    juce::StringArray recentFiles;
    guerrero::Segmentation pendingSample;
    bool hasSample = false;
    // The ids added by each dump, newest last, so "Undo poured" can remove the
    // last batch and its segmentation record together.
    std::vector<std::pair<uint32_t, std::vector<guerrero::EventId>>> pouredBatches;
    std::unique_ptr<juce::FileChooser> fileChooser;
    std::unique_ptr<juce::FileChooser> exportChooser;
    std::unique_ptr<juce::FileChooser> saveChooser;
    std::unique_ptr<PlaybackEngine> playback;

    // P7: the application's look and feel, so a caption is one line in the
    // laboratory too, and the caption-tooltip rule, so a caption that does
    // not fit is in the tooltip here as well.
    upic::UpicLookAndFeel labLaf;
    upic::CaptionTooltipRule captionTooltips;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CompositionLabComponent)
};