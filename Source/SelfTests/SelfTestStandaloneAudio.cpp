#include "../ExactValue.h"
#include <JuceHeader.h>
#include "../MainComponent.h"
#include "SelfTest.h"
#include "SelfTestAccess.h"
#include "../StandaloneAudioHost.h"
#include "../ApplicationAudio.h"
#include "../DeviceSettings.h"

//==============================================================================
// R7.2 (the review's R076): the stand-alone audio host.
//
// The app used to inherit juce::AudioAppComponent, which hid the device
// wiring behind three calls - setAudioChannels(), shutdownAudio() and the
// public deviceManager - and drove the app through JUCE's own
// AudioSourcePlayer. R7.2 replaces that inheritance with an adapter of the
// app's own (Source/StandaloneAudioHost.h).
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

    // A source that records what the adapter did to it.
    struct RecordingSource : juce::AudioSource
    {
        int prepareCount = 0;
        int releaseCount = 0;
        int blockCount = 0;
        double rate = 0.0;
        int blockSize = 0;
        float seenLeft = 0.0f;
        float seenRight = 0.0f;

        void prepareToPlay (int samplesPerBlockExpected, double sampleRate) override
        {
            ++prepareCount;
            blockSize = samplesPerBlockExpected;
            rate = sampleRate;
        }

        void releaseResources() override { ++releaseCount; }

        void getNextAudioBlock (const juce::AudioSourceChannelInfo& info) override
        {
            ++blockCount;

            if (info.buffer == nullptr)
                return;

            const auto channels = info.buffer->getNumChannels();

            if (channels > 0) seenLeft = info.buffer->getSample (0, 0);
            if (channels > 1) seenRight = info.buffer->getSample (1, 0);

            // the source renders into the buffer it was given
            info.buffer->clear();

            if (channels > 0)
                info.buffer->setSample (0, 0, 0.25f);
        }
    };

    // A MIDI device that does nothing (the selftest watches the opener).
    struct FakeMidiDevice final : MidiHub::Device
    {
        void start() override {}
        void stop() override {}
    };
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

        auto* manager = SelfTestAccess::deviceManager (mc);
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
        SelfTestAccess::showAudioOverlay (mc);
        auto* overlay = SelfTestAccess::overlay (mc, "audio");
        auto* selector = overlay != nullptr ? findDeviceSelector (*overlay) : nullptr;
        check (selector != nullptr && manager != nullptr
               && &selector->deviceManager == manager,
               "R7.2 the audio overlay edits the app's own device manager");

        const auto inputsBefore = manager != nullptr
            ? manager->getAudioDeviceSetup().inputChannels.countNumberOfSetBits() : -1;

        SelfTestAccess::closeOverlays (mc);
        check (manager != nullptr
               && SelfTestAccess::deviceManager (mc) == manager
               && manager->getAudioDeviceSetup().inputChannels.countNumberOfSetBits() == inputsBefore
               && overlay != nullptr
               && findDeviceSelector (*overlay) == nullptr,
               "R7.2 closing the audio overlay leaves the device manager alone");
    }

    // --- the plugin opens no device ----------------------------------------
    {
        auto sessionAudio = std::make_shared<ApplicationAudio> (true);
        auto mcHolder = std::make_unique<MainComponent> (true, sessionAudio);
        auto& mc = *mcHolder;

        auto* manager = SelfTestAccess::deviceManager (mc);
        const bool noDevice = manager == nullptr
                           || manager->getCurrentAudioDevice() == nullptr;
        const bool noChannels = manager == nullptr
                             || (manager->getAudioDeviceSetup().inputChannels.countNumberOfSetBits() == 0
                              && manager->getAudioDeviceSetup().outputChannels.countNumberOfSetBits() == 0);

        check (noDevice, "R7.2 the plugin opens no audio device");
        check (noChannels, "R7.2 the plugin asks the device manager for no channels");
        // Exercise the AudioSource interface against the session-owned runtime.
        // Constructing a second runtime in the editor would leave this one idle.
        juce::AudioSource& source = mc;
        source.prepareToPlay (256, 48000.0);
        const bool prepared = sessionAudio->audioRuntime.audioIsPrepared()
                           && upic::exactlyEqual (sessionAudio->audioSampleRate(), 48000.0);
        source.releaseResources();
        check (prepared && ! sessionAudio->audioRuntime.audioIsPrepared(),
               "R7.2 the plugin editor prepares and releases the session audio runtime");
    }

    // --- the adapter's own contract ---------------------------------------
    {
        RecordingSource source;
        upic::StandaloneAudioHost host (source);

        // the device's start prepares the source with the device's rate
        SelfTestAccess::prepareSource (host, 48000.0, 256);
        check (source.prepareCount == 1
               && upic::exactlyEqual (source.rate, 48000.0)
               && source.blockSize == 256
               && upic::exactlyEqual (SelfTestAccess::preparedSampleRate (host), 48000.0)
               && SelfTestAccess::preparedBlockSize (host) == 256,
               "R7.2 the adapter prepares the source with the device's rate and block",
               juce::String (source.rate, 0) + " Hz, " + juce::String (source.blockSize) + " samples");

        // the callback hands the device's input to the source, in place
        float left[8]  = { 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f };
        float right[8] = { 0.25f, 0.25f, 0.25f, 0.25f, 0.25f, 0.25f, 0.25f, 0.25f };
        const float* input[2] = { left, right };
        float outLeft[8] = {};
        float outRight[8] = {};
        float* output[2] = { outLeft, outRight };
        const juce::AudioIODeviceCallbackContext context;

        host.audioDeviceIOCallbackWithContext (input, 2, output, 2, 8, context);
        check (source.blockCount == 1
               && upic::exactlyEqual (source.seenLeft, 0.5f)
               && upic::exactlyEqual (source.seenRight, 0.25f),
               "R7.2 the adapter hands the device's input to the source in place",
               juce::String (source.seenLeft, 4) + " / " + juce::String (source.seenRight, 4));
        check (upic::exactlyEqual (outLeft[0], 0.25f) && upic::exactlyEqual (outRight[0], 0.0f),
               "R7.2 the source's render lands in the device's output channels",
               juce::String (outLeft[0], 4) + " / " + juce::String (outRight[0], 4));

        // the device's stop releases the source - once
        host.audioDeviceStopped();
        host.audioDeviceStopped();
        check (source.releaseCount == 1,
               "R7.2 the adapter releases the source when the device stops",
               juce::String (source.releaseCount) + " release(s)");

        // the close after a stop does not release a second time
        host.close();
        check (source.releaseCount == 1,
               "R7.2 closing the adapter after a stop does not release again",
               juce::String (source.releaseCount) + " release(s)");
    }

    // --- the close releases a prepared source ------------------------------
    {
        RecordingSource source;
        upic::StandaloneAudioHost host (source);

        SelfTestAccess::prepareSource (host, 44100.0, 512);
        host.close();
        check (source.releaseCount == 1 && source.prepareCount == 1,
               "R7.2 closing the adapter releases the prepared source once",
               juce::String (source.releaseCount) + " release(s)");

        // a block that arrives after the release is silent - the old player
        // had no source in that window and zeroed the outputs
        float lateLeft[8];
        float lateRight[8];
        std::fill (lateLeft, lateLeft + 8, 1.0f);
        std::fill (lateRight, lateRight + 8, 1.0f);
        float* lateOut[2] = { lateLeft, lateRight };
        const juce::AudioIODeviceCallbackContext context;

        host.audioDeviceIOCallbackWithContext (nullptr, 0, lateOut, 2, 8, context);
        check (upic::exactlyEqual (lateLeft[0], 0.0f) && upic::exactlyEqual (lateRight[0], 0.0f) && source.blockCount == 0,
               "R7.2 a block after the release is silent",
               juce::String (lateLeft[0], 4) + " / " + juce::String (lateRight[0], 4));
    }

    // --- the edge and the app ----------------------------------------------
    {
        auto sessionAudio = std::make_shared<ApplicationAudio> (true);
        auto mcHolder = std::make_unique<MainComponent> (true, sessionAudio);
        auto& mc = *mcHolder;
        auto* host = SelfTestAccess::standaloneAudioHost (mc);

        check (host != nullptr
               && &SelfTestAccess::source (*host) == static_cast<juce::AudioSource*> (&mc),
               "R7.2 the host drives the app's own audio source");
        check (host != nullptr
               && SelfTestAccess::deviceManager (mc) == &host->deviceManager(),
               "R7.2 the app's device manager is the host's own");
    }

    // --- the device choice (UPIC-278) ---------------------------------------
    //
    // The choice is the data the app remembers: the audio device's type, its
    // output, its input, and the MIDI input's identifier. These checks need
    // no sound card - the choice is data, and the decision about what can
    // still be used is a pure function of it.
    {
        upic::device_settings::Choice choice;
        choice.type      = "Windows Audio";
        choice.output    = "Speakers (Realtek)";
        choice.input     = "Microphone (Realtek)";
        choice.midiInput = "midi-identifier-1";

        const auto value = upic::device_settings::choiceToVar (choice);
        const auto back = upic::device_settings::choiceFromVar (value);
        check (back.type == choice.type && back.output == choice.output
               && back.input == choice.input && back.midiInput == choice.midiInput,
               "UPIC-278 the device choice survives the store's round trip");

        const auto empty = upic::device_settings::choiceFromVar (juce::JSON::parse ("{}"));
        check (upic::device_settings::isEmpty (empty),
               "UPIC-278 a store value without the choice is an empty choice");

        const auto notAnObject = upic::device_settings::choiceFromVar (juce::var (42));
        check (upic::device_settings::isEmpty (notAnObject),
               "UPIC-278 a store value that is not an object is an empty choice");

        // what is plugged in now
        upic::device_settings::Available available;
        available.types.add ("Windows Audio");
        available.types.add ("ASIO");
        available.outputs.add ("Speakers (Realtek)");
        available.outputs.add ("Headphones (Steam Streaming)");
        available.inputs.add ("Microphone (Realtek)");
        available.defaultOutput = "Speakers (Realtek)";
        available.defaultInput = "Microphone (Realtek)";

        const auto kept = upic::device_settings::resolve (choice, available);
        check (kept.output == choice.output && kept.input == choice.input,
               "UPIC-278 a choice that still fits is kept as it is");

        // the output device is gone: the type's default takes its place
        auto goneOutput = choice; goneOutput.output = "A device that is gone";
        const auto fellBack = upic::device_settings::resolve (goneOutput, available);
        check (fellBack.type == choice.type && fellBack.output == available.defaultOutput,
               "UPIC-278 an output device that is gone falls back to the type's default");

        // the input device is gone: the type's default takes its place
        auto goneInput = choice; goneInput.input = "A microphone that is gone";
        const auto fellBackInput = upic::device_settings::resolve (goneInput, available);
        check (fellBackInput.input == available.defaultInput,
               "UPIC-278 an input device that is gone falls back to the type's default");

        // the type is gone: the whole audio choice goes with it
        auto goneType = choice; goneType.type = "A type that is gone";
        const auto dropped = upic::device_settings::resolve (goneType, available);
        check (dropped.type.isEmpty() && dropped.output.isEmpty() && dropped.input.isEmpty(),
               "UPIC-278 a device type that is gone drops the audio choice");

        // the MIDI choice does not depend on the audio one
        check (dropped.midiInput == choice.midiInput,
               "UPIC-278 the MIDI choice is independent of the audio device");
    }

    // --- the app remembers the choices (UPIC-278) ---------------------------
    //
    // The store is only read when the persistence is on, and the selftest
    // never turns it on: a saved device is never opened by the checks. The
    // MIDI half is watched through the hub's own seams, so no MIDI device
    // is needed either.
    {
        check (! MainComponent::sessionSettingsArePersistent(),
               "UPIC-278 the selftest does not persist the session settings");

        auto sessionAudio = std::make_shared<ApplicationAudio> (true);
        auto mcHolder = std::make_unique<MainComponent> (true, sessionAudio);
        auto& mc = *mcHolder;

        juce::Array<juce::MidiDeviceInfo> fakeDevices;
        fakeDevices.add (juce::MidiDeviceInfo ("UPIC Test In", "id-a"));

        juce::String askedFor;
        SelfTestAccess::setHubSeams (mc.midiHub(),
            [fakeDevices] { return fakeDevices; },
            [&askedFor] (const juce::String& id, juce::MidiInputCallback*)
            {
                askedFor = id;
                return std::unique_ptr<MidiHub::Device> (new FakeMidiDevice());
            });

        // the store is not read: no device is opened
        mc.loadDeviceChoice();
        check (askedFor.isEmpty(),
               "UPIC-278 the selftest never opens a device from the store");

        // the choice's own seam: the MIDI device is opened by its identifier
        upic::device_settings::Choice choice;
        choice.type = "a device type that does not exist";
        choice.midiInput = "id-a";
        mc.applyDeviceChoice (choice);
        check (askedFor == "id-a" && mc.midiHub().isOpen(),
               "UPIC-278 the saved MIDI device is opened by its identifier",
               askedFor);

        // a device type that is gone opens no device
        check (SelfTestAccess::currentAudioDevice (mc) == nullptr,
               "UPIC-278 a device type that is gone opens no device");

        // the choice the app would remember
        const auto value = mc.deviceChoiceToVar();
        check (value.hasProperty ("type") && value.hasProperty ("output")
               && value.hasProperty ("input") && value.hasProperty ("midi"),
               "UPIC-278 the remembered choice carries the type, the output, the input and the MIDI device");
        check (value.getProperty ("midi", "").toString() == "id-a",
               "UPIC-278 the remembered MIDI device is the one that is open");
    }
}
