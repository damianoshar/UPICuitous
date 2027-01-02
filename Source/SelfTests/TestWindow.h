#pragma once
#include <JuceHeader.h>
#include <memory>

namespace upic
{
    // Exercise the real component tree without exposing the shell's layout
    // or its private test accessors to the visual suites.
    std::unique_ptr<juce::Component> makeTestWindow (bool pluginMode);
    juce::String testWindowGroupCaption (const juce::String& key);
    void disableSelfTestRecovery();
}
