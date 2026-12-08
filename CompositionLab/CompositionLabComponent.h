#pragma once

#include <JuceHeader.h>

#include "CompositionLabDocument.h"

// Phase 0 shell: load a composition document and run the scaffold generator.
// The score, generator lab, 3D station and reductions arrive in later phases.
class CompositionLabComponent : public juce::Component
{
public:
    CompositionLabComponent();

    void loadDocument (const juce::File& file);

    void resized() override;
    void paint (juce::Graphics& g) override;

private:
    void runScaffold();

    juce::Label title;
    juce::TextButton loadButton {"Load document..."};
    juce::TextButton scaffoldButton {"Run scaffold generator"};
    juce::TextEditor log;
    std::unique_ptr<juce::FileChooser> fileChooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CompositionLabComponent)
};
