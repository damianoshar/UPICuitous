#pragma once

#include <JuceHeader.h>

//==============================================================================
// R7.2 (the review's R076): the stand-alone audio host.
//
// The app used to inherit juce::AudioAppComponent, which hid the whole
// device wiring behind three calls - setAudioChannels(), shutdownAudio() and
// a public deviceManager - and drove the app through JUCE's own
// AudioSourcePlayer. The review asks for the platform difference to live in
// an adapter of the app's own ("Standalone audio device -> StandaloneAudioHost").
//
// This header is that adapter. It owns the AudioDeviceManager, opens the
// device with the channel counts the app asks for, and is the device's
// callback:
//
//   - the device starts  -> the app's audio source is prepared with the
//                           device's rate and block size;
//   - the device's block -> the source is given the device's buffer, in
//                           place (channel k carries the input k on entry and
//                           takes the render on exit);
//   - the device stops   -> the source is released.
//
// The plugin has no device: it drives the same source itself, through the
// plugin's session (Plugin/PluginSession.cpp). The adapter still exists in
// plugin mode - the settings card needs a manager to show - but it never
// opens a device there.
//
// The app's audio source is a juce::AudioSource, so the adapter knows
// nothing about the app itself: the three calls it makes are the whole
// contract.
//==============================================================================

namespace upic
{
    class StandaloneAudioHost : public juce::AudioIODeviceCallback
    {
    public:
        explicit StandaloneAudioHost (juce::AudioSource& source);
        ~StandaloneAudioHost() override;

        StandaloneAudioHost (const StandaloneAudioHost&) = delete;
        StandaloneAudioHost& operator= (const StandaloneAudioHost&) = delete;

        // --- the device -----------------------------------------------------

        /** Opens (or re-opens) the device with the requested channel counts.

            The app asks for the outputs only until the user enables the live
            input; a re-open with more inputs restarts the device, exactly as
            the old setAudioChannels() call did. */
        void open (int numInputChannels, int numOutputChannels);

        /** Stops the device and releases the source. Calling it twice is
            harmless - the source is released once. */
        void close();

        bool isOpen() const noexcept { return open_; }

        /** The manager the settings card edits. */
        juce::AudioDeviceManager& deviceManager() noexcept { return deviceManager_; }
        const juce::AudioDeviceManager& deviceManager() const noexcept { return deviceManager_; }

        /** The device that is open now (null when there is none). */
        juce::AudioIODevice* currentDevice() const noexcept
        {
            return deviceManager_.getCurrentAudioDevice();
        }

        // --- the device's callback -------------------------------------------

        void audioDeviceAboutToStart (juce::AudioIODevice* device) override;

        void audioDeviceIOCallbackWithContext (const float* const* inputChannelData,
                                               int totalNumInputChannels,
                                               float* const* outputChannelData,
                                               int totalNumOutputChannels,
                                               int numSamples,
                                               const juce::AudioIODeviceCallbackContext& context) override;

        void audioDeviceStopped() override;

        // --- the suite's doors ------------------------------------------------

        /** The suite drives the adapter without a device: this is the
            preparation the device's start would trigger. */
        void prepareSourceForTest (double sampleRate, int blockSize);

        /** The source the adapter drives - the app's component. */
        juce::AudioSource& sourceForTest() const noexcept { return source_; }

        double preparedSampleRateForTest() const noexcept { return sampleRate_; }
        int preparedBlockSizeForTest() const noexcept { return blockSize_; }

    private:
        void prepareSource (double sampleRate, int blockSize,
                            int numInputChannels, int numOutputChannels);
        void releaseSource();

        juce::AudioDeviceManager deviceManager_;
        juce::AudioSource& source_;

        // The same shape as JUCE's own AudioSourcePlayer: the callback and
        // the close take the lock, so the source cannot be released while a
        // block is in flight.
        juce::CriticalSection sourceLock_;

        static constexpr int maxChannels = 128;

        float* channels_[maxChannels] {};
        float* outputChannels_[maxChannels] {};
        const float* inputChannels_[maxChannels] {};

        // the spare channels for the (never used) case of more inputs than
        // outputs; it is sized when the device starts, so the callback never
        // allocates.
        juce::AudioBuffer<float> spareChannels_;

        double sampleRate_ = 0.0;
        int blockSize_ = 0;
        bool prepared_ = false;
        bool open_ = false;
    };

    //==============================================================================
    inline StandaloneAudioHost::StandaloneAudioHost (juce::AudioSource& source)
        : source_ (source)
    {
    }

    inline StandaloneAudioHost::~StandaloneAudioHost()
    {
        close();
    }

    //==============================================================================
    inline void StandaloneAudioHost::open (int numInputChannels, int numOutputChannels)
    {
        // The callback is registered before the device starts, so the first
        // open prepares the source exactly once - the same count the old
        // setAudioChannels() produced (its player had no source yet during
        // the first start, and setSource() prepared it once afterwards).
        // On a re-open the callback is already registered: initialise() stops
        // the device (release) and starts it (prepare), and addAudioCallback()
        // is a no-op.
        deviceManager_.addAudioCallback (this);

        const auto error = deviceManager_.initialise (numInputChannels,
                                                      numOutputChannels,
                                                      nullptr,
                                                      true);
        if (error.isNotEmpty())
            juce::Logger::writeToLog ("UPICuitous: the audio device could not start - " + error);

        open_ = true;
    }

    inline void StandaloneAudioHost::close()
    {
        open_ = false;

        // The source is released once: the manager's removeAudioCallback()
        // calls audioDeviceStopped() when a device is open, and that path
        // sees the source already released.
        {
            const juce::ScopedLock sl (sourceLock_);
            releaseSource();
        }

        deviceManager_.removeAudioCallback (this);
        deviceManager_.closeAudioDevice();
    }

    //==============================================================================
    inline void StandaloneAudioHost::audioDeviceAboutToStart (juce::AudioIODevice* device)
    {
        if (device == nullptr)
            return;

        prepareSource (device->getCurrentSampleRate(),
                       device->getCurrentBufferSizeSamples(),
                       device->getActiveInputChannels().countNumberOfSetBits(),
                       device->getActiveOutputChannels().countNumberOfSetBits());
    }

    inline void StandaloneAudioHost::prepareSource (double sampleRate, int blockSize,
                                                    int numInputChannels, int numOutputChannels)
    {
        const juce::ScopedLock sl (sourceLock_);

        sampleRate_ = sampleRate;
        blockSize_ = blockSize;
        prepared_ = true;

        // The spare channels are sized here, on the device's thread, so the
        // callback never allocates. The app opens two outputs and at most
        // two inputs, so the spare is normally empty.
        spareChannels_.setSize (juce::jmax (0, numInputChannels - numOutputChannels),
                                juce::jmax (1, blockSize),
                                false, false, true);

        source_.prepareToPlay (blockSize, sampleRate);
    }

    inline void StandaloneAudioHost::releaseSource()
    {
        if (! prepared_)
            return;

        prepared_ = false;
        sampleRate_ = 0.0;
        blockSize_ = 0;
        source_.releaseResources();
    }

    inline void StandaloneAudioHost::audioDeviceStopped()
    {
        const juce::ScopedLock sl (sourceLock_);
        releaseSource();
    }

    //==============================================================================
    inline void StandaloneAudioHost::audioDeviceIOCallbackWithContext (const float* const* inputChannelData,
                                                                       int totalNumInputChannels,
                                                                       float* const* outputChannelData,
                                                                       int totalNumOutputChannels,
                                                                       int numSamples,
                                                                       const juce::AudioIODeviceCallbackContext& context)
    {
        juce::ignoreUnused (context);

        const juce::ScopedLock sl (sourceLock_);

        // Compact the channels the device gave us: a null pointer means the
        // channel is not in use (the device says so per channel).
        int numInputs = 0;
        int numOutputs = 0;

        if (inputChannelData != nullptr)
        {
            for (int i = 0; i < totalNumInputChannels && numInputs < maxChannels; ++i)
                if (inputChannelData[i] != nullptr)
                    inputChannels_[numInputs++] = inputChannelData[i];
        }

        if (outputChannelData != nullptr)
        {
            for (int i = 0; i < totalNumOutputChannels && numOutputs < maxChannels; ++i)
                if (outputChannelData[i] != nullptr)
                    outputChannels_[numOutputs++] = outputChannelData[i];
        }

        if (numOutputs == 0)
            return;

        // A block can arrive between the release and the callback's removal.
        // The old player's source was null in that window, so it zeroed the
        // outputs; the adapter keeps the same silence.
        if (! prepared_)
        {
            for (int i = 0; i < numOutputs; ++i)
                std::memset (outputChannels_[i], 0, (size_t) numSamples * sizeof (float));

            return;
        }

        // The device's convention is in place: channel k carries the input k
        // on entry and takes the render on exit. The input is copied into
        // the output channel, and an output channel without an input is
        // cleared first - the same mapping JUCE's AudioSourcePlayer used.
        for (int i = 0; i < numOutputs; ++i)
        {
            channels_[i] = outputChannels_[i];

            if (i < numInputs)
                std::memcpy (channels_[i], inputChannels_[i],
                             (size_t) numSamples * sizeof (float));
            else
                std::memset (channels_[i], 0, (size_t) numSamples * sizeof (float));
        }

        int numActive = numOutputs;

        if (numInputs > numOutputs)
        {
            // More inputs than outputs: the extra inputs need somewhere to
            // live, because the output channels may be read-only host
            // memory. The app never asks for that (it opens two outputs and
            // at most two inputs), so the spare is normally empty.
            const auto spare = juce::jmin (numInputs - numOutputs,
                                           spareChannels_.getNumChannels());

            for (int i = 0; i < spare; ++i)
            {
                channels_[numActive] = spareChannels_.getWritePointer (i);
                std::memcpy (channels_[numActive], inputChannels_[numOutputs + i],
                             (size_t) numSamples * sizeof (float));
                ++numActive;
            }
        }

        juce::AudioBuffer<float> buffer (channels_, numActive, numSamples);
        juce::AudioSourceChannelInfo info (&buffer, 0, numSamples);
        source_.getNextAudioBlock (info);
    }

    //==============================================================================
    inline void StandaloneAudioHost::prepareSourceForTest (double sampleRate, int blockSize)
    {
        prepareSource (sampleRate, blockSize, 0, 2);
    }
}
