#pragma once

#include <JuceHeader.h>

#include "CompositionLabDocument.h"
#include "ExportPanel.h"
#include "GeneratorLabPanel.h"
#include "ModulationPanel.h"
#include "PlaybackEngine.h"
#include "ReductionPanel.h"
#include "ScoreView.h"
#include "CompositionTreePanel.h"
#include "StartScreen.h"
#include "VoiceDashboardPanel.h"
#include "Station3DPanel.h"
#include "guerrero/core/RhythmicRealization.h"

// The canonical Guerrero document is shared with the host shell and the
// workbench: the laboratory holds a non-owning pointer set by the shell (or
// by the standalone shim's window).
#include "GuerreroDocument.h"

// P7: the laboratory is part of the UPICuitous application now, so it wears
// the application's look and feel and reads the application's token table.
// The rules live in Source/; the include path is set by the root CMake file.
#include "ControlTheme.h"
#include "UiMetrics.h"
#include "UpicButtonIcons.h"
#include "UpicCaptionTooltips.h"
#include "UpicLookAndFeel.h"

#include <functional>
#include <limits>
#include <map>
#include <set>
#include <utility>
#include <vector>

// The tab component holds only the page it shows: JUCE detaches every other
// page's component from the tree until its tab becomes current. A click on
// the tab bar arrives here directly, without selectTab, so the hook is the
// one place a page's arrival can be observed.
class LabTabs : public juce::TabbedComponent
{
public:
    explicit LabTabs (juce::TabbedButtonBar::Orientation orientation)
        : juce::TabbedComponent (orientation) {}

    std::function<void (int)> onPageShown;

    void currentTabChanged (int newCurrentTabIndex,
                            const juce::String& newCurrentTabName) override
    {
        juce::TabbedComponent::currentTabChanged (newCurrentTabIndex,
                                                  newCurrentTabName);
        if (onPageShown != nullptr) onPageShown (newCurrentTabIndex);
    }
};

// The composition laboratory shell: load a document, show the multi-layer
// score, and run the second-layer workstation and the lab tabs.
class CompositionLabComponent : public juce::Component,
                                private juce::Timer,
                                private juce::ListBoxModel
{
public:
    CompositionLabComponent();

    // The shared canonical document (non-owning). The shell sets it when the
    // lab workspace is created; the standalone shim's window owns a document
    // and points the component at it.
    void setDocument (upic::GuerreroDocument* newDocument);
    bool hasComposition() const noexcept
    {
        return document != nullptr && document->hasDocument();
    }

    // Called after every committed change of the shared document (including
    // load/new/import and undo/redo) so the host can republish the schedule
    // and refresh its projection state.
    std::function<void()> onDocumentEdited;

    // The standalone shim lets the laboratory own its PlaybackEngine (and so
    // its AudioDeviceManager). In the unified application the host owns the
    // audio device; the lab does not construct a second manager and Play is
    // routed to the host adapter through onPlayRequested instead.
    void setStandalonePlayback (bool on) noexcept { standalonePlayback = on; }
    bool isStandalonePlayback() const noexcept { return standalonePlayback; }

    // The host adapter's playback state, polled by the laboratory while the
    // host owns the device (non-standalone). `onPlayRequested` toggles the
    // host playback, `onStopRequested` stops it, and `onPlaybackState`
    // reports the host's position/length and any render error.
    struct PlaybackStatus
    {
        bool playing = false;
        double positionSeconds = 0.0;
        double lengthSeconds = 0.0;
        juce::String error;
    };
    std::function<void()> onPlayRequested;
    std::function<juce::String (const guerrero::Composition&, guerrero::OfflineRenderTimbre, bool)> onAuditionRequested;
    std::function<void()> onStopRequested;
    std::function<void (double)> onSeekRequested;   // 0..1 position in the host buffer
    std::function<PlaybackStatus()> onPlaybackState;

    // Re-read the shared document after a change made outside the laboratory
    // (the workbench, the host's document commands, a test hook). Unlike
    // setDocument it keeps the same document pointer; an empty document
    // leaves the start screen in place.
    void refreshFromDocument (bool reopenStation = false);
    void setHostVoiceMaterials (std::function<juce::String (int)> describe,
                                std::function<juce::String (int, bool)> edit)
    {
        voicePanel.setHostMaterials (std::move (describe), std::move (edit));
    }
    void refreshHostVoiceMaterial() { voicePanel.refreshHostMaterial(); }
    void setUpicProjectionLossPreview (
        std::function<compositionlab::UpicProjectionLossPreview (const guerrero::Composition&)> preview);

    void loadDocument (const juce::File& file);
    void showStartScreen();
    void hideStartScreen();
    void createStarter (const compositionlab::StarterOptions& options);
    void chooseDocument();
    void importMidi();
    void togglePlayback();
    bool setMutedMaterials (std::set<guerrero::MaterialId> ids);
    juce::String startStandalonePlayback (const guerrero::Composition& composition,
                                         guerrero::OfflineRenderTimbre timbre = guerrero::OfflineRenderTimbre::Sine,
                                          bool repeat = false);
    void stopPlayback();
    void updatePlayheadUi();
    void rememberRecent (const juce::File& file);
    void loadRecentList();
    void saveRecentList();
    void refreshRecentDocuments();
    void clearRecent();
    void removeMissingRecent();
    void refreshRecentCombo();
    void selectTab (int index);
    void pageBecameCurrent (int index);
    void selectGenerator (const juce::String& id);
    void setScoreColourMode (int mode);

    // Lab layout: the body shows the score grid and, when there is room, the
    // tab panel beside it. The Tabs/Grid button toggles between the tab panel
    // across the whole body and the grid; on a narrow window the grid takes
    // the body on its own and the button brings the tabs back.
    void setTabsView (bool showTabsFullScreen);
    bool isTabsView() const noexcept { return tabsTakeOver; }
    bool isScoreGridVisible() const;
    bool isTabsPanelVisible() const;
    juce::Rectangle<int> scoreGridBounds() const;
    juce::Rectangle<int> tabsPanelBounds() const;
    juce::Viewport* currentTabViewport();
    // Headless layout checks: the scrollable content, whether the outer
    // viewport has off-screen content to scroll to, and the Tabs/Grid
    // switch's bounds.
    juce::Rectangle<int> contentBounds() const noexcept { return labContent.getLocalBounds(); }
    juce::Rectangle<int> tabsButtonBounds() const noexcept { return tabsViewButton.getBounds(); }
    bool labCanScrollVertically() const { return labViewport.canScrollVertically(); }
    void applyStationExtra (const juce::String& name);
    void importStationPassage();
    void undoDocument();
    void redoDocument();

    // Headless checks for the second-layer pour flow and the segment list:
    // the same code paths the buttons run, without a real window.
    bool takeSampleForTest() { takeSample(); return hasSample; }
    void dumpSampleForTest() { dumpSample(); }
    void undoPouredForTest() { undoPoured(); }
    void encapsulateForTest (int startMeasure, int endMeasure, int limit,
                             int voice, std::uint32_t slot, bool secondLayer, bool instant)
    {
        encapsulateSecondLayerButton.setToggleState (secondLayer, juce::dontSendNotification);
        refreshMeasureBoxes();
        startMeasureBox.setSelectedId (startMeasure, juce::dontSendNotification);
        endMeasureBox.setSelectedId (endMeasure, juce::dontSendNotification);
        slotBox.setSelectedId (limit, juce::dontSendNotification);
        positionVoiceField.setValue (voice);
        positionSlotField.setValue (slot);
        encapsulateArea (instant);
    }
    bool removeSelectedSegmentForTest()
    {
        const int before = segmentCountForTest();
        removeSelectedSegment();
        return segmentCountForTest() == before - 1;
    }
    int segmentCountForTest() const
    {
        return hasComposition()
                   ? (int) document->composition().segmentations.size() : 0;
    }
    int segmentListRowCountForTest() const
    {
        return hasComposition()
                   ? (int) document->composition().segmentations.size() : 0;
    }
    int selectedSegmentRowForTest() const { return segmentsList.getSelectedRow(); }
    bool selectSegmentRowForTest (int row)
    {
        if (row < 0 || row >= segmentListRowCountForTest())
            return false;
        segmentsList.selectRow (row);
        return segmentsList.getSelectedRow() == row;
    }
    int segmentPouredCountForTest (int row) const
    {
        return row >= 0 && row < (int) segmentEventCounts.size()
                   ? segmentEventCounts[(size_t) row] : -1;
    }
    guerrero::EventId selectedSegmentInScoreForTest() const
    {
        return scoreView.selectedSegment();
    }
    bool selectEventInScoreForTest (bool secondLayer, int index,
                                    bool toggle = false)
    {
        if (! hasComposition())
            return false;
        const auto& composition = document->composition();
        const int count = secondLayer ? (int) composition.secondLayer.size()
                                      : (int) composition.events.size();
        if (index < 0 || index >= count)
            return false;
        scoreView.selectEventForTest (secondLayer, index, toggle);
        return true;
    }
    int scoreSelectionCountForTest() const
    {
        return scoreView.selectedEventCount();
    }
    guerrero::EventId selectedEventInScoreForTest() const
    {
        return scoreView.selectedEvent();
    }
    bool deleteSelectedEventsForTest()
    {
        if (! scoreView.hasSelection())
            return false;
        deleteSelectedEvents();
        return ! scoreView.hasSelection();
    }
    void makeSelectedGraceNotesForTest() { makeSelectedGraceNotes(); }
    bool editSelectedDurationsForTest (bool extend, bool relative = false)
    {
        return editSelectedDurations (extend, relative);
    }
    bool scrollSelectedNotesForTest (bool right, bool toLimit) { return scrollSelectedNotes (right, toLimit); }
    bool setSelectedSpellingForTest (bool preferFlats) { return setSelectedSpelling (preferFlats); }
    bool transposeSelectionForTest (int quarterTones) { return transposeSelection (quarterTones); }
    enum class EraseMode
    {
        Events = 1, Dynamics, Articulations, GraceNotes, ArticulationPhrases,
        ArchitecturalPhrases, Expression, WholePhrases, FilteredEvents, Techniques
    };
    bool eraseSelectedForTest (EraseMode mode, const juce::String& voices = {},
                               const juce::String& materials = {})
    {
        return eraseSelected (mode, voices, materials);
    }
    bool jumpToSlotForTest (guerrero::VoiceId voice, std::uint32_t slot)
    { return jumpToSlot (voice, slot); }
    bool jumpToSectionForTest (guerrero::SectionId section) { return jumpToSection (section); }
    bool repeatSelectedNotesForTest (int repeats) { return repeatSelectedNotes (juce::String (repeats)); }
    bool repeatSelectedNotesForTest (const juce::String& pattern) { return repeatSelectedNotes (pattern); }
    bool setRhythmGridForTest (guerrero::VoiceId voice, std::uint32_t bar, const juce::String& text)
    { return setRhythmGrid (voice, bar, text); }
    bool applySelectedTupletMeshForTest() { return applySelectedTupletMesh(); }
    bool toggleTupletMeshPreviewForTest() { return toggleTupletMeshPreview(); }
    bool toggleWorkingTupletMeshForTest() { return toggleWorkingTupletMesh(); }
    bool fillRhythmGridForTest (const juce::String& voices, std::uint32_t firstBar, std::uint32_t lastBar)
    { return editGridRange (GridAction::fill, voices, firstBar, lastBar); }
    bool copyGridForTest (const juce::String& voices, std::uint32_t first, std::uint32_t last)
    { return editGridRange (GridAction::copy, voices, first, last); }
    bool pasteGridForTest (const juce::String& voices, std::uint32_t first)
    { return editGridRange (GridAction::paste, voices, first, first); }
    bool insertAtSlotForTest (guerrero::VoiceId voice, std::uint32_t slot,
                              std::uint32_t length, int pitch)
    { return insertAtSlot (voice, slot, length, pitch, 0, 0.8); }
    bool setScreenColourForTest (const juce::String& text) { return setScreenColour (text); }
    bool setInstrumentColoursForTest (const juce::String& text) { return setInstrumentColours (text); }
    bool setFirstMeasureForTest (const juce::String& text) { return setFirstMeasure (text); }
    bool setTempoMapForTest (const juce::String& text) { return setTempoMap (text); }
    bool loadTempoFileForTest (const juce::File& file) { return loadTempoFile (file); }
    bool saveTempoFileForTest (const juce::File& file) { return saveTempoFile (file); }
    bool setDensityTargetsForTest (const juce::String& text) { return setDensityTargets (text); }
    juce::String densityComparisonForTest() const { return densityComparison(); }
    bool loadScoreClipboardForTest (const juce::File& file) { return loadScoreClipboard (file); }
    bool saveScoreClipboardForTest (const juce::File& file) { return saveScoreClipboard (file); }
    bool replaceNoteWithCopyForTest (bool keepTargetColour) { return replaceNoteWithCopy (keepTargetColour); }
    bool copyScoreSelectionForTest() { return copyScoreSelection(); }
    bool pasteScoreAtSlotForTest (guerrero::VoiceId voice, std::uint32_t slot,
                                  std::optional<int> pitch = {}, guerrero::RationalBeatTime scale = {1, 1},
                                  bool retrograde = false, bool invert = false)
    { return pasteScoreAtSlot (voice, slot, pitch, scale, retrograde, invert); }
    bool selectSecondLayerEventInScoreForTest (int index)
    {
        if (! hasComposition() || index < 0
            || index >= (int) document->composition().secondLayer.size())
            return false;
        scoreView.selectSecondLayerEventForTest (index);
        return scoreView.hasSelection() && scoreView.selectedIsSecondLayer();
    }
    void deleteEventForTest (bool secondLayer, guerrero::EventId id)
    {
        deleteSelectedEvent (secondLayer, id);
    }
    juce::String statusTextForTest() const { return status.getText(); }

    // First-layer event list hooks (the list mirrors composition.events).
    int firstLayerEventCountForTest() const
    {
        return hasComposition() ? (int) document->composition().events.size() : 0;
    }
    int firstLayerEventListRowCountForTest() const
    {
        return hasComposition() ? (int) document->composition().events.size() : 0;
    }
    bool selectFirstLayerEventListRowForTest (int row, bool addToSelection = false)
    {
        if (row < 0 || row >= firstLayerEventListRowCountForTest())
            return false;
        eventsList.selectRow (row, true, ! addToSelection);
        return eventsList.isRowSelected (row);
    }
    bool removeSelectedFirstLayerEventForTest()
    {
        const int before = firstLayerEventCountForTest();
        removeSelectedFirstLayerEvents();
        return firstLayerEventCountForTest() < before;
    }
    bool clearFirstLayerEventsForTest()
    {
        clearFirstLayerEvents();
        return firstLayerEventCountForTest() == 0;
    }

    // Voice dashboard hooks: select a row and invoke its Delete voice action.
    std::function<void (const std::vector<ScoreView::EventRef>&)> onCompositionTreeSelection;
    CompositionTreePanel& compositionTreeForTest() noexcept { return compositionTree; }
    VoiceDashboardPanel& voicePanelForTest() noexcept { return voicePanel; }
    int voiceRowCountForTest() const { return voicePanel.voiceCountForTest(); }
    bool selectVoiceRowForTest (int row) { return voicePanel.selectVoiceRowForTest (row); }
    int selectedVoiceForTest() const { return voicePanel.selectedVoiceForTest(); }
    bool deleteSelectedVoiceForTest() { return voicePanel.deleteSelectedVoiceForTest(); }
    void deleteVoiceForTest (int voice) { deleteVoice (voice); }

    // W3 headless checks drive the real panels and the preview overlay.
    GeneratorLabPanel& generatorPanelForTest() noexcept { return generatorPanel; }
    ModulationPanel& modulationPanelForTest() noexcept { return modulationPanel; }
    ReductionPanel& reductionPanelForTest() noexcept { return reductionPanel; }
    Station3DPanel& stationPanelForTest() noexcept { return stationPanel; }
    ExportPanel& exportPanelForTest() noexcept { return exportPanel; }
    ScoreView& scoreViewForTest() noexcept { return scoreView; }
    juce::StringArray scoreLayerNamesForTest() const;
    bool setVoiceInstrumentsForTest (const juce::String& text) { return setVoiceInstruments (text); }
    bool setScoreFiltersForTest (const juce::String& voices, const juce::String& materials,
                                 const juce::String& instruments = {})
    {
        return setScoreFilters (voices, materials, instruments);
    }
    void chooseVoiceFilterForTest (const juce::String& name)
    {
        voiceFilterBox.setText (name, juce::sendNotificationSync);
    }
    void showScoreVoicePickerForTest() { showScoreVoicePicker(); }
    bool setSelectedMaterialForTest (const juce::String& text) { return setSelectedCategory (text, false); }
    bool showCopiedScaleFitForTest() { return showCopiedScaleFit(); }
    bool sealForTest (bool on) { return editHarmonicGuides (on); }
    bool fitHarmonyForTest (const juce::String& shapes, const juce::String& material = {},
                            bool sounding = true, const juce::String& seed = {}, const juce::String& ranges = {},
                            bool avoidRepeatsOnRefit = false, bool pitchRests = false,
                            bool bySystem = false)
    { return editHarmonicGuides (std::nullopt, shapes, material, {}, sounding, seed, ranges, avoidRepeatsOnRefit, pitchRests, bySystem); }
    bool fitScaleForTest (const juce::String& scale, const juce::String& interval,
                          const juce::String& tones, const juce::String& material)
    { return editHarmonicGuides (std::nullopt, scale, material, std::make_pair (interval, tones)); }
    bool setSelectedFlavourForTest (const juce::String& text) { return setSelectedCategory (text, true); }
    bool buildDynamicsPatternForTest (std::optional<guerrero::MaterialId> material = {})
    { return buildDynamicsPattern (material); }
    juce::String dynamicsPatternForTest() const { return lastDynamicsPattern; }
    bool applyDynamicsPatternForTest (const juce::String& text, std::optional<guerrero::MaterialId> material = {},
                                      const juce::String& shortest = {}, const juce::String& longest = {},
                                      const juce::String& every = "0")
    { return applyDynamicsPattern (text, material, shortest, longest, every); }
    bool sustainForTest (const juce::String& text, bool reverse, std::optional<guerrero::MaterialId> material = {})
    { return setSustain (text, reverse, material); }
    bool shapeDynamicsForTest (bool contour, const juce::String& a, const juce::String& b,
                               std::optional<guerrero::MaterialId> material = std::nullopt, bool smooth = false,
                               bool separate = false, const juce::String& sections = {})
    { return shapeDynamics (contour, a, b, material, smooth, separate, sections); }
    juce::DocumentWindow* openExpressionPaletteForTest() { showExpressionPalette(); return expressionPalette.get(); }
    void armExpressionForTest (const juce::String& label, std::optional<guerrero::MaterialId> material = std::nullopt);
    bool editSelectedDynamicsForTest (std::optional<double> level,
                                      guerrero::WrittenDynamic written = guerrero::WrittenDynamic::Automatic,
                                      std::optional<guerrero::MaterialId> material = std::nullopt)
    { return editSelectedDynamics (level, written, material); }
    bool setSelectedTechnique (std::uint8_t technique, std::optional<guerrero::MaterialId> material = {});
    bool toggleSelectedArticulationForTest (guerrero::WrittenArticulation mark,
                                           std::optional<guerrero::MaterialId> material = std::nullopt)
    { return toggleSelectedArticulation (mark, material); }
    bool saveScoreSystem (guerrero::ScoreSystem system);
    void selectScoreSystem (std::uint32_t id);
    juce::String compositionData() const;

    bool keyPressed (const juce::KeyPress& key) override;

    void resized() override;
    void paint (juce::Graphics& g) override;
    void timerCallback() override;

private:
    struct FirstLayerListModel : public juce::ListBoxModel
    {
        CompositionLabComponent* owner = nullptr;
        int getNumRows() override;
        void paintListBoxItem (int row, juce::Graphics& g, int width, int height,
                               bool rowIsSelected) override;
        void selectedRowsChanged (int lastRowSelected) override;
    };

    void refreshVoiceFilter();
    void refreshScoreSystems();
    void showSystemEditor (std::uint32_t id);
    void removeSelectedSystem();
    void showCompositionData();
    void showScoreMatrix (bool showDynamics);
    juce::DocumentWindow* standaloneWindow() const;
    bool toggleFullScreen();
    void showDensityMenu();
    void showDensityTargetEditor();
    bool setDensityTargets (const juce::String& text);
    juce::String densityComparison() const;
    void showPolyphonyReview();
    void showScreenColourEditor();
    bool setScreenColour (const juce::String& value);
    void showInstrumentColourEditor();
    bool setInstrumentColours (const juce::String& text);
    void showPitchInformation();
    void showTextReport (const juce::String& title, const juce::String& text);
    void showInstrumentEditor();
    void showScoreFilterEditor();
    void showScoreVoicePicker();
    bool setScoreFilters (const juce::String& voices, const juce::String& materials,
                          const juce::String& instruments);
    void showCategoryEditor (bool isFlavour);
    void showHarmonicFit (bool fromScale, const juce::StringArray& initialScale = {});
    bool showCopiedScaleFit();
    bool editHarmonicGuides (std::optional<bool> seal, const juce::String& shapes = {},
                             const juce::String& material = {},
                             std::optional<std::pair<juce::String, juce::String>> scaleSettings = {},
                             bool sounding = true, const juce::String& seed = {}, const juce::String& ranges = {},
                             bool avoidRepeatsOnRefit = false, bool pitchRests = false, bool bySystem = false);
    bool setSelectedCategory (const juce::String& text, bool isFlavour);
    using PatternLine = std::vector<std::vector<guerrero::MusicalEvent*>>;
    std::vector<PatternLine> selectedPatternLines (std::optional<guerrero::MaterialId> material,
                                                   guerrero::RationalBeatTime shortest = {},
                                                   guerrero::RationalBeatTime longest = {});
    bool buildDynamicsPattern (std::optional<guerrero::MaterialId> material);
    void showSustain (std::optional<guerrero::MaterialId> material);
    bool setSustain (const juce::String&, bool reverse, std::optional<guerrero::MaterialId> material);
    void showDynamicsPattern (std::optional<guerrero::MaterialId> material);
    bool applyDynamicsPattern (const juce::String& text, std::optional<guerrero::MaterialId> material,
                               const juce::String& shortest, const juce::String& longest, const juce::String& every);
    juce::String lastDynamicsPattern {"mf+accent, ., p"};
    void showDynamicsShape (bool contour, std::optional<guerrero::MaterialId> material);
    bool shapeDynamics (bool contour, const juce::String& a, const juce::String& b,
                        std::optional<guerrero::MaterialId> material, bool smooth,
                        bool separate, const juce::String& sectionLevels);
    void showDynamicsEditor (std::optional<guerrero::MaterialId> material = std::nullopt, bool byMouse = false);
    void chooseExpressionMark (int item, std::optional<guerrero::MaterialId> material, bool byMouse,
                               const std::array<juce::String, 3>& limits = {});
    using MarkTargets = std::vector<guerrero::MusicalEvent*>;
    bool setTechniqueOn (const MarkTargets&, std::uint8_t);
    bool toggleArticulationOn (const MarkTargets&, guerrero::WrittenArticulation);
    void showExpressionPalette();
    void fitExpressionPalette();
    bool stopMouseExpression();
    bool editSelectedDynamics (std::optional<double> level,
                               guerrero::WrittenDynamic written = guerrero::WrittenDynamic::Automatic,
                               std::optional<guerrero::MaterialId> material = std::nullopt);
    std::vector<guerrero::MusicalEvent*> selectedPitchedEvents (std::optional<guerrero::MaterialId> material);
    bool toggleSelectedArticulation (guerrero::WrittenArticulation mark,
                                     std::optional<guerrero::MaterialId> material = std::nullopt);
    bool setVoiceInstruments (const juce::String& text);
    bool applyVoiceInstruments (std::map<guerrero::VoiceId, std::uint32_t> assignments);
    void redrawScore (bool pitches);
    void refreshMeasureBoxes();
    void refreshSegments();
    void refreshEvents();
    void updateEventListButtons();
    void refreshAfterEdit();
    int selectedSegmentIndex() const;
    int getNumRows() override;
    void paintListBoxItem (int row, juce::Graphics& g, int width, int height,
                           bool rowIsSelected) override;
    void selectedRowsChanged (int lastRowSelected) override;
    void syncSelectedSegmentHighlight();
    void syncSegmentSelectionFromScore();
    void takeSample();
    void dumpSample();
    void undoPoured();
    void deleteSelectedEvent (bool secondLayer, guerrero::EventId id);
    void deleteSelectedEvents();
    void makeSelectedGraceNotes();
    bool editSelectedDurations (bool extend, bool relative, int slots = 1);
    bool scrollSelectedNotes (bool right, bool toLimit);
    bool commitScoreTimingEdits (const std::vector<guerrero::MusicalEvent>& firstEdits,
                                 const std::vector<guerrero::MusicalEvent>& secondEdits, const juce::String& label);
    void showEraser();
    void showEnharmony();
    void showTransposition();
    bool transposeSelection (int quarterTones);
    bool setSelectedSpelling (bool preferFlats);
    void showEraserFilter();
    bool eraseSelected (EraseMode mode, const juce::String& voices = {},
                        const juce::String& materials = {});
    bool commitScorePosition();
    bool jumpToSlot (guerrero::VoiceId voice, std::uint32_t slot);
    void showSectionJumpList();
    bool jumpToSection (guerrero::SectionId section);
    void showRepeatedNotesEditor();
    bool repeatSelectedNotes (const juce::String& input);
    void chooseRhythmGridMeasure();
    void showRhythmGridEditor (guerrero::VoiceId voice, std::uint32_t bar);
    void showRhythmGridFill (guerrero::VoiceId voice, std::uint32_t firstBar);
    enum class GridAction { fill, copy, paste };
    struct GridClipboard
    {
        std::vector<std::uint32_t> denominators;
        std::vector<std::vector<std::vector<std::uint32_t>>> rows;
    } gridClipboard;
    bool editGridRange (GridAction action, const juce::String& voices,
                        std::uint32_t firstBar, std::uint32_t lastBar);
    bool setRhythmGrid (guerrero::VoiceId voice, std::uint32_t bar, const juce::String& text);
    bool applySelectedTupletMesh();
    bool toggleTupletMeshPreview();
    bool toggleWorkingTupletMesh();
    bool showTupletMeshPreview (bool wholeScore);
    bool convertWorkingMeshTimes (std::vector<guerrero::MusicalEvent>& events,
                                  guerrero::MeshDirection direction = guerrero::MeshDirection::ToUniformSlots);
    void clearTupletMeshPreview();
    bool retimeSelectedTuplets (guerrero::Composition& composition, std::size_t& changed);
    void showFirstMeasureEditor();
    void showTempoMapEditor();
    void showTempoMapMenu();
    enum class TempoFileAction { loadMap, saveMap, saveEvents, saveSelection, saveLevels, saveSelectedLevels };
    void chooseTempoFile (TempoFileAction action);
    bool loadTempoFile (const juce::File& file);
    bool saveTempoFile (const juce::File& file);
    juce::String tempoMapText() const;
    bool setTempoMap (const juce::String& text);
    bool setFirstMeasure (const juce::String& text);
    void showInsertAtSlot();
    bool insertAtSlot (guerrero::VoiceId voice, std::uint32_t slot, std::uint32_t length,
                       int pitch, guerrero::MaterialId material, double dynamics);
    bool copyScoreSelection();
    void setScoreClipboard (std::vector<guerrero::MusicalEvent> events);
    std::vector<guerrero::MusicalEvent> selectedScoreEvents() const;
    void chooseScoreClipboardFile (bool save);
    bool loadScoreClipboard (const juce::File& file);
    bool saveScoreClipboard (const juce::File& file);
    void showPasteModify();
    bool replaceNoteWithCopy (bool keepTargetColour);
    bool pasteScoreAtTime (guerrero::VoiceId voice, guerrero::RationalBeatTime start,
                           std::optional<int> pitch, guerrero::RationalBeatTime scale,
                           bool retrograde, bool invert, std::optional<guerrero::EventId> replaced,
                           std::optional<guerrero::MaterialId> colour);
    bool pasteScoreAtSlot (guerrero::VoiceId voice, std::uint32_t slot,
                           std::optional<int> pitch, guerrero::RationalBeatTime scale = {1, 1},
                           bool retrograde = false, bool invert = false);
    void removeSelectedFirstLayerEvents();
    void clearFirstLayerEvents();
    void deleteVoice (int voice);
    void previewSample();
    void removeSelectedSegment();
    bool makeSample (guerrero::Segmentation& sample);
    void encapsulateArea (bool instant);
    bool recordDocumentChange (const juce::String& label);
    void syncDocumentViews (bool clearPreview, bool reopenStation = false);
    struct ScoreLayerControl
    {
        juce::ToggleButton CompositionLabComponent::*button;
        void (ScoreView::*setter) (bool);
        bool enabledByDefault;
        int width;
        bool firstRow;
        const char* shown;
        const char* hidden;
    };
    static const std::vector<ScoreLayerControl>& scoreLayerControls();
    void refreshAfterHistory (const juce::String& message);
    void syncHistoryButtons();
    bool isPlaybackActive() const;
    void layoutTabPages();

    // The whole laboratory lives in a vertical viewport so a short window
    // scrolls its content instead of hiding controls; the grid and the tab
    // panel are children of labContent like the header rows.
    juce::Component labContent;
    juce::Viewport labViewport;

    juce::Label title;
    juce::TextButton newButton {"New composition"};
    juce::TextButton loadButton {"Load document..."};
    juce::TextButton importMidiButton {"Import MIDI..."};
    juce::TextButton exportButton {"Export MusicXML..."};
    juce::TextButton saveButton {"Save document..."};
    juce::TextButton playButton {"Play"};
    juce::TextButton tabsViewButton {"Tabs"};
    juce::Slider playheadSlider;
    juce::Label playheadLabel;
    juce::TextButton undoButton {"Undo"};
    juce::TextButton redoButton {"Redo"};
    juce::TextButton takeSampleButton {"Take sample"};
    juce::TextButton encapsulateAreaButton {"Encapsulate delimiting area"};
    juce::TextButton instantEncapsulateButton {"Instant encapsulate"};
    juce::ToggleButton encapsulateSecondLayerButton {"Second layer encapsulates"};
    juce::TextButton dumpButton {"Dump to second layer"};
    juce::TextButton undoPouredButton {"Undo poured"};
    juce::TextButton previewButton {"Preview"};
    juce::TextButton removeSegmentButton {"Remove"};
    juce::TextButton deleteEventButton {"Delete event"};
    juce::TextButton makeGraceButton {"Make grace note"};
    juce::TextButton eraserButton {"Eraser..."};
    juce::TextButton setMaterialButton {"Set material..."};
    juce::TextButton setFlavourButton {"Set flavour..."};
    static constexpr auto expressionTooltip = "Assign dynamics, articulations or techniques, or hide repeated dynamics in the score selection";
    juce::TextButton editDynamicsButton {"Set dynamics..."};
    std::unique_ptr<juce::DocumentWindow> expressionPalette;
    juce::TextButton enharmonyButton {"Enharmony..."};
    juce::TextButton zoomTimeOutButton {"T -"};
    juce::TextButton zoomTimeInButton {"T +"};
    compositionlab::ui::LabNumberField positionVoiceField {
        "Voice", 1.0, (double) std::numeric_limits<int>::max(), 1.0, 0};
    compositionlab::ui::LabNumberField positionSlotField {
        "Slot", 1.0, (double) std::numeric_limits<std::uint32_t>::max(), 1.0, 0};
    juce::TextButton jumpSlotButton {"Go to slot"};
    juce::TextButton scoreMatrixButton {"Total matrix..."};
    juce::TextButton dynamicsMatrixButton {"Dynamics matrix..."};
    juce::TextButton polyphonyButton {"Polyphony..."};
    juce::TextButton pitchInformationButton {"Pitch information..."};
    juce::TextButton screenColourButton {"Screen colour..."};
    juce::TextButton firstMeasureButton {"First measure..."};
    juce::TextButton tempoMapButton {"Tempo map..."};
    juce::TextButton densityMapButton {"Density map..."};
    juce::TextButton insertSlotButton {"Insert note..."};
    juce::TextButton loadScoreClipboardButton {"Load for paste..."};
    juce::TextButton saveScoreClipboardButton {"Save copy..."};
    juce::TextButton clearScoreClipboardButton {"Clear copy"};
    juce::TextButton copyScoreButton {"Copy"};
    juce::TextButton pasteScoreButton {"Paste"};
    juce::TextButton pasteModifyButton {"Paste modify..."};
    std::vector<guerrero::MusicalEvent> copiedScoreEvents;
    std::uint64_t scoreClipboardRevision = 0;
    juce::TextButton zoomPitchOutButton {"P -"};
    juce::TextButton zoomPitchInButton {"P +"};
    juce::TextButton resetViewButton {"Reset view"};
    juce::TextButton jumpSectionButton {"Go to section..."};
    juce::TextButton rhythmGridButton {"Rhythm grid..."};
    juce::TextButton repeatNotesButton {"Repeat notes..."};
    juce::ComboBox startMeasureBox;
    juce::ComboBox endMeasureBox;
    juce::ComboBox slotBox;
    juce::ComboBox relationshipBox;
    juce::TextEditor sampleVoicesEditor;
    juce::Label eventsTitle;
    juce::ListBox eventsList;
    juce::TextButton removeFirstLayerButton {"Remove selected"};
    juce::TextButton clearFirstLayerButton {"Clear first layer"};
    FirstLayerListModel firstLayerListModel;
    juce::Label segmentsTitle;
    juce::ListBox segmentsList;
    std::vector<int> segmentEventCounts;
    juce::ToggleButton pitchBtn {"Pitch"};
    juce::ToggleButton dynamicsBtn {"Dynamics"};
    juce::ToggleButton materialsBtn {"Materials"};
    juce::ToggleButton measuresBtn {"Measures"};
    juce::ToggleButton massesBtn {"Masses"};
    juce::ToggleButton sectionsBtn {"Sections"};
    juce::ToggleButton densityBtn {"Density"};
    juce::ToggleButton architecturalPhrasesBtn {"Architectural phrases"};
    juce::ToggleButton articulationPhrasesBtn {"Articulation phrases"};
    juce::ToggleButton noteNamesBtn {"Note names"};
    juce::ToggleButton techniquesBtn {"Techniques"};
    juce::ToggleButton articulationsBtn {"Articulations"};
    juce::ToggleButton graceNotesBtn {"Grace notes"};
    juce::ToggleButton tupletsBtn {"Tuplets"};
    juce::ToggleButton tupletMeshBtn {"Tuplet mesh"};
    juce::ToggleButton staffBtn {"Voice staff"};
    juce::ToggleButton pointerPitchBtn {"Pointer pitch"};
    juce::ToggleButton bassClefBtn {"Bass clef"};
    juce::ToggleButton verticalStaffBtn {"Vertical staff"};
    juce::ToggleButton segmentsBtn {"Segments"};
    juce::ToggleButton tempiBtn {"Tempi"};
    juce::ToggleButton secondLayerBtn {"2nd layer"};
    juce::ComboBox voiceFilterBox;
    juce::ComboBox scoreSystemBox;
    juce::TextButton editSystemsButton { "Systems..." };
    juce::TextButton seeDataButton { "See data..." };
    std::uint32_t selectedSystemId = 0;
    juce::ComboBox colourBox;
    juce::TextButton editInstrumentsButton {juce::String (L"Instruments\u2026")};
    juce::TextButton redrawScoreButton {juce::String (L"Score view\u2026")};
    juce::ComboBox recentBox;
    juce::Label status;
    ScoreView scoreView;
    GeneratorLabPanel generatorPanel;
    ModulationPanel modulationPanel;
    ReductionPanel reductionPanel;
    Station3DPanel stationPanel;
    VoiceDashboardPanel voicePanel;
    CompositionTreePanel compositionTree;
    ExportPanel exportPanel;
    StartScreen startScreen;
    // One scrollable page per tab (vertical always, sideways when narrow),
    // declared before tabs so the tab component drops its pointers first.
    std::vector<std::unique_ptr<juce::Viewport>> tabViewports;
    LabTabs tabs { juce::TabbedButtonBar::TabsAtTop };
    bool tabsTakeOver = false;

    upic::GuerreroDocument* document = nullptr;
    std::unique_ptr<guerrero::Composition> tupletMeshPreview;
    bool workingTupletMesh = false;
    std::vector<int> filterVoices;
    std::vector<guerrero::RationalBeatTime> measureBeatStarts;
    juce::StringArray recentFiles;
    guerrero::Segmentation pendingSample;
    bool hasSample = false;
    std::unique_ptr<juce::FileChooser> fileChooser;
    std::unique_ptr<juce::FileChooser> exportChooser;
    std::unique_ptr<juce::FileChooser> saveChooser;
    std::unique_ptr<PlaybackEngine> playback;
    std::set<guerrero::MaterialId> mutedMaterials;
    std::set<guerrero::MaterialId> playbackMaterials() const;
    bool standalonePlayback = true;

    // P7: the application's look and feel, so a caption is one line in the
    // laboratory too, and the caption-tooltip rule, so a caption that does
    // not fit is in the tooltip here as well.
    upic::UpicLookAndFeel labLaf;
    upic::CaptionTooltipRule captionTooltips;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CompositionLabComponent)
};
