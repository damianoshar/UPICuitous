#include "CompositionLabComponent.h"

#include "RecentDocuments.h"
#include "guerrero/upic/MidiImport.h"
#include "ScoreColours.h"
#include "StarterComposition.h"

// P7: the shared caption-tooltip rule, the same one the shell runs.
#include "UpicCaptionTooltips.h"

#include "guerrero/core/CompositionIO.h"
#include "guerrero/core/Segmentation.h"
#include "guerrero/upic/CompositionMusicXml.h"

#include <algorithm>
#include <set>

namespace {

// P7: the laboratory's metrics come from the shared table. The rows, the
// gaps, the paddings and the action widths are named there; the editors'
// own widths stay where they are, because they are the content's widths.
namespace srf = upic::ui_metrics::surfaces;
namespace met = upic::ui_metrics;

juce::String timeText (double seconds)
{
    const int total = (int) std::floor (juce::jmax (0.0, seconds));
    return juce::String (total / 60) + ":"
           + juce::String (total % 60).paddedLeft ('0', 2);
}

// The label shown for a history step: a step that carries no label (a host
// command that does not name itself) still reads as a change in the tooltip.
juce::String changeLabel (const std::string& label)
{
    return label.empty() ? juce::String ("change") : juce::String (label);
}

} // anonymous namespace

CompositionLabComponent::CompositionLabComponent()
{
    // P7: the application's look and feel. A caption is one line here as
    // well, and a caption that does not fit is ellipsized - the tooltip
    // carries the whole caption.
    setLookAndFeel (&labLaf);

    title.setText ("CompositionLab - multi-layer score", juce::dontSendNotification);
    title.setFont (juce::Font (juce::FontOptions (20.0f)));
    title.setColour (juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible (title);

    addAndMakeVisible (newButton);
    addAndMakeVisible (loadButton);
    exportButton.setEnabled (false);
    saveButton.setEnabled (false);
    addAndMakeVisible (exportButton);
    addAndMakeVisible (saveButton);
    addAndMakeVisible (takeSampleButton);
    addAndMakeVisible (dumpButton);
    addAndMakeVisible (undoPouredButton);
    addAndMakeVisible (previewButton);
    addAndMakeVisible (removeSegmentButton);
    addAndMakeVisible (startMeasureBox);
    addAndMakeVisible (endMeasureBox);
    addAndMakeVisible (slotBox);
    addAndMakeVisible (relationshipBox);
    addAndMakeVisible (sampleVoicesEditor);
    addAndMakeVisible (segmentsBox);

    for (auto* button : { &pitchBtn, &dynamicsBtn, &materialsBtn, &measuresBtn,
                          &massesBtn, &sectionsBtn, &densityBtn, &phrasesBtn,
                          &noteNamesBtn, &techniquesBtn, &tupletsBtn, &staffBtn,
                          &secondLayerBtn })
    {
        button->setClickingTogglesState (true);
        addAndMakeVisible (*button);
    }
    pitchBtn.setToggleState (true, juce::dontSendNotification);
    dynamicsBtn.setToggleState (true, juce::dontSendNotification);
    materialsBtn.setToggleState (true, juce::dontSendNotification);
    measuresBtn.setToggleState (true, juce::dontSendNotification);
    massesBtn.setToggleState (true, juce::dontSendNotification);
    sectionsBtn.setToggleState (true, juce::dontSendNotification);
    densityBtn.setToggleState (false, juce::dontSendNotification);
    phrasesBtn.setToggleState (true, juce::dontSendNotification);
    noteNamesBtn.setToggleState (true, juce::dontSendNotification);
    techniquesBtn.setToggleState (true, juce::dontSendNotification);
    tupletsBtn.setToggleState (false, juce::dontSendNotification);
    staffBtn.setToggleState (false, juce::dontSendNotification);
    secondLayerBtn.setToggleState (true, juce::dontSendNotification);

    // P7: the layer toggles are parameter switches - the role says so, so
    // they draw the tick box whatever their captions are. The tooltip
    // follows the state: it says what the layer does when it is on and
    // what it does when it is off.
    auto declareLayer = [] (juce::ToggleButton& button,
                            const juce::String& onText,
                            const juce::String& offText)
    {
        upic::buttonIcons::declareToggleRole (button,
            upic::ui_metrics::control_roles::parameterSwitch, onText, offText);
    };
    declareLayer (pitchBtn,      "the score draws the pitch lines",
                                "the score draws no pitch lines");
    declareLayer (dynamicsBtn,   "the score draws the dynamic marks",
                                "the score draws no dynamic marks");
    declareLayer (materialsBtn,  "the score draws the material bands",
                                "the score draws no material bands");
    declareLayer (measuresBtn,   "the score draws the measure lines",
                                "the score draws no measure lines");
    declareLayer (massesBtn,     "the score draws the mass spans",
                                "the score draws no mass spans");
    declareLayer (sectionsBtn,   "the score draws the section spans",
                                "the score draws no section spans");
    declareLayer (densityBtn,    "the score draws the density curve",
                                "the score draws no density curve");
    declareLayer (phrasesBtn,    "the score draws the phrase spans",
                                "the score draws no phrase spans");
    declareLayer (noteNamesBtn,  "the score names the notes",
                                "the score names no notes");
    declareLayer (techniquesBtn, "the score names the techniques",
                                "the score names no techniques");
    declareLayer (tupletsBtn,    "the score marks the tuplets",
                                "the score marks no tuplets");
    declareLayer (staffBtn,      "the score draws the staff",
                                "the score draws no staff");
    declareLayer (secondLayerBtn, "the score draws the second layer",
                                 "the score draws no second layer");

    // P7: the buttons wear the application's face, so the laboratory's
    // chrome is the application's chrome.
    for (auto* button : { &newButton, &loadButton, &importMidiButton,
                           &exportButton, &saveButton, &playButton,
                           &undoButton, &redoButton, &takeSampleButton,
                           &dumpButton, &undoPouredButton, &previewButton,
                           &removeSegmentButton })
        button->setColour (juce::TextButton::buttonColourId,
                            juce::Colour (upic::control_theme::look().buttonFace));

    pitchBtn.onClick = [this] { scoreView.setShowPitch (pitchBtn.getToggleState()); };
    dynamicsBtn.onClick = [this] { scoreView.setShowDynamics (dynamicsBtn.getToggleState()); };
    materialsBtn.onClick = [this] { scoreView.setShowMaterials (materialsBtn.getToggleState()); };
    measuresBtn.onClick = [this] { scoreView.setShowMeasures (measuresBtn.getToggleState()); };
    massesBtn.onClick = [this] { scoreView.setShowMasses (massesBtn.getToggleState()); };
    sectionsBtn.onClick = [this] { scoreView.setShowSections (sectionsBtn.getToggleState()); };
    densityBtn.onClick = [this] { scoreView.setShowDensity (densityBtn.getToggleState()); };
    phrasesBtn.onClick = [this] { scoreView.setShowPhrases (phrasesBtn.getToggleState()); };
    noteNamesBtn.onClick = [this] { scoreView.setShowNoteNames (noteNamesBtn.getToggleState()); };
    techniquesBtn.onClick = [this] { scoreView.setShowTechniques (techniquesBtn.getToggleState()); };
    tupletsBtn.onClick = [this] { scoreView.setShowTuplets (tupletsBtn.getToggleState()); };
    staffBtn.onClick = [this] { scoreView.setShowStaff (staffBtn.getToggleState()); };
    secondLayerBtn.onClick = [this]
    {
        scoreView.setShowSecondLayer (secondLayerBtn.getToggleState());
    };

    voiceFilterBox.addItem ("All voices", 1);
    voiceFilterBox.setSelectedId (1, juce::dontSendNotification);
    voiceFilterBox.onChange = [this]
    {
        const int id = voiceFilterBox.getSelectedId();
        int voice = -1;
        if (id >= 2 && id - 2 < (int) filterVoices.size())
            voice = filterVoices[(size_t) (id - 2)];
        scoreView.setVoiceFilter (voice);
        voicePanel.setSelectedVoice (voice);
    };
    addAndMakeVisible (voiceFilterBox);

    for (int mode = 0; mode < compositionlab::kScoreColourModeCount; ++mode)
        colourBox.addItem (
            compositionlab::scoreColourModeName (
                (compositionlab::ScoreColourMode) mode),
            mode + 1);
    colourBox.setSelectedId (1, juce::dontSendNotification);
    colourBox.setTooltip ("Colour events by material, pitch, voice, dynamics or duration");
    colourBox.onChange = [this]
    {
        const int mode = juce::jlimit (
            0, compositionlab::kScoreColourModeCount - 1,
            colourBox.getSelectedId() - 1);
        scoreView.setColourMode ((compositionlab::ScoreColourMode) mode);
    };
    addAndMakeVisible (colourBox);

    voicePanel.onVoiceSelected = [this] (int voice)
    {
        int id = 1;
        if (voice >= 0)
        {
            for (size_t i = 0; i < filterVoices.size(); ++i)
                if (filterVoices[i] == voice)
                {
                    id = 2 + (int) i;
                    break;
                }
        }
        if (id == 1)
            voicePanel.setSelectedVoice (-1);
        voiceFilterBox.setSelectedId (id, juce::sendNotificationSync);
    };

    recentBox.setTextWhenNothingSelected ("Recent documents...");
    recentBox.setTooltip ("Open a recently loaded or saved composition");
    recentBox.onChange = [this]
    {
        const int id = recentBox.getSelectedId();
        if (id < 1 || id - 1 >= recentFiles.size())
            return;
        const auto path = recentFiles[id - 1];
        recentBox.setSelectedId (0, juce::dontSendNotification);
        loadDocument (juce::File (path));
    };
    addAndMakeVisible (recentBox);

    status.setFont (juce::Font (juce::FontOptions (13.0f)));
    status.setColour (juce::Label::textColourId, juce::Colour (0xffc8ccd6));
    status.setText ("Load a composition to see its score.", juce::dontSendNotification);
    addAndMakeVisible (status);

    addAndMakeVisible (scoreView);
    tabs.addTab ("Generate", juce::Colour (0xff23252e), &generatorPanel, false);
    tabs.addTab ("Modulate", juce::Colour (0xff23252e), &modulationPanel, false);
    tabs.addTab ("Reduce", juce::Colour (0xff23252e), &reductionPanel, false);
    tabs.addTab ("3D station", juce::Colour (0xff23252e), &stationPanel, false);
    tabs.addTab ("Export", juce::Colour (0xff23252e), &exportPanel, false);
    tabs.addTab ("Voices", juce::Colour (0xff23252e), &voicePanel, false);
    addAndMakeVisible (tabs);

    addAndMakeVisible (startScreen);
    startScreen.onCreate = [this] (const compositionlab::StarterOptions& options)
    { createStarter (options); };
    startScreen.onOpen = [this] { chooseDocument(); };
    startScreen.onOpenRecent = [this] (const juce::String& path)
    { loadDocument (juce::File (path)); };
    startScreen.onCancel = [this] { hideStartScreen(); };
    startScreen.onClearRecent = [this] { clearRecent(); };
    startScreen.onRemoveMissing = [this] { removeMissingRecent(); };
    loadRecentList();
    startScreen.setRecentFiles (recentFiles);
    refreshRecentCombo();
    startScreen.setCanCancel (false);
    startScreen.setVisible (true);

    generatorPanel.onPreviewChanged = [this]
    {
        scoreView.setPreviewEvents (generatorPanel.previewEvents());
    };
    auto refreshDocument = [this] (const juce::String& label)
    {
        if (! recordDocumentChange (label))
            return;
        auto& composition = document->composition();
        voicePanel.setComposition (&composition);
        scoreView.setComposition (&composition);
        scoreView.setPreviewEvents (generatorPanel.previewEvents());
        refreshVoiceFilter();
        refreshMeasureBoxes();
        refreshSegments();
        status.setText (label + ": "
                            + juce::String ((int) composition.events.size())
                            + " events.",
                        juce::dontSendNotification);
    };
    generatorPanel.onDocumentChanged = refreshDocument;
    modulationPanel.onDocumentChanged = refreshDocument;
    reductionPanel.onPreviewChanged = [this]
    {
        scoreView.setPreviewEvents (reductionPanel.previewEvents());
    };
    stationPanel.onPreviewChanged = [this]
    {
        scoreView.setPreviewEvents (stationPanel.previewEvents());
    };
    reductionPanel.onDocumentChanged = refreshDocument;
    stationPanel.onDocumentChanged = refreshDocument;

    setWantsKeyboardFocus (true);
    undoButton.setTooltip ("Undo the last document change (Ctrl+Z)");
    redoButton.setTooltip ("Redo the last undone change (Ctrl+Shift+Z)");
    undoButton.onClick = [this] { undoDocument(); };
    redoButton.onClick = [this] { redoDocument(); };
    addAndMakeVisible (undoButton);
    addAndMakeVisible (redoButton);
    syncHistoryButtons();

    addAndMakeVisible (playButton);
    playButton.setEnabled (false);
    playheadSlider.setRange (0.0, 1.0, 0.0);
    playheadSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    playheadSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    playheadSlider.setEnabled (false);
    playheadSlider.setTooltip ("Drag to scrub the audition");
    playheadSlider.onValueChange = [this]
    {
        if (! hasComposition())
            return;
        if (! standalonePlayback)
        {
            const PlaybackStatus state = onPlaybackState != nullptr
                                             ? onPlaybackState()
                                             : PlaybackStatus {};
            const double fraction = playheadSlider.getValue();
            if (onSeekRequested != nullptr)
                onSeekRequested (fraction);
            playheadLabel.setText (
                timeText (fraction * state.lengthSeconds) + " / "
                    + timeText (state.lengthSeconds),
                juce::dontSendNotification);
            scoreView.setPlayhead (fraction);
            return;
        }
        if (playback == nullptr)
            return;
        const double length = playback->lengthSeconds();
        playback->seekSeconds (playheadSlider.getValue() * length);
        playheadLabel.setText (
            timeText (playheadSlider.getValue() * length) + " / "
                + timeText (length),
            juce::dontSendNotification);
        scoreView.setPlayhead (playheadSlider.getValue());
    };
    addAndMakeVisible (playheadSlider);
    playheadLabel.setFont (juce::Font (juce::FontOptions (11.0f)));
    playheadLabel.setColour (juce::Label::textColourId,
                             juce::Colour (0xffb8bdc8));
    playheadLabel.setText ("0:00 / 0:00", juce::dontSendNotification);
    addAndMakeVisible (playheadLabel);
    playButton.setTooltip ("Audition the composition through the audio device");
    playButton.onClick = [this] { togglePlayback(); };

    newButton.onClick = [this] { showStartScreen(); };

    loadButton.onClick = [this] { chooseDocument(); };
    importMidiButton.onClick = [this] { importMidi(); };
    addAndMakeVisible (importMidiButton);

    exportButton.onClick = [this]
    {
        if (! hasComposition())
        {
            status.setText ("Load a composition first.", juce::dontSendNotification);
            return;
        }
        exportChooser = std::make_unique<juce::FileChooser> (
            "Export the composition as MusicXML", juce::File(), "*.musicxml");
        exportChooser->launchAsync (
            juce::FileBrowserComponent::saveMode
                | juce::FileBrowserComponent::canSelectFiles
                | juce::FileBrowserComponent::warnAboutOverwriting,
            [this] (const juce::FileChooser& chooser)
            {
                const auto file = chooser.getResult();
                if (file == juce::File() || ! hasComposition())
                    return;
                const auto exported =
                    guerrero::exportCompositionMusicXml (document->composition());
                if (! exported.success)
                {
                    status.setText ("Export failed: " + juce::String (exported.error),
                                    juce::dontSendNotification);
                    return;
                }
                const auto text = juce::String::fromUTF8 (
                    exported.text.data(), (int) exported.text.size());
                if (! file.replaceWithText (text))
                {
                    status.setText ("Could not write " + file.getFullPathName(),
                                    juce::dontSendNotification);
                    return;
                }
                status.setText ("Exported " + file.getFileName()
                                    + (exported.lossy ? " (lossy)" : ""),
                                juce::dontSendNotification);
            });
    };

    saveButton.onClick = [this]
    {
        if (! hasComposition())
        {
            status.setText ("Load a composition first.", juce::dontSendNotification);
            return;
        }
        saveChooser = std::make_unique<juce::FileChooser> (
            "Save the composition document", juce::File(), "*.json");
        saveChooser->launchAsync (
            juce::FileBrowserComponent::saveMode
                | juce::FileBrowserComponent::canSelectFiles
                | juce::FileBrowserComponent::warnAboutOverwriting,
            [this] (const juce::FileChooser& chooser)
            {
                const auto file = chooser.getResult();
                if (file == juce::File() || ! hasComposition())
                    return;
                juce::String error;
                if (! document->saveToURL (juce::URL (file), error))
                {
                    status.setText ("Save failed: " + error,
                                    juce::dontSendNotification);
                    return;
                }
                status.setText ("Saved " + file.getFileName(), juce::dontSendNotification);
                rememberRecent (file);
            });
    };

    slotBox.addItem ("8 slots", 8);
    slotBox.addItem ("16 slots (working)", 16);
    slotBox.addItem ("32 slots (extension)", 32);
    slotBox.setSelectedId (16, juce::dontSendNotification);

    relationshipBox.addItem ("Proportional", 1);
    relationshipBox.addItem ("Equal mesh", 2);
    relationshipBox.setSelectedId (1, juce::dontSendNotification);

    sampleVoicesEditor.setText ("all", juce::dontSendNotification);
    sampleVoicesEditor.setTooltip (
        "Source voices in click order (for example 1, 3, 5); 'all' samples every voice.");
    sampleVoicesEditor.setMultiLine (false);
    sampleVoicesEditor.setReturnKeyStartsNewLine (false);
    sampleVoicesEditor.setInputRestrictions (48, "0123456789, ");
    sampleVoicesEditor.setFont (juce::Font (juce::FontOptions (13.0f)));

    takeSampleButton.onClick = [this] { takeSample(); };
    dumpButton.onClick = [this] { dumpSample(); };
    undoPouredButton.onClick = [this] { undoPoured(); };
    previewButton.onClick = [this] { previewSample(); };
    removeSegmentButton.onClick = [this] { removeSelectedSegment(); };
}

void CompositionLabComponent::setDocument (upic::GuerreroDocument* newDocument)
{
    stopPlayback();
    document = newDocument;
    hasSample = false;
    pouredBatches.clear();

    if (! hasComposition())
    {
        // The panels and views must not keep a pointer into a previous
        // document's composition.
        generatorPanel.setComposition (nullptr);
        modulationPanel.setComposition (nullptr);
        reductionPanel.setComposition (nullptr);
        stationPanel.setComposition (nullptr);
        exportPanel.setComposition (nullptr);
        voicePanel.setComposition (nullptr);
        scoreView.setComposition (nullptr);
        refreshVoiceFilter();
        refreshMeasureBoxes();
        refreshSegments();
        syncHistoryButtons();
        playButton.setEnabled (false);
        exportButton.setEnabled (false);
        saveButton.setEnabled (false);
        status.setText ("Create or load a composition to begin.",
                        juce::dontSendNotification);
        // Entering the lab with no document offers the starter / open flow.
        // The start screen cannot be cancelled: there is nothing behind it.
        showStartScreen();
        return;
    }

    syncDocumentViews (true);
    playButton.setEnabled (true);
    exportButton.setEnabled (true);
    saveButton.setEnabled (true);
    hideStartScreen();
    status.setText ("Document: "
                        + juce::String ((int) document->composition().events.size())
                        + " events, revision "
                        + juce::String ((juce::int64) document->revision()),
                    juce::dontSendNotification);
}

void CompositionLabComponent::refreshFromDocument()
{
    if (! hasComposition())
        return;

    if (isPlaybackActive())
        stopPlayback();
    hasSample = false;
    pouredBatches.clear();

    syncDocumentViews (true);
    playButton.setEnabled (true);
    exportButton.setEnabled (true);
    saveButton.setEnabled (true);
    if (startScreen.isVisible())
        hideStartScreen();
    else
        resized();
    scoreView.repaint();
    status.setText ("Document: "
                        + juce::String ((int) document->composition().events.size())
                        + " events, revision "
                        + juce::String ((juce::int64) document->revision()),
                    juce::dontSendNotification);
}

void CompositionLabComponent::syncDocumentViews (bool clearPreview)
{
    if (! hasComposition())
        return;

    // Every panel and view reads the shared document's composition in place.
    auto& composition = document->composition();
    generatorPanel.setComposition (&composition);
    modulationPanel.setComposition (&composition);
    reductionPanel.setComposition (&composition);
    stationPanel.setComposition (&composition);
    exportPanel.setComposition (&composition);
    voicePanel.setComposition (&composition);
    scoreView.setComposition (&composition);
    if (clearPreview)
        scoreView.setPreviewEvents (nullptr);
    refreshVoiceFilter();
    refreshMeasureBoxes();
    refreshSegments();
    syncHistoryButtons();
}

void CompositionLabComponent::importStationPassage()
{
    stationPanel.importCurrentSelection();
}

void CompositionLabComponent::showStartScreen()
{
    loadRecentList();
    startScreen.setRecentFiles (recentFiles);
    startScreen.setCanCancel (hasComposition());
    startScreen.setVisible (true);
    resized();
    startScreen.toFront (false);
}

void CompositionLabComponent::hideStartScreen()
{
    startScreen.setVisible (false);
    resized();
}

void CompositionLabComponent::createStarter (
    const compositionlab::StarterOptions& options)
{
    auto fresh = compositionlab::makeStarterComposition (options);
    if (! fresh.validate())
    {
        status.setText ("The starter composition is not valid: "
                            + juce::String (fresh.getValidationErrors().empty()
                                                ? "unknown error"
                                                : fresh.getValidationErrors().front()),
                        juce::dontSendNotification);
        return;
    }

    if (document == nullptr)
    {
        status.setText ("No document owner.", juce::dontSendNotification);
        return;
    }

    document->setComposition (std::move (fresh), "New composition");
    hasSample = false;
    pouredBatches.clear();
    stopPlayback();
    syncDocumentViews (true);
    playButton.setEnabled (true);
    exportButton.setEnabled (true);
    saveButton.setEnabled (true);
    hideStartScreen();
    if (onDocumentEdited != nullptr)
        onDocumentEdited();
    status.setText ("New composition: "
                        + juce::String (document->composition().name)
                        + " (" + juce::String (options.numerator) + "/"
                        + juce::String (options.denominator) + ", "
                        + juce::String (options.bpm, 1) + " bpm)",
                    juce::dontSendNotification);
}

void CompositionLabComponent::chooseDocument()
{
    fileChooser = std::make_unique<juce::FileChooser> (
        "Load composition", juce::File(), "*.json");
    fileChooser->launchAsync (
        juce::FileBrowserComponent::openMode
            | juce::FileBrowserComponent::canSelectFiles,
        [this] (const juce::FileChooser& chooser)
        {
            const auto file = chooser.getResult();
            if (file.existsAsFile())
                loadDocument (file);
        });
}

void CompositionLabComponent::importMidi()
{
    fileChooser = std::make_unique<juce::FileChooser> (
        "Import MIDI", juce::File(), "*.mid;*.midi");
    fileChooser->launchAsync (
        juce::FileBrowserComponent::openMode
            | juce::FileBrowserComponent::canSelectFiles,
        [this] (const juce::FileChooser& chooser)
        {
            const auto file = chooser.getResult();
            if (! file.existsAsFile())
                return;

            juce::MemoryBlock bytes;
            if (! file.loadFileAsData (bytes))
            {
                status.setText ("Could not read " + file.getFileName(),
                                juce::dontSendNotification);
                return;
            }
            const auto imported = guerrero::importMidi (
                static_cast<const std::uint8_t*> (bytes.getData()),
                bytes.getSize());
            if (! imported.success)
            {
                status.setText ("MIDI import failed: "
                                    + juce::String (imported.error),
                                juce::dontSendNotification);
                return;
            }
            if (document == nullptr)
            {
                status.setText ("No document owner.", juce::dontSendNotification);
                return;
            }

            document->setComposition (std::move (imported.composition),
                                      "Import MIDI");
            hasSample = false;
            pouredBatches.clear();
            syncDocumentViews (true);
            exportButton.setEnabled (true);
            saveButton.setEnabled (true);
            hideStartScreen();
            if (onDocumentEdited != nullptr)
                onDocumentEdited();
            status.setText ("Imported " + file.getFileName() + ": "
                                + juce::String ((int) imported.notes)
                                + " notes"
                                + (imported.losses.empty()
                                       ? juce::String()
                                       : ", " + juce::String ((int) imported.losses.size())
                                             + " losses"),
                            juce::dontSendNotification);
        });
}

void CompositionLabComponent::loadRecentList()
{
    recentFiles = compositionlab::loadRecentDocuments (
        compositionlab::recentDocumentsFile());
}

void CompositionLabComponent::saveRecentList()
{
    compositionlab::saveRecentDocuments (compositionlab::recentDocumentsFile(),
                                         recentFiles);
}

void CompositionLabComponent::refreshRecentDocuments()
{
    // Phase 5: the shell writes the same shared list (a document loaded or
    // saved through the workbench), so reload it before showing it again.
    loadRecentList();
    startScreen.setRecentFiles (recentFiles);
    refreshRecentCombo();
}

void CompositionLabComponent::refreshRecentCombo()
{
    recentBox.clear (juce::dontSendNotification);
    for (int i = 0; i < recentFiles.size(); ++i)
    {
        const juce::File file (recentFiles[i]);
        recentBox.addItem (file.getFileName() + "  ("
                               + file.getParentDirectory().getFileName() + ")",
                           i + 1);
    }
    recentBox.setSelectedId (0, juce::dontSendNotification);
    recentBox.setEnabled (! recentFiles.isEmpty());
}

void CompositionLabComponent::clearRecent()
{
    recentFiles.clear();
    saveRecentList();
    startScreen.setRecentFiles (recentFiles);
    refreshRecentCombo();
    status.setText ("Recent documents cleared.", juce::dontSendNotification);
}

void CompositionLabComponent::removeMissingRecent()
{
    const int before = recentFiles.size();
    recentFiles = compositionlab::removeMissingRecentDocuments (recentFiles);
    saveRecentList();
    startScreen.setRecentFiles (recentFiles);
    refreshRecentCombo();
    status.setText ("Removed " + juce::String (before - recentFiles.size())
                        + " missing recent document(s).",
                    juce::dontSendNotification);
}

void CompositionLabComponent::rememberRecent (const juce::File& file)
{
    recentFiles = compositionlab::rememberRecentDocument (recentFiles, file);
    saveRecentList();
    startScreen.setRecentFiles (recentFiles);
    refreshRecentCombo();
}

void CompositionLabComponent::selectGenerator (const juce::String& id)
{
    generatorPanel.selectGenerator (id);
}

void CompositionLabComponent::setScoreColourMode (int mode)
{
    colourBox.setSelectedId (
        juce::jlimit (1, compositionlab::kScoreColourModeCount, mode),
        juce::sendNotificationSync);
}

void CompositionLabComponent::applyStationExtra (const juce::String& name)
{
    if (name == "golden")
        stationPanel.applyGolden();
    else if (name == "plastic")
        stationPanel.applyPlastic();
    else if (name == "toroidal")
        stationPanel.applyToroidal();
    else if (name == "perspective")
        stationPanel.applyPerspectiveExtra();
}

void CompositionLabComponent::selectTab (int index)
{
    tabs.setCurrentTabIndex (
        juce::jlimit (0, juce::jmax (0, tabs.getNumTabs() - 1), index));
    tabs.repaint();
    scoreView.repaint();
}

void CompositionLabComponent::loadDocument (const juce::File& file)
{
    if (document == nullptr)
    {
        status.setText ("No document owner.", juce::dontSendNotification);
        return;
    }

    juce::String error;
    if (! document->loadFromURL (juce::URL (file), error, "Load document"))
    {
        status.setText ("Could not load " + file.getFileName() + ": " + error,
                        juce::dontSendNotification);
        return;
    }

    const auto& composition = document->composition();
    hasSample = false;
    pouredBatches.clear();
    syncDocumentViews (true);
    rememberRecent (file);
    stopPlayback();
    playButton.setEnabled (true);
    exportButton.setEnabled (true);
    saveButton.setEnabled (true);
    hideStartScreen();
    if (onDocumentEdited != nullptr)
        onDocumentEdited();
    status.setText ("Loaded " + file.getFileName() + ": "
                        + juce::String ((int) composition.events.size()) + " events, "
                        + juce::String ((int) composition.masses.size()) + " masses, "
                        + juce::String ((int) composition.sections.size()) + " sections"
                        + (composition.secondLayer.empty()
                               ? juce::String()
                               : ", " + juce::String ((int) composition.secondLayer.size())
                                     + " second-layer events"),
                    juce::dontSendNotification);
}

void CompositionLabComponent::refreshVoiceFilter()
{
    filterVoices.clear();
    voiceFilterBox.clear (juce::dontSendNotification);
    voiceFilterBox.addItem ("All voices", 1);

    if (! hasComposition())
    {
        voiceFilterBox.setSelectedId (1, juce::dontSendNotification);
        return;
    }

    const auto& composition = document->composition();
    std::set<int> voices;
    for (const auto& event : composition.events)
        voices.insert ((int) event.voiceId);
    for (const int voice : voices)
    {
        filterVoices.push_back (voice);
        voiceFilterBox.addItem ("Voice " + juce::String (voice),
                                2 + (int) filterVoices.size() - 1);
    }

    voiceFilterBox.setSelectedId (1, juce::dontSendNotification);
    voicePanel.setSelectedVoice (-1);
    scoreView.setVoiceFilter (-1);
}

void CompositionLabComponent::refreshMeasureBoxes()
{
    measureBeatStarts.clear();
    startMeasureBox.clear (juce::dontSendNotification);
    endMeasureBox.clear (juce::dontSendNotification);

    if (! hasComposition())
    {
        startMeasureBox.addItem ("m1", 1);
        endMeasureBox.addItem ("m1", 1);
        startMeasureBox.setSelectedId (1, juce::dontSendNotification);
        endMeasureBox.setSelectedId (1, juce::dontSendNotification);
        return;
    }

    const auto& composition = document->composition();
    double end = 0.0;
    for (const auto& event : composition.events)
        end = std::max (end, event.startTime.toDouble() + event.duration.toDouble());
    for (const auto& mass : composition.masses)
        end = std::max (end, mass.startTime.toDouble() + mass.duration.toDouble());
    for (const auto& section : composition.sections)
        end = std::max (end, section.startTime.toDouble() + section.duration.toDouble());
    if (end <= 0.0)
        end = 4.0;

    guerrero::RationalBeatTime t;
    measureBeatStarts.push_back (t);
    while (t.toDouble() < end && measureBeatStarts.size() < 2001)
    {
        const auto meter = composition.meterForMeasure (
            (std::uint32_t) (measureBeatStarts.size() - 1));
        t = (t + guerrero::RationalBeatTime (
                 4LL * (std::int64_t) meter.numerator, meter.denominator)).canonical();
        measureBeatStarts.push_back (t);
    }

    const int count = juce::jmax (1, (int) measureBeatStarts.size() - 1);
    for (int i = 1; i <= count; ++i)
    {
        startMeasureBox.addItem ("m" + juce::String (i), i);
        endMeasureBox.addItem ("m" + juce::String (i), i);
    }
    startMeasureBox.setSelectedId (1, juce::dontSendNotification);
    endMeasureBox.setSelectedId (count, juce::dontSendNotification);
}

void CompositionLabComponent::refreshSegments()
{
    segmentsBox.clear (juce::dontSendNotification);
    if (! hasComposition())
    {
        scoreView.repaint();
        return;
    }

    const auto& composition = document->composition();
    for (size_t i = 0; i < composition.segmentations.size(); ++i)
    {
        const auto& segment = composition.segmentations[i];
        const bool equalMesh =
            segment.relationship == guerrero::SegmentationRelationship::EqualMesh;
        segmentsBox.addItem (juce::String ((int) i + 1) + ". "
                                 + juce::String (segment.name) + " ("
                                 + juce::String (segment.slotCount) + " slots, "
                                 + (equalMesh ? "equal mesh" : "proportional")
                                 + ")",
                             1 + (int) i);
    }
    if (! composition.segmentations.empty())
        segmentsBox.setSelectedId ((int) composition.segmentations.size(),
                                   juce::dontSendNotification);
    scoreView.repaint();
}

int CompositionLabComponent::selectedSegmentIndex() const
{
    if (! hasComposition())
        return -1;
    const auto& composition = document->composition();
    const int id = segmentsBox.getSelectedId();
    if (id < 1 || id - 1 >= (int) composition.segmentations.size())
        return -1;
    return id - 1;
}

bool CompositionLabComponent::makeSample (guerrero::Segmentation& sample)
{
    if (! hasComposition() || measureBeatStarts.size() < 2)
    {
        status.setText ("Load a composition first.", juce::dontSendNotification);
        return false;
    }

    const auto& composition = document->composition();

    const int count = (int) measureBeatStarts.size() - 1;
    const int startId = startMeasureBox.getSelectedId();
    const int endId = endMeasureBox.getSelectedId();
    if (startId < 1 || endId < 1 || startId > count || endId > count
        || endId < startId)
    {
        status.setText ("Choose a measure range whose end is at or after its start.",
                        juce::dontSendNotification);
        return false;
    }

    sample = guerrero::Segmentation{};
    sample.id = 1;
    for (const auto& existing : composition.segmentations)
        sample.id = std::max (sample.id, existing.id + 1);
    sample.name = "segment " + std::to_string (sample.id);
    sample.sourceStart = measureBeatStarts[(size_t) (startId - 1)];
    sample.sourceDuration = measureBeatStarts[(size_t) endId] - sample.sourceStart;
    sample.destinationStart = measureBeatStarts.back();

    const int slots = juce::jlimit (1, 32, slotBox.getSelectedId());
    sample.slotCount = (std::uint32_t) slots;
    // The destination region is the mesh itself at one slot per quarter beat,
    // matching the band the score draws for a segment.
    sample.destinationDuration = guerrero::RationalBeatTime (slots, 1);
    sample.relationship = relationshipBox.getSelectedId() == 2
        ? guerrero::SegmentationRelationship::EqualMesh
        : guerrero::SegmentationRelationship::Proportional;

    sample.sourceVoices.clear();
    const auto text = sampleVoicesEditor.getText().trim();
    if (! text.equalsIgnoreCase ("all") && text.isNotEmpty())
    {
        juce::StringArray parts;
        parts.addTokens (text, ",", "");
        for (const auto& part : parts)
        {
            const auto trimmed = part.trim();
            if (trimmed.isEmpty())
                continue;
            const int voice = trimmed.getIntValue();
            if (voice <= 0)
            {
                status.setText ("Voices must be positive numbers, for example 1, 3.",
                                juce::dontSendNotification);
                return false;
            }
            sample.sourceVoices.push_back ((guerrero::VoiceId) voice);
        }
    }
    return true;
}

bool CompositionLabComponent::recordDocumentChange (const juce::String& label)
{
    if (! hasComposition())
        return false;
    if (isPlaybackActive())
        stopPlayback();
    std::string error;
    if (! document->commitEdited (label.toStdString(), error))
    {
        status.setText ("Not changed: " + juce::String (error),
                        juce::dontSendNotification);
        syncHistoryButtons();
        scoreView.repaint();
        return false;
    }
    syncHistoryButtons();
    scoreView.repaint();
    if (onDocumentEdited != nullptr)
        onDocumentEdited();
    return true;
}

void CompositionLabComponent::refreshAfterHistory (const juce::String& message)
{
    stopPlayback();
    pouredBatches.clear();
    hasSample = false;

    syncDocumentViews (true);
    scoreView.repaint();
    if (onDocumentEdited != nullptr)
        onDocumentEdited();
    status.setText (message + ": "
                        + juce::String ((int) document->composition().events.size())
                        + " events, "
                        + juce::String ((int) document->undoCount()) + " undo / "
                        + juce::String ((int) document->redoCount()) + " redo",
                    juce::dontSendNotification);
}

void CompositionLabComponent::syncHistoryButtons()
{
    const bool canUndo = hasComposition() && document->canUndo();
    const bool canRedo = hasComposition() && document->canRedo();
    undoButton.setEnabled (canUndo);
    redoButton.setEnabled (canRedo);
    undoButton.setTooltip (canUndo
                               ? "Undo "
                                     + changeLabel (document->nextUndoLabel())
                                     + " (Ctrl+Z)"
                               : juce::String ("Nothing to undo"));
    redoButton.setTooltip (canRedo
                               ? "Redo "
                                     + changeLabel (document->nextRedoLabel())
                                     + " (Ctrl+Shift+Z)"
                               : juce::String ("Nothing to redo"));
}

void CompositionLabComponent::undoDocument()
{
    if (! hasComposition())
        return;
    std::string label;
    if (! document->undo (label))
    {
        status.setText ("There is nothing to undo.", juce::dontSendNotification);
        return;
    }
    refreshAfterHistory ("Undid " + changeLabel (label));
}

void CompositionLabComponent::redoDocument()
{
    if (! hasComposition())
        return;
    std::string label;
    if (! document->redo (label))
    {
        status.setText ("There is nothing to redo.", juce::dontSendNotification);
        return;
    }
    refreshAfterHistory ("Redid " + changeLabel (label));
}

bool CompositionLabComponent::keyPressed (const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();
    const auto code = key.getKeyCode();
    // Escape closes the start screen when there is a document behind it
    // (the same rule as its Cancel button); with no document it is the only
    // surface in the workspace.
    if (code == juce::KeyPress::escapeKey)
    {
        if (startScreen.isVisible() && hasComposition())
        {
            hideStartScreen();
            return true;
        }
        return false;
    }
    const auto lower = code >= 'A' && code <= 'Z' ? code + ('a' - 'A') : code;
    if (mods.isCommandDown() && ! mods.isShiftDown() && lower == 'z')
    {
        undoDocument();
        return true;
    }
    if (mods.isCommandDown() && ! mods.isShiftDown() && lower == 'y')
    {
        redoDocument();
        return true;
    }
    if (mods.isCommandDown() && mods.isShiftDown() && lower == 'z')
    {
        redoDocument();
        return true;
    }
    return false;
}

void CompositionLabComponent::togglePlayback()
{
    if (! hasComposition())
    {
        status.setText ("Load a composition first.", juce::dontSendNotification);
        return;
    }

    // The unified app's host owns the audio device. This component never
    // constructs its own PlaybackEngine there (no second AudioDeviceManager);
    // the host adapter is asked through onPlayRequested and polled for state.
    if (! standalonePlayback)
    {
        if (onPlayRequested == nullptr)
        {
            status.setText ("Playback needs the shared host audio.",
                            juce::dontSendNotification);
            return;
        }
        onPlayRequested();
        const PlaybackStatus state = onPlaybackState != nullptr
                                         ? onPlaybackState()
                                         : PlaybackStatus {};
        if (state.playing)
        {
            playButton.setButtonText ("Stop");
            playheadSlider.setEnabled (true);
            startTimer (100);
            status.setText ("Playing " + juce::String (document->composition().name) + ".",
                            juce::dontSendNotification);
            return;
        }
        if (state.error.isNotEmpty())
        {
            const auto error = state.error;
            stopPlayback();
            status.setText ("Playback failed: " + error,
                            juce::dontSendNotification);
            return;
        }
        stopPlayback();
        status.setText ("Playback stopped.", juce::dontSendNotification);
        return;
    }

    if (playback != nullptr && playback->isPlaying())
    {
        stopPlayback();
        status.setText ("Playback stopped.", juce::dontSendNotification);
        return;
    }

    if (playback == nullptr)
    {
        playback = std::make_unique<PlaybackEngine>();
        if (! playback->open())
        {
            status.setText ("No audio device: " + playback->lastError(),
                            juce::dontSendNotification);
            playback.reset();
            return;
        }
    }

    auto& composition = document->composition();
    if (! playback->play (composition))
    {
        status.setText ("Playback failed: " + playback->lastError(),
                        juce::dontSendNotification);
        return;
    }
    playButton.setButtonText ("Stop");
    playheadSlider.setEnabled (true);
    startTimer (100);
    status.setText ("Playing " + juce::String (composition.name) + ".",
                    juce::dontSendNotification);
}

bool CompositionLabComponent::isPlaybackActive() const
{
    if (! standalonePlayback)
        return onPlaybackState != nullptr && onPlaybackState().playing;
    return playback != nullptr && playback->isPlaying();
}

void CompositionLabComponent::stopPlayback()
{
    if (! standalonePlayback)
    {
        if (onStopRequested != nullptr)
            onStopRequested();
    }
    else if (playback != nullptr)
    {
        playback->stop();
    }
    playButton.setButtonText ("Play");
    playheadSlider.setValue (0.0, juce::dontSendNotification);
    playheadSlider.setEnabled (false);
    playheadLabel.setText ("0:00 / 0:00", juce::dontSendNotification);
    scoreView.setPlayhead (-1.0);
    stopTimer();
}

void CompositionLabComponent::updatePlayheadUi()
{
    if (! standalonePlayback)
    {
        const PlaybackStatus state = onPlaybackState != nullptr
                                         ? onPlaybackState()
                                         : PlaybackStatus {};
        const double length = state.lengthSeconds;
        const double position = juce::jlimit (0.0, length, state.positionSeconds);
        if (length > 0.0)
        {
            playheadSlider.setValue (
                juce::jlimit (0.0, 1.0, position / length),
                juce::dontSendNotification);
            playheadLabel.setText (
                timeText (position) + " / " + timeText (length),
                juce::dontSendNotification);
            scoreView.setPlayhead (position / length);
        }
        return;
    }
    if (playback == nullptr)
        return;
    const double length = playback->lengthSeconds();
    const double position = playback->positionSeconds();
    if (length > 0.0)
    {
        playheadSlider.setValue (
            juce::jlimit (0.0, 1.0, position / length),
            juce::dontSendNotification);
        playheadLabel.setText (timeText (position) + " / " + timeText (length),
                               juce::dontSendNotification);
        scoreView.setPlayhead (position / length);
    }
}

void CompositionLabComponent::timerCallback()
{
    if (! standalonePlayback)
    {
        const PlaybackStatus state = onPlaybackState != nullptr
                                         ? onPlaybackState()
                                         : PlaybackStatus {};
        updatePlayheadUi();
        if (! state.playing && playButton.getButtonText() == "Stop")
        {
            playButton.setButtonText ("Play");
            playheadSlider.setEnabled (false);
            stopTimer();
            const bool reachedEnd = state.lengthSeconds > 0.0
                                    && state.positionSeconds
                                           >= state.lengthSeconds - 1.0e-3;
            status.setText (state.error.isNotEmpty()
                                ? "Playback failed: " + state.error
                                : (reachedEnd ? "Playback finished."
                                              : "Playback stopped."),
                            juce::dontSendNotification);
        }
        return;
    }
    updatePlayheadUi();
    if (playback != nullptr && ! playback->isPlaying()
        && playButton.getButtonText() == "Stop")
    {
        playButton.setButtonText ("Play");
        playheadSlider.setEnabled (false);
        stopTimer();
        status.setText ("Playback finished.", juce::dontSendNotification);
    }
}

void CompositionLabComponent::takeSample()
{
    if (! makeSample (pendingSample))
        return;

    const auto embedded =
        guerrero::embedSegmentation (document->composition(), pendingSample);
    if (! embedded.success)
    {
        hasSample = false;
        status.setText ("Take sample: " + juce::String (embedded.error),
                        juce::dontSendNotification);
        return;
    }

    hasSample = true;
    status.setText ("Sample " + juce::String ((int) pendingSample.id) + ": "
                        + juce::String ((int) embedded.events.size())
                        + " events, " + juce::String (pendingSample.slotCount)
                        + " slots, "
                        + (pendingSample.relationship
                                   == guerrero::SegmentationRelationship::EqualMesh
                               ? "equal mesh" : "proportional")
                        + (embedded.exact ? ", exact" : ", quantised"),
                    juce::dontSendNotification);
}

void CompositionLabComponent::dumpSample()
{
    if (! hasSample || ! hasComposition())
    {
        status.setText ("Take a sample first.", juce::dontSendNotification);
        return;
    }

    auto& composition = document->composition();
    const auto embedded = guerrero::embedSegmentation (composition, pendingSample);
    if (! embedded.success)
    {
        status.setText ("Dump: " + juce::String (embedded.error),
                        juce::dontSendNotification);
        return;
    }

    guerrero::EventId nextId = 1;
    for (const auto& event : composition.events)
        nextId = std::max (nextId, event.id + 1);
    for (const auto& event : composition.secondLayer)
        nextId = std::max (nextId, event.id + 1);

    std::vector<guerrero::EventId> ids;
    ids.reserve (embedded.events.size());
    for (auto mapped : embedded.events)
    {
        mapped.id = nextId++;
        composition.secondLayer.push_back (mapped);
        ids.push_back (mapped.id);
    }

    const auto pouredCount = ids.size();
    composition.segmentations.push_back (pendingSample);
    pouredBatches.emplace_back (pendingSample.id, std::move (ids));
    if (! recordDocumentChange ("Dump to second layer"))
    {
        pouredBatches.pop_back();
        return;
    }
    hasSample = false;
    refreshSegments();
    status.setText ("Poured " + juce::String ((int) pouredCount)
                        + " events into the second layer.",
                    juce::dontSendNotification);
}

void CompositionLabComponent::undoPoured()
{
    if (! hasComposition() || pouredBatches.empty())
    {
        status.setText ("There is no pour to undo.", juce::dontSendNotification);
        return;
    }

    auto batch = std::move (pouredBatches.back());
    pouredBatches.pop_back();

    auto& composition = document->composition();
    composition.secondLayer.erase (
        std::remove_if (composition.secondLayer.begin(),
                        composition.secondLayer.end(),
                        [&batch] (const guerrero::MusicalEvent& event)
                        {
                            return std::find (batch.second.begin(),
                                              batch.second.end(), event.id)
                                   != batch.second.end();
                        }),
        composition.secondLayer.end());
    composition.segmentations.erase (
        std::remove_if (composition.segmentations.begin(),
                        composition.segmentations.end(),
                        [&batch] (const guerrero::Segmentation& segment)
                        { return segment.id == batch.first; }),
        composition.segmentations.end());

    if (! recordDocumentChange ("Undo poured"))
    {
        pouredBatches.push_back (std::move (batch));
        return;
    }
    refreshSegments();
    status.setText ("Undid the last pour.", juce::dontSendNotification);
}

void CompositionLabComponent::previewSample()
{
    if (! hasComposition())
        return;

    const auto& composition = document->composition();
    guerrero::Segmentation sample;
    if (hasSample)
        sample = pendingSample;
    else
    {
        const int index = selectedSegmentIndex();
        if (index < 0)
        {
            status.setText ("Take a sample or select a segment first.",
                            juce::dontSendNotification);
            return;
        }
        sample = composition.segmentations[(size_t) index];
    }

    const auto embedded = guerrero::embedSegmentation (composition, sample);
    if (! embedded.success)
    {
        status.setText ("Preview: " + juce::String (embedded.error),
                        juce::dontSendNotification);
        return;
    }
    const auto expanded = guerrero::expandSegmentation (sample, embedded.events);
    if (! expanded.success)
    {
        status.setText ("Preview: " + juce::String (expanded.error),
                        juce::dontSendNotification);
        return;
    }

    int exact = 0;
    for (const auto& mapped : expanded.events)
    {
        const auto it = std::find_if (
            composition.events.begin(), composition.events.end(),
            [&mapped] (const guerrero::MusicalEvent& original)
            { return original.id == mapped.id; });
        if (it != composition.events.end() && it->startTime == mapped.startTime
            && it->duration == mapped.duration)
            ++exact;
    }

    status.setText ("Preview: " + juce::String ((int) embedded.events.size())
                        + " events, " + juce::String (sample.slotCount)
                        + " slots, "
                        + (sample.relationship
                                   == guerrero::SegmentationRelationship::EqualMesh
                               ? "equal mesh" : "proportional")
                        + ", round-trip exact " + juce::String (exact) + "/"
                        + juce::String ((int) expanded.events.size()),
                    juce::dontSendNotification);
}

void CompositionLabComponent::removeSelectedSegment()
{
    const int index = selectedSegmentIndex();
    if (index < 0)
    {
        status.setText ("Select a segment first.", juce::dontSendNotification);
        return;
    }

    auto& composition = document->composition();
    const auto id = composition.segmentations[(size_t) index].id;
    const auto savedBatches = pouredBatches;
    for (auto it = pouredBatches.begin(); it != pouredBatches.end(); ++it)
    {
        if (it->first != id)
            continue;
        const auto ids = it->second;
        composition.secondLayer.erase (
            std::remove_if (composition.secondLayer.begin(),
                            composition.secondLayer.end(),
                            [&ids] (const guerrero::MusicalEvent& event)
                            { return std::find (ids.begin(), ids.end(), event.id)
                                     != ids.end(); }),
            composition.secondLayer.end());
        pouredBatches.erase (it);
        break;
    }

    composition.segmentations.erase (composition.segmentations.begin() + index);
    if (! recordDocumentChange ("Remove segment"))
    {
        pouredBatches = savedBatches;
        return;
    }
    refreshSegments();
    status.setText ("Removed segment " + juce::String (index + 1),
                    juce::dontSendNotification);
}

void CompositionLabComponent::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff16161a));
}

void CompositionLabComponent::resized()
{
    auto area = getLocalBounds().reduced (srf::labShellMargin);
    title.setBounds (area.removeFromTop (srf::labTitleRow));
    area.removeFromTop (met::inlineGap);

    auto top = area.removeFromTop (srf::labCommandRow);
    newButton.setBounds (top.removeFromLeft (130).reduced (0, 1));
    top.removeFromLeft (met::rowGap);
    loadButton.setBounds (top.removeFromLeft (130).reduced (0, 1));
    top.removeFromLeft (met::rowGap);
    importMidiButton.setBounds (top.removeFromLeft (120).reduced (0, 1));
    top.removeFromLeft (met::rowGap);
    exportButton.setBounds (top.removeFromLeft (130).reduced (0, 1));
    top.removeFromLeft (met::rowGap);
    saveButton.setBounds (top.removeFromLeft (120).reduced (0, 1));
    top.removeFromLeft (met::rowGap);
    playButton.setBounds (top.removeFromLeft (64).reduced (0, 1));
    top.removeFromLeft (met::rowGap);
    undoButton.setBounds (top.removeFromLeft (64).reduced (0, 1));
    top.removeFromLeft (met::inlineGap);
    redoButton.setBounds (top.removeFromLeft (64).reduced (0, 1));
    top.removeFromLeft (met::rowGap);
    recentBox.setBounds (top.removeFromLeft (170).reduced (0, 1));
    top.removeFromLeft (met::rowGap);
    voiceFilterBox.setBounds (top.removeFromLeft (110).reduced (0, 1));
    top.removeFromLeft (met::sectionGap);
    status.setBounds (top);

    if (startScreen.isVisible())
    {
        startScreen.setBounds (area);
        return;
    }

    area.removeFromTop (met::inlineGap);
    auto playRow = area.removeFromTop (srf::labPlayheadRow);
    playheadSlider.setBounds (playRow.removeFromLeft (360));
    playRow.removeFromLeft (met::sectionGap);
    playheadLabel.setBounds (playRow.removeFromLeft (130));
    startScreen.setBounds ({});

    area.removeFromTop (met::rowGap);
    auto layers = area.removeFromTop (srf::labLayerRow);
    pitchBtn.setBounds (layers.removeFromLeft (60));
    dynamicsBtn.setBounds (layers.removeFromLeft (82));
    materialsBtn.setBounds (layers.removeFromLeft (82));
    measuresBtn.setBounds (layers.removeFromLeft (82));
    massesBtn.setBounds (layers.removeFromLeft (72));
    sectionsBtn.setBounds (layers.removeFromLeft (76));
    layers.removeFromLeft (met::wideGap);
    colourBox.setBounds (layers.removeFromLeft (150).reduced (0, 1));

    area.removeFromTop (met::hairlineGap);
    auto layers2 = area.removeFromTop (srf::labLayerRow);
    densityBtn.setBounds (layers2.removeFromLeft (72));
    phrasesBtn.setBounds (layers2.removeFromLeft (72));
    noteNamesBtn.setBounds (layers2.removeFromLeft (90));
    techniquesBtn.setBounds (layers2.removeFromLeft (90));
    tupletsBtn.setBounds (layers2.removeFromLeft (72));
    staffBtn.setBounds (layers2.removeFromLeft (60));
    secondLayerBtn.setBounds (layers2.removeFromLeft (80));

    area.removeFromTop (met::hairlineGap);
    auto source = area.removeFromTop (srf::labSourceRow);
    startMeasureBox.setBounds (source.removeFromLeft (64).reduced (0, 1));
    source.removeFromLeft (met::inlineGap);
    endMeasureBox.setBounds (source.removeFromLeft (64).reduced (0, 1));
    source.removeFromLeft (met::rowGap);
    slotBox.setBounds (source.removeFromLeft (130).reduced (0, 1));
    source.removeFromLeft (met::inlineGap);
    relationshipBox.setBounds (source.removeFromLeft (130).reduced (0, 1));
    source.removeFromLeft (met::rowGap);
    sampleVoicesEditor.setBounds (source.removeFromLeft (200).reduced (0, 1));

    area.removeFromTop (met::hairlineGap);
    auto actions = area.removeFromTop (srf::labActionRow);
    // The action row's buttons live in the named band: never below its
    // floor, never above its cap.
    const auto actionWidth = [] (int wanted)
    {
        return juce::jlimit (srf::labActionWidthMin, srf::labActionWidthMax, wanted);
    };
    takeSampleButton.setBounds (actions.removeFromLeft (
                                    actionWidth (srf::labTakeSampleWidth)).reduced (0, 1));
    actions.removeFromLeft (met::inlineGap);
    dumpButton.setBounds (actions.removeFromLeft (
                               actionWidth (srf::labDumpWidth)).reduced (0, 1));
    actions.removeFromLeft (met::inlineGap);
    undoPouredButton.setBounds (actions.removeFromLeft (
                                    actionWidth (srf::labUndoPouredWidth)).reduced (0, 1));
    actions.removeFromLeft (met::inlineGap);
    previewButton.setBounds (actions.removeFromLeft (
                                  actionWidth (srf::labPreviewWidth)).reduced (0, 1));
    actions.removeFromLeft (met::inlineGap);
    removeSegmentButton.setBounds (actions.removeFromLeft (
                                       actionWidth (srf::labRemoveSegmentWidth)).reduced (0, 1));
    actions.removeFromLeft (met::rowGap);
    segmentsBox.setBounds (actions.removeFromLeft (200));

    area.removeFromTop (met::sectionGap);
    auto body = area;
    startScreen.setBounds (body);
    auto rightPanel = body.removeFromRight (srf::labSidePanelWidth);
    body.removeFromRight (met::sectionGap);
    tabs.setBounds (rightPanel);
    scoreView.setBounds (body);

    // P7: the caption-tooltip rule, the same one the shell runs. A caption
    // that does not fit its control is ellipsized, and the tooltip carries
    // the whole caption.
    captionTooltips.apply (*this, &labLaf);
}
