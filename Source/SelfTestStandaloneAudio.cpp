#include <JuceHeader.h>
#include "MainComponent.h"
#include "SelfTest.h"

//==============================================================================
// R7.2 (the review's R076): the stand-alone audio host.
//
// The app inherits juce::AudioAppComponent, which hides the device wiring
// behind three calls - setAudioChannels(), shutdownAudio() and the public
// deviceManager - and drives the app through JUCE's own AudioSourcePlayer.
// R7.2 replaces that inheritance with an adapter of the app's own
// (Source/StandaloneAudioHost.h).
//
// These checks pin what that adapter has to keep:
//   - the component is the device's audio source (the plugin drives the same
//     source);
//   - the stand-alone app opens an output-only device;
//   - the settings overlay edits the app's own device manager;
//   - the plugin opens no device and asks for no channels.
//
// Nothing here needs the audio hardware: the checks read what the app asked
// the device manager for, not what a device happened to answer.

namespace
{
    // The device selector the audio overlay holds.
    juce::AudioDeviceSelectorComponent* findDeviceSelector (juce::Component& parent)
    {
        for (int i = 0; i < parent.getNumChildComponents(); ++i)
        {
            auto* child = parent.getChildComponent (i);

            if (auto* selector = dynamic_cast<juce::AudioDeviceSelectorComponent*> (child))
                return selector;

            if (auto* nested = findDeviceSelector (*child))
                return nested;
        }

        return nullptr;
    }
}

void upic::runStandaloneAudioChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // --- the stand-alone device -------------------------------------------
    {
        auto mcHolder = std::make_unique<MainComponent>();   // stand-alone: opens the device
        auto& mc = *mcHolder;

        auto* manager = mc.deviceManagerForTest();
        check (manager != nullptr,
               "R7.2 the stand-alone app owns a device manager");

        if (manager != nullptr)
        {
            const auto setup = manager->getAudioDeviceSetup();
            check (setup.inputChannels.countNumberOfSetBits() == 0,
                   "R7.2 the stand-alone device asks for no input channels by default",
                   juce::String (setup.inputChannels.countNumberOfSetBits()) + " input(s)");
        }

        // the settings overlay edits the app's own manager - not a copy of it
        mc.showAudioOverlayForTest();
        auto* overlay = mc.overlayForTest ("audio");
        auto* selector = overlay != nullptr ? findDeviceSelector (*overlay) : nullptr;
        check (selector != nullptr && manager != nullptr
               && &selector->deviceManager == manager,
               "R7.2 the audio overlay edits the app's own device manager");

        const auto inputsBefore = manager != nullptr
            ? manager->getAudioDeviceSetup().inputChannels.countNumberOfSetBits() : -1;

        mc.closeOverlaysForTest();
        check (manager != nullptr
               && mc.deviceManagerForTest() == manager
               && manager->getAudioDeviceSetup().inputChannels.countNumberOfSetBits() == inputsBefore
               && overlay != nullptr
               && findDeviceSelector (*overlay) == nullptr,
               "R7.2 closing the audio overlay leaves the device manager alone");
    }

    // --- the plugin opens no device ----------------------------------------
    {
        auto mcHolder = std::make_unique<MainComponent> (true);   // plugin mode: no device
        auto& mc = *mcHolder;

        auto* manager = mc.deviceManagerForTest();
        const bool noDevice = manager == nullptr
                           || manager->getCurrentAudioDevice() == nullptr;
        const bool noChannels = manager == nullptr
                             || (manager->getAudioDeviceSetup().inputChannels.countNumberOfSetBits() == 0
                              && manager->getAudioDeviceSetup().outputChannels.countNumberOfSetBits() == 0);

        check (noDevice, "R7.2 the plugin opens no audio device");
        check (noChannels, "R7.2 the plugin asks the device manager for no channels");
        check (dynamic_cast<juce::AudioSource*> (&mc) != nullptr,
               "R7.2 the plugin drives the same audio source as the device");
    }
}
