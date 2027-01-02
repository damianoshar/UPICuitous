#pragma once

#include "HostTestAccess.h"
#include "../ExactValue.h"
#include "SelfTestWP7Shared.h"
#include "SelfTestAccess.h"

//==============================================================================
// The WP7 independence checks (R8.4).
//
// The piece does not depend on the library: deleting the folder changes neither the piece nor its banks.
//
// The checks are the committed ones; the split only groups them by behaviour.
namespace upic
{
inline void runWP7IndependenceChecks (SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name,
                       const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };


        //======================================================================
        // 6. The piece does not depend on the library: deleting the folder
        //    changes neither the piece nor its banks.
        //======================================================================
        {

            useLibraryRoot ("independence");

            auto mcHolder = std::make_unique<MainComponent> (true);
            auto& mc = *mcHolder;
            check (mc.loadFromVar (testPiece (true, true)),
                   "wp7 independence: the piece loads");
            SelfTestAccess::selectWaveform (mc, 5);
            check (SelfTestAccess::libraryPublishWave (mc),
                   "wp7 independence: the wavetable publishes");
            SelfTestAccess::selectEnvelope (mc, 7);
            check (SelfTestAccess::libraryPublishEnvelope (mc),
                   "wp7 independence: the envelope publishes");

            const auto before = juce::JSON::toString (mc.pieceToVar(), false);
            const int waves = (int) SelfTestAccess::waveforms (mc).size();
            const int envs = (int) SelfTestAccess::envelopes (mc).size();

            upic::library_repository::rootFolder().deleteRecursively();

            check (juce::JSON::toString (mc.pieceToVar(), false) == before
                   && (int) SelfTestAccess::waveforms (mc).size() == waves
                   && (int) SelfTestAccess::envelopes (mc).size() == envs,
                   "wp7 independence: deleting the library does not change the piece");
        }

        //======================================================================
        // 6b. Route arbitration: a block uses one route, and a stale
        //     extraction generation cannot render beside another route.
        //======================================================================
        {
            useLibraryRoot ("routes");

            constexpr double sr = 44100.0;
            const auto sine = sineBuffer (441.0, 88200, sr);
            auto mcHolder = std::make_unique<MainComponent> (true);
            auto& mc = *mcHolder;
            mc.setSize (1280, 800);
            check (mc.loadFromVar (minimalPiece()),
                   "wp7 routes: the empty-score fixture loads");
            mc.prepareToPlay (512, sr);
            check (SelfTestAccess::setSampleSlot (mc, 0, sine, sr),
                   "wp7 routes: the preview material is installed");

            SelfTestAccess::openSampleExtract (mc);
            SelfTestAccess::sampleExtractDetect (mc);
            SelfTestAccess::sampleExtractPreview (mc);
            check (SelfTestAccess::sampleExtractPreviewUsesCycle (mc)
                   && SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::sampleExtract
                   && SelfTestAccess::audioPreviewRouteGeneration (mc)
                        == SelfTestAccess::sampleExtractPreviewGeneration (mc),
                   "wp7 routes: the extraction route publishes its snapshot generation",
                   juce::String (SelfTestAccess::audioPreviewRouteGeneration (mc)));

            juce::AudioBuffer<float> out (2, 512);
            juce::AudioSourceChannelInfo info (&out, 0, out.getNumSamples());
            const auto peakOf = [&out]
            {
                float peak = 0.0f;
                for (int c = 0; c < out.getNumChannels(); ++c)
                    for (int i = 0; i < out.getNumSamples(); ++i)
                        peak = juce::jmax (peak, std::abs (out.getSample (c, i)));
                return peak;
            };

            out.clear();
            mc.getNextAudioBlock (info);
            check (peakOf() > 0.001f,
                   "wp7 routes: the extracted route renders its own material",
                   juce::String (peakOf(), 4) + " peak");

            // The forced scrub route is applied after the snapshot is taken.
            // It must not render the extraction payload from that snapshot.
            SelfTestAccess::setAudioPreviewRouteOverride (mc, static_cast<int> (AudioPreviewRoute::scrub));
            out.clear();
            mc.getNextAudioBlock (info);
            check (SelfTestAccess::audioPreviewRouteSeen (mc) == AudioPreviewRoute::scrub
                   && peakOf() <= 1.0e-6f,
                   "wp7 routes: a scrub route excludes the extraction material",
                   juce::String (peakOf(), 7) + " peak");

            // The same transition, but with an extraction generation that is
            // one newer than the snapshot. The generation gate must reject it.
            const auto generation = SelfTestAccess::sampleExtractPreviewGeneration (mc);
            SelfTestAccess::setAudioPreviewRouteOverride (mc, static_cast<int> (AudioPreviewRoute::sampleExtract), 1);
            out.clear();
            mc.getNextAudioBlock (info);
            check (SelfTestAccess::audioPreviewRouteSeen (mc) == AudioPreviewRoute::sampleExtract
                   && SelfTestAccess::audioPreviewRouteGenerationSeen (mc) == generation + 1
                   && peakOf() <= 1.0e-6f,
                   "wp7 routes: a stale extraction generation renders nothing",
                   juce::String (SelfTestAccess::audioPreviewRouteGenerationSeen (mc))
                   + " / " + juce::String (peakOf(), 7));

            SelfTestAccess::setAudioPreviewRouteOverride (mc, -1);
            out.clear();
            mc.getNextAudioBlock (info);
            check (peakOf() > 0.001f,
                   "wp7 routes: clearing the override restores the extraction route",
                   juce::String (peakOf(), 4) + " peak");

            // The ordinary routes claim the same token. A scrub or freeze
            // cancels the extraction request instead of mixing with it.
            HostTestAccess::sampleExtractScrub (mc, 0.1);
            check (SelfTestAccess::sampleExtractPreviewRoute (mc) == SampleExtractRoute::none
                   && SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::scrub
                   && SelfTestAccess::audioPreviewRouteGeneration (mc)
                        == SelfTestAccess::ordinaryPreviewGeneration (mc)
                   && SelfTestAccess::sampleExtractPublishedRouteIsNone (mc),
                   "wp7 routes: a scrub cancels extraction and claims the route");

            // Closing the extraction panel must not release the ordinary
            // route that replaced it.
            SelfTestAccess::closeSampleExtract (mc);
            check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::scrub,
                   "wp7 routes: closing extraction does not steal the scrub route");

            SelfTestAccess::sampleExtractFreeze (mc, 0.1);
            check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::freeze
                   && SelfTestAccess::audioPreviewRouteGeneration (mc)
                        == SelfTestAccess::ordinaryPreviewGeneration (mc)
                   && SelfTestAccess::sampleExtractPreviewRoute (mc) == SampleExtractRoute::none,
                   "wp7 routes: a freeze replaces the scrub route exclusively");

            // A freeze-tail update is a new versioned record, published with
            // a matching route token. The held voice keeps its transport, but
            // no audio block may combine the new deadline with an old token.
            SelfTestAccess::sampleExtractFreezeStop (mc);
            check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::freeze
                   && SelfTestAccess::audioPreviewRouteGeneration (mc)
                        == SelfTestAccess::ordinaryPreviewGeneration (mc)
                   && SelfTestAccess::scrubFreezeStopAt (mc) > 0.0,
                   "wp7 routes: a freeze-tail update republishes one matching generation");

            // Expiry belongs to one freeze generation. A later tail update
            // must re-adopt the held freeze even if an older block expired
            // the previous generation just before the update was published.
            SelfTestAccess::sampleExtractFreezeStopAt (mc, juce::Time::getMillisecondCounterHiRes() + 1.0);
            const auto expiringGeneration = SelfTestAccess::ordinaryPreviewGeneration (mc);
            juce::Thread::sleep (5);
            out.clear();
            mc.getNextAudioBlock (info);
            check (SelfTestAccess::audioFreezeExpired (mc)
                   && SelfTestAccess::audioFreezeGeneration (mc) == expiringGeneration,
                   "wp7 routes: freeze expiry is tagged with its generation");
            SelfTestAccess::sampleExtractFreezeStopAt (mc, juce::Time::getMillisecondCounterHiRes() + 1000.0);
            out.clear();
            mc.getNextAudioBlock (info);
            check (! SelfTestAccess::audioFreezeExpired (mc)
                   && SelfTestAccess::audioFreezeActive (mc)
                   && SelfTestAccess::audioFreezeGeneration (mc)
                        == SelfTestAccess::ordinaryPreviewGeneration (mc),
                   "wp7 routes: a newer freeze tail re-adopts the held freeze");

            // Invalidating the captured extraction source is also an
            // extraction-only cancellation; the freeze keeps the token.
            check (SelfTestAccess::setSampleSlot (mc, 0, sineBuffer (330.0, 8192, sr), sr),
                   "wp7 routes: the replacement material is installed");
            check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::freeze,
                   "wp7 routes: invalidating extraction does not steal the freeze route");

            SelfTestAccess::sampleExtractFreezeCancel (mc);
            check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::none,
                   "wp7 routes: cancelling the freeze releases the route");

            // A deferred lifecycle cancellation owns one exact extraction
            // generation. A newer preview armed after the host request must
            // survive that old cancellation.
#if JUCE_MODAL_LOOPS_PERMITTED
            // The check below drains the real message queue, so the queue
            // must hold nothing else: the app's pending work (the timer
            // ticks, a queued layout) would otherwise run in the middle of
            // the scenario and the check would measure that work instead of
            // the deferred cancellation. The flush delivers it first.
            if (auto* const messages =
                    juce::MessageManager::getInstanceWithoutCreating();
                messages != nullptr && messages->isThisTheMessageThread())
                messages->runDispatchLoopUntil (20);
#endif
            SelfTestAccess::openSampleExtract (mc);
            SelfTestAccess::sampleExtractDetect (mc);
            SelfTestAccess::sampleExtractPreview (mc);
            check (SelfTestAccess::sampleExtractPreviewRoute (mc)
                       == SampleExtractRoute::extracted
                   && SelfTestAccess::audioPreviewRoute (mc)
                       == AudioPreviewRoute::sampleExtract,
                   "wp7 routes: the extraction route is armed before the generation test");
            const auto oldExtractionGeneration =
                SelfTestAccess::sampleExtractPreviewGeneration (mc);
            std::thread oldRelease ([&mc] { mc.releaseResources(); });
            oldRelease.join();
            SelfTestAccess::sampleExtractPreview (mc);
            const auto newExtractionGeneration =
                SelfTestAccess::sampleExtractPreviewGeneration (mc);

            // The release above queued the old generation's cancellation on
            // the message thread. Drain that real callback now: it must see
            // the newer generation and leave the new preview untouched.
#if JUCE_MODAL_LOOPS_PERMITTED
            if (auto* const messages =
                    juce::MessageManager::getInstanceWithoutCreating();
                messages != nullptr && messages->isThisTheMessageThread())
                messages->runDispatchLoopUntil (20);
#else
            SelfTestAccess::cancelSampleExtractPreviewGeneration (mc, oldExtractionGeneration);
#endif
            check (newExtractionGeneration > oldExtractionGeneration
                   && SelfTestAccess::sampleExtractPreviewRoute (mc)
                          != SampleExtractRoute::none
                   && SelfTestAccess::audioPreviewRoute (mc)
                          == AudioPreviewRoute::sampleExtract,
                   "wp7 routes: an old deferred cancellation preserves a newer extraction",
                   juce::String (newExtractionGeneration) + "/"
                     + juce::String (oldExtractionGeneration) + ", route "
                     + juce::String ((int) SelfTestAccess::sampleExtractPreviewRoute (mc))
                     + ", audio " + juce::String ((int) SelfTestAccess::audioPreviewRoute (mc)));

            // A device/host release cancels every route and clears the
            // ordinary route state, not only the extraction snapshot.
            HostTestAccess::sampleExtractScrub (mc, 0.2);
            check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::scrub
                   && SelfTestAccess::scrubPreviewActive (mc)
                   && SelfTestAccess::scrubPreviewRemaining (mc) > 0,
                   "wp7 routes: the scrub route is armed before the release");
            mc.releaseResources();
            check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::none
                   && ! SelfTestAccess::scrubPreviewActive (mc)
                   && ! SelfTestAccess::scrubFreezeActive (mc)
                   && SelfTestAccess::scrubPreviewRemaining (mc) == 0
                   && upic::exactlyEqual (SelfTestAccess::scrubFreezeStopAt (mc), 0.0)
                   && upic::exactlyEqual (SelfTestAccess::scrubFreezeTransitionStart (mc), 0.0)
                   && upic::exactlyEqual (SelfTestAccess::scrubFreezeTransitionEnd (mc), 0.0),
                   "wp7 routes: a host release clears every preview route");

            // The host may release from a non-message thread. The atomic
            // route state must disappear before that call returns; only the
            // panel cancellation is deferred to the message thread.
            HostTestAccess::sampleExtractScrub (mc, 0.2);
            check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::scrub,
                   "wp7 routes: the scrub route is armed before the off-thread release");
            std::thread hostRelease ([&mc] { mc.releaseResources(); });
            hostRelease.join();
            check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::none
                   && ! SelfTestAccess::scrubPreviewActive (mc)
                   && ! SelfTestAccess::scrubFreezeActive (mc)
                   && SelfTestAccess::scrubPreviewRemaining (mc) == 0,
                   "wp7 routes: an off-thread host release clears the route immediately");

            // Preparation is also a lifecycle boundary, even if the host did
            // not send a separate release first.
            HostTestAccess::sampleExtractScrub (mc, 0.2);
            mc.prepareToPlay (512, sr);
            check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::none
                   && ! SelfTestAccess::scrubPreviewActive (mc)
                   && ! SelfTestAccess::scrubFreezeActive (mc)
                   && SelfTestAccess::scrubPreviewRemaining (mc) == 0,
                   "wp7 routes: host preparation clears every preview route");

            // An ordinary request belongs to one piece. Replacing that piece
            // must end the request before the new model can be rendered.
            HostTestAccess::sampleExtractScrub (mc, 0.2);
            check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::scrub,
                   "wp7 routes: the scrub route is armed before the model replacement");
            check (mc.loadFromVar (minimalPiece()),
                   "wp7 routes: the replacement piece loads");
            check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::none
                   && ! SelfTestAccess::scrubPreviewActive (mc)
                   && ! SelfTestAccess::scrubFreezeActive (mc)
                   && SelfTestAccess::scrubPreviewRemaining (mc) == 0,
                   "wp7 routes: a model replacement cancels the ordinary route");

            // Play owns the score output. It ends the ordinary request, and
            // no new scrub/freeze claim is accepted until the transport is
            // stopped again.
            SelfTestAccess::sampleExtractFreeze (mc, 0.2);
            check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::freeze,
                   "wp7 routes: the freeze route is armed before transport start");
            SelfTestAccess::startPlayback (mc);
            check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::none
                   && ! SelfTestAccess::scrubPreviewActive (mc)
                   && ! SelfTestAccess::scrubFreezeActive (mc),
                   "wp7 routes: transport start cancels the ordinary route");
            HostTestAccess::sampleExtractScrub (mc, 0.2);
            check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::none,
                   "wp7 routes: a running transport refuses an ordinary preview");
            SelfTestAccess::stopPlayback (mc);
            check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::none
                   && ! SelfTestAccess::scrubPreviewActive (mc),
                   "wp7 routes: Stop does not revive the ordinary preview");
            for (int i = 0; i < 100 && SelfTestAccess::isPlaying (mc); ++i)
                mc.getNextAudioBlock (info);
            check (! SelfTestAccess::isPlaying (mc),
                   "wp7 routes: the stop fade settles before the next route test");
            HostTestAccess::sampleExtractScrub (mc, 0.2);
            check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::scrub,
                   "wp7 routes: a new ordinary preview is accepted after Stop");
            mc.prepareToPlay (512, sr);

            // Undo and redo restore through the same model loader. Both
            // boundaries must cancel a route armed against the old model.
            // The step is made by a real change (the page's acceleration,
            // through the knob's own handler): a bare mark moves the epoch
            // but writes no piece, and a command whose undo would restore
            // the piece to itself books no step to undo (U7a).
            mc.beginEdit ("Route ownership");
            SelfTestAccess::editPageWarp (mc, SelfTestAccess::pageWarp (mc) + 0.2);
            mc.endEdit();
            check (mc.undoDepth() > 0,
                   "wp7 routes: the route-ownership fixture creates an undo step");
            HostTestAccess::sampleExtractScrub (mc, 0.2);
            check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::scrub,
                   "wp7 routes: the scrub route is armed before undo");
            mc.undo();
            check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::none
                   && ! SelfTestAccess::scrubPreviewActive (mc),
                   "wp7 routes: undo cancels the ordinary route");
            HostTestAccess::sampleExtractScrub (mc, 0.2);
            check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::scrub,
                   "wp7 routes: the scrub route is armed before redo");
            mc.redo();
            check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::none
                   && ! SelfTestAccess::scrubPreviewActive (mc),
                   "wp7 routes: redo cancels the ordinary route");

            // A claim that captured its epoch just before a host boundary
            // must be stale when it finally takes the route lock. Pause the
            // claim at that exact point, run the boundary on a host thread,
            // and let the claim continue: it must refuse rather than re-arm
            // a route after preparation/release has closed the gate.
            SelfTestAccess::pauseNextAudioPreviewRouteClaim (mc);
            std::atomic<bool> boundarySawPause { false };
            std::thread boundary ([&mc, &boundarySawPause]
            {
                const auto deadline = juce::Time::getMillisecondCounterHiRes() + 2000.0;
                while (! SelfTestAccess::audioPreviewRouteClaimPaused (mc)
                       && juce::Time::getMillisecondCounterHiRes() < deadline)
                    juce::Thread::sleep (1);
                boundarySawPause.store (
                    SelfTestAccess::audioPreviewRouteClaimPaused (mc),
                    std::memory_order_release);
                mc.releaseResources();
                SelfTestAccess::resumeAudioPreviewRouteClaim (mc);
            });
            HostTestAccess::sampleExtractScrub (mc, 0.25);
            boundary.join();
            check (boundarySawPause.load (std::memory_order_acquire)
                   && SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::none
                   && ! SelfTestAccess::scrubPreviewActive (mc)
                   && SelfTestAccess::scrubPreviewRemaining (mc) == 0,
                   "wp7 routes: a claim racing a lifecycle boundary is refused");

            // The host release invalidated the preparation, so the audio
            // callback stays silent until the next preparation is applied.
            // The message thread applies it here, so the generation becomes
            // current again straight away.
            mc.prepareToPlay (512, sr);
            check (SelfTestAccess::audioPreparationIsCurrent (mc),
                   "wp7 routes: the preparation is current again after a host release");

            // The forced extraction route must also be safe before the audio
            // reader owns a snapshot. It may select the route, but it cannot
            // dereference a missing snapshot or render stale material.
            SelfTestAccess::setAudioPreviewSkipSnapshot (mc, true);
            SelfTestAccess::setAudioPreviewRouteOverride (mc, static_cast<int> (AudioPreviewRoute::sampleExtract));
            out.clear();
            mc.getNextAudioBlock (info);
            check (SelfTestAccess::audioPreviewRouteSeen (mc)
                       == AudioPreviewRoute::sampleExtract
                   && SelfTestAccess::audioPreviewRouteGenerationSeen (mc) == 0
                   && peakOf() <= 1.0e-6f,
                   "wp7 routes: a forced extraction route is null-safe without a snapshot",
                   juce::String (SelfTestAccess::audioPreviewRouteGenerationSeen (mc))
                   + " / " + juce::String (peakOf(), 7));
            SelfTestAccess::setAudioPreviewRouteOverride (mc, -1);
            SelfTestAccess::setAudioPreviewSkipSnapshot (mc, false);
        }

        //======================================================================
        // 6a-4. The audio itself proves the route ownership: a model
        //       replacement and a Stop leave the ordinary preview silent,
        //       and cancelling the ordinary route never steals the
        //       extraction route.
        //======================================================================
        {
            useLibraryRoot ("routeaudio");

            constexpr double sr = 44100.0;
            auto mcHolder = std::make_unique<MainComponent> (true);
            auto& mc = *mcHolder;
            check (mc.loadFromVar (audiblePiece()),
                   "wp7 route audio: the audible fixture loads");
            mc.prepareToPlay (512, sr);

            juce::AudioBuffer<float> out (2, 512);
            juce::AudioSourceChannelInfo info (&out, 0, out.getNumSamples());
            const auto peakOf = [&out]
            {
                float peak = 0.0f;
                for (int c = 0; c < out.getNumChannels(); ++c)
                    for (int i = 0; i < out.getNumSamples(); ++i)
                        peak = juce::jmax (peak, std::abs (out.getSample (c, i)));
                return peak;
            };

            // The armed scrub preview really renders, so the silence checks
            // below are not vacuous.
            HostTestAccess::sampleExtractScrub (mc, 0.2);
            out.clear();
            mc.getNextAudioBlock (info);
            check (peakOf() > 0.001f,
                   "wp7 route audio: the armed scrub preview renders sound",
                   juce::String (peakOf(), 6) + " peak");

            // A model replacement ends the request: the next block is silent.
            check (mc.loadFromVar (audiblePiece()),
                   "wp7 route audio: the replacement fixture loads");
            out.clear();
            mc.getNextAudioBlock (info);
            check (peakOf() <= 1.0e-6f,
                   "wp7 route audio: a model replacement leaves the ordinary preview silent",
                   juce::String (peakOf(), 7) + " peak");

            // Stop must not revive the ordinary preview either. The block
            // after the stop fade is silent.
            HostTestAccess::sampleExtractScrub (mc, 0.2);
            SelfTestAccess::startPlayback (mc);
            SelfTestAccess::stopPlayback (mc);
            for (int i = 0; i < 200 && SelfTestAccess::isPlaying (mc); ++i)
                mc.getNextAudioBlock (info);
            out.clear();
            mc.getNextAudioBlock (info);
            check (! SelfTestAccess::isPlaying (mc) && peakOf() <= 1.0e-6f,
                   "wp7 route audio: Stop leaves the ordinary preview silent",
                   juce::String (peakOf(), 7) + " peak");

            // The ordinary cancellation is the ordinary routes' business
            // only: an armed extraction preview keeps its route and its
            // material.
            check (SelfTestAccess::setSampleSlot (mc, 0, sineBuffer (441.0, 88200, sr), sr),
                   "wp7 route audio: the extraction material is installed");
            SelfTestAccess::openSampleExtract (mc);
            SelfTestAccess::sampleExtractDetect (mc);
            SelfTestAccess::sampleExtractPreview (mc);
            check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::sampleExtract,
                   "wp7 route audio: the extraction route is armed");
            SelfTestAccess::cancelOrdinaryPreviewRoutes (mc);
            out.clear();
            mc.getNextAudioBlock (info);
            check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::sampleExtract
                   && peakOf() > 0.001f,
                   "wp7 route audio: cancelling the ordinary routes preserves the extraction",
                   juce::String (peakOf(), 6) + " peak");
        }

        //======================================================================
        // 6b. The ordinary preview record is coherent under concurrent
        //     publication and audio-thread consumption.
        //======================================================================
        {
            useLibraryRoot ("coherence");

            constexpr double sr = 44100.0;
            auto mcHolder = std::make_unique<MainComponent> (true);
            auto& mc = *mcHolder;
            check (mc.loadFromVar (minimalPiece()),
                   "wp7 coherence: the fixture loads");
            mc.prepareToPlay (512, sr);

            juce::AudioBuffer<float> out (2, 512);
            juce::AudioSourceChannelInfo info (&out, 0, out.getNumSamples());
            std::atomic<bool> writerDone { false };
            std::atomic<bool> readerStarted { false };
            std::atomic<int> blocksRead { 0 };
            std::thread audioReader ([&]
            {
                readerStarted.store (true, std::memory_order_release);
                while (! writerDone.load (std::memory_order_acquire))
                {
                    out.clear();
                    mc.getNextAudioBlock (info);
                    blocksRead.fetch_add (1, std::memory_order_relaxed);
                }
            });

            const auto readerDeadline = juce::Time::getMillisecondCounterHiRes() + 2000.0;
            while (! readerStarted.load (std::memory_order_acquire)
                   && juce::Time::getMillisecondCounterHiRes() < readerDeadline)
                juce::Thread::sleep (1);
            for (int i = 0; i < 400; ++i)
            {
                if ((i & 1) == 0)
                    HostTestAccess::sampleExtractScrub (mc, 0.01 + (double) i * 0.001);
                else
                    SelfTestAccess::sampleExtractFreeze (mc, 0.01 + (double) i * 0.001);
            }
            writerDone.store (true, std::memory_order_release);
            audioReader.join();

            check (blocksRead.load (std::memory_order_relaxed) > 0
                   && SelfTestAccess::ordinaryPreviewCoherenceFailureCount (mc) == 0,
                   "wp7 coherence: concurrent route publication never forms a mixed record",
                   juce::String (blocksRead.load (std::memory_order_relaxed))
                   + " blocks, "
                   + juce::String (SelfTestAccess::ordinaryPreviewCoherenceFailureCount (mc))
                   + " failures");
        }

        //======================================================================
        // 6b-2. A host setup thread may prepare while the message thread
        //       replaces the model. Preparation must not read the model.
        //======================================================================
        {
            auto mcHolder = std::make_unique<MainComponent> (true);
            auto& mc = *mcHolder;
            check (mc.loadFromVar (minimalPiece()),
                   "wp7 host prepare: the fixture loads");

            std::atomic<int> preparations { 0 };
            std::thread host ([&]
            {
                for (int i = 0; i < 20; ++i)
                {
                    mc.prepareToPlay (512, 44100.0);
                    preparations.fetch_add (1, std::memory_order_relaxed);
                }
            });

            bool loadsSucceeded = true;
            for (int i = 0; i < 20; ++i)
                loadsSucceeded = loadsSucceeded && mc.loadFromVar (minimalPiece());
            host.join();

            check (preparations.load (std::memory_order_relaxed) == 20
                   && loadsSucceeded,
                   "wp7 host prepare: off-thread preparation is safe during model replacement");

            // The host thread only records the request; the message thread
            // applies it. The newest request must become the published
            // generation, otherwise the audio callback would stay silent for
            // ever after a host preparation.
            const bool generationPublished = drainMessageManagerQueueUntil (
                [&mc] { return SelfTestAccess::audioPreparationIsCurrent (mc); });

            check (generationPublished,
                   "wp7 host prepare: the message thread publishes the requested preparation generation",
                   juce::String (SelfTestAccess::audioPreparationGeneration (mc)));
        }

        //======================================================================
        // 6b-3. A deferred lifecycle cancellation cannot outlive an
        //       off-message-thread destruction of the component.
        //======================================================================
        {
            auto mcHolder = std::make_unique<MainComponent> (true);
            const auto gateAlive =
                SelfTestAccess::audioPreviewCallbackGateAliveFlag (*mcHolder);
            std::thread hostRelease ([&mcHolder] { mcHolder->releaseResources(); });
            hostRelease.join();

            std::atomic<bool> destroyStarted { false };
            std::atomic<bool> destroyFinished { false };
            std::thread destroyer ([&mcHolder, &destroyStarted, &destroyFinished]
            {
                destroyStarted.store (true, std::memory_order_release);
                mcHolder.reset();
                destroyFinished.store (true, std::memory_order_release);
            });

            const auto pumpStart = juce::Time::getMillisecondCounterHiRes();
            // The queued cancellation is dispatched only once the destructor
            // has begun, so the callback observes the gate the derived
            // destructor closed while the object is still in progress. The
            // destructor's MessageManager::Lock is granted by a message this
            // thread must dispatch (juce_MessageManager.cpp:299-345), so the
            // pump may not stop while the destruction is outstanding: a loop
            // that quits at its deadline starves the destructor and the join
            // after it then waits for a thread this one has stopped serving.
            // The budget below therefore reports, it does not release.
            const double starveAfter = 15000.0;
            const double reportAfter = 240000.0;
            bool reported = false;
            juce::int64 pumpTurns = 0, pumpMsgs = 0, budgetHits = 0, topId = 0, topRun = 0;
            double nextNoteAt = 5000.0;
            while (! destroyFinished.load (std::memory_order_acquire))
            {
                const double elapsed = juce::Time::getMillisecondCounterHiRes() - pumpStart;
                if (elapsed >= nextNoteAt && nextNoteAt < reportAfter)
                {
                    t.note ("wp7 6b-3 pump: destruction outstanding at " + juce::String (elapsed, 0)
                            + " ms - " + juce::String (pumpTurns) + " turns, " + juce::String (pumpMsgs)
                            + " messages dispatched, " + juce::String (budgetHits)
                            + " turns hit the 64/25ms budget, busiest message id " + juce::String (topId)
                            + " x" + juce::String (topRun));
                    nextNoteAt = elapsed < 30000.0 ? 30000.0 : (elapsed < 120000.0 ? 120000.0 : reportAfter);
                }
                if (elapsed > reportAfter && ! reported)
                {
                    reported = true;
                    check (false, "wp7 teardown: an off-thread release and destruction complete safely",
                           "still outstanding after " + juce::String (elapsed, 0) + " ms of pumping, "
                               + juce::String (pumpTurns) + " turns and " + juce::String (pumpMsgs)
                               + " messages; the pump keeps running because the destructor this row"
                                 " waits on is dispatched by this thread, and no second row is"
                                 " printed for this check");
                }
#if JUCE_WINDOWS
                PumpTurn turn;
                if (destroyStarted.load (std::memory_order_acquire) && pumpMessageManagerQueueOnce (&turn))
                {
                    ++pumpTurns;
                    pumpMsgs += turn.messages;
                    if (turn.hitBudget)
                        ++budgetHits;
                    if (turn.topCount > topRun)
                    {
                        topRun = turn.topCount;
                        topId = turn.topId;
                    }
                    continue;
                }
#endif
                juce::Thread::sleep (1);
            }
            destroyer.join();
            const double pumpMs = juce::Time::getMillisecondCounterHiRes() - pumpStart;

            // A stalled teardown has already been spoken for by the report above. Emitting a
            // second row under the same name would move the booked row count and the count of
            // distinct names, so the FAIL stays the only row this check prints.
            if (! reported)
            {
                t.note ("wp7 6b-3 pump: destruction took " + juce::String (pumpMs, 0) + " ms over "
                        + juce::String (pumpTurns) + " turns and " + juce::String (pumpMsgs)
                        + " dispatched messages, " + juce::String (budgetHits)
                        + " of them budget-bound, busiest message id " + juce::String (topId)
                        + " x" + juce::String (topRun));

                check (destroyFinished.load (std::memory_order_acquire),
                       "wp7 teardown: an off-thread release and destruction complete safely",
                       juce::String (pumpMs, 1) + " ms of pump over " + juce::String (pumpTurns)
                           + " turns and " + juce::String (pumpMsgs) + " messages"
                           + (pumpMs > starveAfter ? " past the 15 s the loop used to quit at" : ""));
            }
        }

        //======================================================================
        // 6c. The idle timer does not repaint the score on every tick.
        //======================================================================
        {
            auto mcHolder = std::make_unique<MainComponent> (true);
            auto& mc = *mcHolder;
            mc.stopTimer(); // make the count deterministic
            check (mc.loadFromVar (minimalPiece()),
                   "wp7 idle paint: the idle fixture loads");
            const auto before = SelfTestAccess::scoreTimerRepaintRequestCount (mc);
            mc.timerCallback();
            const auto afterFirst = SelfTestAccess::scoreTimerRepaintRequestCount (mc);
            mc.timerCallback();
            const auto afterSecond = SelfTestAccess::scoreTimerRepaintRequestCount (mc);
            check (afterFirst == before + 1 && afterSecond == afterFirst,
                   "wp7 idle paint: an idle timer tick does not repaint the score",
                   juce::String (before) + "/" + juce::String (afterFirst)
                   + "/" + juce::String (afterSecond));
        }
}
}
