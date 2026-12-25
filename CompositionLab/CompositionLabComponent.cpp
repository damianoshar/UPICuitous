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

// A poured second-layer event is a visual copy of a main event; for documents
// written before a segment recorded its poured-event ids, fall back to
// matching the segment's embedded events by their shape in the second layer.
bool samePouredShape (const guerrero::MusicalEvent& a,
                      const guerrero::MusicalEvent& b)
{
    return a.startTime == b.startTime
        && a.duration == b.duration
        && a.voiceId == b.voiceId
        && a.materialId == b.materialId
        && a.pitch == b.pitch
        && a.chord == b.chord
        && a.dynamics == b.dynamics
        && a.articulation == b.articulation
        && a.flags == b.flags;
}

bool ownsPouredId (const guerrero::Segmentation& segment,
                   guerrero::EventId id)
{
    return std::find (segment.pouredEventIds.begin(),
                      segment.pouredEventIds.end(), id)
           != segment.pouredEventIds.end();
}

void erasePouredEventsForSegment (guerrero::Composition& composition,
                                  const guerrero::Segmentation& segment)
{
    if (! segment.pouredEventIds.empty())
    {
        composition.secondLayer.erase (
            std::remove_if (composition.secondLayer.begin(),
                            composition.secondLayer.end(),
                            [&segment] (const guerrero::MusicalEvent& event)
                            { return ownsPouredId (segment, event.id); }),
            composition.secondLayer.end());
        return;
    }

    // Legacy segment without an ownership list (a document written before
    // the ids were persisted, or a segment edited by the workbench): recompute
    // the mapped events and remove the matching second-layer copies.
    const auto embedded = guerrero::embedSegmentation (composition, segment);
    if (! embedded.success)
        return;
    for (const auto& expected : embedded.events)
    {
        auto it = std::find_if (composition.secondLayer.begin(),
                                composition.secondLayer.end(),
                                [&expected] (const guerrero::MusicalEvent& e)
                                {
                                    return samePouredShape (expected, e);
                                });
        if (it == composition.secondLayer.end())
        {
            // The main events may have been transposed after the pour:
            // match the timing/voice/material shape.
            it = std::find_if (composition.secondLayer.begin(),
                               composition.secondLayer.end(),
                               [&expected] (const guerrero::MusicalEvent& e)
                               {
                                   return e.startTime == expected.startTime
                                       && e.duration == expected.duration
                                       && e.voiceId == expected.voiceId
                                       && e.materialId == expected.materialId
                                       && e.dynamics == expected.dynamics;
                               });
        }
        if (it != composition.secondLayer.end())
            composition.secondLayer.erase (it);
    }
}

int countPouredEventsForSegment (const guerrero::Composition& composition,
                                 const guerrero::Segmentation& segment)
{
    if (! segment.pouredEventIds.empty())
        return (int) std::count_if (
            composition.secondLayer.begin(), composition.secondLayer.end(),
            [&segment] (const guerrero::MusicalEvent& event)
            { return ownsPouredId (segment, event.id); });

    const auto embedded = guerrero::embedSegmentation (composition, segment);
    if (! embedded.success)
        return 0;

    int count = 0;
    for (const auto& expected : embedded.events)
    {
        auto it = std::find_if (composition.secondLayer.begin(),
                                composition.secondLayer.end(),
                                [&expected] (const guerrero::MusicalEvent& e)
                                { return samePouredShape (expected, e); });
        if (it == composition.secondLayer.end())
            it = std::find_if (composition.secondLayer.begin(),
                               composition.secondLayer.end(),
                               [&expected] (const guerrero::MusicalEvent& e)
                               {
                                   return e.startTime == expected.startTime
                                       && e.duration == expected.duration
                                       && e.voiceId == expected.voiceId
                                       && e.materialId == expected.materialId
                                       && e.dynamics == expected.dynamics;
                               });
        if (it != composition.secondLayer.end())
            ++count;
    }
    return count;
}

void forgetPouredEvent (guerrero::Composition& composition,
                        guerrero::EventId id)
{
    for (auto& segment : composition.segmentations)
        segment.pouredEventIds.erase (
            std::remove (segment.pouredEventIds.begin(),
                         segment.pouredEventIds.end(), id),
            segment.pouredEventIds.end());
}

} // anonymous namespace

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

// A row of controls that flows left to right and wraps onto another line
// when the next control would not fit. A narrow window therefore wraps its
// buttons onto more lines instead of squeezing them to zero width, and the
// laboratory's outer viewport scrolls to the wrapped rows.
struct FlowRow
{
    juce::Rectangle<int> bounds;   // x and width are used; y is the first line
    int rowHeight = 0;
    int gap = 0;
    int lineGap = 0;
    int lineTop = 0;
    int cursorX = 0;
    bool lineHasItems = false;

    FlowRow (juce::Rectangle<int> area, int height, int itemGap, int wrappedGap)
        : bounds (area), rowHeight (height), gap (itemGap), lineGap (wrappedGap),
          lineTop (area.getY()), cursorX (area.getX())
    {
    }

    juce::Rectangle<int> take (int width, bool trim = true)
    {
        const int w = juce::jlimit (0, bounds.getWidth(), width);
        if (lineHasItems && cursorX + w > bounds.getRight())
        {
            lineTop += rowHeight + lineGap;
            cursorX = bounds.getX();
            lineHasItems = false;
        }
        auto result = juce::Rectangle<int> (cursorX, lineTop, w, rowHeight);
        cursorX += w + gap;
        lineHasItems = true;
        return trim ? result.reduced (0, 1) : result;
    }

    // Adds an extra space after the last control, but only while a line is
    // open: a wrapped line starts at the left edge again.
    void gapBefore (int pixels)
    {
        if (lineHasItems)
            cursorX += pixels;
    }

    // Takes the rest of the current line when at least `minimumWidth` remains,
    // otherwise wraps and takes a whole line.
    juce::Rectangle<int> takeRest (int minimumWidth, bool trim = false)
    {
        int available = bounds.getRight() - cursorX;
        if (lineHasItems && available < minimumWidth)
        {
            lineTop += rowHeight + lineGap;
            cursorX = bounds.getX();
            lineHasItems = false;
            available = bounds.getWidth();
        }
        auto result = juce::Rectangle<int> (cursorX, lineTop,
                                            juce::jmax (0, available), rowHeight);
        cursorX = bounds.getRight();
        lineHasItems = true;
        return trim ? result.reduced (0, 1) : result;
    }

    int finish() const
    {
        return lineTop + rowHeight - bounds.getY();
    }
};

} // anonymous namespace

CompositionLabComponent::CompositionLabComponent()
{
    // P7: the application's look and feel. A caption is one line here as
    // well, and a caption that does not fit is ellipsized - the tooltip
    // carries the whole caption.
    setLookAndFeel (&labLaf);

    // The whole laboratory scrolls vertically when the window is short, so a
    // control is never lost below the edge; the body keeps its minimum height
    // (labMinBodyHeight) and the content is taller than the window instead.
    labViewport.setViewedComponent (&labContent, false);
    labViewport.setScrollBarsShown (true, false);
    addAndMakeVisible (labViewport);
    auto addLab = [this] (juce::Component& component) { labContent.addAndMakeVisible (component); };

    title.setText ("CompositionLab - multi-layer score", juce::dontSendNotification);
    title.setFont (juce::Font (juce::FontOptions (20.0f)));
    title.setColour (juce::Label::textColourId, juce::Colours::white);
    addLab (title);

    addLab (newButton);
    addLab (loadButton);
    exportButton.setEnabled (false);
    saveButton.setEnabled (false);
    addLab (exportButton);
    addLab (saveButton);
    addLab (takeSampleButton);
    addLab (dumpButton);
    addLab (undoPouredButton);
    addLab (previewButton);
    addLab (removeSegmentButton);
    addLab (deleteEventButton);
    addLab (zoomTimeOutButton);
    addLab (zoomTimeInButton);
    addLab (zoomPitchOutButton);
    addLab (zoomPitchInButton);
    addLab (resetViewButton);
    addLab (startMeasureBox);
    addLab (endMeasureBox);
    addLab (slotBox);
    addLab (relationshipBox);
    addLab (sampleVoicesEditor);
    addLab (eventsTitle);
    addLab (eventsList);
    addLab (removeFirstLayerButton);
    addLab (clearFirstLayerButton);
    addLab (segmentsTitle);
    addLab (segmentsList);

    for (auto* button : { &pitchBtn, &dynamicsBtn, &materialsBtn, &measuresBtn,
                          &massesBtn, &sectionsBtn, &densityBtn, &phrasesBtn,
                          &noteNamesBtn, &techniquesBtn, &tupletsBtn, &staffBtn,
                          &secondLayerBtn })
    {
        button->setClickingTogglesState (true);
        addLab (*button);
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
                           &removeSegmentButton, &deleteEventButton,
                           &removeFirstLayerButton, &clearFirstLayerButton,
                           &tabsViewButton })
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
        if (secondLayerBtn.getToggleState())
            syncSegmentSelectionFromScore();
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
    addLab (voiceFilterBox);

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
    addLab (colourBox);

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
    voicePanel.onDeleteVoice = [this] (int voice) { deleteVoice (voice); };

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
    addLab (recentBox);

    status.setFont (juce::Font (juce::FontOptions (13.0f)));
    status.setColour (juce::Label::textColourId, juce::Colour (0xffc8ccd6));
    status.setText ("Load a composition to see its score.", juce::dontSendNotification);
    addLab (status);

    addLab (scoreView);
    // Every tab page sits in its own vertical viewport with a minimum content
    // size, so a short window scrolls the panel instead of cutting its lower
    // controls away. The tab bar itself stays fixed above the viewport.
    auto addScrollableTab = [this] (const juce::String& name, juce::Component& panel)
    {
        auto viewport = std::make_unique<juce::Viewport>();
        viewport->setViewedComponent (&panel, false);
        viewport->setScrollBarsShown (true, true);
        auto* page = viewport.get();
        tabViewports.push_back (std::move (viewport));
        tabs.addTab (name, juce::Colour (0xff23252e), page, false);
    };
    addScrollableTab ("Generate", generatorPanel);
    addScrollableTab ("Modulate", modulationPanel);
    addScrollableTab ("Reduce", reductionPanel);
    addScrollableTab ("3D station", stationPanel);
    addScrollableTab ("Export", exportPanel);
    addScrollableTab ("Voices", voicePanel);
    addLab (tabs);

    addLab (startScreen);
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
    modulationPanel.onPreviewChanged = [this]
    {
        scoreView.setPreviewEvents (modulationPanel.previewEvents());
    };
    auto refreshDocument = [this] (const juce::String& label)
    {
        if (! recordDocumentChange (label))
            return;
        refreshAfterEdit();
        status.setText (label + ": "
                            + juce::String ((int) document->composition().events.size())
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
    modulationPanel.onUndoRequested = [this] { undoDocument(); };
    reductionPanel.onUndoRequested = [this] { undoDocument(); };
    stationPanel.onUndoRequested = [this] { undoDocument(); };

    setWantsKeyboardFocus (true);
    undoButton.setTooltip ("Undo the last document change (Ctrl+Z)");
    redoButton.setTooltip ("Redo the last undone change (Ctrl+Shift+Z)");
    undoButton.onClick = [this] { undoDocument(); };
    redoButton.onClick = [this] { redoDocument(); };
    addLab (undoButton);
    addLab (redoButton);
    syncHistoryButtons();

    addLab (playButton);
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
    addLab (playheadSlider);
    playheadLabel.setFont (juce::Font (juce::FontOptions (11.0f)));
    playheadLabel.setColour (juce::Label::textColourId,
                             juce::Colour (0xffb8bdc8));
    playheadLabel.setText ("0:00 / 0:00", juce::dontSendNotification);
    addLab (playheadLabel);
    playButton.setTooltip ("Audition the composition through the audio device");
    playButton.onClick = [this] { togglePlayback(); };

    // Lab layout: one button toggles the body between the tabs screen and the
    // score grid; its caption says what pressing it shows next.
    tabsViewButton.setTooltip ("Show the tabs panel instead of the score grid");
    tabsViewButton.onClick = [this] { setTabsView (! tabsTakeOver); };
    addLab (tabsViewButton);

    newButton.onClick = [this] { showStartScreen(); };

    loadButton.onClick = [this] { chooseDocument(); };
    importMidiButton.onClick = [this] { importMidi(); };
    addLab (importMidiButton);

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

    eventsTitle.setText ("Events (first layer)", juce::dontSendNotification);
    eventsTitle.setFont (juce::Font (juce::FontOptions (12.0f)));
    eventsTitle.setColour (juce::Label::textColourId, juce::Colour (0xffb8bdc8));
    firstLayerListModel.owner = this;
    eventsList.setModel (&firstLayerListModel);
    eventsList.setMultipleSelectionEnabled (true);
    eventsList.setRowHeight (20);
    eventsList.setOutlineThickness (1);
    eventsList.setColour (juce::ListBox::backgroundColourId,
                          juce::Colour (0xff14161c));
    eventsList.setColour (juce::ListBox::outlineColourId,
                          juce::Colour (0xff2a2c36));
    eventsList.setColour (juce::ListBox::textColourId,
                          juce::Colour (0xffd8dbe4));
    removeFirstLayerButton.setTooltip (
        "Delete the selected first-layer event(s) (undoable)");
    removeFirstLayerButton.setEnabled (false);
    removeFirstLayerButton.onClick = [this] { removeSelectedFirstLayerEvents(); };
    clearFirstLayerButton.setTooltip (
        "Delete every first-layer event (second-layer pours are kept)");
    clearFirstLayerButton.setEnabled (false);
    clearFirstLayerButton.onClick = [this] { clearFirstLayerEvents(); };

    segmentsTitle.setText ("Segments (second-layer pours)", juce::dontSendNotification);
    segmentsTitle.setFont (juce::Font (juce::FontOptions (12.0f)));
    segmentsTitle.setColour (juce::Label::textColourId, juce::Colour (0xffb8bdc8));
    segmentsList.setModel (this);
    segmentsList.setRowHeight (20);
    segmentsList.setOutlineThickness (1);
    segmentsList.setColour (juce::ListBox::backgroundColourId,
                            juce::Colour (0xff14161c));
    segmentsList.setColour (juce::ListBox::outlineColourId,
                            juce::Colour (0xff2a2c36));
    segmentsList.setColour (juce::ListBox::textColourId,
                            juce::Colour (0xffd8dbe4));

    takeSampleButton.onClick = [this] { takeSample(); };
    dumpButton.onClick = [this] { dumpSample(); };
    undoPouredButton.onClick = [this] { undoPoured(); };
    previewButton.onClick = [this] { previewSample(); };
    removeSegmentButton.onClick = [this] { removeSelectedSegment(); };

    deleteEventButton.setEnabled (false);
    deleteEventButton.setTooltip (
        "Delete the selected event(s) from the document (Del)");
    deleteEventButton.onClick = [this] { deleteSelectedEvents(); };
    scoreView.onSelectionChanged = [this]
    {
        deleteEventButton.setEnabled (scoreView.hasSelection());
        syncSegmentSelectionFromScore();
    };
    scoreView.onDeleteEvent = [this] (bool secondLayer, guerrero::EventId id)
    {
        deleteSelectedEvent (secondLayer, id);
    };
    scoreView.onDeleteSelection = [this] { deleteSelectedEvents(); };

    zoomTimeOutButton.setTooltip ("Zoom out in time");
    zoomTimeInButton.setTooltip ("Zoom in in time");
    zoomPitchOutButton.setTooltip ("Zoom out in pitch");
    zoomPitchInButton.setTooltip ("Zoom in in pitch");
    resetViewButton.setTooltip ("Reset the score view (Home)");
    zoomTimeOutButton.onClick = [this] { scoreView.zoomTime (1.25); };
    zoomTimeInButton.onClick = [this] { scoreView.zoomTime (0.8); };
    zoomPitchOutButton.onClick = [this] { scoreView.zoomPitch (1.25); };
    zoomPitchInButton.onClick = [this] { scoreView.zoomPitch (0.8); };
    resetViewButton.onClick = [this] { scoreView.resetView(); };
}

void CompositionLabComponent::setDocument (upic::GuerreroDocument* newDocument)
{
    stopPlayback();
    document = newDocument;
    hasSample = false;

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
        refreshEvents();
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
    scoreView.setComposition (&composition);
    generatorPanel.setComposition (&composition);
    modulationPanel.setComposition (&composition);
    reductionPanel.setComposition (&composition);
    stationPanel.setComposition (&composition);
    exportPanel.setComposition (&composition);
    voicePanel.setComposition (&composition);
    if (clearPreview)
        scoreView.setPreviewEvents (nullptr);
    refreshVoiceFilter();
    refreshMeasureBoxes();
    refreshSegments();
    refreshEvents();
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
    // A preview belongs to the tab that made it; leaving that tab hides it
    // so an unrelated tab never shows a stale outline over the document.
    scoreView.setPreviewEvents (nullptr);
    layoutTabPages();
    tabs.repaint();
    scoreView.repaint();
}

void CompositionLabComponent::setTabsView (bool showTabsFullScreen)
{
    if (tabsTakeOver == showTabsFullScreen)
        return;
    tabsTakeOver = showTabsFullScreen;
    resized();
}

bool CompositionLabComponent::isScoreGridVisible() const
{
    return ! startScreen.isVisible() && scoreView.isVisible()
           && ! scoreView.getBounds().isEmpty();
}

bool CompositionLabComponent::isTabsPanelVisible() const
{
    return ! startScreen.isVisible() && tabs.isVisible()
           && ! tabs.getBounds().isEmpty();
}

juce::Rectangle<int> CompositionLabComponent::scoreGridBounds() const
{
    return isScoreGridVisible() ? scoreView.getBounds()
                                : juce::Rectangle<int>();
}

juce::Rectangle<int> CompositionLabComponent::tabsPanelBounds() const
{
    return isTabsPanelVisible() ? tabs.getBounds() : juce::Rectangle<int>();
}

juce::Viewport* CompositionLabComponent::currentTabViewport()
{
    const int index = tabs.getCurrentTabIndex();
    if (index < 0 || index >= (int) tabViewports.size())
        return nullptr;
    return tabViewports[(size_t) index].get();
}

void CompositionLabComponent::layoutTabPages()
{
    // Each tab page is laid out at no less than its own minimum size and at
    // least as large as the visible viewport; when the tab panel is smaller
    // than that, the page's viewport scrolls (horizontally too) instead of
    // hiding the lower controls below the edge. Generator and Voices keep
    // their own inner viewports, so their page minimums only hold the header,
    // the inner viewport and the button rows.
    struct PageSize
    {
        juce::Component* panel;
        int minWidth;
        int minHeight;
    };
    const PageSize pages[] = {
        { &generatorPanel,  srf::labTabMinContentWidth, 420 },
        { &modulationPanel, srf::labTabMinContentWidth, 780 },
        { &reductionPanel,  srf::labTabMinContentWidth, 700 },
        { &stationPanel,    srf::labTabMinContentWidth, 1400 },
        { &exportPanel,     srf::labTabMinContentWidth, 680 },
        { &voicePanel,      srf::labTabMinContentWidth, 340 },
    };
    const int count = juce::jmin ((int) tabViewports.size(),
                                  (int) juce::numElementsInArray (pages));
    for (int i = 0; i < count; ++i)
    {
        auto* viewport = tabViewports[(size_t) i].get();
        auto* panel = pages[i].panel;
        if (viewport == nullptr || panel == nullptr)
            continue;
        // A few passes: the first sizes the page against the viewport, the
        // next ones account for the width and height the scrollbars take.
        for (int pass = 0; pass < 3; ++pass)
        {
            const int w = juce::jmax (pages[i].minWidth,
                                      viewport->getMaximumVisibleWidth());
            const int h = juce::jmax (pages[i].minHeight,
                                      viewport->getMaximumVisibleHeight());
            if (panel->getWidth() == w && panel->getHeight() == h)
                break;
            panel->setSize (w, h);
        }
    }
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

int CompositionLabComponent::FirstLayerListModel::getNumRows()
{
    return owner != nullptr ? owner->firstLayerEventListRowCountForTest() : 0;
}

void CompositionLabComponent::FirstLayerListModel::paintListBoxItem (
    int row, juce::Graphics& g, int width, int height, bool rowIsSelected)
{
    if (owner == nullptr || ! owner->hasComposition())
        return;
    const auto& events = owner->document->composition().events;
    if (row < 0 || row >= (int) events.size())
        return;
    const auto& event = events[(size_t) row];

    if (rowIsSelected)
    {
        g.setColour (juce::Colour (0xff3a3f52));
        g.fillRect (0, 0, width, height);
    }
    g.setColour (juce::Colour (rowIsSelected ? 0xffffffff : 0xffd8dbe4));
    g.setFont (juce::Font (juce::FontOptions (12.0f)));
    juce::String text;
    text << (row + 1) << ". event " << (juce::int64) event.id
         << "   voice " << (int) event.voiceId
         << "   @" << juce::String (event.startTime.toDouble(), 2)
         << " +" << juce::String (event.duration.toDouble(), 2);
    if (event.pitch.has_value())
        text << "   pitch " << (int) event.pitch->value;
    else
        text << "   rest";
    text << "   mat " << (int) event.materialId;
    g.drawText (text, 6, 0, width - 10, height,
                juce::Justification::centredLeft, true);
}

void CompositionLabComponent::FirstLayerListModel::selectedRowsChanged (int)
{
    if (owner != nullptr)
        owner->updateEventListButtons();
}

void CompositionLabComponent::refreshEvents()
{
    eventsList.updateContent();
    eventsList.deselectAllRows();
    updateEventListButtons();
    eventsList.repaint();
}

void CompositionLabComponent::updateEventListButtons()
{
    const bool hasDoc = hasComposition();
    removeFirstLayerButton.setEnabled (hasDoc && ! eventsList.getSelectedRows().isEmpty());
    clearFirstLayerButton.setEnabled (
        hasDoc && ! document->composition().events.empty());
}

void CompositionLabComponent::refreshAfterEdit()
{
    if (! hasComposition())
        return;
    auto& composition = document->composition();
    voicePanel.setComposition (&composition);
    scoreView.setComposition (&composition);
    // A document change clears any preview: the stale pink outline must not
    // look like a second copy of the events that were just edited.
    generatorPanel.discardPreview();
    modulationPanel.discardPreview();
    reductionPanel.discardPreview();
    stationPanel.discardPreview();
    scoreView.setPreviewEvents (nullptr);
    refreshVoiceFilter();
    refreshMeasureBoxes();
    refreshSegments();
    refreshEvents();
    syncHistoryButtons();
}

void CompositionLabComponent::refreshSegments()
{
    segmentEventCounts.clear();
    if (! hasComposition())
    {
        segmentsList.updateContent();
        segmentsList.deselectAllRows();
        scoreView.setSelectedSegment (0);
        scoreView.repaint();
        return;
    }

    const auto& composition = document->composition();
    const int previousRow = segmentsList.getSelectedRow();
    const uint32_t previousId =
        previousRow >= 0 && previousRow < (int) composition.segmentations.size()
            ? composition.segmentations[(size_t) previousRow].id
            : 0;

    segmentEventCounts.reserve (composition.segmentations.size());
    for (const auto& segment : composition.segmentations)
        segmentEventCounts.push_back (
            countPouredEventsForSegment (composition, segment));

    segmentsList.updateContent();
    int rowToSelect = -1;
    if (previousId != 0)
        for (size_t i = 0; i < composition.segmentations.size(); ++i)
            if (composition.segmentations[i].id == previousId)
            {
                rowToSelect = (int) i;
                break;
            }
    if (rowToSelect < 0 && ! composition.segmentations.empty())
        rowToSelect = (int) composition.segmentations.size() - 1;
    if (rowToSelect >= 0)
        segmentsList.selectRow (rowToSelect, true, true);
    else
        segmentsList.deselectAllRows();
    selectedRowsChanged (rowToSelect);
    scoreView.repaint();
}

void CompositionLabComponent::syncSelectedSegmentHighlight()
{
    const int index = selectedSegmentIndex();
    const uint32_t id =
        index >= 0 && hasComposition()
            ? document->composition().segmentations[(size_t) index].id
            : 0;
    scoreView.setSelectedSegment (id);
}

void CompositionLabComponent::syncSegmentSelectionFromScore()
{
    if (! hasComposition() || ! scoreView.hasSelection()
        || ! scoreView.selectedIsSecondLayer())
        return;
    const auto& composition = document->composition();
    const auto id = scoreView.selectedEvent();
    for (size_t i = 0; i < composition.segmentations.size(); ++i)
        if (ownsPouredId (composition.segmentations[i], id))
        {
            if (segmentsList.getSelectedRow() != (int) i)
                segmentsList.selectRow ((int) i);
            return;
        }
}

int CompositionLabComponent::getNumRows()
{
    return hasComposition() ? (int) document->composition().segmentations.size() : 0;
}

void CompositionLabComponent::paintListBoxItem (int row, juce::Graphics& g,
                                                int width, int height,
                                                bool rowIsSelected)
{
    if (! hasComposition() || row < 0)
        return;
    const auto& composition = document->composition();
    if (row >= (int) composition.segmentations.size())
        return;

    const auto& segment = composition.segmentations[(size_t) row];
    const bool equalMesh =
        segment.relationship == guerrero::SegmentationRelationship::EqualMesh;
    const double srcStart = segment.sourceStart.toDouble();
    const double srcEnd = (segment.sourceStart + segment.sourceDuration).toDouble();
    const double dstStart = segment.destinationStart.toDouble();
    const double dstEnd =
        (segment.destinationStart + guerrero::resolvedDestinationDuration (segment))
            .toDouble();
    const int poured = row < (int) segmentEventCounts.size()
                           ? segmentEventCounts[(size_t) row] : 0;

    if (rowIsSelected)
    {
        g.setColour (juce::Colour (0xff3a3f52));
        g.fillRect (0, 0, width, height);
    }
    g.setColour (juce::Colour (rowIsSelected ? 0xffffffff : 0xffd8dbe4));
    g.setFont (juce::Font (juce::FontOptions (12.0f)));
    const juce::String text =
        juce::String (row + 1) + ". " + juce::String (segment.name)
        + "   src " + juce::String (srcStart, 2) + "-" + juce::String (srcEnd, 2)
        + "  -> " + juce::String (dstStart, 2) + "-" + juce::String (dstEnd, 2)
        + "   " + juce::String (segment.slotCount) + " slots, "
        + (equalMesh ? "equal mesh" : "proportional")
        + "   " + juce::String (poured) + " poured";
    g.drawText (text, 6, 0, width - 10, height,
                juce::Justification::centredLeft, true);
}

void CompositionLabComponent::selectedRowsChanged (int)
{
    syncSelectedSegmentHighlight();
    scoreView.repaint();
}

int CompositionLabComponent::selectedSegmentIndex() const
{
    if (! hasComposition())
        return -1;
    const auto& composition = document->composition();
    const int row = segmentsList.getSelectedRow();
    if (row < 0 || row >= (int) composition.segmentations.size())
        return -1;
    return row;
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
    // The segment records exactly which second-layer events it poured, so a
    // later removal is exact after a reload or an undo/redo restore.
    pendingSample.pouredEventIds = std::move (ids);
    composition.segmentations.push_back (pendingSample);
    if (! recordDocumentChange ("Dump to second layer"))
        return;
    hasSample = false;
    refreshAfterEdit();
    // The newest pour is the one just added: keep it selected and highlighted.
    if (! composition.segmentations.empty())
        segmentsList.selectRow ((int) composition.segmentations.size() - 1);
    status.setText ("Poured " + juce::String ((int) pouredCount)
                        + " events into the second layer.",
                    juce::dontSendNotification);
}

void CompositionLabComponent::undoPoured()
{
    if (! hasComposition())
        return;
    auto& composition = document->composition();
    if (composition.segmentations.empty())
    {
        status.setText ("There is no pour to undo.", juce::dontSendNotification);
        return;
    }

    const auto savedSecond = composition.secondLayer;
    const auto savedSegments = composition.segmentations;

    // The last segment is the last pour; it owns the second-layer events it
    // poured (older documents without the ownership link fall back to matching
    // the embedded shape).
    const auto segment = composition.segmentations.back();
    erasePouredEventsForSegment (composition, segment);
    composition.segmentations.pop_back();
    // Documents written before the ownership link existed: once no segments
    // remain, no second-layer event can belong to one either.
    if (composition.segmentations.empty())
        composition.secondLayer.clear();

    if (! recordDocumentChange ("Undo poured"))
    {
        composition.secondLayer = savedSecond;
        composition.segmentations = savedSegments;
        return;
    }
    refreshAfterEdit();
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
    const auto savedSecond = composition.secondLayer;
    const auto savedSegments = composition.segmentations;

    erasePouredEventsForSegment (composition, composition.segmentations[(size_t) index]);
    composition.segmentations.erase (composition.segmentations.begin() + index);
    if (composition.segmentations.empty())
        composition.secondLayer.clear();
    if (! recordDocumentChange ("Remove segment"))
    {
        composition.secondLayer = savedSecond;
        composition.segmentations = savedSegments;
        return;
    }
    refreshAfterEdit();
    status.setText ("Removed segment " + juce::String (index + 1),
                    juce::dontSendNotification);
}

void CompositionLabComponent::removeSelectedFirstLayerEvents()
{
    if (! hasComposition())
        return;
    const auto rows = eventsList.getSelectedRows();
    if (rows.isEmpty())
    {
        status.setText ("Select a first-layer event first.",
                        juce::dontSendNotification);
        return;
    }

    auto& composition = document->composition();
    const auto saved = composition;
    std::vector<guerrero::EventId> ids;
    ids.reserve ((size_t) rows.size());
    for (int i = 0; i < rows.size(); ++i)
    {
        const int row = rows[i];
        if (row >= 0 && row < (int) composition.events.size())
            ids.push_back (composition.events[(size_t) row].id);
    }
    if (ids.empty())
        return;

    const size_t before = composition.events.size();
    composition.events.erase (
        std::remove_if (composition.events.begin(), composition.events.end(),
                        [&ids] (const guerrero::MusicalEvent& event)
                        {
                            return std::find (ids.begin(), ids.end(), event.id)
                                   != ids.end();
                        }),
        composition.events.end());
    const int deleted = (int) (before - composition.events.size());
    if (deleted == 0)
        return;

    const juce::String label = deleted == 1 ? "Delete event" : "Delete events";
    if (! recordDocumentChange (label))
    {
        composition = saved;
        return;
    }
    refreshAfterEdit();
    status.setText ("Deleted " + juce::String (deleted)
                        + (deleted == 1 ? " first-layer event"
                                        : " first-layer events"),
                    juce::dontSendNotification);
}

void CompositionLabComponent::clearFirstLayerEvents()
{
    if (! hasComposition())
        return;
    auto& composition = document->composition();
    if (composition.events.empty())
    {
        status.setText ("The first layer is already empty.",
                        juce::dontSendNotification);
        return;
    }

    const auto saved = composition;
    const int removed = (int) composition.events.size();
    composition.events.clear();
    if (! recordDocumentChange ("Clear first layer"))
    {
        composition = saved;
        return;
    }
    refreshAfterEdit();
    status.setText ("Cleared " + juce::String (removed)
                        + (removed == 1 ? " first-layer event."
                                        : " first-layer events."),
                    juce::dontSendNotification);
}

void CompositionLabComponent::deleteVoice (int voice)
{
    if (! hasComposition() || voice <= 0)
        return;
    auto& composition = document->composition();
    const auto saved = composition;

    const size_t firstBefore = composition.events.size();
    composition.events.erase (
        std::remove_if (composition.events.begin(), composition.events.end(),
                        [voice] (const guerrero::MusicalEvent& event)
                        { return (int) event.voiceId == voice; }),
        composition.events.end());
    const int removedFirst = (int) (firstBefore - composition.events.size());

    std::vector<guerrero::EventId> removedSecond;
    for (const auto& event : composition.secondLayer)
        if ((int) event.voiceId == voice)
            removedSecond.push_back (event.id);
    composition.secondLayer.erase (
        std::remove_if (composition.secondLayer.begin(),
                        composition.secondLayer.end(),
                        [voice] (const guerrero::MusicalEvent& event)
                        { return (int) event.voiceId == voice; }),
        composition.secondLayer.end());
    for (const auto id : removedSecond)
        forgetPouredEvent (composition, id);

    const size_t gridsBefore = composition.rhythmGrids.size();
    composition.rhythmGrids.erase (
        std::remove_if (composition.rhythmGrids.begin(),
                        composition.rhythmGrids.end(),
                        [voice] (const guerrero::RhythmGrid& grid)
                        { return (int) grid.voiceId == voice; }),
        composition.rhythmGrids.end());
    bool sourceVoiceChanged = false;
    for (auto& segment : composition.segmentations)
    {
        const size_t before = segment.sourceVoices.size();
        segment.sourceVoices.erase (
            std::remove (segment.sourceVoices.begin(), segment.sourceVoices.end(),
                         (guerrero::VoiceId) voice),
            segment.sourceVoices.end());
        sourceVoiceChanged = sourceVoiceChanged
                             || segment.sourceVoices.size() != before;
    }

    const int removed = removedFirst + (int) removedSecond.size();
    if (removed == 0 && composition.rhythmGrids.size() == gridsBefore
        && ! sourceVoiceChanged)
    {
        status.setText ("Voice " + juce::String (voice)
                            + " has no events to delete.",
                        juce::dontSendNotification);
        return;
    }
    if (! recordDocumentChange ("Delete voice"))
    {
        composition = saved;
        return;
    }
    refreshAfterEdit();
    status.setText ("Deleted voice " + juce::String (voice) + " ("
                        + juce::String (removed)
                        + (removed == 1 ? " event)." : " events)."),
                    juce::dontSendNotification);
}

void CompositionLabComponent::deleteSelectedEvents()
{
    if (! hasComposition() || ! scoreView.hasSelection())
        return;
    const auto selected = scoreView.selectedEvents();
    auto& composition = document->composition();
    const auto saved = composition;
    int deleted = 0;
    int deletedSecond = 0;
    for (const auto& ref : selected)
    {
        auto& list = ref.secondLayer ? composition.secondLayer
                                     : composition.events;
        const auto it = std::find_if (
            list.begin(), list.end(),
            [&ref] (const guerrero::MusicalEvent& event)
            { return event.id == ref.id; });
        if (it == list.end())
            continue;
        list.erase (it);
        if (ref.secondLayer)
        {
            forgetPouredEvent (composition, ref.id);
            ++deletedSecond;
        }
        ++deleted;
    }
    if (deleted == 0)
    {
        scoreView.clearSelection();
        return;
    }
    const juce::String label = deleted == 1 ? "Delete event" : "Delete events";
    if (! recordDocumentChange (label))
    {
        composition = saved;
        return;
    }
    scoreView.clearSelection();
    refreshAfterEdit();

    juce::String message;
    if (deleted == 1)
        message = deletedSecond ? "Deleted a second-layer event"
                                : "Deleted an event";
    else
        message = "Deleted " + juce::String (deleted) + " events"
                  + (deletedSecond > 0
                         ? " (" + juce::String (deletedSecond)
                               + " in the 2nd layer)"
                         : juce::String());
    status.setText (message, juce::dontSendNotification);
}

void CompositionLabComponent::deleteSelectedEvent (bool secondLayer,
                                                   guerrero::EventId id)
{
    if (! hasComposition() || id == 0)
        return;
    auto& composition = document->composition();
    const auto saved = composition;
    auto& list = secondLayer ? composition.secondLayer : composition.events;
    const auto it = std::find_if (list.begin(), list.end(),
                                  [id] (const guerrero::MusicalEvent& event)
                                  { return event.id == id; });
    if (it == list.end())
    {
        scoreView.clearSelection();
        return;
    }
    list.erase (it);
    if (secondLayer)
        forgetPouredEvent (composition, id);
    if (! recordDocumentChange ("Delete event"))
    {
        composition = saved;
        return;
    }
    scoreView.clearSelection();
    refreshAfterEdit();
    status.setText (juce::String (secondLayer ? "Deleted a second-layer event"
                                              : "Deleted an event"), 
                    juce::dontSendNotification);
}

void CompositionLabComponent::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff16161a));
}

void CompositionLabComponent::resized()
{
    labViewport.setBounds (getLocalBounds());

    const int shellMargin = srf::labShellMargin;
    const int viewportHeight = labViewport.getHeight();

    // Runs the top-down layout at `width` (the content width inside the outer
    // viewport), sets every bound and returns the height the content needs.
    auto layoutAt = [this, shellMargin, viewportHeight] (int width) -> int
    {
        const int contentWidth = juce::jmax (1, width);
        auto area = juce::Rectangle<int> (0, 0, contentWidth,
                                          juce::jmax (1, viewportHeight))
                        .reduced (shellMargin);
        const int left = area.getX();
        const int usableWidth = area.getWidth();
        int y = area.getY();

        title.setBounds (left, y, usableWidth, srf::labTitleRow);
        y += srf::labTitleRow + met::inlineGap;

        // The command row flows: on a narrow window its buttons wrap onto
        // further lines instead of being squeezed to zero width.
        {
            FlowRow row (juce::Rectangle<int> (left, y, usableWidth, 0),
                         srf::labCommandRow, met::rowGap, met::hairlineGap);
            newButton.setBounds (row.take (130));
            loadButton.setBounds (row.take (130));
            importMidiButton.setBounds (row.take (120));
            exportButton.setBounds (row.take (130));
            saveButton.setBounds (row.take (120));
            playButton.setBounds (row.take (64));
            // The Tabs/Grid switch belongs to a loaded composition; the
            // start screen owns the body while it is up.
            tabsViewButton.setVisible (! startScreen.isVisible());
            if (! startScreen.isVisible())
                tabsViewButton.setBounds (row.take (64));
            undoButton.setBounds (row.take (64));
            redoButton.setBounds (row.take (64));
            recentBox.setBounds (row.take (170));
            voiceFilterBox.setBounds (row.take (110));
            row.gapBefore (met::sectionGap - met::rowGap);
            status.setBounds (row.takeRest (140));
            y += row.finish();
        }

        if (startScreen.isVisible())
        {
            // The start screen keeps its minimum height; on a short window the
            // outer viewport scrolls to it.
            const int bodyHeight = juce::jmax (srf::labMinStartHeight,
                                               viewportHeight - shellMargin - y);
            startScreen.setBounds (left, y, usableWidth, bodyHeight);
            scoreView.setBounds ({});
            tabs.setBounds ({});
            scoreView.setVisible (false);
            tabs.setVisible (false);
            return juce::jmax (viewportHeight, y + bodyHeight + shellMargin);
        }
        startScreen.setBounds ({});

        y += met::inlineGap;
        {
            FlowRow row (juce::Rectangle<int> (left, y, usableWidth, 0),
                         srf::labPlayheadRow, met::rowGap, met::hairlineGap);
            playheadSlider.setBounds (row.take (360, false));
            playheadLabel.setBounds (row.take (130, false));
            y += row.finish();
        }

        y += met::rowGap;
        {
            FlowRow row (juce::Rectangle<int> (left, y, usableWidth, 0),
                         srf::labLayerRow, met::rowGap, met::hairlineGap);
            pitchBtn.setBounds (row.take (60, false));
            dynamicsBtn.setBounds (row.take (82, false));
            materialsBtn.setBounds (row.take (82, false));
            measuresBtn.setBounds (row.take (82, false));
            massesBtn.setBounds (row.take (72, false));
            sectionsBtn.setBounds (row.take (76, false));
            row.gapBefore (met::wideGap - met::rowGap);
            colourBox.setBounds (row.take (150));
            y += row.finish();
        }

        y += met::hairlineGap;
        {
            FlowRow row (juce::Rectangle<int> (left, y, usableWidth, 0),
                         srf::labLayerRow, met::rowGap, met::hairlineGap);
            densityBtn.setBounds (row.take (72, false));
            phrasesBtn.setBounds (row.take (72, false));
            noteNamesBtn.setBounds (row.take (90, false));
            techniquesBtn.setBounds (row.take (90, false));
            tupletsBtn.setBounds (row.take (72, false));
            staffBtn.setBounds (row.take (60, false));
            secondLayerBtn.setBounds (row.take (80, false));
            y += row.finish();
        }

        y += met::hairlineGap;
        {
            FlowRow row (juce::Rectangle<int> (left, y, usableWidth, 0),
                         srf::labLayerRow, met::rowGap, met::hairlineGap);
            zoomTimeOutButton.setBounds (row.take (58));
            zoomTimeInButton.setBounds (row.take (58));
            zoomPitchOutButton.setBounds (row.take (58));
            zoomPitchInButton.setBounds (row.take (58));
            resetViewButton.setBounds (row.take (90));
            y += row.finish();
        }

        y += met::hairlineGap;
        {
            FlowRow row (juce::Rectangle<int> (left, y, usableWidth, 0),
                         srf::labSourceRow, met::rowGap, met::hairlineGap);
            startMeasureBox.setBounds (row.take (64));
            endMeasureBox.setBounds (row.take (64));
            slotBox.setBounds (row.take (130));
            relationshipBox.setBounds (row.take (130));
            sampleVoicesEditor.setBounds (row.take (200));
            y += row.finish();
        }

        y += met::hairlineGap;
        {
            FlowRow row (juce::Rectangle<int> (left, y, usableWidth, 0),
                         srf::labActionRow, met::rowGap, met::hairlineGap);
            // The action row's buttons live in the named band: never below its
            // floor, never above its cap.
            const auto actionWidth = [] (int wanted)
            {
                return juce::jlimit (srf::labActionWidthMin,
                                     srf::labActionWidthMax, wanted);
            };
            takeSampleButton.setBounds (row.take (
                actionWidth (srf::labTakeSampleWidth)));
            dumpButton.setBounds (row.take (
                actionWidth (srf::labDumpWidth)));
            undoPouredButton.setBounds (row.take (
                actionWidth (srf::labUndoPouredWidth)));
            previewButton.setBounds (row.take (
                actionWidth (srf::labPreviewWidth)));
            removeSegmentButton.setBounds (row.take (
                actionWidth (srf::labRemoveSegmentWidth)));
            deleteEventButton.setBounds (row.take (110));
            y += row.finish();
        }

        // The first-layer event list mirrors composition.events and owns its
        // own deletion controls, so generated events have a visible delete
        // path as well as the score selection.
        y += met::hairlineGap;
        {
            auto header = juce::Rectangle<int> (left, y, usableWidth,
                                                srf::labActionRow);
            removeFirstLayerButton.setBounds (
                header.removeFromRight (juce::jmin (130, usableWidth / 3))
                    .reduced (0, 1));
            header.removeFromRight (met::hairlineGap);
            clearFirstLayerButton.setBounds (
                header.removeFromRight (juce::jmin (130, usableWidth / 3))
                    .reduced (0, 1));
            header.removeFromRight (met::hairlineGap);
            eventsTitle.setBounds (header);
            y += srf::labActionRow;
        }
        y += met::hairlineGap;
        eventsList.setBounds (left, y, usableWidth, srf::labSegmentListHeight);
        y += srf::labSegmentListHeight;

        y += met::hairlineGap;
        segmentsTitle.setBounds (left, y, usableWidth, srf::labSegmentHeaderRow);
        y += srf::labSegmentHeaderRow + met::hairlineGap;
        segmentsList.setBounds (left, y, usableWidth, srf::labSegmentListHeight);
        y += srf::labSegmentListHeight;

        y += met::sectionGap;
        const int bodyTop = y;
        // The body never collapses below its minimum height: a short window
        // scrolls the outer viewport instead of hiding the score grid or the
        // tab panel.
        const int bodyHeight = juce::jmax (srf::labMinBodyHeight,
                                           viewportHeight - shellMargin - bodyTop);
        auto body = juce::Rectangle<int> (left, bodyTop, usableWidth, bodyHeight);

        // On a narrow window the grid takes the body on its own and the
        // Tabs/Grid switch brings the tabs back full-body; on a wide window
        // the grid shares the body with the tab panel unless the switch asks
        // for the tabs screen.
        const bool canSplit = usableWidth >= srf::labSidePanelWidth
                                                + met::sectionGap
                                                + srf::labMinSplitGridWidth;
        const bool showTabs = tabsTakeOver || canSplit;
        const bool showGrid = ! tabsTakeOver;
        scoreView.setVisible (showGrid);
        tabs.setVisible (showTabs);
        if (showTabs && showGrid)
        {
            auto rightPanel = body.removeFromRight (srf::labSidePanelWidth);
            body.removeFromRight (met::sectionGap);
            tabs.setBounds (rightPanel);
            scoreView.setBounds (body);
        }
        else if (showTabs)
        {
            tabs.setBounds (body);
            scoreView.setBounds ({});
        }
        else
        {
            scoreView.setBounds (body);
            tabs.setBounds ({});
        }

        // The Tabs/Grid switch's caption says what pressing it shows next.
        tabsViewButton.setButtonText (tabsTakeOver ? "Grid" : "Tabs");
        tabsViewButton.setTooltip (tabsTakeOver
                                       ? "Show the score grid"
                                       : "Show the tabs panel");

        layoutTabPages();
        return juce::jmax (viewportHeight, bodyTop + bodyHeight + shellMargin);
    };

    // The outer viewport shows its vertical scrollbar when the content is
    // taller than the window, and the scrollbar narrows the content; lay out
    // once more at the width that leaves.
    int contentWidth = juce::jmax (1, labViewport.getWidth());
    int contentHeight = layoutAt (contentWidth);
    const int scrollbarWidth = labViewport.getScrollBarThickness();
    if (contentHeight > labViewport.getHeight() && contentWidth > scrollbarWidth)
    {
        contentWidth -= scrollbarWidth;
        contentHeight = layoutAt (contentWidth);
    }
    labContent.setSize (contentWidth, contentHeight);

    // P7: the caption-tooltip rule, the same one the shell runs. A caption
    // that does not fit its control is ellipsized, and the tooltip carries
    // the whole caption.
    captionTooltips.apply (*this, &labLaf);
}
