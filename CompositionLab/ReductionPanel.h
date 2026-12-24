#pragma once

// The reduction panel: voice condensation, region compression, basins and
// material migration over a selection. A preview is drawn over the score; Apply
// replaces the document's events and appends a provenance record. Undo restores
// both the events and the record list.

#include <JuceHeader.h>

#include "LabControls.h"
#include "guerrero/core/Modulation.h"
#include "guerrero/core/Types.h"
#include "guerrero/reduction/Reduction.h"

#include <functional>
#include <vector>

class ReductionPanel : public juce::Component
{
public:
    ReductionPanel();

    void setComposition (guerrero::Composition* composition);

    const std::vector<guerrero::MusicalEvent>* previewEvents() const;

    std::function<void()> onPreviewChanged;
    std::function<void (const juce::String&)> onDocumentChanged;

    void resized() override;
    void paint (juce::Graphics& g) override;

private:
    struct UndoEntry
    {
        std::vector<guerrero::MusicalEvent> events;
        std::size_t reductionCount = 0;
    };

    guerrero::ReductionKind selectedKind() const;
    void updateFields();
    bool commitFields (std::string& error);
    bool readSelection (guerrero::EventSelection& selection, bool requireRange,
                        std::string& error);
    guerrero::reduction::ReductionResult compute();
    guerrero::ReductionRecord makeRecord (
        const guerrero::reduction::ReductionResult& result);
    void preview();
    void apply();
    void undo();
    void clearPreview();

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
    compositionlab::ui::LabNumberField factorField {"Basins factor", 0.0, 1.0,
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
    juce::TextButton undoButton {"Undo last"};
    juce::TextButton clearButton {"Clear"};
    juce::Label status;

    guerrero::Composition* composition = nullptr;
    guerrero::reduction::ReductionResult previewResult;
    bool hasPreview = false;
    std::vector<UndoEntry> undoStack;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ReductionPanel)
};
