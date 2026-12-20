#pragma once

// The lab's start screen: create a named composition with a tempo, an initial
// meter and an optional template, or open a recent document.

#include <JuceHeader.h>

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

private:
    void applyTemplate();
    void create();

    juce::Label title, subtitle;
    juce::Label nameLabel, tempoLabel, meterLabel, templateLabel;
    juce::TextEditor nameEditor, tempoEditor;
    juce::TextEditor numeratorEditor, denominatorEditor;
    juce::ComboBox templateBox;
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