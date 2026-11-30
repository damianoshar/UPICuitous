#pragma once
#include <JuceHeader.h>

class UpicuitousAudioProcessor;

//==============================================================================
// Hosts the processor-owned session component (v1.11). The app layout is
// fully responsive, so the editor is resizable (640x400 up to 4096x2400, the
// sizes verified for the stand-alone app).
//
// R7.1: the editor attaches the component the processor's session exposes;
// it does not include or name the desktop shell.
//==============================================================================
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
