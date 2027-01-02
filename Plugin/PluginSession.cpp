#include "PluginSession.h"
#include "ApplicationAudio.h"
#include "PieceCodec.h"

namespace upic
{
    struct PluginSession::HeadlessState
    {
        PieceModel piece;
        std::uint64_t revision = 0;

        HeadlessState()
        {
            piece.sieveR = { 0 };
            piece.waveforms = defaultWaveforms();
            piece.envelopes = defaultEnvelopes();
            piece.amplitudeTables = defaultAmplitudeTables();
            piece.pages.push_back (demoPage());
            piece.pages.back().id = 1;
            piece.sampleSlots.resize (kMaxSampleSlots);
            int id = 0;
            for (auto& slot : piece.sampleSlots) slot.id = ++id;
        }

        void publish (ApplicationAudio& audio, PieceModel model)
        {
            auto snap = std::make_unique<ModelSnapshot>();
            snap->waveforms = model.waveforms;
            snap->envelopes = model.envelopes;
            snap->amplitudeTables = model.amplitudeTables;
            snap->sequences = model.sequences;
            snap->channels = model.channels;
            snap->pages = model.pages;
            snap->slots = model.sampleSlots;
            snap->currentPage = model.currentPage;
            snap->seqPages = model.seqPages;
            snap->loopPage = true;
            ApplicationAudio::compilePages (*snap);
            if (model.samplePitchMode < 0) model.samplePitchMode = audio.engine.getSamplePitchMode();
            if (model.livePitchMode < 0) model.livePitchMode = audio.engine.getLivePitchMode();
            audio.prepareVocoders (model.pages, model.currentPage, model.samplePitchMode, model.livePitchMode);
            const juce::ScopedLock lock (audio.audioEnginePreparationLock);
            audio.transportMachine.reset();
            audio.masterGain.store (model.masterGain);
            for (auto* engine : { &audio.engine, &audio.scrubEngine })
            {
                engine->setScrubGrainMs (model.scrubGrainMs);
                engine->setSampleGrainMs (model.sampleGrainMs);
                engine->setLiveGrainMs (model.liveGrainMs);
                engine->setSamplePitchMode (model.samplePitchMode);
                engine->setLivePitchMode (model.livePitchMode);
            }
            snap->pageEpoch = ++audio.pageEpoch;
            snap->revision = ++revision;
            audio.snapshotPublisher.publish (snap.release(), revision, juce::Time::getMillisecondCounter());
            piece = std::move (model);
        }
    };

    PluginSession::PluginSession()
        : audio_ (std::make_shared<ApplicationAudio> (true)), state_ (std::make_unique<HeadlessState>())
    {
        state_->publish (*audio_, std::move (state_->piece));
    }

    PluginSession::~PluginSession() = default;

    //==========================================================================
    void PluginSession::prepareToPlay (int samplesPerBlock, double sampleRate)
    {
        const juce::ScopedLock lock (lifecycle_);
        if (presentation_) return presentation_->prepare (samplesPerBlock, sampleRate);
        audio_->prepare (audio_->audioRuntime.requestPreparation(), samplesPerBlock, sampleRate);
        if (latencyCallback_) latencyCallback_ (audio_->latency (state_->piece.pages.at ((size_t) state_->piece.currentPage)));
    }

    void PluginSession::releaseResources()
    {
        const juce::ScopedLock lock (lifecycle_);
        if (presentation_) return presentation_->release();
        audio_->audioRuntime.invalidatePreparation();
    }

    void PluginSession::setInputChannelCount (int channels)
    {
        audio_->numLiveInputs.store (juce::jlimit (0, 2, channels));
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
            audio_->midi.injectMessage (m.getMessage());

        // v1.33.4 (H3): the host's transport. The host's playhead is read by
        // the processor (where the host hands it over) and passed here as
        // plain numbers - the component acts on them on the message thread,
        // so the audio thread never touches the UI. A host that does not
        // offer a playhead says so ("known" = false) and the app keeps its
        // own transport.
        audio_->hostTransportKnown.store (transport.known, std::memory_order_relaxed);
        audio_->hostTransportPlaying.store (transport.playing, std::memory_order_relaxed);
        audio_->hostTransportPosSec.store (transport.positionSec, std::memory_order_relaxed);

        // v1.33.4 (M24): the component gets the host buffer's MAIN BUS
        // channels - the input channels AND the output channels. Passing only
        // the output bus's view made a stereo-in / mono-out layout lose the
        // right input channel.
        const int numChannels = juce::jmax (inputBus.getNumChannels(),
                                            outputBus.getNumChannels());
        const int n = juce::jmin (buffer.getNumSamples(), outputBus.getNumSamples());
        if (n <= 0 || numChannels <= 0 || numChannels > limits::kMaxChannels
            || numChannels > buffer.getNumChannels())
            return;

        // the input count comes from the host's main input bus (the tap reads
        // at most two channels) ...
        setInputChannelCount (juce::jmin (2, inputBus.getNumChannels()));
        // ... and the output count tells the component which channels it may
        // clear and write (the others may be read-only host memory).
        audio_->outChannels.store (juce::jmax (1, outputBus.getNumChannels()));

        // a view over the first numChannels channels of the host buffer:
        // JUCE's convention is that the input channels come first and the
        // output channels overlap them.
        std::array<float*, limits::kMaxChannels> chans {};
        for (int c = 0; c < numChannels; ++c)
            chans[(size_t) c] = buffer.getWritePointer (c);
        juce::AudioBuffer<float> view (chans.data(), numChannels,
                                       buffer.getNumSamples());

        juce::AudioSourceChannelInfo info (&view, 0, n);
        audio_->render (info);
    }

    //==========================================================================
    void PluginSession::getStateInformation (juce::MemoryBlock& destData)
    {
        const juce::ScopedLock lock (lifecycle_);
        const auto text = presentation_ ? presentation_->save()
                                        : juce::JSON::toString (pieceToVar (state_->piece), false);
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

        const juce::ScopedLock lock (lifecycle_);
        if (presentation_) return presentation_->restore (v);
        try
        {
            PieceModel candidate;
            PieceDiagnostics diagnostics;
            if (! pieceFromVar (v, candidate, diagnostics)) return;
            state_->publish (*audio_, std::move (candidate));
            if (latencyCallback_) latencyCallback_ (audio_->latency (state_->piece.pages.at ((size_t) state_->piece.currentPage)));
        }
        catch (...)
        {
            juce::Logger::writeToLog ("UPICuitous: host state rejected");
        }
    }

    void PluginSession::setLatencyCallback (std::function<void (int)> callback)
    {
        latencyCallback_ = std::move (callback);
    }

    std::unique_ptr<PluginPresentation> PluginSession::attachPresentation (decltype (&makePresentation) create)
    {
        const juce::ScopedLock lock (lifecycle_);
        if (presentation_) return {};
        auto view = create (audio_, state_->piece, latencyCallback_);
        presentation_ = view.get();
        state_.reset();
        return view;
    }
}
