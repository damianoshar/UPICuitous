#pragma once

// The modulation panel: apply an A3-family operation (transpose, invert,
// retrograde, scale, offset, dynamics, material) to a selection of the
// document's events. Applies immediately and keeps a session undo of the
// previous event list.

#include <JuceHeader.h>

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
    juce::ComboBox operationBox;
    juce::Label amountLabel;
    juce::TextEditor amountEditor;
    juce::Label centreLabel;
    juce::TextEditor centreEditor;
    juce::Label materialLabel;
    juce::TextEditor materialEditor;

    juce::Label selectionTitle;
    juce::Label voicesLabel;
    juce::TextEditor voicesEditor;
    juce::Label materialsLabel;
    juce::TextEditor materialsEditor;
    juce::Label fromLabel;
    juce::TextEditor fromEditor;
    juce::Label toLabel;
    juce::TextEditor toEditor;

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