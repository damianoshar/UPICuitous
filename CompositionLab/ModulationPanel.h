#pragma once

// The modulation panel: apply an A3-family operation (transpose, invert,
// retrograde, scale, offset, dynamics, material) to a selection of the
// document's events. Applies immediately and keeps a session undo of the
// previous event list.

#include <JuceHeader.h>

#include "LabControls.h"
#include "guerrero/core/Modulation.h"
#include "guerrero/core/Types.h"

#include <functional>
#include <vector>

class ModulationPanel : public juce::Component
{
public:
    ModulationPanel();

    void setComposition (guerrero::Composition* composition);

    std::function<void (const juce::String&)> onDocumentChanged;

    void resized() override;
    void paint (juce::Graphics& g) override;

private:
    void updateFields();
    void apply();
    void undo();
    bool readSelection (guerrero::EventSelection& selection);

    juce::Label title;
    compositionlab::ui::LabChoiceField operationField {"Operation"};
    compositionlab::ui::LabNumberField amountField {"Amount", -100000.0, 100000.0,
                                                    1.0, 2, "q.t."};
    compositionlab::ui::LabNumberField centreField {"Invert centre", 0.0, 240.0,
                                                    1.0, 0, "q.t."};
    compositionlab::ui::LabNumberField materialField {"Material", 0.0, 1000000.0,
                                                      1.0, 0};

    juce::Label selectionTitle;
    compositionlab::ui::LabListField voicesField {"Voices (empty = all)"};
    compositionlab::ui::LabListField materialsField {"Materials (empty = all)"};
    compositionlab::ui::LabNumberField fromField {"From beat", -100000.0, 100000.0,
                                                  1.0, 2, "beats"};
    compositionlab::ui::LabNumberField toField {"To beat", -100000.0, 100000.0,
                                                1.0, 2, "beats"};

    juce::TextButton applyButton {"Apply to document"};
    juce::TextButton undoButton {"Undo last"};
    juce::Label status;

    guerrero::Composition* composition = nullptr;
    struct UndoEntry
    {
        std::vector<guerrero::MusicalEvent> events;
        std::size_t modulationCount = 0;
    };
    std::vector<UndoEntry> undoStack;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ModulationPanel)
};
