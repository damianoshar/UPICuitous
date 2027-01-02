#pragma once

#include <JuceHeader.h>

#include <functional>
#include <memory>

class ApplicationAudio;
class UpicuitousAudioProcessor;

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

    // Owned by the processor only after an editor is first requested.
    // The session never needs a window, component or message loop to render.
    struct PieceModel;
    struct PluginPresentation
    {
        virtual ~PluginPresentation() = default;
        virtual juce::Component& content() = 0;
        virtual juce::String save() = 0;
        virtual void restore (const juce::var&) = 0;
        virtual void prepare (int, double) = 0;
        virtual void release() = 0;
    };

    std::unique_ptr<PluginPresentation> makePresentation (std::shared_ptr<ApplicationAudio>,
                                                         const PieceModel&, std::function<void (int)>);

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

        void setLatencyCallback (std::function<void (int)> callback);
        bool hasPresentation() const noexcept { return presentation_ != nullptr; }

    private:
        friend class ::UpicuitousAudioProcessor;
        friend struct PluginSessionTestAccess;
        std::unique_ptr<PluginPresentation> attachPresentation (decltype (&makePresentation) create);
        struct HeadlessState;
        std::shared_ptr<ApplicationAudio> audio_;
        std::unique_ptr<HeadlessState> state_;
        std::function<void (int)> latencyCallback_;
        juce::CriticalSection lifecycle_;
        PluginPresentation* presentation_ = nullptr;
    };
}
