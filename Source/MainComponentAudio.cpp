#include "ExactValue.h"
#include "MainComponent.h"
#include "ApplicationAudio.h"
#include <atomic>
#include <cmath>
#include <memory>
#if GUERRERO_INTEGRATION && UPIC_LAB_WORKSPACE
#include "guerrero/core/OfflineRender.h"
#endif

//==============================================================================
// R6.3: the preview routes.
//
// The route token, the ordinary record, its handover and the arbitration
// table have one owner now (`Source/PreviewRouter.h`). This file keeps the
// shell's side of the four ordinary calls - the transport question, the
// lifecycle epoch capture, the selftest pause hook and the extraction
// cancellation the router asks for - and the audio thread's consumption.

//==============================================================================
// R6.3: the shell's side of the ordinary preview claims.
//
// The router owns the table; the shell owns the questions only it can
// answer. A claim refuses a running transport, captures the lifecycle epoch,
// supplies the material's dimensions, and hands the router the extraction
// cancellation that keeps the two families exclusive. The router applies the
// table under its own lock.
bool MainComponent::claimScrubPreviewRoute (double timeSec, double rate)
{
    // A stopped score may be auditioned, but a running transport owns the
    // score output. Refuse the preview rather than letting it resume after
    // Stop with stale transport state.
    if (transportActive())
        return false;

    const auto routeEpoch = applicationAudio->previewRouter.captureEpoch();

    // Selftest-only: hold the claim after its epoch capture so the host
    // lifecycle boundary can run first. Production never enables this.
    if (applicationAudio->audioPreviewRouteClaimPauseRequestedForTest.exchange (
            false, std::memory_order_acq_rel))
    {
        applicationAudio->audioPreviewRouteClaimPausedFlagForTest.store (true, std::memory_order_release);
        const auto deadline = juce::Time::getMillisecondCounterHiRes() + 2000.0;
        while (! applicationAudio->audioPreviewRouteClaimResumeForTest.load (std::memory_order_acquire)
               && juce::Time::getMillisecondCounterHiRes() < deadline)
            juce::Thread::sleep (1);
        // A missed test handshake must never hang the suite. The claim is
        // stale by construction if its resume signal did not arrive.
        if (! applicationAudio->audioPreviewRouteClaimResumeForTest.load (std::memory_order_acquire))
            return false;
    }

    return applicationAudio->previewRouter.claimScrub (
        routeEpoch, timeSec, rate,
        applicationAudio->scrubPreviewLen.load (std::memory_order_relaxed),
        [this]
        {
            // Only an armed extraction preview needs cancelling; the router
            // cannot see the shell's panel state.
            if (sampleExtractPreviewState.route != SampleExtractRoute::none)
                cancelSampleExtractPreview();
        });
}

bool MainComponent::claimScrubFreezeRoute (double timeSec)
{
    if (transportActive())
        return false;

    return applicationAudio->previewRouter.claimFreeze (
        applicationAudio->previewRouter.captureEpoch(), timeSec, (double) scrubCrossMs,
        applicationAudio->scrubPreviewLen.load (std::memory_order_relaxed),
        [this]
        {
            if (sampleExtractPreviewState.route != SampleExtractRoute::none)
                cancelSampleExtractPreview();
        });
}

void MainComponent::updateScrubFreezeStop (double stopAtMs)
{
    applicationAudio->previewRouter.updateFreezeStop (stopAtMs);
}

void MainComponent::cancelScrubFreezeRoute()
{
    applicationAudio->previewRouter.cancelFreeze();
}

void MainComponent::cancelOrdinaryPreviewRoutes()
{
    applicationAudio->previewRouter.cancelOrdinary();
}

//==============================================================================
// The realtime audio path: the snapshot the audio thread reads, the block
// callback, the score render and the device settings.

//==============================================================================
// v1.18 (wave 15): snapshot publication + the small message <-> audio
// signals. All of these are called on the message thread.
void MainComponent::prepareVocodersIfNeeded (int sampleMode, int liveMode)
{
    applicationAudio->prepareVocoders (pages, currentPage, sampleMode, liveMode);
}

void MainComponent::publishModelSnapshot (bool continuous)
{
    // v1.33.4 (M21): the vocoder's memory is prepared before the snapshot
    // goes out, so an arc that plays through the vocoder finds it there
    prepareVocodersIfNeeded (applicationAudio->engine.getSamplePitchMode(), applicationAudio->engine.getLivePitchMode());
    auto* snap = new ModelSnapshot();
    snap->waveforms = waveforms;
    snap->envelopes = envelopes;
    snap->amplitudeTables = ampTables;
    snap->sequences = sequences;
    snap->channels = channels;
    snap->pages = pages;
    snap->slots = sampleSlots; // shared buffers: only the pointers are copied
    // WP7: the sample extraction panel's A/B preview is built here, on the
    // message thread. The audio thread only reads the finished page.
    addSampleExtractPreview (*snap);

    // Keep a message-thread-owned copy for the selftest. The audio reader's
    // live snapshot pointer is not safe to inspect from this thread: the
    // reader may retire and the writer may free that snapshot at any time.
    publishedSampleExtractPreview.state = snap->sampleExtractPreview;
    publishedSampleExtractPreview.page = snap->samplePreviewPage;
    publishedSampleExtractPreview.slots = snap->samplePreviewSlots;
    publishedSampleExtractPreview.waves = snap->samplePreviewWaves;
    publishedSampleExtractPreview.envelopes = snap->samplePreviewEnvelopes;

    {
        const auto route = static_cast<std::uint64_t> (
            snap->sampleExtractPreview.route);
        const bool hasPayload = snap->samplePreviewPage != nullptr
                             && (! snap->samplePreviewSlots.empty()
                                 || ! snap->samplePreviewWaves.empty());
        applicationAudio->publishedSampleExtractSnapshotState.store (
            route | (hasPayload ? std::uint64_t { 4 } : std::uint64_t { 0 }),
            std::memory_order_release);
    }
    snap->currentPage = currentPage;
    snap->pageEpoch = applicationAudio->pageEpoch.load(std::memory_order_relaxed);
    snap->seqPages = seqPages;
    snap->loopPage = loopPage;
    ApplicationAudio::compilePages (*snap);

    // v1.33.4 (M22): the revision this snapshot was built from
    snap->revision = document.revision();
    // L2: a live drag edit updates the sounding model in place; the reader
    // must not fade/reset the voices for it.
    snap->continuous = continuous;
    // R6.2: the publisher owns the handover, the policy and the count. The
    // epoch is what the status timer watches - it moves with every change,
    // so a drag is published while it is drawn. The revision moves once per
    // command.
    const auto publishedEpoch = document.epoch();
    const auto publishedMs = (uint64_t) juce::Time::getMillisecondCounter();
    applicationAudio->snapshotPublisher.publish (snap, publishedEpoch, publishedMs);
}

void MainComponent::seekPlayhead(double t)
{
    if (! applyingNetworkAction && networkSync.role() == upic::NetworkSync::Role::leader)
        networkSync.seek (juce::Time::getMillisecondCounter(), t,
                          transportActive() && ! transportStopping(), networkSend);
    playheadSec = t;
    applicationAudio->playheadAtEnd.store(false, std::memory_order_relaxed);
    applicationAudio->seekTo.store(t, std::memory_order_relaxed);
    applicationAudio->seekSerial.fetch_add(1, std::memory_order_relaxed);
}

void MainComponent::bumpPageEpoch()
{
    applicationAudio->pageEpoch.fetch_add(1, std::memory_order_relaxed);
}

void MainComponent::requestEngineReset()
{
    applicationAudio->engineResetSerial.fetch_add(1, std::memory_order_relaxed);
}

double MainComponent::displayPlayhead() const
{
    return transportActive()
               ? applicationAudio->playheadPublished.load(std::memory_order_relaxed)
               : playheadSec;
}

void MainComponent::startPlayback()
{
    if (! applyingNetworkAction && networkSync.role() != upic::NetworkSync::Role::off)
    {
        if (networkSync.role() == upic::NetworkSync::Role::follower)
        {
            flash ("Waiting for the network leader. Choose Sync Off for local playback.");
            return;
        }
        if (! transportActive())
        {
            const double at = displayPlayhead();
            networkSync.play (juce::Time::getMillisecondCounter(),
                              at >= curPage().durationSec - 0.05 ? 0.0 : at, networkSend);
        }
        return;
    }
#if GUERRERO_INTEGRATION && UPIC_LAB_WORKSPACE
    // One playing surface: starting the host transport ends lab audition.
    if (labPlaybackIsPlaying())
        stopLabPlayback();
#endif
    // R6.1: the machine owns the table. It says what a Play does from here,
    // and it changes the state after the shell's side effects are in place.
    bool hasLive = false;

    const auto outcome = applicationAudio->transportMachine.play ([&] (upic::TransportOutcome what)
    {
        // WP7: the score and the preview routes are separate. Play ends both
        // the ordinary scrub/freeze request and the extraction preview; neither
        // may resume with stale transport state after Stop.
        cancelOrdinaryPreviewRoutes();
        cancelSampleExtractPreview();

        // a Stop click after Play is a fresh single click, not a double-click
        lastStopClickMs = -1.0e9;

        // Play while the stop fade is still running: cancel it with the SAME
        // gain envelope. The fade had not finished, so the engine was not reset
        // and the voices still hold their positions; the gain simply ramps back
        // up from where the fade reached. (The old code cleared wantsStop and
        // forced the next block to full gain - a step at the block boundary.)
        if (what != upic::TransportOutcome::started)
            return;

        // A new run: any deferred stop raised for the previous run is now stale.
        applicationAudio->transportRun.fetch_add (1, std::memory_order_acq_rel);
#if GUERRERO_INTEGRATION
        // Republish so the schedule and the score overlay reflect the current
        // document and material. The build runs here, on the message thread;
        // the audio thread only takes the finished snapshot. The event
        // renderer keeps the transport position, so a Play at 5 s does not
        // replay the composition's beat-zero notes.
        hasLive = publishGuerreroSchedule();
#endif

        // Stopped: a fresh start.
        juce::ScopedLock l(dataLock);
        // the audio thread owns the playhead: only seek when the piece ended
        const double rate = applicationAudio->audioPlayRate;
        // direction-aware seek: playing backwards from the start wraps to the end
        if (rate < 0.0)
        {
            if (applicationAudio->playheadAtEnd.load(std::memory_order_relaxed)
                || displayPlayhead() <= 0.05)
                seekPlayhead(curPage().durationSec);
        }
        else if (applicationAudio->playheadAtEnd.load(std::memory_order_relaxed)
              || displayPlayhead() >= curPage().durationSec - 0.05)
        {
            seekPlayhead(0.0);
        }
        requestEngineReset(); // re-anchor every voice at the playhead
        for (auto& a : curPage().arcs)
            if (a.mode == 2 && ! a.muted) { hasLive = true; break; }
    });

    // F1: Play while the transport is starting or playing is a no-op. The
    // accepted decision (2026-11-17) is explicit: a restart is its own
    // command, not something a second Play click can do by accident. The
    // old code reset the engine here, which cut every voice and re-anchored
    // it mid-phrase - the reported "Start/Stop" bug.
    if (outcome == upic::TransportOutcome::ignored)
        return;

    // Live arcs are silent without input: enable it on first playback.
    if (hasLive && ! inputEnabled)
        ensureLiveInputFor ([safe = juce::Component::SafePointer<MainComponent> (this)] (bool ready)
        {
            if (safe != nullptr && ! ready)
                safe->flash ("Live material is silent without audio input");
        });
    score.setPlaying(true);
    playBtn.setButtonText("Playing...");
}

void MainComponent::stopPlayback(bool fromAudio)
{
    if (! applyingNetworkAction)
    {
        if (networkSync.role() == upic::NetworkSync::Role::leader)
            networkSync.stop (juce::Time::getMillisecondCounter(), displayPlayhead(), networkSend);
        else if (! fromAudio && networkSync.role() == upic::NetworkSync::Role::follower)
            setNetworkRole (upic::NetworkSync::Role::off);
    }
    // WP4 fix: the ordinary Stop returns the transport to the internal
    // source; the sequence is re-armed only by its own Play.
    applicationAudio->seqPlayActive.store (false, std::memory_order_relaxed);
    {
        juce::ScopedLock l(dataLock);
        // R6.1: the machine owns the table. F1: the stop is a state, not a
        // flag. The audio thread keeps rendering and ramps the score to
        // silence over kStopFadeSec, then halts on its own (Stopping ->
        // Stopped).
        const auto outcome = applicationAudio->transportMachine.stop();
        if (outcome == upic::TransportOutcome::idle)
        {
            // Idle: a plain Stop click is a no-op. Only the stop posted by
            // the audio thread knows where the fade / page end landed -
            // syncing on a plain Stop click while idle would overwrite a
            // scrub with the last playback position.
            if (fromAudio)
            {
                const double p = applicationAudio->playheadPublished.load(std::memory_order_relaxed);
                if (p > 0.0) playheadSec = p;
            }
        }
        // Stopping: a second Stop is a no-op - the fade is already running.
    }
    score.setPlaying(transportActive());
    playBtn.setButtonText("Play"); // reusable at once (Play cancels the fade)
}

//==============================================================================
//==============================================================================
void MainComponent::prepareToPlay(int samplesPerBlockExpected, double sampleRate)
{
    // A host preparation is a request, not permission for the host thread to
    // touch the model or its engines. Publish the request first; the
    // requested and published generations then tell the audio callback
    // whether the matching preparation is live. R6.4: the generations are
    // the runtime's (`Source/AudioRuntime.h`).
    const auto generation = applicationAudio->audioRuntime.requestPreparation();

    auto* const messages = juce::MessageManager::getInstanceWithoutCreating();
    const bool onMessageThread = messages != nullptr
                              && messages->isThisTheMessageThread();
    if (onMessageThread)
    {
        applyAudioPreparation (generation, samplesPerBlockExpected, sampleRate);
        return;
    }

    // End the old device's routes immediately, even though the new engine
    // preparation has to wait for the message thread. The actual preparation
    // repeats the boundary when it applies the request.
    cancelPreviewRoutesForHostLifecycle();

    if (messages != nullptr)
    {
        postToMessageThread ([generation, samplesPerBlockExpected, sampleRate]
                            (MainComponent& component)
        {
            component.applyAudioPreparation (generation,
                                             samplesPerBlockExpected,
                                             sampleRate);
        });
    }
    else
    {
        // There is no message thread to own the model/engine preparation.
        // Leave the requested generation unpublished; the callback stays
        // silent rather than mutating message-owned state on this thread.
        juce::Logger::writeToLog (
            "UPICuitous: host preparation could not reach the message thread");
    }
}

void MainComponent::invalidateAudioPreparation()
{
    applicationAudio->audioRuntime.invalidatePreparation();
}

void MainComponent::applyAudioPreparation (std::uint64_t generation,
                                            int samplesPerBlockExpected,
                                            double sampleRate)
{
    if (! applicationAudio->audioRuntime.preparationIsCurrent (generation))
        return;

    // The lifecycle boundary covers the engine reset. A route publisher that
    // starts during this window captures the odd epoch and is refused.
    juce::ScopedLock lifecycleLock (applicationAudio->audioPreviewLifecycleLock);
    if (! applicationAudio->audioRuntime.preparationIsCurrent (generation))
        return;

    const auto extractionGeneration = beginPreviewRoutesForHostLifecycle();
    struct LifecycleEnd
    {
        MainComponent& owner;
        ~LifecycleEnd() { owner.endPreviewRoutesForHostLifecycle(); }
    } lifecycleEnd { *this };
    cancelSampleExtractPreviewForHostLifecycle (extractionGeneration);

    applicationAudio->prepare (generation, samplesPerBlockExpected, sampleRate);
}

void MainComponent::getNextAudioBlock (const juce::AudioSourceChannelInfo& info)
{
#if GUERRERO_INTEGRATION && UPIC_LAB_WORKSPACE
    applicationAudio->render (info, this, [] (void* context, float* left, float* right, int count, double rate)
    {
        static_cast<MainComponent*> (context)->mixLabPlayback (left, right, count, rate);
    });
#else
    applicationAudio->render (info);
#endif
}

std::uint64_t MainComponent::beginPreviewRoutesForHostLifecycle()
{
    // WP7: a device/host restart cancels every preview route, not only the
    // extraction one. The caller holds audioPreviewLifecycleLock, so
    // overlapping preparation/release calls cannot end one another's gate.
    // The router opens an odd epoch, clears the ordinary record and releases
    // the token in one step; a publisher that captured either side of the
    // boundary is rejected rather than merely delayed. The extraction
    // generation is read after that step: a claim that was already inside
    // the router's lock has completed by now, so its generation is the one
    // the deferred cancellation below must own.
    applicationAudio->previewRouter.beginLifecycle();
    return applicationAudio->sampleExtractPreviewGenerationPublished.load (
        std::memory_order_acquire);
}

void MainComponent::endPreviewRoutesForHostLifecycle()
{
    // Odd -> even: publishers that captured the active odd epoch now see a
    // different value and refuse their stale claim.
    applicationAudio->previewRouter.endLifecycle();
}

void MainComponent::cancelPreviewRoutesForHostLifecycle()
{
    juce::ScopedLock lifecycleLock (applicationAudio->audioPreviewLifecycleLock);
    const auto extractionGeneration = beginPreviewRoutesForHostLifecycle();
    struct LifecycleEnd
    {
        MainComponent& owner;
        ~LifecycleEnd() { owner.endPreviewRoutesForHostLifecycle(); }
    } lifecycleEnd { *this };
    cancelSampleExtractPreviewForHostLifecycle (extractionGeneration);
}

void MainComponent::cancelSampleExtractPreviewForHostLifecycle (
    std::uint64_t generation)
{
    // The extraction state and panel belong to the message thread. The
    // generation was captured at the lifecycle boundary; a deferred
    // cancellation must not cancel a newer extraction preview that was
    // armed after that request.
    auto* const messages = juce::MessageManager::getInstanceWithoutCreating();
    if (messages != nullptr && messages->isThisTheMessageThread())
    {
        cancelSampleExtractPreviewGeneration (generation);
        return;
    }

    if (messages != nullptr)
    {
        postToMessageThread ([generation] (MainComponent& component)
        {
            component.cancelSampleExtractPreviewGeneration (generation);
        });
    }
}

void MainComponent::closeAudioPreviewCallbackGate()
{
    applicationAudio->audioRuntime.closeGate();
}

void MainComponent::releaseResources()
{
    // A release invalidates a preparation that may still be queued on the
    // message thread. The requested and published generations then differ,
    // so the audio callback stays silent until a newer prepare is applied.
    invalidateAudioPreparation();
    cancelPreviewRoutesForHostLifecycle();
#if GUERRERO_INTEGRATION && UPIC_LAB_WORKSPACE
    // The device stopped, so the lab's audition cannot continue. This may run
    // on the audio thread: only the lock-free generation is cleared here; the
    // buffer snapshot is retired by the next start/stop on the message thread
    // and freed by the destructor after the audio thread has stopped.
    labPlaybackRequestedGeneration.store (0, std::memory_order_release);
    labPlaybackFinished.store (false, std::memory_order_release);
    labPlaybackSeekFraction.store (-1.0, std::memory_order_relaxed);
#endif

    // v1.18: keep the live snapshot across a device/host restart - it is
    // immutable and valid; only the destructor hands it back (after the audio
    // thread has been shut down). Retiring it here would leave a restarted
    // host with no model until the 30 Hz timer ticks.
}

//==============================================================================
// R7.2: the stand-alone audio device.
//
// The host owns the device manager and is the device's callback; this
// component is the source it drives. The plugin never opens a device: the
// plugin's session drives the same source itself.

void MainComponent::openStandaloneAudio (int numInputChannels, int numOutputChannels)
{
    if (standaloneAudioHost == nullptr)
        standaloneAudioHost = std::make_unique<upic::StandaloneAudioHost> (*this);

    // UPIC-278: the saved device state (when there is one) is used for this
    // open, and only for this one - the state is spent here.
    standaloneAudioHost->open (numInputChannels, numOutputChannels, pendingDeviceState.get());
    pendingDeviceState.reset();
}

juce::AudioIODevice* MainComponent::currentAudioDevice() const noexcept
{
    return standaloneAudioHost != nullptr ? standaloneAudioHost->currentDevice() : nullptr;
}

//==============================================================================
// The audio settings: the device selector as an in-app overlay (on
// Android JUCE has no floating windows, so a dialog could never be
// dismissed there).

void MainComponent::showAudioSettings()
{
    // v1.7: an in-app overlay instead of a DialogWindow - on Android JUCE
    // has no floating windows, so the dialog had no title bar and no close
    // button there and could never be dismissed.
    // Inputs are allowed: enabling them requests RECORD_AUDIO at runtime
    // (manifest) and falls back to output-only when denied or absent.
    closeSettings();
    if (audioSelector == nullptr)
        audioSelector = std::make_unique<juce::AudioDeviceSelectorComponent>(
            standaloneAudioHost->deviceManager(), 0, 2, 0, 2, false, false, true, false);
    audioOverlay.addAndMakeVisible(*audioSelector);
    // v1.26: keep the OK button above the selector. On some layouts the
    // selector's viewport can otherwise sit over the button and eat its click.
    audioOkBtn.toFront(false);
    audioOverlay.setBounds(getLocalBounds());
    audioOverlay.setVisible(true);
    audioOverlay.toFront(false);
    resized(); // position the selector + OK button inside the card
    raiseCollapseControls();
}

void MainComponent::closeAudioSettings()
{
    // device changes already applied live in the selector; OK / backdrop
    // tap / Esc just dismiss the overlay
    audioOverlay.setVisible(false);
    if (audioSelector != nullptr && audioSelector->getParentComponent() == &audioOverlay)
        audioOverlay.removeChildComponent(audioSelector.get());
}

//==============================================================================
// Phase 4: the host audio adapter for the composition laboratory's audition.
//
// The host owns the only AudioDeviceManager. Lab Play renders the shared
// Guerrero composition through the same offline renderer the standalone shim
// uses, publishes the interleaved buffer as an immutable snapshot, and the
// host's audio callback mixes it into the output. No second device is opened
// and no PlaybackEngine is constructed in the unified application.
//==============================================================================
#if GUERRERO_INTEGRATION && UPIC_LAB_WORKSPACE

void MainComponent::startLabPlayback (const guerrero::Composition* audition, guerrero::OfflineRenderTimbre timbre, bool repeat)
{
    labPlaybackError.clear();

    auto fail = [this] (const juce::String& message)
    {
        labPlaybackRequestedGeneration.store (0, std::memory_order_release);
        labPlaybackFinished.store (false, std::memory_order_release);
        labPlaybackPositionSeconds.store (0.0, std::memory_order_relaxed);
        labPlaybackLengthSeconds.store (0.0, std::memory_order_relaxed);
        labPlaybackError = message;
    };

    if (! applicationAudio->audioRuntime.audioIsPrepared())
    {
        fail ("No audio device is open.");
        return;
    }
    if (audition == nullptr && ! guerreroDocument.hasDocument())
    {
        fail ("Load a composition first.");
        return;
    }

    // One playing surface: the host transport stops before lab playback starts.
    if (transportActive() || transportStopping())
        stopPlayback();

    const double rate = audioSampleRate() > 0.0 ? audioSampleRate() : 44100.0;
    guerrero::OfflineRenderOptions options;
    options.sampleRate = rate;
    options.channels = 2;
    options.timbre = timbre;
    const auto& composition = audition != nullptr ? *audition : guerreroDocument.composition();
    const auto rendered = guerrero::renderComposition (composition, options);
    if (! rendered.success || rendered.samples.empty())
    {
        fail (rendered.success ? juce::String ("Nothing to play.")
                               : juce::String (rendered.error));
        return;
    }

    auto* snap = new LabPlaybackSnapshot();
    snap->samples = std::make_shared<const std::vector<float>> (rendered.samples);
    snap->channels = options.channels;
    snap->sampleRate = options.sampleRate;
    snap->repeat = repeat;
    const auto generation = ++labPlaybackGeneration;
    snap->generation = generation;
    const auto frames = (std::int64_t) (rendered.samples.size() / (size_t) options.channels);

    labPlaybackFinished.store (false, std::memory_order_release);
    labPlaybackSeekFraction.store (-1.0, std::memory_order_relaxed);
    labPlaybackPositionSeconds.store (0.0, std::memory_order_relaxed);
    labPlaybackLengthSeconds.store ((double) frames / options.sampleRate,
                                    std::memory_order_relaxed);
    labPlaybackPublisher.publish (snap);
    labPlaybackPublished = true;
    labPlaybackRequestedGeneration.store (generation, std::memory_order_release);
}

void MainComponent::stopLabPlayback()
{
    const bool wasPublished = labPlaybackPublished;
    labPlaybackPublished = false;
    labPlaybackRequestedGeneration.store (0, std::memory_order_release);
    labPlaybackFinished.store (false, std::memory_order_release);
    labPlaybackSeekFraction.store (-1.0, std::memory_order_relaxed);
    labPlaybackPositionSeconds.store (0.0, std::memory_order_relaxed);
    labPlaybackLengthSeconds.store (0.0, std::memory_order_relaxed);

    if (! wasPublished)
        return;

    // The empty snapshot retires the buffer on the audio thread and resets
    // its cursor; a stale block cannot play the old buffer because its
    // generation no longer matches the requested one.
    auto* snap = new LabPlaybackSnapshot();
    snap->generation = ++labPlaybackGeneration;
    labPlaybackPublisher.publish (snap);
}

void MainComponent::toggleLabPlayback()
{
    if (labPlaybackIsPlaying())
        stopLabPlayback();
    else
        startLabPlayback();
}

void MainComponent::seekLabPlayback (double fraction)
{
    if (! std::isfinite (fraction))
        return;
    if (! labPlaybackIsPlaying())
        return;
    labPlaybackSeekFraction.store (juce::jlimit (0.0, 1.0, fraction),
                                   std::memory_order_release);
}

void MainComponent::mixLabPlayback (float* left, float* right, int numSamples, double sampleRate)
{
    auto* snap = labPlaybackPublisher.take (labPlaybackLive);
    const auto requested = labPlaybackRequestedGeneration.load (std::memory_order_acquire);
    if (snap == nullptr || snap->samples == nullptr || snap->samples->empty()
        || requested == 0 || snap->generation != requested)
        return;

    if (snap->generation != labPlaybackSeenGeneration)
    {
        labPlaybackSeenGeneration = snap->generation;
        labPlaybackCursorFrames = 0.0;
    }
    if (labPlaybackFinished.load (std::memory_order_acquire))
        return;

    const auto& samples = *snap->samples;
    const int channelCount = juce::jmax (1, snap->channels);
    const auto frameCount = (std::int64_t) (samples.size() / (size_t) channelCount);
    if (frameCount <= 0)
        return;

    const double sourceRate = snap->sampleRate > 0.0 ? snap->sampleRate : sampleRate;
    const double step = sampleRate > 0.0 ? sourceRate / sampleRate : 1.0;
    const int chL = 0;
    const int chR = channelCount > 1 ? 1 : 0;
    const float gain = applicationAudio->masterSmoothed;
    double pos = labPlaybackCursorFrames;

    const double requestedSeek = labPlaybackSeekFraction.exchange (-1.0,
                                                                std::memory_order_acq_rel);
    if (requestedSeek >= 0.0)
        pos = juce::jlimit (0.0, 1.0, requestedSeek) * (double) frameCount;

    for (int i = 0; i < numSamples; ++i)
    {
        if (snap->repeat && pos >= (double) frameCount)
            pos = std::fmod (pos, (double) frameCount);
        if (pos >= (double) frameCount)
        {
            labPlaybackFinished.store (true, std::memory_order_release);
            labPlaybackPositionSeconds.store (
                (double) frameCount / sourceRate, std::memory_order_relaxed);
            pos = (double) frameCount;
            break;
        }
        const auto i0 = (std::int64_t) pos;
        const double frac = pos - (double) i0;
        const auto i1 = snap->repeat ? (i0 + 1) % frameCount : juce::jmin (i0 + 1, frameCount - 1);
        const float aL = samples[(size_t) (i0 * channelCount + chL)];
        const float bL = samples[(size_t) (i1 * channelCount + chL)];
        const float aR = samples[(size_t) (i0 * channelCount + chR)];
        const float bR = samples[(size_t) (i1 * channelCount + chR)];
        left[i] += (aL + (bL - aL) * (float) frac) * gain;
        if (right != nullptr)
            right[i] += (aR + (bR - aR) * (float) frac) * gain;
        pos += step;
    }

    if (snap->repeat && pos >= (double) frameCount)
        pos = std::fmod (pos, (double) frameCount);
    labPlaybackCursorFrames = pos;
    if (pos >= (double) frameCount)
    {
        labPlaybackFinished.store (true, std::memory_order_release);
        labPlaybackPositionSeconds.store (
            (double) frameCount / sourceRate, std::memory_order_relaxed);
    }
    else
    {
        labPlaybackPositionSeconds.store (pos / sourceRate, std::memory_order_relaxed);
    }
}

#endif // GUERRERO_INTEGRATION && UPIC_LAB_WORKSPACE

// R6.4: the deferred-work gate lives in `Source/AudioRuntime.h` now. A
// lifecycle cancellation may have to cross from a host thread to the
// message thread; the shared gate keeps a queued callback from touching
// the component after an off-thread destructor has begun.

// Queue work on the message thread without relying on Component's
// SafePointer. SafePointer invalidation is not reliable when a plugin
// host destroys the component on another thread: a queued callback could
// retain a non-null pointer to freed storage. The shared gate is closed
// before teardown; a callback either owns the gate while the component
// is whole or observes the closed gate and does nothing.
//
// M6: this path ALLOCATES (callAsync allocates a message for every
// call), so it must never be used from the audio thread. The audio
// thread's own hand-off goes through the preallocated mailbox below.
// The three remaining callers run on the message thread or on the
// host's setup thread - never on the real-time audio thread - and the
// assertion catches a violation in the debug build.
void MainComponent::postToMessageThread (std::function<void (MainComponent&)> callback)
{
    jassert (! ApplicationAudio::inAudioCallback);

    auto* const messages = juce::MessageManager::getInstanceWithoutCreating();
    if (messages == nullptr)
        return;

    const auto gate = applicationAudio->audioRuntime.gate();
    auto* const component = this;
    messages->callAsync ([gate, component,
                          invoke = std::move (callback)]() mutable
    {
        std::lock_guard<std::mutex> lock (gate->mutex);
        if (gate->alive.load (std::memory_order_acquire))
            invoke (*component);
    });
}

// The message thread's side: take the records out and act on them. This
// runs in the timer tick, so it holds no lock and the component is whole.
void MainComponent::drainAudioMessages()
{
    using AudioMessageKind = ApplicationAudio::AudioMessageKind;
    using AudioMessage = ApplicationAudio::AudioMessage;
    constexpr int kAudioMessageSlots = ApplicationAudio::kAudioMessageSlots;
    for (;;)
    {
        const int read = applicationAudio->audioMessageRead.load (std::memory_order_relaxed);
        if (read == applicationAudio->audioMessageWrite.load (std::memory_order_acquire))
            return;

        // The producer only writes a slot the consumer has released, so
        // the record is complete here (the release/acquire pair on the
        // indices is the hand-off).
        const AudioMessage& slot = applicationAudio->audioMessages[read];

        switch (slot.kind)
        {
            case AudioMessageKind::stopPlayback:
                // The request belongs to the transport run that raised it. If the user
                // has started a new run since, the message is stale: applying it
                // would stop playback that only just began. `generation` carries
                // the run id for this kind.
                if ((std::uint32_t) slot.generation
                    == applicationAudio->transportRun.load (std::memory_order_relaxed))
                    stopPlayback (true);
                break;

            case AudioMessageKind::pageChanged:
                // the epoch guard drops a late notification if the user
                // picked another page meanwhile
                if (applicationAudio->pageEpoch.load (std::memory_order_relaxed) == slot.generation)
                {
                    currentPage = juce::jlimit (0, (int) pages.size() - 1, slot.page);
                    refreshBoxes();
                    refreshScoreBinding();
                }
                break;

            case AudioMessageKind::finalizeCapture:
                finalizeCapture();
                break;

            case AudioMessageKind::none:
                break;
        }

        // The slot is released only after it has been acted on, so the
        // producer can never overwrite a record that is still in use.
        applicationAudio->audioMessageRead.store ((read + 1) % kAudioMessageSlots,
                                std::memory_order_release);
        ++audioMessagesDrained;
    }
}


int MainComponent::modelSnapshotPublishCount() const
{ return applicationAudio->snapshotPublisher.publishCount(); }

int MainComponent::lastBlockRate() const
{ return applicationAudio->lastBlockRateHz.load (std::memory_order_relaxed); }

int MainComponent::scrubTailMsValue() const
{ return applicationAudio->scrubTailMs.load (std::memory_order_relaxed); }

const juce::AudioBuffer<float>& MainComponent::reversePlaybackBuffer() const
{ return applicationAudio->revBuf[applicationAudio->revPlayIdx]; }

int MainComponent::reverseBufferFrames() const
{ return applicationAudio->revBufFrames.load(std::memory_order_relaxed); }

bool MainComponent::reverseIsOn() const
{ return applicationAudio->revLiveOn.load(std::memory_order_relaxed); }

MidiHub& MainComponent::midiHub()
{ return applicationAudio->midi; }

double MainComponent::audioSampleRate() const
{ return applicationAudio->audioSampleRate(); }

MainComponent::TransportState MainComponent::transport() const
{ return applicationAudio->transport(); }

bool MainComponent::transportActive() const
{ return applicationAudio->transportActive(); }

bool MainComponent::transportStopping() const
{ return applicationAudio->transportMachine.stopping(); }

void MainComponent::setPluginOutputChannelCount(int numChannels)
{
    if (! pluginMode_) return;
    applicationAudio->outChannels.store (juce::jlimit (1, upic::limits::kMaxChannels, numChannels),
                       std::memory_order_relaxed);
}
