#pragma once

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
            mc.selectWaveformForTest (5);
            check (SelfTestAccess::libraryPublishWave (mc),
                   "wp7 independence: the wavetable publishes");
            mc.selectEnvelopeForTest (7);
            check (SelfTestAccess::libraryPublishEnvelope (mc),
                   "wp7 independence: the envelope publishes");

            const auto before = juce::JSON::toString (mc.pieceToVar(), false);
            const int waves = (int) mc.waveformsForTest().size();
            const int envs = (int) mc.envelopesForTest().size();

            upic::library_repository::rootFolder().deleteRecursively();

            check (juce::JSON::toString (mc.pieceToVar(), false) == before
                   && (int) mc.waveformsForTest().size() == waves
                   && (int) mc.envelopesForTest().size() == envs,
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
            check (mc.setSampleSlotForTest (0, sine, sr),
                   "wp7 routes: the preview material is installed");

            mc.openSampleExtractForTest();
            SelfTestAccess::sampleExtractDetect (mc);
            SelfTestAccess::sampleExtractPreview (mc);
            check (mc.sampleExtractPreviewUsesCycleForTest()
                   && mc.audioPreviewRouteForTest() == AudioPreviewRoute::sampleExtract
                   && mc.audioPreviewRouteGenerationForTest()
                        == mc.sampleExtractPreviewGenerationForTest(),
                   "wp7 routes: the extraction route publishes its snapshot generation",
                   juce::String (mc.audioPreviewRouteGenerationForTest()));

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
            mc.setAudioPreviewRouteOverrideForTest (
                static_cast<int> (AudioPreviewRoute::scrub));
            out.clear();
            mc.getNextAudioBlock (info);
            check (mc.audioPreviewRouteSeenForTest() == AudioPreviewRoute::scrub
                   && peakOf() <= 1.0e-6f,
                   "wp7 routes: a scrub route excludes the extraction material",
                   juce::String (peakOf(), 7) + " peak");

            // The same transition, but with an extraction generation that is
            // one newer than the snapshot. The generation gate must reject it.
            const auto generation = mc.sampleExtractPreviewGenerationForTest();
            mc.setAudioPreviewRouteOverrideForTest (
                static_cast<int> (AudioPreviewRoute::sampleExtract), 1);
            out.clear();
            mc.getNextAudioBlock (info);
            check (mc.audioPreviewRouteSeenForTest() == AudioPreviewRoute::sampleExtract
                   && mc.audioPreviewRouteGenerationSeenForTest() == generation + 1
                   && peakOf() <= 1.0e-6f,
                   "wp7 routes: a stale extraction generation renders nothing",
                   juce::String (mc.audioPreviewRouteGenerationSeenForTest())
                   + " / " + juce::String (peakOf(), 7));

            mc.setAudioPreviewRouteOverrideForTest (-1);
            out.clear();
            mc.getNextAudioBlock (info);
            check (peakOf() > 0.001f,
                   "wp7 routes: clearing the override restores the extraction route",
                   juce::String (peakOf(), 4) + " peak");

            // The ordinary routes claim the same token. A scrub or freeze
            // cancels the extraction request instead of mixing with it.
            mc.sampleExtractScrubForTest (0.1);
            check (mc.sampleExtractPreviewRouteForTest() == SampleExtractRoute::none
                   && mc.audioPreviewRouteForTest() == AudioPreviewRoute::scrub
                   && mc.audioPreviewRouteGenerationForTest()
                        == mc.ordinaryPreviewGenerationForTest()
                   && mc.sampleExtractPublishedRouteIsNoneForTest(),
                   "wp7 routes: a scrub cancels extraction and claims the route");

            // Closing the extraction panel must not release the ordinary
            // route that replaced it.
            mc.closeSampleExtractForTest();
            check (mc.audioPreviewRouteForTest() == AudioPreviewRoute::scrub,
                   "wp7 routes: closing extraction does not steal the scrub route");

            SelfTestAccess::sampleExtractFreeze (mc, 0.1);
            check (mc.audioPreviewRouteForTest() == AudioPreviewRoute::freeze
                   && mc.audioPreviewRouteGenerationForTest()
                        == mc.ordinaryPreviewGenerationForTest()
                   && mc.sampleExtractPreviewRouteForTest() == SampleExtractRoute::none,
                   "wp7 routes: a freeze replaces the scrub route exclusively");

            // A freeze-tail update is a new versioned record, published with
            // a matching route token. The held voice keeps its transport, but
            // no audio block may combine the new deadline with an old token.
            SelfTestAccess::sampleExtractFreezeStop (mc);
            check (mc.audioPreviewRouteForTest() == AudioPreviewRoute::freeze
                   && mc.audioPreviewRouteGenerationForTest()
                        == mc.ordinaryPreviewGenerationForTest()
                   && mc.scrubFreezeStopAtForTest() > 0.0,
                   "wp7 routes: a freeze-tail update republishes one matching generation");

            // Expiry belongs to one freeze generation. A later tail update
            // must re-adopt the held freeze even if an older block expired
            // the previous generation just before the update was published.
            mc.sampleExtractFreezeStopAtForTest (
                juce::Time::getMillisecondCounterHiRes() + 1.0);
            const auto expiringGeneration = mc.ordinaryPreviewGenerationForTest();
            juce::Thread::sleep (5);
            out.clear();
            mc.getNextAudioBlock (info);
            check (mc.audioFreezeExpiredForTest()
                   && mc.audioFreezeGenerationForTest() == expiringGeneration,
                   "wp7 routes: freeze expiry is tagged with its generation");
            mc.sampleExtractFreezeStopAtForTest (
                juce::Time::getMillisecondCounterHiRes() + 1000.0);
            out.clear();
            mc.getNextAudioBlock (info);
            check (! mc.audioFreezeExpiredForTest()
                   && mc.audioFreezeActiveForTest()
                   && mc.audioFreezeGenerationForTest()
                        == mc.ordinaryPreviewGenerationForTest(),
                   "wp7 routes: a newer freeze tail re-adopts the held freeze");

            // Invalidating the captured extraction source is also an
            // extraction-only cancellation; the freeze keeps the token.
            check (mc.setSampleSlotForTest (
                       0, sineBuffer (330.0, 8192, sr), sr),
                   "wp7 routes: the replacement material is installed");
            check (mc.audioPreviewRouteForTest() == AudioPreviewRoute::freeze,
                   "wp7 routes: invalidating extraction does not steal the freeze route");

            SelfTestAccess::sampleExtractFreezeCancel (mc);
            check (mc.audioPreviewRouteForTest() == AudioPreviewRoute::none,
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
            mc.openSampleExtractForTest();
            SelfTestAccess::sampleExtractDetect (mc);
            SelfTestAccess::sampleExtractPreview (mc);
            check (mc.sampleExtractPreviewRouteForTest()
                       == SampleExtractRoute::extracted
                   && mc.audioPreviewRouteForTest()
                       == AudioPreviewRoute::sampleExtract,
                   "wp7 routes: the extraction route is armed before the generation test");
            const auto oldExtractionGeneration =
                mc.sampleExtractPreviewGenerationForTest();
            std::thread oldRelease ([&mc] { mc.releaseResources(); });
            oldRelease.join();
            SelfTestAccess::sampleExtractPreview (mc);
            const auto newExtractionGeneration =
                mc.sampleExtractPreviewGenerationForTest();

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
                   && mc.sampleExtractPreviewRouteForTest()
                          != SampleExtractRoute::none
                   && mc.audioPreviewRouteForTest()
                          == AudioPreviewRoute::sampleExtract,
                   "wp7 routes: an old deferred cancellation preserves a newer extraction",
                   juce::String (newExtractionGeneration) + "/"
                     + juce::String (oldExtractionGeneration) + ", route "
                     + juce::String ((int) mc.sampleExtractPreviewRouteForTest())
                     + ", audio " + juce::String ((int) mc.audioPreviewRouteForTest()));

            // A device/host release cancels every route and clears the
            // ordinary route state, not only the extraction snapshot.
            mc.sampleExtractScrubForTest (0.2);
            check (mc.audioPreviewRouteForTest() == AudioPreviewRoute::scrub
                   && mc.scrubPreviewActiveForTest()
                   && mc.scrubPreviewRemainingForTest() > 0,
                   "wp7 routes: the scrub route is armed before the release");
            mc.releaseResources();
            check (mc.audioPreviewRouteForTest() == AudioPreviewRoute::none
                   && ! mc.scrubPreviewActiveForTest()
                   && ! mc.scrubFreezeActiveForTest()
                   && mc.scrubPreviewRemainingForTest() == 0
                   && mc.scrubFreezeStopAtForTest() == 0.0
                   && mc.scrubFreezeTransitionStartForTest() == 0.0
                   && mc.scrubFreezeTransitionEndForTest() == 0.0,
                   "wp7 routes: a host release clears every preview route");

            // The host may release from a non-message thread. The atomic
            // route state must disappear before that call returns; only the
            // panel cancellation is deferred to the message thread.
            mc.sampleExtractScrubForTest (0.2);
            check (mc.audioPreviewRouteForTest() == AudioPreviewRoute::scrub,
                   "wp7 routes: the scrub route is armed before the off-thread release");
            std::thread hostRelease ([&mc] { mc.releaseResources(); });
            hostRelease.join();
            check (mc.audioPreviewRouteForTest() == AudioPreviewRoute::none
                   && ! mc.scrubPreviewActiveForTest()
                   && ! mc.scrubFreezeActiveForTest()
                   && mc.scrubPreviewRemainingForTest() == 0,
                   "wp7 routes: an off-thread host release clears the route immediately");

            // Preparation is also a lifecycle boundary, even if the host did
            // not send a separate release first.
            mc.sampleExtractScrubForTest (0.2);
            mc.prepareToPlay (512, sr);
            check (mc.audioPreviewRouteForTest() == AudioPreviewRoute::none
                   && ! mc.scrubPreviewActiveForTest()
                   && ! mc.scrubFreezeActiveForTest()
                   && mc.scrubPreviewRemainingForTest() == 0,
                   "wp7 routes: host preparation clears every preview route");

            // An ordinary request belongs to one piece. Replacing that piece
            // must end the request before the new model can be rendered.
            mc.sampleExtractScrubForTest (0.2);
            check (mc.audioPreviewRouteForTest() == AudioPreviewRoute::scrub,
                   "wp7 routes: the scrub route is armed before the model replacement");
            check (mc.loadFromVar (minimalPiece()),
                   "wp7 routes: the replacement piece loads");
            check (mc.audioPreviewRouteForTest() == AudioPreviewRoute::none
                   && ! mc.scrubPreviewActiveForTest()
                   && ! mc.scrubFreezeActiveForTest()
                   && mc.scrubPreviewRemainingForTest() == 0,
                   "wp7 routes: a model replacement cancels the ordinary route");

            // Play owns the score output. It ends the ordinary request, and
            // no new scrub/freeze claim is accepted until the transport is
            // stopped again.
            SelfTestAccess::sampleExtractFreeze (mc, 0.2);
            check (mc.audioPreviewRouteForTest() == AudioPreviewRoute::freeze,
                   "wp7 routes: the freeze route is armed before transport start");
            mc.startPlaybackForTest();
            check (mc.audioPreviewRouteForTest() == AudioPreviewRoute::none
                   && ! mc.scrubPreviewActiveForTest()
                   && ! mc.scrubFreezeActiveForTest(),
                   "wp7 routes: transport start cancels the ordinary route");
            mc.sampleExtractScrubForTest (0.2);
            check (mc.audioPreviewRouteForTest() == AudioPreviewRoute::none,
                   "wp7 routes: a running transport refuses an ordinary preview");
            mc.stopPlaybackForTest();
            check (mc.audioPreviewRouteForTest() == AudioPreviewRoute::none
                   && ! mc.scrubPreviewActiveForTest(),
                   "wp7 routes: Stop does not revive the ordinary preview");
            for (int i = 0; i < 100 && mc.isPlayingForTest(); ++i)
                mc.getNextAudioBlock (info);
            check (! mc.isPlayingForTest(),
                   "wp7 routes: the stop fade settles before the next route test");
            mc.sampleExtractScrubForTest (0.2);
            check (mc.audioPreviewRouteForTest() == AudioPreviewRoute::scrub,
                   "wp7 routes: a new ordinary preview is accepted after Stop");
            mc.prepareToPlay (512, sr);

            // Undo and redo restore through the same model loader. Both
            // boundaries must cancel a route armed against the old model.
            mc.beginEdit ("Route ownership");
            mc.markModelChanged();
            mc.endEdit();
            check (mc.undoDepth() > 0,
                   "wp7 routes: the route-ownership fixture creates an undo step");
            mc.sampleExtractScrubForTest (0.2);
            check (mc.audioPreviewRouteForTest() == AudioPreviewRoute::scrub,
                   "wp7 routes: the scrub route is armed before undo");
            mc.undo();
            check (mc.audioPreviewRouteForTest() == AudioPreviewRoute::none
                   && ! mc.scrubPreviewActiveForTest(),
                   "wp7 routes: undo cancels the ordinary route");
            mc.sampleExtractScrubForTest (0.2);
            check (mc.audioPreviewRouteForTest() == AudioPreviewRoute::scrub,
                   "wp7 routes: the scrub route is armed before redo");
            mc.redo();
            check (mc.audioPreviewRouteForTest() == AudioPreviewRoute::none
                   && ! mc.scrubPreviewActiveForTest(),
                   "wp7 routes: redo cancels the ordinary route");

            // A claim that captured its epoch just before a host boundary
            // must be stale when it finally takes the route lock. Pause the
            // claim at that exact point, run the boundary on a host thread,
            // and let the claim continue: it must refuse rather than re-arm
            // a route after preparation/release has closed the gate.
            mc.pauseNextAudioPreviewRouteClaimForTest();
            std::atomic<bool> boundarySawPause { false };
            std::thread boundary ([&mc, &boundarySawPause]
            {
                const auto deadline = juce::Time::getMillisecondCounterHiRes() + 2000.0;
                while (! mc.audioPreviewRouteClaimPausedForTest()
                       && juce::Time::getMillisecondCounterHiRes() < deadline)
                    juce::Thread::sleep (1);
                boundarySawPause.store (
                    mc.audioPreviewRouteClaimPausedForTest(),
                    std::memory_order_release);
                mc.releaseResources();
                mc.resumeAudioPreviewRouteClaimForTest();
            });
            mc.sampleExtractScrubForTest (0.25);
            boundary.join();
            check (boundarySawPause.load (std::memory_order_acquire)
                   && mc.audioPreviewRouteForTest() == AudioPreviewRoute::none
                   && ! mc.scrubPreviewActiveForTest()
                   && mc.scrubPreviewRemainingForTest() == 0,
                   "wp7 routes: a claim racing a lifecycle boundary is refused");

            // The host release invalidated the preparation, so the audio
            // callback stays silent until the next preparation is applied.
            // The message thread applies it here, so the generation becomes
            // current again straight away.
            mc.prepareToPlay (512, sr);
            check (mc.audioPreparationIsCurrentForTest(),
                   "wp7 routes: the preparation is current again after a host release");

            // The forced extraction route must also be safe before the audio
            // reader owns a snapshot. It may select the route, but it cannot
            // dereference a missing snapshot or render stale material.
            mc.setAudioPreviewSkipSnapshotForTest (true);
            mc.setAudioPreviewRouteOverrideForTest (
                static_cast<int> (AudioPreviewRoute::sampleExtract));
            out.clear();
            mc.getNextAudioBlock (info);
            check (mc.audioPreviewRouteSeenForTest()
                       == AudioPreviewRoute::sampleExtract
                   && mc.audioPreviewRouteGenerationSeenForTest() == 0
                   && peakOf() <= 1.0e-6f,
                   "wp7 routes: a forced extraction route is null-safe without a snapshot",
                   juce::String (mc.audioPreviewRouteGenerationSeenForTest())
                   + " / " + juce::String (peakOf(), 7));
            mc.setAudioPreviewRouteOverrideForTest (-1);
            mc.setAudioPreviewSkipSnapshotForTest (false);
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
            mc.sampleExtractScrubForTest (0.2);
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
            mc.sampleExtractScrubForTest (0.2);
            mc.startPlaybackForTest();
            mc.stopPlaybackForTest();
            for (int i = 0; i < 200 && mc.isPlayingForTest(); ++i)
                mc.getNextAudioBlock (info);
            out.clear();
            mc.getNextAudioBlock (info);
            check (! mc.isPlayingForTest() && peakOf() <= 1.0e-6f,
                   "wp7 route audio: Stop leaves the ordinary preview silent",
                   juce::String (peakOf(), 7) + " peak");

            // The ordinary cancellation is the ordinary routes' business
            // only: an armed extraction preview keeps its route and its
            // material.
            check (mc.setSampleSlotForTest (
                       0, sineBuffer (441.0, 88200, sr), sr),
                   "wp7 route audio: the extraction material is installed");
            mc.openSampleExtractForTest();
            SelfTestAccess::sampleExtractDetect (mc);
            SelfTestAccess::sampleExtractPreview (mc);
            check (mc.audioPreviewRouteForTest() == AudioPreviewRoute::sampleExtract,
                   "wp7 route audio: the extraction route is armed");
            mc.cancelOrdinaryPreviewRoutesForTest();
            out.clear();
            mc.getNextAudioBlock (info);
            check (mc.audioPreviewRouteForTest() == AudioPreviewRoute::sampleExtract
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
                    mc.sampleExtractScrubForTest (0.01 + (double) i * 0.001);
                else
                    SelfTestAccess::sampleExtractFreeze (mc, 0.01 + (double) i * 0.001);
            }
            writerDone.store (true, std::memory_order_release);
            audioReader.join();

            check (blocksRead.load (std::memory_order_relaxed) > 0
                   && mc.ordinaryPreviewCoherenceFailureCountForTest() == 0,
                   "wp7 coherence: concurrent route publication never forms a mixed record",
                   juce::String (blocksRead.load (std::memory_order_relaxed))
                   + " blocks, "
                   + juce::String (mc.ordinaryPreviewCoherenceFailureCountForTest())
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
                [&mc] { return mc.audioPreparationIsCurrentForTest(); });

            check (generationPublished,
                   "wp7 host prepare: the message thread publishes the requested preparation generation",
                   juce::String (mc.audioPreparationGenerationForTest()));
        }

        //======================================================================
        // 6b-3. A deferred lifecycle cancellation cannot outlive an
        //       off-message-thread destruction of the component.
        //======================================================================
        {
            auto mcHolder = std::make_unique<MainComponent> (true);
            const auto gateClosed =
                mcHolder->audioPreviewCallbackGateClosedFlagForTest();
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

            const auto deadline = juce::Time::getMillisecondCounterHiRes() + 5000.0;
            while (! destroyFinished.load (std::memory_order_acquire)
                   && juce::Time::getMillisecondCounterHiRes() < deadline)
            {
#if JUCE_WINDOWS
                // Wait until the destructor has closed the callback gate
                // before dispatching the queued cancellation. The callback
                // must observe the closed gate while the derived destructor
                // is still in progress.
                if (gateClosed != nullptr
                    && gateClosed->load (std::memory_order_acquire)
                    && pumpMessageManagerQueueOnce())
                    continue;
                juce::Thread::sleep (1);
#else
                juce::Thread::sleep (1);
#endif
            }
            destroyer.join();

            check (destroyFinished.load (std::memory_order_acquire),
                   "wp7 teardown: an off-thread release and destruction complete safely");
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
            const auto before = mc.scoreTimerRepaintRequestCountForTest();
            mc.timerCallback();
            const auto afterFirst = mc.scoreTimerRepaintRequestCountForTest();
            mc.timerCallback();
            const auto afterSecond = mc.scoreTimerRepaintRequestCountForTest();
            check (afterFirst == before + 1 && afterSecond == afterFirst,
                   "wp7 idle paint: an idle timer tick does not repaint the score",
                   juce::String (before) + "/" + juce::String (afterFirst)
                   + "/" + juce::String (afterSecond));
        }
}
}
