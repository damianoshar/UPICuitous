#pragma once

// The reduction panel: voice condensation, region compression, basins and
// material migration over a selection. Changing a value refreshes the preview
// overlay automatically; Apply replaces the document's events and appends a
// provenance record as one shared-history step. Undo uses that history.

#include <JuceHeader.h>

#include "LabControls.h"
#include "guerrero/core/Modulation.h"
#include "guerrero/core/Types.h"
#include "guerrero/geometry/Geometry3D.h"
#include "guerrero/reduction/Reduction.h"

#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <vector>

class ReductionPanel : public juce::Component
{
public:
    ReductionPanel();

    void setComposition (guerrero::Composition* composition);

    const std::vector<guerrero::MusicalEvent>* previewEvents() const;
    std::size_t previewAffectedCount() const noexcept;
    bool hasPreview() const noexcept { return previewActive; }

    // A document change from another panel or the history clears the overlay
    // without touching this panel's status line.
    void discardPreview();

    std::function<void()> onPreviewChanged;
    std::function<void (const juce::String&)> onDocumentChanged;
    std::function<void()> onUndoRequested;
    std::function<std::vector<guerrero::MusicalEvent>()> getScoreCopy;
    std::function<void (std::vector<guerrero::MusicalEvent>)> onCopyForPaste;

    // Headless checks drive the same controls the UI uses.
    bool setOperationForTest (int operationId, bool flush = true);
    juce::StringArray enabledOperationFieldsForTest() const;
    bool setNumberForTest (const juce::String& key, double value,
                           bool flush = true);
    bool setToggleForTest (const juce::String& key, bool value,
                           bool flush = true);
    bool setVoicesForTest (const juce::StringArray& items, bool flush = true);
    bool setMaterialsForTest (const juce::StringArray& items, bool flush = true);
    bool clearBeatRangeForTest (bool flush = true);
    void flushPreviewForTest() { previewScheduler.flush(); }
    bool isPreviewPendingForTest() const { return previewScheduler.isPending(); }
    void applyForTest() { apply(); }
    void cancelPreviewForTest() { clearPreview(); }
    void pressUndoForTest() { undo(); }
    bool importScoreCopyForTest() { return importScoreCopy(); }
    bool copyBasinsForPasteForTest() { return copyBasinsForPaste(); }
    bool importGuideForTest() { return importGuide(); }
    bool loadGuideFileForTest (const juce::File& file) { return loadBasinsFile (file, true); }
    bool loadBasinsSourceForTest (const juce::File& file) { return loadBasinsFile (file, false); }
    bool saveBasinsFileForTest (const juce::File& file) { return saveBasinsFile (file); }
    bool pourIntoGuideForTest() { return pourIntoGuide(); }
    void showGuideForTest (bool show) { showGuideToggle.setToggleState (show, juce::sendNotificationSync); }
    juce::String statusTextForTest() const { return status.getText(); }

    void resized() override;
    void paint (juce::Graphics& g) override;

private:
    guerrero::ReductionKind selectedKind() const;
    void updateFields();
    bool commitFields (std::string& error);
    bool readSelection (guerrero::EventSelection& selection, bool requireRange,
                        std::string& error);
    guerrero::reduction::ReductionResult compute();
    guerrero::ReductionRecord makeRecord (
        const guerrero::reduction::ReductionResult& result);
    void requestPreview();
    void refreshPreviewNow();
    void notifyPreviewChanged();
    void preview();
    void apply();
    void undo();
    void clearPreview();
    bool importScoreCopy();
    bool copyBasinsForPaste();
    bool importGuide();
    void chooseBasinsFile (bool guide);
    bool loadBasinsFile (const juce::File& file, bool guide);
    void chooseBasinsExport();
    bool saveBasinsFile (const juce::File& file);
    void setBasinsSource (std::vector<guerrero::MusicalEvent> events);
    void setGuide (std::vector<guerrero::MusicalEvent> events);
    bool pourIntoGuide();

    juce::Label title;
    compositionlab::ui::LabChoiceField operationField {"Operation"};
    compositionlab::ui::LabNumberField targetVoicesField {"Target voices", 1.0,
                                                          128.0, 1.0, 0};
    compositionlab::ui::LabNumberField maxPolyphonyField {"Max polyphony",
                                                          0.0, 128.0, 1.0, 0};
    compositionlab::ui::LabNumberField destinationStartField {
        "Destination start", -100000.0, 100000.0, 0.25, 2, "beats"};
    compositionlab::ui::LabNumberField destinationDurationField {
        "Destination duration", 0.0, 100000.0, 0.25, 2, "beats"};
    compositionlab::ui::LabNumberField destinationVoiceField {
        "Destination voice", 1.0, (double) std::numeric_limits<int>::max(), 1.0, 0};
    compositionlab::ui::LabNumberField factorField {"Basins factor", 0.01, 1.0,
                                                    0.01, 2};
    compositionlab::ui::LabNumberField attractionBeatsField {
        "Attraction beats", 0.0, 100000.0, 0.25, 2, "beats"};
    compositionlab::ui::LabNumberField attractionSemitonesField {
        "Attraction semitones", 0.0, 100000.0, 0.5, 2, "st"};
    compositionlab::ui::LabNumberField attractionForceField {
        "Attraction force", 0.0, 1.0, 0.05, 2};
    juce::ToggleButton preserveVoicesToggle {"Keep source voices"};
    juce::ToggleButton removeSourceToggle {"Remove the source"};
    juce::ToggleButton remapVoicesToggle {"Remap voices 1..N"};

    juce::Label selectionTitle;
    compositionlab::ui::LabListField voicesField {"Voices (empty = all)"};
    compositionlab::ui::LabListField materialsField {"Materials (empty = all)"};
    compositionlab::ui::LabNumberField fromField {"Source from beat",
                                                  -100000.0, 100000.0, 0.25, 2,
                                                  "beats"};
    compositionlab::ui::LabNumberField toField {"Source to beat",
                                                -100000.0, 100000.0, 0.25, 2,
                                                "beats"};

    juce::TextButton previewButton {"Preview"};
    juce::TextButton applyButton {"Apply"};
    juce::TextButton undoButton {"Undo"};
    juce::TextButton clearButton {"Cancel"};
    juce::TextButton importScoreCopyButton {"Import score copy"};
    juce::TextButton useWholeScoreButton {"Use whole score"};
    juce::TextButton copyBasinsButton {"Copy for paste"};
    juce::TextButton importBasinsFileButton {"3D source…"};
    juce::TextButton exportBasinsFileButton {"Save 3D…"};
    juce::TextButton importGuideButton {"Import guide"};
    juce::TextButton pourIntoGuideButton {"Pour into guide"};
    juce::ToggleButton showGuideToggle {"Guide only"};
    juce::TextButton importGuideFileButton {"3D guide…"};
    juce::Label status;

    guerrero::Composition* composition = nullptr;
    std::vector<guerrero::MusicalEvent> basinsSource;
    std::vector<guerrero::MusicalEvent> basinsGuide;
    std::vector<guerrero::geometry::Point3> basinsSourcePoints;
    std::unique_ptr<juce::FileChooser> basinsChooser;
    guerrero::reduction::ReductionResult previewResult;
    bool previewActive = false;
    compositionlab::ui::LabPreviewScheduler previewScheduler;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ReductionPanel)
};
