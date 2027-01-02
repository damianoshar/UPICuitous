#pragma once

// The 3D station panel: import a passage, transform it in 3D, inspect the
// coordinates and project it back into a valid score region. Changing the
// transform, a mathematical extra or a projection setting refreshes the
// preview overlay without editing the document; Send to document commits one
// shared-history step and Undo uses that history. The station file is
// saved/loaded through the engine's versioned format.

#include <JuceHeader.h>

#include "LabControls.h"
#include "Station3DView.h"
#include "guerrero/core/Types.h"
#include "guerrero/geometry/Station3D.h"

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

class Station3DPanel : public juce::Component
{
public:
    static constexpr int minimumContentHeight = 1710;
    Station3DPanel();

    void setComposition (guerrero::Composition* composition, bool reopen = false);
    void importCurrentSelection();
    const std::vector<guerrero::MusicalEvent>* previewEvents() const;
    bool hasPreview() const noexcept { return previewActive; }
    std::size_t previewEventCount() const noexcept
    {
        return previewActive ? previewResult.events.size() : 0;
    }
    int previewDroppedCount() const noexcept
    {
        return previewActive ? previewResult.dropped : 0;
    }
    bool isPreviewPending() const noexcept { return previewScheduler.isPending(); }

    // A document change from another panel or the history clears the overlay
    // without touching this panel's status line.
    void discardPreview();

    void applyGolden();
    void applyPlastic();
    void applyToroidal();
    void applyPerspectiveExtra();
    void importGeometryFile (bool openMusic = false);
    void loadGeometryPoints (const std::vector<guerrero::geometry::Point3>& points,
                             const juce::String& source,
                             const std::vector<guerrero::VoiceId>& pointVoices = {},
                             const std::vector<guerrero::MaterialId>& pointMaterials = {});
    void exportGeometryFile (bool openMusic = false);

    std::function<void()> onPreviewChanged;
    std::function<const std::vector<guerrero::MusicalEvent>&()> scoreEventsForImport;
    std::function<std::vector<guerrero::MusicalEvent>()> selectedScoreEventsForImport;
    std::function<juce::String (std::vector<guerrero::MusicalEvent>&)> prepareScoreTiming;
    std::function<void (const juce::String&)> onDocumentChanged;
    std::function<bool (std::shared_ptr<const guerrero::station::Workspace>, std::string&)> onWorkspaceChange;
    std::function<void (const std::vector<guerrero::MusicalEvent>&)> onCopyForPaste;
    std::function<void()> onUndoRequested;

    // Headless checks drive the same controls the UI uses.
    bool setNumberForTest (const juce::String& key, double value,
                           bool flush = true);
    bool setToggleForTest (const juce::String& key, bool value,
                           bool flush = true);
    bool setSelectionListsForTest (const juce::StringArray& voices,
                                   const juce::StringArray& materials);
    bool setSelectionRangeForTest (double fromBeat, double toBeat);
    bool clearSelectionRangeForTest();
    bool setFilterListsForTest (const juce::StringArray& voices,
                                const juce::StringArray& materials,
                                bool flush = true);
    bool setOptionalNumberForTest (const juce::String& key,
                                   std::optional<double> value,
                                   bool flush = true);
    bool setViewChoiceForTest (const juce::String& key,
                               const juce::String& text);
    bool setViewAngleForTest (const juce::String& key, double value);
    void resetViewForTest() { resetView(); }
    Station3DView& viewForTest() noexcept { return view; }
    const Station3DView& viewForTest() const noexcept { return view; }
    int displayedPointCountForTest() const noexcept
    {
        return (int) model.points.size();
    }
    int basePointCountForTest() const noexcept
    {
        return (int) baseModel.points.size();
    }
    int directTextEditorCountForTest() const;
    const guerrero::station::PolyphonyReport& polyphonyReportForTest() const noexcept
    {
        return polyphonyReport;
    }
    bool isPolyphonyWarningArmedForTest() const noexcept
    {
        return polyphonyOverrideArmed;
    }
    double getNumberForTest (const juce::String& key) const;
    bool importSelectionForTest() { importPassage(); return hasModel; }
    bool importCollForTest (const juce::File& file) { return readStationFile (file, true); }
    bool exportCollForTest (const juce::File& file, bool extended)
    {
        return writeStationFile (file, extended ? SaveFormat::CollWithPolyphony : SaveFormat::Coll);
    }
    bool importObjectForTest (const juce::File& file) { return loadGeometryFile (file); }
    bool exportObjectForTest (const juce::File& file) { return writeGeometryFile (file); }
    bool rotateAboutAxisForTest (guerrero::geometry::Point3 pivot, guerrero::geometry::Point3 unit, double degrees,
                                 double step = 0, guerrero::geometry::Point3 shift = {})
    {
        return rotateAboutAxis (pivot, unit, degrees, step, shift);
    }
    bool roundOffForTest (const juce::String& steps) { return roundOff (steps); }
    bool scaleAxesForTest (guerrero::geometry::Point3 factors) { return scaleAxes (factors); }
    bool changePointColourForTest (guerrero::MaterialId material) { return changePointColour (material); }
    void previewBackForTest() { previewBack(); }
    void flushPreviewForTest() { previewScheduler.flush(); }
    void sendToDocumentForTest() { sendToDocument(); }
    bool copyForPasteForTest() { return copyForPaste(); }
    bool keepWorkspaceForTest() { return keepWorkspace(); }
    void removeWorkspaceForTest() { removeWorkspace(); }
    void pressUndoForTest() { undo(); }
    void cancelPreviewForTest() { cancelPreview(); }
    juce::String statusTextForTest() const { return status.getText(); }
    juce::Component& tagLegendForTest() { return legend; }
    bool tagLegendVisibleForTest() const { return legendScroll.isVisible(); }
    juce::String pointReadoutForTest() const { return pointReadout.getText(); }

    void resized() override;
    void paint (juce::Graphics& g) override;

private:
    void importPassage();
    void drawModel();
    void importScoreEvents (const std::vector<guerrero::MusicalEvent>& source,
                            const guerrero::station::StationSelection& selection);
    void loadFile (bool collOnly = false);
    bool loadGeometryFile (const juce::File& file);
    bool writeGeometryFile (const juce::File& file);
    enum class SaveFormat { Native, Coll, CollWithPolyphony };
    void saveFile (SaveFormat format = SaveFormat::Native);
    bool readStationFile (const juce::File& file, bool collOnly);
    bool writeStationFile (const juce::File& file, SaveFormat format);
    bool applyTransform();
    bool refreshModelFromTransform (std::string& error);
    guerrero::station::StationModel transformedModel() const;
    guerrero::geometry::Transform3D modelTransform() const;
    bool showFilteredModel (const guerrero::station::StationModel& candidate, std::string& error);
    bool showFilteredModel (const guerrero::station::StationModel& candidate,
                            const guerrero::station::StationFilter& filter, std::string& error);
    void choosePointColour();
    bool changePointColour (guerrero::MaterialId material);
    bool findFilteredPoints (const guerrero::station::StationModel& candidate,
                             guerrero::station::StationFilter& filter, std::vector<std::size_t>& indices,
                             std::string& error);
    void removeFilteredPoints();
    void chooseRotationAxis();
    bool rotateAboutAxis (guerrero::geometry::Point3 pivot, guerrero::geometry::Point3 direction, double degrees,
                          double step, guerrero::geometry::Point3 shift);
    void invertDynamics();
    void chooseAxisScale();
    bool scaleAxes (guerrero::geometry::Point3 factors);
    void chooseRounding();
    bool roundOff (const juce::String& steps);
    bool commitGeometry (guerrero::station::StationModel candidate, const juce::String& label, bool clearFilters = false);
    void rememberModelEdit (const guerrero::station::StationFilter& filter);
    void undoModelEdit();
    void restoreModelControls (const guerrero::station::Workspace& workspace);
    void resetFilters();
    bool buildFilter (guerrero::station::StationFilter& filter,
                      std::string& error);
    void onFilterChanged();
    void applyAxisViewChoice();
    void applyColourModeChoice();
    void applyTracerChoice();
    void resetView();
    void centre();
    void resetTransform();
    void rememberPrimalModel();
    void retrievePrimalModel();
    void requestPreview();
    void refreshPreviewNow();
    void notifyPreviewChanged();
    void previewBack();
    void sendToDocument();
    bool copyForPaste();
    bool keepWorkspace();
    void removeWorkspace();
    void restoreWorkspace();
    void setProjection (const guerrero::station::ProjectionOptions& projection);
    void updateProjectionControls();
    void cancelPreview();
    void undo();
    void updateInfo();
    void updateLegend();
    void showModelInformation();
    bool buildSelection (guerrero::station::StationSelection& selection,
                         std::string& error);
    bool commitProjectionFields (std::string& error);
    guerrero::station::ProjectionOptions projectionOptions() const;

    juce::Label title;
    Station3DView view;
    struct TagLegend final : juce::Component
    {
        void paint (juce::Graphics&) override;
        void fitWidth (int width);
        Station3DView::ColourMode mode = Station3DView::ColourMode::Voice;
        std::vector<std::uint32_t> ids;
        std::vector<int> counts;
        int columns = 16;
    };
    TagLegend legend;
    juce::Viewport legendScroll;
    juce::Label legendTitle;
    juce::Label info;
    juce::TextButton modelInformationButton {"Information..."};
    juce::Label pointReadout;

    juce::Label selectionTitle;
    compositionlab::ui::LabListField voicesField {"Voices (empty = all)"};
    compositionlab::ui::LabListField materialsField {"Materials (empty = all)"};
    compositionlab::ui::LabNumberField fromField {"From beat", -100000.0, 100000.0,
                                                  0.25, 2, "beats"};
    compositionlab::ui::LabNumberField toField {"To beat", -100000.0, 100000.0,
                                                0.25, 2, "beats"};

    juce::Label filterTitle;
    compositionlab::ui::LabListField filterVoicesField {"Filter voices (empty = all)"};
    compositionlab::ui::LabListField filterMaterialsField {"Filter materials (empty = all)"};
    compositionlab::ui::LabNumberField colourField {"Colour", 0.0, 255.0, 1.0, 0};
    compositionlab::ui::LabNumberField zoneMinXField {"Zone X min", -100000.0,
                                                      100000.0, 0.25, 2, "beats"};
    compositionlab::ui::LabNumberField zoneMaxXField {"Zone X max", -100000.0,
                                                      100000.0, 0.25, 2, "beats"};
    compositionlab::ui::LabNumberField zoneMinYField {"Zone Y min", -100000.0,
                                                      100000.0, 1.0, 1, "q.t."};
    compositionlab::ui::LabNumberField zoneMaxYField {"Zone Y max", -100000.0,
                                                      100000.0, 1.0, 1, "q.t."};
    compositionlab::ui::LabNumberField zoneMinZField {"Zone Z min", -100000.0,
                                                      100000.0, 0.05, 2};
    compositionlab::ui::LabNumberField zoneMaxZField {"Zone Z max", -100000.0,
                                                      100000.0, 0.05, 2};

    juce::Label viewTitle;
    compositionlab::ui::LabChoiceField axisViewChoice {"View axis"};
    compositionlab::ui::LabNumberField viewYawField {"View yaw", -180.0, 180.0,
                                                     5.0, 1, "deg"};
    compositionlab::ui::LabNumberField viewPitchField {"View pitch", -90.0, 90.0,
                                                       5.0, 1, "deg"};
    compositionlab::ui::LabChoiceField colourModeChoice {"Colour by"};
    compositionlab::ui::LabChoiceField tracerChoice {"Tracers"};
    juce::TextButton resetViewButton {"Reset view"};

    juce::Label transformTitle;
    compositionlab::ui::LabNumberField rotationStepField {"Rotation step", 0.01, 360.0, 1.0, 2, "deg"};
    compositionlab::ui::LabNumberField rotXField {"Rot X", -360.0, 360.0, 5.0,
                                                  2, "deg"};
    compositionlab::ui::LabNumberField rotYField {"Rot Y", -360.0, 360.0, 5.0,
                                                  2, "deg"};
    compositionlab::ui::LabNumberField rotZField {"Rot Z", -360.0, 360.0, 5.0,
                                                  2, "deg"};
    compositionlab::ui::LabNumberField scaleField {"Scale", 0.01, 1000.0, 0.1,
                                                   3};
    compositionlab::ui::LabNumberField moveStepField {"Move step", 0.01, 100000.0, 1.0, 2};
    compositionlab::ui::LabNumberField moveXField {"Move X", -100000.0, 100000.0,
                                                   1.0, 2};
    compositionlab::ui::LabNumberField moveYField {"Move Y", -100000.0, 100000.0,
                                                   1.0, 2};
    compositionlab::ui::LabNumberField moveZField {"Move Z", -100000.0, 100000.0,
                                                   1.0, 2};

    juce::Label extrasTitle;
    juce::TextButton roundButton {"Round off..."};
    juce::TextButton goldenButton {"Golden"};
    juce::TextButton plasticButton {"Plastic"};
    juce::TextButton toroidalButton {"Toroidal"};
    juce::TextButton perspectiveButton {"Apply perspective"};
    juce::ToggleButton perspectiveViewToggle {"Perspective view"};
    juce::TextButton rotationAxisButton {"Rotate about axis..."};
    juce::TextButton invertDynamicsButton {"Invert dynamics"};
    juce::TextButton scaleAxesButton {"Scale X/Y/Z..."};
    std::optional<Station3DView::RotationAxis> lastRotationAxis;
    double lastRotationAngle = 90.0;
    compositionlab::ui::LabNumberField perspectiveField {"Perspective", 0.0, 1.0,
                                                         0.05, 2};

    juce::Label projectionTitle;
    compositionlab::ui::LabNumberField beatMinField {"Beat min", -100000.0,
                                                     100000.0, 0.25, 2, "beats"};
    compositionlab::ui::LabNumberField beatMaxField {"Beat max", -100000.0,
                                                     100000.0, 0.25, 2, "beats"};
    compositionlab::ui::LabNumberField pitchMinField {"Pitch min", 0.0, 240.0,
                                                      1.0, 0, "q.t."};
    compositionlab::ui::LabNumberField pitchMaxField {"Pitch max", 0.0, 240.0,
                                                      1.0, 0, "q.t."};
    compositionlab::ui::LabNumberField onsetGridField {"Onset grid", 1.0,
        guerrero::station::kMaxOnsetGridTicks, 1.0, 0, "ticks"};
    juce::ToggleButton compressToggle {"Compress out of range"};
    juce::ToggleButton preserveTimeToggle {"Keep X timing"};
    juce::ToggleButton scaleDurationsToggle {"Scale durations"};
    juce::ToggleButton splitVoicesToggle {"Split voices"};
    juce::ToggleButton joinChordsToggle {"Join coincident pitches"};
    juce::ToggleButton axesToggle {"Axes"};
    juce::ToggleButton gridToggle {"Grid"};
    juce::ToggleButton projectPerspectiveToggle {"Perspective on transfer"};
    juce::ToggleButton oneTickDurationsToggle {"One-tick durations"};
    compositionlab::ui::LabChoiceField pitchReadingChoice {"Score reading"};

    juce::TextButton importButton {"Import passage"};
    juce::TextButton importSelectionButton {"From score selection"};
    juce::ToggleButton traceLevelsToggle {"Trace sustained levels"};
    juce::TextButton drawModelButton {"Draw model..."};
    juce::TextButton loadButton {"Load file..."};
    juce::TextButton saveButton {"Save file..."};
    juce::TextButton geometryButton {"3D file..."};
    juce::TextButton centreButton {"Centre"};
    juce::TextButton resetButton {"Reset transform"};
    juce::TextButton retrievePrimalButton {"Retrieve primal"};
    juce::TextButton pointColourButton {"Point colour..."};
    juce::TextButton removePointsButton {"Remove filtered points"};
    juce::TextButton previewButton {"Preview back"};
    juce::TextButton sendButton {"Send to document"};
    juce::TextButton copyForPasteButton {"Copy for paste"};
    juce::TextButton keepWorkspaceButton {"Keep with score"};
    juce::TextButton undoButton {"Undo"};
    juce::TextButton undoModelButton {"Undo model edit"};
    juce::TextButton cancelButton {"Cancel"};
    juce::Label status;

    guerrero::Composition* composition = nullptr;
    std::shared_ptr<const guerrero::station::Workspace> savedWorkspace;
    std::optional<guerrero::station::Workspace> priorModel;
    guerrero::station::StationModel baseModel;
    guerrero::station::StationModel primalModel;
    guerrero::station::StationModel model;
    bool hasModel = false;
    guerrero::station::ProjectionResult previewResult;
    bool previewActive = false;
    bool previewValid = false;
    bool suppressCallbacks = false;
    bool polyphonyOverrideArmed = false;
    guerrero::station::PolyphonyReport polyphonyReport;
    compositionlab::ui::LabPreviewScheduler previewScheduler;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Station3DPanel)
};
