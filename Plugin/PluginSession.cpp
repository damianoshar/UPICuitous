#include "PluginSession.h"

#include "MainComponent.h"
#include "PieceLimits.h"

#include <utility>
#include <vector>

//==============================================================================
// R7.1: the plugin's session implementation. This is the one translation unit
// in the plugin that names the desktop shell; the processor and the editor
// reach it through PluginSession.h.
//==============================================================================

namespace upic
{
    PluginSession::PluginSession()
        : main_ (std::make_unique<MainComponent> (true))
    {
        // plugin mode: the host supplies the audio - no device is opened, and
        // the Live tab reads the input bus (see
        // MainComponent::setPluginInputChannelCount)
        main_->onLatencyChanged = [this] (int samples)
        {
            if (latencyCallback_)
                latencyCallback_ (samples);
        };
    }

    PluginSession::~PluginSession() = default;

    //==========================================================================
    void PluginSession::prepareToPlay (int samplesPerBlock, double sampleRate)
    {
        main_->prepareToPlay (samplesPerBlock, sampleRate);
    }

    void PluginSession::releaseResources()
    {
        main_->releaseResources();
    }

    void PluginSession::setInputChannelCount (int channels)
    {
        main_->setPluginInputChannelCount (juce::jmin (2, channels));
    }

    //==========================================================================
    void PluginSession::processBlock (juce::AudioBuffer<float>& buffer,
                                      juce::AudioBuffer<float>& inputBus,
                                      juce::AudioBuffer<float>& outputBus,
                                      const juce::MidiBuffer& midi,
                                      PluginHostTransport transport)
    {
        // v1.25 (wave 22): host MIDI goes into the same handler the
        // stand-alone app uses. Parameter binding (master gain / intensity)
        // follows the latest message; scrub CCs drive the signed playhead.
        for (const auto m : midi)
            main_->injectMidiMessage (m.getMessage());

        // v1.33.4 (H3): the host's transport. The host's playhead is read by
        // the processor (where the host hands it over) and passed here as
        // plain numbers - the component acts on them on the message thread,
        // so the audio thread never touches the UI. A host that does not
        // offer a playhead says so ("known" = false) and the app keeps its
        // own transport.
        main_->setHostTransport (transport.known, transport.playing,
                                 transport.positionSec);

        // v1.33.4 (M24): the component gets the host buffer's MAIN BUS
        // channels - the input channels AND the output channels. Passing only
        // the output bus's view made a stereo-in / mono-out layout lose the
        // right input channel.
        const int numChannels = juce::jmax (inputBus.getNumChannels(),
                                            outputBus.getNumChannels());
        const int n = juce::jmin (buffer.getNumSamples(), outputBus.getNumSamples());
        if (n <= 0 || numChannels <= 0)
            return;

        // the input count comes from the host's main input bus (the tap reads
        // at most two channels) ...
        main_->setPluginInputChannelCount (juce::jmin (2, inputBus.getNumChannels()));
        // ... and the output count tells the component which channels it may
        // clear and write (the others may be read-only host memory).
        main_->setPluginOutputChannelCount (outputBus.getNumChannels());

        // a view over the first numChannels channels of the host buffer:
        // JUCE's convention is that the input channels come first and the
        // output channels overlap them.
        std::vector<float*> chans;
        chans.reserve ((size_t) numChannels);
        for (int c = 0; c < numChannels; ++c)
            chans.push_back (buffer.getWritePointer (c));
        juce::AudioBuffer<float> view (chans.data(), numChannels,
                                       buffer.getNumSamples());

        juce::AudioSourceChannelInfo info (&view, 0, n);
        main_->getNextAudioBlock (info);
    }

    //==========================================================================
    void PluginSession::getStateInformation (juce::MemoryBlock& destData)
    {
        const auto text = main_->pieceStateText();
        destData.replaceAll (text.toRawUTF8(), text.getNumBytesAsUTF8());
    }

    void PluginSession::setStateInformation (const void* data, int sizeInBytes)
    {
        // SECURITY (S-03): the host state blob is untrusted input. A null
        // pointer, a negative size or a blob far bigger than any real piece is
        // rejected before it is parsed.
        if (data == nullptr || sizeInBytes <= 0)
            return;
        if ((size_t) sizeInBytes > limits::kMaxPieceBytes)
        {
            juce::Logger::writeToLog ("UPICuitous: the host state is too large - ignored");
            return;
        }

        // The piece is parsed here, on the thread the host called us on, so a
        // malformed blob cannot take the plugin down with a bad_alloc or a
        // JSON parse error. The component itself clamps every count it reads.
        juce::var v;
        try
        {
            const auto text = juce::String::fromUTF8 (static_cast<const char*> (data), sizeInBytes);
            v = juce::JSON::parse (text);
        }
        catch (const std::exception& e)
        {
            juce::Logger::writeToLog (juce::String ("UPICuitous: the host state could not be parsed - ")
                                      + e.what());
            return;
        }
        catch (...)
        {
            juce::Logger::writeToLog ("UPICuitous: the host state could not be parsed - ignored");
            return;
        }

        if (v.isVoid())
            return;

        // loadFromVar() touches the UI components, so it belongs on the
        // message thread. JUCE calls setStateInformation there already; if
        // some host calls it from elsewhere, the load is marshalled instead of
        // touching the UI from a foreign thread.
        //
        // v1.33.4 (H10): the marshalled load used to capture a raw pointer to
        // the component. If the host destroyed the processor before the
        // message was delivered, the callback dereferenced freed memory. The
        // handle is created while the component is alive and is nulled when
        // it dies, so a late state blob is skipped instead of crashing.
        juce::Component::SafePointer<MainComponent> safe (main_.get());

        if (juce::MessageManager::getInstance() != nullptr
            && ! juce::MessageManager::getInstance()->isThisTheMessageThread())
        {
            juce::MessageManager::getInstance()->callAsync ([safe, v]
            {
                applyState (safe, v);
            });
            return;
        }

        applyState (safe, v);
    }

    //==========================================================================
    void PluginSession::setLatencyCallback (std::function<void (int)> callback)
    {
        latencyCallback_ = std::move (callback);
    }

    juce::Component& PluginSession::component() noexcept
    {
        return *main_;
    }

    const juce::Component& PluginSession::component() const noexcept
    {
        return *main_;
    }

    MainComponent& PluginSession::mainComponentForTest() noexcept
    {
        return *main_;
    }
}
