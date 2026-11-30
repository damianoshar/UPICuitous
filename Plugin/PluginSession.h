#pragma once

//==============================================================================
// R7.1 (the review's R075): the plugin's session.
//
// The processor used to include `MainComponent.h` and hand the desktop shell
// straight to the editor. That made the plugin's own boundary the whole
// application: the host-facing code and the UI were one dependency.
//
// This header is the plugin's face to the application. The processor owns a
// PluginSession; the editor attaches the component the session exposes. The
// shell is named only by the forward declaration below and by this class's
// implementation, so the processor and the editor no longer include it.
//
// The session still owns the app component - extracting an application core
// out of MainComponent is a later step - but the plugin's lifetime is now
// one type:
//
//   - the host's preparation and release;
//   - one host block: the MIDI, the host transport and the main bus;
//   - the host state (the piece's JSON text);
//   - the latency the component publishes;
//   - the component the editor attaches.
//
// The editor may come and go; the session, and the audio, do not.
//==============================================================================

#include <JuceHeader.h>

#include <functional>
#include <memory>

class MainComponent;

namespace upic
{
    /** The host's transport for one block - plain numbers, read on the audio
        thread and handed to the component as plain numbers. */
    struct PluginHostTransport
    {
        bool known = false;
        bool playing = false;
        double positionSec = 0.0;
    };

    class PluginSession
    {
    public:
        PluginSession();
        ~PluginSession();

        PluginSession (const PluginSession&) = delete;
        PluginSession& operator= (const PluginSession&) = delete;

        // --- the host's lifecycle -------------------------------------------

        void prepareToPlay (int samplesPerBlock, double sampleRate);
        void releaseResources();

        /** The host's main input count (the tap reads at most two). */
        void setInputChannelCount (int channels);

        // --- one host block --------------------------------------------------

        /** Hands the block's MIDI and transport to the app, then renders the
            app into the host's main bus.

            The bus views are the host's own views: the component reads the
            input channels and writes the output channels in place, exactly
            as the stand-alone device callback does. */
        void processBlock (juce::AudioBuffer<float>& buffer,
                           juce::AudioBuffer<float>& inputBus,
                           juce::AudioBuffer<float>& outputBus,
                           const juce::MidiBuffer& midi,
                           PluginHostTransport transport);

        // --- the host's state ------------------------------------------------

        /** Writes the piece's JSON text - the same text as a saved
            `.upic.json` file. */
        void getStateInformation (juce::MemoryBlock& destData);

        /** Parses and loads a host state blob.

            The blob is untrusted input: a null pointer, a negative size and
            an oversized blob are refused before parsing. The load is
            marshalled to the message thread when the host calls from
            elsewhere. */
        void setStateInformation (const void* data, int sizeInBytes);

        /** v1.33.4 (H10): the lifetime-safe state load.

            The marshalled load carries a handle that is nulled when the
            component dies - never a raw pointer. It is public because the
            smoke test pins that behaviour; production code reaches it only
            through setStateInformation(). */
        template <typename SafeHandle>
        static void applyState (const SafeHandle& handle, const juce::var& v)
        {
            if (handle == nullptr)
            {
                juce::Logger::writeToLog ("UPICuitous: the host state arrived after the plugin was closed - ignored");
                return;
            }

            try
            {
                // v1.33.4 (M25): a state that is not a piece is refused, and
                // the current state is kept (the host gets a log line, not a
                // wiped plugin).
                if (! handle->loadFromVar (v))
                    juce::Logger::writeToLog ("UPICuitous: the host state was not a piece - the current state was kept");
            }
            catch (const std::exception& e)
            {
                juce::Logger::writeToLog (juce::String ("UPICuitous: the host state was rejected - ") + e.what());
            }
            catch (...)
            {
                juce::Logger::writeToLog ("UPICuitous: the host state was rejected - ignored");
            }
        }

        // --- the component the editor attaches -------------------------------

        /** The session's component. The editor attaches this for as long as
            it exists; closing the editor detaches it and leaves it alive. */
        juce::Component& component() noexcept;
        const juce::Component& component() const noexcept;

        /** v1.16: the component tells the processor what latency the current
            page needs; the processor forwards it to the host. */
        void setLatencyCallback (std::function<void (int)> callback);

        /** The smoke test's door to the app's own checks. Production code
            never calls it. */
        MainComponent& mainComponentForTest() noexcept;

    private:
        // Declared before the component so it outlives the timer that calls
        // it: the component may publish its latency while it is being torn
        // down, and the callback must still be a live object then.
        std::function<void (int)> latencyCallback_;
        std::unique_ptr<MainComponent> main_;
    };
}
