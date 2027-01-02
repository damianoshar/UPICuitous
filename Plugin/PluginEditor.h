#pragma once
#include <JuceHeader.h>

class UpicuitousAudioProcessor;

// The window borrows the processor's lazily created editor content.
class UpicuitousAudioProcessorEditor : public juce::AudioProcessorEditor
{
public:
    explicit UpicuitousAudioProcessorEditor(UpicuitousAudioProcessor&);
    ~UpicuitousAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    UpicuitousAudioProcessor& processor;
    juce::Component& main;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(UpicuitousAudioProcessorEditor)
};
