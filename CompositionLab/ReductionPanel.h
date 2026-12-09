#pragma once

// The reduction panel: voice condensation, region compression, basins and
// material migration over a selection. A preview is drawn over the score; Apply
// replaces the document's events and appends a provenance record. Undo restores
// both the events and the record list.

#include <JuceHeader.h>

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
    bool readSelection (guerrero::EventSelection& selection, bool requireRange,
                        std::string& error) const;
    guerrero::reduction::ReductionResult compute();
    guerrero::ReductionRecord makeRecord (
        const guerrero::reduction::ReductionResult& result) const;
    void preview();
    void apply();
    void undo();
    void clearPreview();

    juce::Label title;
    juce::ComboBox operationBox;
    juce::Label targetVoicesLabel;
    juce::TextEditor targetVoicesEditor;
    juce::Label maxPolyphonyLabel;
    juce::TextEditor maxPolyphonyEditor;
    juce::Label destinationStartLabel;
    juce::TextEditor destinationStartEditor;
    juce::Label destinationDurationLabel;
    juce::TextEditor destinationDurationEditor;
    juce::Label factorLabel;
    juce::TextEditor factorEditor;
    juce::Label attractionBeatsLabel;
    juce::TextEditor attractionBeatsEditor;
    juce::Label attractionSemitonesLabel;
    juce::TextEditor attractionSemitonesEditor;
    juce::Label attractionForceLabel;
    juce::TextEditor attractionForceEditor;
    juce::ToggleButton preserveVoicesToggle {"Keep source voices"};
    juce::ToggleButton removeSourceToggle {"Remove the source"};
    juce::ToggleButton remapVoicesToggle {"Remap voices 1..N"};

    juce::Label selectionTitle;
    juce::Label voicesLabel;
    juce::TextEditor voicesEditor;
    juce::Label materialsLabel;
    juce::TextEditor materialsEditor;
    juce::Label fromLabel;
    juce::TextEditor fromEditor;
    juce::Label toLabel;
    juce::TextEditor toEditor;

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