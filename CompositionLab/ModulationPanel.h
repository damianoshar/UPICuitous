#pragma once

// The modulation panel: preview and apply an A3-family operation (transpose,
// invert, retrograde, scale, offset, dynamics, material, fractal) or the
// palette/random-weighted/spline-resample operations to a selection of the
// document's events. Changing a value refreshes the preview overlay without
// editing the document; Apply commits one document-history step and the
// panel's Undo button uses that shared history.

#include <JuceHeader.h>

#include "LabControls.h"
#include "guerrero/core/Modulation.h"
#include "guerrero/core/Types.h"

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

class ModulationPanel : public juce::Component
{
public:
    ModulationPanel();

    void setComposition (guerrero::Composition* composition);

    const std::vector<guerrero::MusicalEvent>* previewEvents() const;
    std::size_t previewAffectedCount() const noexcept;
    bool hasPreview() const noexcept { return previewActive; }

    // A document change from another panel or the history clears the overlay
    // without touching this panel's status line.
    void discardPreview();

    std::function<std::vector<guerrero::EventId>()> getSelectedPrimaryIds;
    std::function<void (const std::vector<guerrero::EventId>&)> onTintChanged;
    std::function<void()> onPreviewChanged;
    std::function<void (const juce::String&)> onDocumentChanged;
    std::function<void()> onUndoRequested;

    // Headless checks drive the same controls the UI uses.
    bool setOperationForTest (int kindIndex);
    juce::StringArray enabledOperationFieldsForTest() const;
    bool setAmountForTest (double value, bool flush = true);
    bool setCentreForTest (double value, bool flush = true);
    bool setEndCentreForTest (double value, bool flush = true);
    bool setMaterialForTest (double value, bool flush = true);
    bool setVoicesForTest (const juce::StringArray& items, bool flush = true);
    bool setMaterialsForTest (const juce::StringArray& items, bool flush = true);
    bool setBeatRangeForTest (double fromBeat, double toBeat, bool flush = true);
    bool clearBeatRangeForTest (bool flush = true);
    bool setPaletteForTest (const juce::StringArray& items, bool flush = true);
    bool setSwatchForTest (int material, bool flush = true);
    bool setSeedForTest (double seed, bool flush = true);
    bool setWeightForTest (double weight, bool flush = true);
    bool setResampleStepsForTest (double steps, bool flush = true);
    bool setSplineKindForTest (int index, bool flush = true);
    bool setTensionForTest (double tension, bool flush = true);
    double materialForTest() const { return materialField.getValue(); }
    void flushPreviewForTest() { previewScheduler.flush(); }
    bool isPreviewPendingForTest() const { return previewScheduler.isPending(); }
    void applyForTest() { apply(); }
    bool replayForTest (std::uint32_t recordId, const juce::File& originalScore)
    {
        return replay (recordId, originalScore);
    }
    void cancelPreviewForTest() { cancelPreview(); }
    void pressUndoForTest() { undo(); }
    juce::String statusTextForTest() const { return status.getText(); }

    void resized() override;
    void paint (juce::Graphics& g) override;

private:
    void setTint (std::vector<guerrero::EventId> ids);
    void updateFields();
    void refreshSwatches();
    void selectSwatch (int material);
    void requestPreview();
    void refreshPreviewNow();
    void notifyPreviewChanged();
    bool prepareOperation (guerrero::ModulationSpec& spec,
                           guerrero::EventSelection& selection,
                           juce::String& error);
    bool readSelection (guerrero::EventSelection& selection,
                        juce::String& error);
    void apply();
    void chooseSavedModulation();
    void chooseOriginalScore (std::uint32_t recordId);
    bool replay (std::uint32_t recordId, const juce::File& originalScore);
    void cancelPreview();
    void undo();

    juce::Label title;
    compositionlab::ui::LabChoiceField operationField {"Operation"};
    compositionlab::ui::LabNumberField amountField {"Amount", -100000.0, 100000.0,
                                                    1.0, 2, "q.t."};
    compositionlab::ui::LabNumberField centreField {"Invert centre", 0.0, 240.0,
                                                    1.0, 0, "q.t."};
    compositionlab::ui::LabNumberField endCentreField {"Axis end pitch", 0.0, 127.0,
                                                       1.0, 0, "q.t."};
    compositionlab::ui::LabNumberField materialField {"Material", 0.0, 1000000.0,
                                                      1.0, 0};

    juce::Label paletteLabel;
    juce::TextButton swatchButtons[6];
    compositionlab::ui::LabListField paletteField {"Material palette (cycle)"};
    compositionlab::ui::LabNumberField seedField {"Seed", 0.0, 9.0e15, 1.0, 0};
    compositionlab::ui::LabNumberField weightField {"Weight", 0.0, 10.0, 0.1, 2};
    compositionlab::ui::LabNumberField resampleStepsField {"Resample steps", 2.0,
                                                           256.0, 1.0, 0,
                                                           "steps"};
    compositionlab::ui::LabChoiceField splineField {"Spline"};
    compositionlab::ui::LabNumberField tensionField {"Tension", 0.0, 1.0, 0.05,
                                                     2};

    juce::Label selectionTitle;
    juce::TextButton tintButton {"Tint selection"};
    juce::TextButton clearTintButton {"Clear tint"};
    std::vector<guerrero::EventId> tintIds;
    compositionlab::ui::LabListField voicesField {"Voices (empty = all)"};
    compositionlab::ui::LabListField materialsField {"Materials (empty = all)"};
    compositionlab::ui::LabNumberField fromField {"From beat", -100000.0, 100000.0,
                                                  1.0, 2, "beats"};
    compositionlab::ui::LabNumberField toField {"To beat", -100000.0, 100000.0,
                                                1.0, 2, "beats"};

    juce::TextButton applyButton {"Apply to document"};
    juce::TextButton replayButton {"Replay saved modulation"};
    juce::TextButton cancelButton {"Cancel"};
    juce::TextButton undoButton {"Undo"};
    juce::Label status;

    guerrero::Composition* composition = nullptr;
    guerrero::ModulationResult previewResult;
    bool previewActive = false;
    bool showingReplay = false;
    std::uint64_t documentContext = 0;
    std::unique_ptr<juce::FileChooser> replayFileChooser;
    compositionlab::ui::LabPreviewScheduler previewScheduler;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ModulationPanel)
};
