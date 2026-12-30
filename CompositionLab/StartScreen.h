#pragma once

// The lab's start screen: create a named composition with a tempo, an initial
// meter and an optional template, or open a recent document.

#include <JuceHeader.h>

#include "LabControls.h"
#include "StarterComposition.h"

#include <functional>

class StartScreen : public juce::Component
{
public:
    StartScreen();

    void setRecentFiles (const juce::StringArray& files);
    void setCanCancel (bool canCancel);

    std::function<void (const compositionlab::StarterOptions&)> onCreate;
    std::function<void()> onOpen;
    std::function<void()> onCancel;
    std::function<void (const juce::String&)> onOpenRecent;
    std::function<void()> onClearRecent;
    std::function<void()> onRemoveMissing;

    void paint (juce::Graphics& g) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress& key) override;

    void chooseTemplateForTest (int id) { templateField.setSelectedId (id, true); }
    void setNameForTest (const juce::String& name) { nameEditor.setText (name); }
    void setDenominatorForTest (double denominator) { denominatorField.setValue (denominator); }
    juce::String errorForTest() const { return error.getText(); }

private:
    void applyTemplate();
    void create();

    juce::Label title, subtitle;
    juce::Label nameLabel, meterLabel, templateLabel;
    juce::TextEditor nameEditor;
    compositionlab::ui::LabNumberField tempoField {"Tempo", 20.0, 400.0, 1.0,
                                                   2, "bpm"};
    compositionlab::ui::LabNumberField numeratorField {"", 1.0, 64.0, 1.0, 0};
    compositionlab::ui::LabNumberField denominatorField {"", 1.0, 64.0, 1.0, 0};
    compositionlab::ui::LabChoiceField templateField;
    juce::TextButton createButton {"Create"}, openButton {"Open document..."};
    juce::TextButton cancelButton {"Cancel"};
    juce::Label recentTitle, recentEmpty;
    juce::TextButton clearRecentButton {"Clear recent"};
    juce::TextButton removeMissingButton {"Remove missing"};
    juce::TextButton recentButtons[6];
    juce::StringArray recentPaths;
    juce::Label error;
    bool studyTemplate = false;
    bool canCancel = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StartScreen)
};
