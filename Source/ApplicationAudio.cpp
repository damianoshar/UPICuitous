#include "ApplicationAudio.h"
#include "ExactValue.h"
#include <algorithm>
#include <cmath>

void ApplicationAudio::render (const juce::AudioSourceChannelInfo& info, void* context, MixExtra mixExtra)
{
    // M6: the marker for the real-time audio thread. The debug build
    // asserts that the allocating hand-off (postToMessageThread) is never
    // used here, and the selftest proves that this path allocates nothing.
    const AudioCallbackScope audioScope;

    // Preparation may run on a host setup thread while this callback is
    // active. The callback never waits for it: if preparation owns the
    // engine gate, this block is silent and the next one continues from the
    // fully prepared state.
    juce::CriticalSection::ScopedTryLockType engineLock (audioEnginePreparationLock);
    if (! engineLock.isLocked() || ! audioRuntime.audioIsPrepared())
    {
        const int outCh = juce::jmin (outChannels.load (std::memory_order_relaxed),
                                      info.buffer->getNumChannels());
        for (int c = 0; c < outCh; ++c)
            juce::FloatVectorOperations::clear (
                info.buffer->getWritePointer (c, info.startSample),
                info.numSamples);
        return;
    }

    // Live input runs before the clear: the player buffer initially carries
    // the input channels, and the clear would wipe them.
#if GUERRERO_INTEGRATION
    auto* const guerreroSchedule = guerreroSchedulePublisher.take (guerreroScheduleLive);
#endif
    const bool mon = tapLiveInput(info);

    // v1.5: publish the live input ring view for mode-2 (live input) arcs
    const int revFrames = revBufFrames.load(std::memory_order_relaxed);
    if (revFrames > 0 && revBuf[revPlayIdx].getNumSamples() >= revFrames)
    {
        // v1.20/1.21: the reverse - the shifter can read the frozen, mirrored
        // segment instead of the live ring. The arc decides which one (the
        // arc list's Rev box). v1.30: the capture runs continuously, so the
        // global transport reverse can force the live input backwards even
        // when the Live tab's Rev button is off.
        const auto& play = revBuf[revPlayIdx];
        engine.setLiveReverse(play.getReadPointer(0),
                              play.getNumChannels() > 1 ? play.getReadPointer(1) : nullptr,
                              revFrames, (long long) revPlayHead, liveTapActive);
    }
    else
    {
        engine.setLiveReverse(nullptr, nullptr, 0, 0, false);
    }
    engine.setLiveInput(liveRingA.data(), liveRingB.data(), liveRingSize,
                        liveWritePos, liveTapActive);
    // v1.33.4 (M24): only the OUTPUT channels are cleared and written. A
    // host layout can have more input channels than output ones (stereo in,
    // mono out), and the extra input channels may be read-only memory - the
    // old clear (which wiped every channel of the view) wrote to them.
    const int outCh = juce::jmin (outChannels.load (std::memory_order_relaxed),
                                  info.buffer->getNumChannels());
    for (int c = 0; c < outCh; ++c)
        juce::FloatVectorOperations::clear (info.buffer->getWritePointer (c, info.startSample),
                                            info.numSamples);

    const int n = info.numSamples;
    // The scratch buffers are allocated on the message thread in
    // prepareAudioBuffers/prepareToPlay. Never grow them here: a host that
    // sends a block larger than the prepared capacity gets silence, not an
    // audio-thread allocation (and never an out-of-bounds write).
    const int scoreChannelCount = pluginMode_ ? juce::jmax (2, outCh) : 2;
    if (outCh == 0 || scoreBuf.getNumChannels() < scoreChannelCount || scoreBuf.getNumSamples() < n
        || freezeBuf.getNumChannels() < 2 || freezeBuf.getNumSamples() < n
        || sampleExtractBuf.getNumChannels() < 2 || sampleExtractBuf.getNumSamples() < n)
        return;

    float* L = info.buffer->getWritePointer(0, info.startSample);
    float* R = outCh > 1 ? info.buffer->getWritePointer(1, info.startSample) : nullptr;
    // v1.33.4 (L14): the rate crosses the thread boundary, so it is read
    // ONCE per block (a relaxed atomic load) and handed down.
    const double sr = audioSampleRate();
    lastBlockRateHz.store ((int) std::lround (sr), std::memory_order_relaxed);
    const int scoreFadeN = juce::jmax(1, (int) std::lround(sr * (double) dragSmoothMs.load(std::memory_order_relaxed) / 1000.0));

    if (mon) // monitor mix: live passthrough, independent of the transport
        mixMonitorInput (L, R, n);

    // v1.15: the score renders into its own buffer, so a block that cannot
    // be rendered (the UI thread holds the model lock) can be faded out
    // instead of cut. A hard cut from the previous block's last sample to
    // zero is a click - and it happens whatever the host's buffer size is.
    //
    // v1.33.4 (M21): the buffers are preallocated for the largest block a
    // host may send (prepareAudioBuffers). The capacity check above refuses
    // an oversized host block instead of allocating on the audio thread.
    for (int c = 0; c < scoreChannelCount; ++c)
        scoreBuf.clear (c, 0, n);
    auto* const* scoreChannels = scoreBuf.getArrayOfWritePointers();
    float* SL = scoreChannels[0];
    float* SR = scoreChannels[1];

    freezeBuf.clear();
    float* FL = freezeBuf.getWritePointer(0);
    float* FR = freezeBuf.getWritePointer(1);

    sampleExtractBuf.clear();
    float* XL = sampleExtractBuf.getWritePointer(0);
    float* XR = sampleExtractBuf.getWritePointer(1);

    bool rendered = false;
    bool modelChanged = false;
    const bool playingAtStart = transportActive();
    const bool transportStarting = (transport() == TransportState::starting);
    // L2: mute-while-dragging is an audio gate, not just a skipped publish.
    // The voice goes quiet for the duration of the gesture (faded by the
    // score fade), and the release publishes the final model.
    const bool dragMuted = muteWhileDragging.load (std::memory_order_relaxed)
                        && arcEditing.load (std::memory_order_relaxed);
    {
#if GUERRERO_INTEGRATION
        // A page change or a forward loop wrap re-starts the composition
        // timeline; reverse motion is not a wrap.
        const int guerreroPageBefore = audioPage;
        const double guerreroPlayheadBefore = audioPlayhead;
#endif
        // v1.18 (wave 15): no lock on the audio thread. Take the newest
        // immutable model snapshot and render from it - the message thread
        // owns the live model and frees retired snapshots on its own thread.
        ModelSnapshot* snap = audioPreviewSkipSnapshotForTest.load (
                                  std::memory_order_relaxed)
                                ? nullptr
                                : snapshotPublisher.take();

        // The route is chosen once for the whole block. The extraction
        // generation must also match the snapshot, so an old extraction
        // request cannot survive a cancellation or an ordinary scrub.
        std::uint64_t routeToken = previewRouter.routeToken();

        // Selftest-only: reproduce a route change after the snapshot was
        // taken but before the route token is read. The effective token is
        // local to this block, so the test cannot corrupt the published
        // route. The old snapshot and the new route still cannot mix: the
        // same generation gate below decides the extraction material.
        const auto forcedOverride = audioPreviewRouteTestOverride.load (
            std::memory_order_acquire);
        const int forcedRoute = forcedOverride == ~std::uint64_t { 0 }
            ? -1 : static_cast<int> (static_cast<std::uint32_t> (forcedOverride));
        if (forcedRoute >= 0)
        {
            const int generationOffset = static_cast<int> (forcedOverride >> 32);
            switch (static_cast<AudioPreviewRoute> (forcedRoute))
            {
                case AudioPreviewRoute::scrub:
                    routeToken = makeAudioPreviewRouteToken (
                        AudioPreviewRoute::scrub, 0);
                    break;
                case AudioPreviewRoute::freeze:
                    routeToken = makeAudioPreviewRouteToken (
                        AudioPreviewRoute::freeze, 0);
                    break;
                case AudioPreviewRoute::sampleExtract:
                {
                    const auto snapshotGeneration = snap != nullptr
                        ? snap->sampleExtractPreview.generation
                        : std::uint64_t { 0 };
                    routeToken = makeAudioPreviewRouteToken (
                        AudioPreviewRoute::sampleExtract,
                        snapshotGeneration
                            + static_cast<std::uint64_t> (generationOffset));
                    break;
                }
                case AudioPreviewRoute::none:
                default:
                    routeToken = makeAudioPreviewRouteToken (
                        AudioPreviewRoute::none, 0);
                    break;
            }
        }

        audioPreviewRouteTokenSeenForTest.store (routeToken,
                                                  std::memory_order_release);
        const auto route = audioPreviewRouteFromToken (routeToken);
        const auto routeGeneration = audioPreviewGenerationFromToken (routeToken);

        // a seek / scrub from the UI moves the audio playhead
        const int seek = seekSerial.load(std::memory_order_relaxed);
        if (seek != seenSeekSerial)
        {
            seenSeekSerial = seek;
            audioPlayhead = seekTo.load(std::memory_order_relaxed);
            engine.reset();
#if GUERRERO_INTEGRATION
            // The composition timeline follows the host seek.
            guerreroRenderer.seek (audioPlayhead);
#endif
        }

        // The ordinary route's request is one immutable record. Taking it
        // through the handover cannot mix fields from two generations. The
        // token generation must match it; otherwise a block that loaded an
        // old token cannot consume a newer scrub/freeze record.
        upic::PreviewRouter::OrdinaryPreviewState ordinaryState;
        bool ordinaryStateValid = false;
        if (const auto* const ordinarySnapshot = previewRouter.takeOrdinary();
            ordinarySnapshot != nullptr)
        {
            ordinaryState = ordinarySnapshot->state;
            previewRouter.ordinarySnapshotIsCoherent (*ordinarySnapshot);
            ordinaryStateValid = ordinaryState.generation == routeGeneration;
        }

        if (ordinaryStateValid)
        {
            if (ordinaryState.generation != seenOrdinaryPreviewGeneration)
            {
                seenOrdinaryPreviewGeneration = ordinaryState.generation;
                // A freeze-tail update changes the record generation but not
                // its transport or phase. Adopt the new deadline without
                // restarting the held voice. Re-adopt the active flag too:
                // an older block may have expired its own generation after
                // this record was published.
                audioFreezeGeneration = ordinaryState.generation;
                audioFreezeExpired = false;
                audioFreezeStopAtMs = ordinaryState.freezeStopAtMs;
                if (route == AudioPreviewRoute::freeze)
                    audioFreezeActive = ordinaryState.freezeActive;
            }

            if (ordinaryState.scrubTransport != seenScrubPreviewTransport)
            {
                seenScrubPreviewTransport = ordinaryState.scrubTransport;
                audioScrubPreviewActive = ordinaryState.scrubActive;
                audioScrubPreviewPlayhead = ordinaryState.scrubPlayhead;
                audioScrubPreviewRemaining = ordinaryState.scrubRemaining;
                audioScrubRate = ordinaryState.scrubRate;
                scrubEngine.reset(); // re-anchor to the dragged playhead
            }

            if (route == AudioPreviewRoute::freeze)
            {
                if (ordinaryState.freezeTransport != seenFreezeTransport)
                {
                    seenFreezeTransport = ordinaryState.freezeTransport;
                    audioFreezeActive = ordinaryState.freezeActive;
                    audioFreezeGeneration = ordinaryState.generation;
                    audioFreezeExpired = false;
                }

                if (ordinaryState.freezePhase != seenFreezePhase)
                {
                    seenFreezePhase = ordinaryState.freezePhase;
                    audioPlayhead = ordinaryState.freezePlayhead;
                    engine.reset();
                    // The phase handoff belongs to the audio thread: both
                    // engines' phase pools are audio-thread state. The
                    // destination pool is preallocated, so this fixed-
                    // capacity copy does not allocate.
                    engine.copyOscillatorPhasesFrom(scrubEngine);
                }
            }
        }

        // Play asks for fresh voices (no fade: the transport is starting)
        const int reset = engineResetSerial.load(std::memory_order_relaxed);
        if (reset != seenEngineResetSerial)
        {
            seenEngineResetSerial = reset;
            engine.reset();
        }

        // v1.25 (wave 22): a direction change while playing crossfades over
        // ~20 ms instead of re-anchoring mid-stream (which clicked).
        const int dcs = dirChangeSerial.load(std::memory_order_relaxed);
        if (dcs != seenDirChangeSerial)
        {
            seenDirChangeSerial = dcs;
            dirFadeOutRemaining = kDirCrossfadeSamples;
            audioPlayRate = prevPlayRate.load(std::memory_order_relaxed);
            // v1.30: the live ring's read direction follows the transport
            // when reverse is on, so the live voices must re-anchor on the
            // other ring (forward <-> mirrored).
            engine.resetLiveVoices();
        }

        if (snap != nullptr)
        {
            // A page change must be adopted even while stopped, so the next
            // Play starts on the page the UI shows.
            if (snap->pageEpoch != seenPageEpoch)
            {
                seenPageEpoch = snap->pageEpoch;
                audioPage = snap->pages.empty() ? 0
                    : juce::jlimit(0, (int) snap->pages.size() - 1, snap->currentPage);
                audioPlayhead = 0.0;
                engine.reset();
#if GUERRERO_INTEGRATION
                guerreroRenderer.seek (0.0);
#endif
            }

            // v1.28: gain crossfade between preview and freeze
            const double nowMs = juce::Time::getMillisecondCounterHiRes();
            double previewGain = 0.0;
            double freezeGain = 0.0;
            if (ordinaryStateValid)
            {
                if (route == AudioPreviewRoute::scrub
                    && audioScrubPreviewActive)
                    previewGain = 1.0;

                if (route == AudioPreviewRoute::freeze)
                {
                    if (audioScrubPreviewActive)
                        previewGain = 1.0;
                    if (audioFreezeActive)
                        freezeGain = 1.0;

                    const double ts = ordinaryState.transitionStartMs;
                    const double te = ordinaryState.transitionEndMs;
                    if (audioFreezeActive && te > ts && nowMs < te)
                    {
                        const double prog = juce::jlimit(
                            0.0, 1.0, (nowMs - ts) / (te - ts));
                        freezeGain = prog;
                        if (audioScrubPreviewActive)
                            previewGain = 1.0 - prog;
                    }
                    else if (audioFreezeActive)
                    {
                        // The short preview belongs to the crossfade only.
                        // Once the freeze has taken over, the two ordinary
                        // materials never sound together.
                        previewGain = 0.0;
                    }
                }
            }

            // v1.28: scrub audition (short preview while dragging the playhead)
            // and the freeze sustain (the click without a drag)
            AudioBlock block { L, R, SL, SR, FL, FR, XL, XR, n, playingAtStart, sr };
            block.sr = sr;   // v1.33.4 (L14): the rate, read once per block
            renderScrubPreview (*snap, block, previewGain, routeGeneration);
            renderScrubFreeze (*snap, block, freezeGain, routeGeneration);
            // WP7: the extraction preview is a separate route. It never
            // replaces the ordinary score scrub and never reads the score's
            // sample slots. Its generation must match the route token.
            const bool extractionRoute = route == AudioPreviewRoute::sampleExtract
                                      && snap->sampleExtractPreview.route != SampleExtractRoute::none
                                      && snap->sampleExtractPreview.generation
                                           == audioPreviewGenerationFromToken (routeToken);
            renderSampleExtractPreview (*snap, block, extractionRoute ? 1.0 : 0.0);

            // L2: the change signal is the snapshot's own epoch. It is
            // absorbed only when the snapshot carrying the change has been
            // taken, so the audio never fades ahead of the data. A continuous
            // publication (a drag in place) swaps the model without the
            // model-change fade/reset, so it sounds while it is drawn.
            const auto epoch = snap->epoch;
            const bool snapshotChanged = (epoch != seenModelEpoch);
            seenModelEpoch = epoch;
            modelChanged = snapshotChanged && ! snap->continuous;

            if (playingAtStart && ! dragMuted)
            {
                rendered = true;
                renderScoreBlock (*snap, scoreChannels, scoreChannelCount, n, sr);
                // v1.25 (wave 22): direction-change crossfade. Applied on top of
                // the rendered score; the scoreGain path is forced to 1.0 so it
                // does not double-ramp.
                if (dirFadeOutRemaining > 0 || dirFadeInRemaining > 0)
                {
                    scoreGain = 1.0f;
                    for (int i = 0; i < n; ++i)
                    {
                        float g = 1.0f;
                        if (dirFadeOutRemaining > 0)
                        {
                            int done = kDirCrossfadeSamples - dirFadeOutRemaining;
                            int pos  = done + i;
                            if (pos > kDirCrossfadeSamples) pos = kDirCrossfadeSamples;
                            g = 1.0f - (float) pos / (float) kDirCrossfadeSamples;
                        }
                        else
                        {
                            int done = kDirCrossfadeSamples - dirFadeInRemaining;
                            int pos  = done + i;
                            if (pos > kDirCrossfadeSamples) pos = kDirCrossfadeSamples;
                            g = (float) pos / (float) kDirCrossfadeSamples;
                        }
                        for (int c = 0; c < scoreChannelCount; ++c)
                            scoreChannels[c][i] *= g;
                    }
                    if (dirFadeOutRemaining > 0)
                    {
                        dirFadeOutRemaining -= n;
                        if (dirFadeOutRemaining <= 0)
                        {
                            dirFadeOutRemaining = 0;
                            audioPlayRate = playRate.load(std::memory_order_relaxed);
                            engine.reset();
                            dirFadeInRemaining = kDirCrossfadeSamples;
                        }
                    }
                    else
                    {
                        dirFadeInRemaining -= n;
                        if (dirFadeInRemaining < 0) dirFadeInRemaining = 0;
                    }
                }
            }
        }

        if (! rendered) scoreOscSender.stopped();

#if GUERRERO_INTEGRATION
        if (upic::guerreroTransportWrapped (
                guerreroPageBefore, audioPage,
                guerreroPlayheadBefore, audioPlayhead,
                playRate.load (std::memory_order_relaxed)))
            guerreroRenderer.seek (0.0);

        if (! dragMuted
            && guerreroRenderer.render (guerreroSchedule, snap, playingAtStart, n, SL, SR,
                                        engine.liveInputView (audioPlayRate < 0.0),
                                        (upic::LiveShifter::Mode) engine.getLivePitchMode(),
                                        engine.getLiveGrainMs()))
            rendered = true;
#endif
    }

    // v1.15: fade the score in/out, so that no block boundary can click
    applyScoreFade (scoreChannels, scoreChannelCount, n, scoreFadeN, rendered,
                    modelChanged, transportStarting);

    // F1: the transport's one gain envelope (start and stop) belongs to the
    // score, not the monitor input - stopping must not fade a live mic.
    // `scoreAudible` is the same condition applyScoreFade fades in on: a
    // model-change block is silent, and the start fade must not be spent on
    // it (the first audible block would begin part-way up the ramp).
    applyTransportGain (scoreChannels, scoreChannelCount, n, sr, rendered && ! modelChanged);

    // add the score to the output (the monitor mix is already in there)
    mixMasterGain (info, scoreChannels, juce::jmin (outCh, scoreChannelCount));
    if (! pluginMode_)
    {
        const auto route = audioPreviewRouteFromToken (previewRouter.routeToken());
        audioRuntime.mixDrawingTone (L, R, n, sr, masterGain.load (std::memory_order_relaxed),
                                     route == AudioPreviewRoute::none);
    }

    if (mixExtra != nullptr) mixExtra (context, L, R, n, sr);

    // a model edit was audible this block: drop the old voices now, on the
    // audio thread (the message thread never touches the engine any more)
    if (modelChanged)
        engine.reset();
}

//==============================================================================
// v1.30 (5.3 refactor): the parts of the audio block that were inlined in
// getNextAudioBlock() are their own methods now. They all run on the audio
// thread, so they only touch the members - no message thread, no locks.
//==============================================================================
void ApplicationAudio::mixMonitorInput (float* L, float* R, int n)
{
    const float* s0 = inScratch.getReadPointer(0);
    const float* s1 = inScratch.getNumChannels() > 1 ? inScratch.getReadPointer(1) : s0;
    // M6: the scratch is prepared for the largest block a host may send and
    // is never grown on the audio thread, so a host that breaks the block
    // limit gets its first samples only - the tail stays silent instead of
    // reading past the buffer.
    const int count = juce::jmin (n, inScratch.getNumSamples());
    for (int i = 0; i < count; ++i)
    {
        // v1.15: the monitor gain is smoothed per sample - a step in a
        // gain (a slider move, host automation) is a click
        inGainSmoothed += (inputGain.load() - inGainSmoothed) * kGainSmooth;
        L[i] += s0[i] * inGainSmoothed;
        if (R != nullptr) R[i] += s1[i] * inGainSmoothed;
    }
}

void ApplicationAudio::applyScoreFade (float* const* scoreChannels, int channelCount, int n,
                                    int scoreFadeN,
                                    bool rendered, bool modelChanged,
                                    bool transportStarting)
{
    if (rendered && ! modelChanged)
    {
        if (transportStarting)
        {
            // F1: the transport's gain envelope fades the start in. A second
            // fade here would make the first 30 ms twice as long and the two
            // ramps would multiply; one envelope owns both transport edges.
            scoreGain = 1.0f;
        }
        else if (scoreGain < 1.0f)
        {
            for (int i = 0; i < n; ++i)
            {
                // v1.18: clamp the ramp - without it a block longer than
                // kScoreFadeSamples would keep raising the gain (a 2048-block
                // fade-in peaked at 21x, an audible blast after a model change)
                const float k = juce::jmin(1.0f, (float) i / (float) scoreFadeN);
                const float g = scoreGain + (1.0f - scoreGain) * k;
                for (int c = 0; c < channelCount; ++c)
                    scoreChannels[c][i] *= g;
            }
            scoreGain = 1.0f;
        }
        scoreTail.fill (0.0f);
        if (n > 0)
        {
            for (int c = 0; c < channelCount; ++c)
                scoreTail[(size_t) c] = scoreChannels[c][n - 1];
            if (channelCount == 2)
                scoreTail[1] = scoreTail[0];
        }
    }
    else
    {
        // no score this block (or the model changed under it): ramp the last
        // sample down to zero instead of cutting it (the step from the
        // previous block would be a click)
        for (int i = 0; i < n; ++i)
        {
            const float k = juce::jmin(1.0f, (float) i / (float) scoreFadeN);
            for (int c = 0; c < channelCount; ++c)
                scoreChannels[c][i] = scoreTail[(size_t) c] * scoreGain * (1.0f - k);
        }
        scoreGain = 0.0f;
        scoreTail.fill (0.0f);
    }
}

void ApplicationAudio::mixMasterGain (const juce::AudioSourceChannelInfo& output,
                                   float* const* scoreChannels, int channelCount)
{
    std::array<float*, upic::limits::kMaxChannels> dest {};
    for (int c = 0; c < channelCount; ++c)
        dest[(size_t) c] = output.buffer->getWritePointer (c, output.startSample);
    for (int i = 0; i < output.numSamples; ++i)
    {
        // v1.15: the master gain is smoothed per sample (a step = a click)
        masterSmoothed += (masterGain.load() - masterSmoothed) * kGainSmooth;
        for (int c = 0; c < channelCount; ++c)
            dest[(size_t) c][i] += scoreChannels[c][i] * masterSmoothed;
    }
}

void ApplicationAudio::renderScrubPreview (const ModelSnapshot& snap, AudioBlock& b,
                                        double previewGain,
                                        std::uint64_t routeGeneration)
{
    if (b.playingAtStart || previewGain <= 0.0
        || ! audioScrubPreviewActive)
        return;

    // A newer route publication owns the request now. The old block keeps
    // its private transport, but it must not mix that material with the new
    // route or write anything back into the published record.
    if (previewRouter.ordinaryGeneration() != routeGeneration)
        return;

    const int remaining = audioScrubPreviewRemaining;
    if (remaining <= 0 || snap.pages.empty())
        return;

    const int p = juce::jlimit(0, (int) snap.pages.size() - 1, audioPage);
    const upic::Page& pg = snap.pages[(size_t) p];
    const int chunk = juce::jmin(b.numSamples, remaining);
    juce::FloatVectorOperations::clear (b.scoreL, chunk);
    if (b.scoreR != nullptr) juce::FloatVectorOperations::clear (b.scoreR, chunk);

    const double ph = audioScrubPreviewPlayhead;
    const double rate = audioScrubRate;

    // WP7: the extraction preview has its own renderer and transport. The
    // ordinary score scrub always renders the real page and the real slots.
    scrubEngine.render (pg, ph, snap.waveforms, snap.envelopes, snap.slots,
                        b.scoreL, (b.scoreR != nullptr ? b.scoreR : b.scoreL),
                        chunk, 1.0f, rate, false,
                        snap.lutsFor (p), &snap.amplitudeTables,
                        snap.overridesFor (p), &snap.channelMix);

    const int fade = juce::jmin (chunk / 4, (int) (b.sr * 0.005));
    for (int i = 0; i < chunk; ++i)
    {
        float g = 1.0f;
        if (fade > 0)
        {
            if (i < fade) g = (float) i / (float) fade;
            else if (i >= chunk - fade) g = (float) (chunk - 1 - i) / (float) fade;
        }
        b.scoreL[i] *= g;
        if (b.scoreR != nullptr) b.scoreR[i] *= g;
    }

    const float mg = masterGain.load(std::memory_order_relaxed) * (float) previewGain;
    for (int i = 0; i < chunk; ++i)
    {
        b.outL[i] += b.scoreL[i] * mg;
        if (b.outR != nullptr)
            b.outR[i] += (b.scoreR != nullptr ? b.scoreR[i] : b.scoreL[i]) * mg;
    }

    const int left = remaining - chunk;
    // The transport belongs to this exact published generation. If a newer
    // drag or lifecycle boundary claimed the route while this block was
    // rendering, the next block will adopt that new record. This block only
    // advances its private copy and never overwrites published state.
    if (previewRouter.scrubTransport() == seenScrubPreviewTransport
        && previewRouter.ordinaryGeneration() == routeGeneration)
    {
        audioScrubPreviewPlayhead = ph + (double) chunk * rate / b.sr;
        audioScrubPreviewRemaining = left;
        if (left <= 0)
            audioScrubPreviewActive = false;
    }
}

//==============================================================================
// WP7: the sample extraction A/B preview. It is deliberately a separate
// route: its engine, playhead and remaining count are private, and its
// material is the snapshot's isolated preview-slot vector. An invalid route
// is silence - it never falls through to the score.
void ApplicationAudio::renderSampleExtractPreview (const ModelSnapshot& snap, AudioBlock& b,
                                                double previewGain)
{
    if (b.playingAtStart || previewGain <= 0.0
        || snap.sampleExtractPreview.route == SampleExtractRoute::none)
        return;

    const auto& request = snap.sampleExtractPreview;
    if (request.route == SampleExtractRoute::none || snap.samplePreviewPage == nullptr
        || (snap.samplePreviewSlots.empty() && snap.samplePreviewWaves.empty()))
        return;

    // A generation is adopted as one unit. The message thread publishes the
    // request and its material together; an older audio block can never
    // write a playhead or a remaining count back over the new request.
    if (request.generation != seenSampleExtractPreviewGeneration)
    {
        seenSampleExtractPreviewGeneration = request.generation;
        sampleExtractPreviewPlayhead = 0.0;
        sampleExtractPreviewRemaining = request.durationFrames;
        sampleExtractEngine.reset();
    }

    if (sampleExtractPreviewRemaining <= 0) return;

    const int chunk = juce::jmin (b.numSamples, sampleExtractPreviewRemaining);
    juce::FloatVectorOperations::clear (b.extractL, chunk);
    if (b.extractR != nullptr) juce::FloatVectorOperations::clear (b.extractR, chunk);

    // The extracted side owns an isolated wavetable bank. Reading the
    // piece's bank here could select a different waveform with the same id
    // and break the promise that A/B and "To wave" use the exact same
    // converted asset. The original side has no oscillator arc, so the
    // piece's bank is harmless for that route.
    const auto& routeWaves = snap.wavesForSampleExtractRoute();

    sampleExtractEngine.render (*snap.samplePreviewPage, sampleExtractPreviewPlayhead,
                                 routeWaves, snap.samplePreviewEnvelopes,
                                 snap.samplePreviewSlots,
                                 b.extractL, (b.extractR != nullptr ? b.extractR : b.extractL),
                                 chunk, 1.0f, 1.0, false,
                                 nullptr, nullptr, nullptr);

    // No block-local fade: applying one to every block modulates the
    // preview at the host's block rate. The transport's own gain envelope
    // owns the route boundary.
    const float mg = masterGain.load (std::memory_order_relaxed) * (float) previewGain;
    for (int i = 0; i < chunk; ++i)
    {
        b.outL[i] += b.extractL[i] * mg;
        if (b.outR != nullptr)
            b.outR[i] += (b.extractR != nullptr ? b.extractR[i] : b.extractL[i]) * mg;
    }

    sampleExtractPreviewPlayhead += (double) chunk / b.sr;
    sampleExtractPreviewRemaining -= chunk;
}

void ApplicationAudio::renderScrubFreeze (const ModelSnapshot& snap, AudioBlock& b,
                                       double freezeGain,
                                       std::uint64_t routeGeneration)
{
    if (b.playingAtStart || freezeGain <= 0.0
        || ! audioFreezeActive)
        return;

    // A freeze block may only use the state that belongs to its exact token.
    // A newer freeze, scrub, extraction route or lifecycle boundary changes
    // the ordinary generation before publishing its token. Expiry is tagged
    // with the same generation, so an old block cannot expire a newer tail.
    if (audioFreezeGeneration != routeGeneration || audioFreezeExpired)
        return;
    if (previewRouter.ordinaryGeneration() != routeGeneration)
        return;

    const double nowMs = juce::Time::getMillisecondCounterHiRes();
    const double stopAt = audioFreezeStopAtMs;
    if (stopAt > 0.0 && nowMs >= stopAt)
    {
        // Expiry is private, generation-tagged audio-thread state. It never
        // writes the published record or clears the shared active flag.
        audioFreezeExpired = true;
        return;
    }

    if (snap.pages.empty())
        return;

    const int p = juce::jlimit(0, (int) snap.pages.size() - 1, audioPage);
    const upic::Page& pg = snap.pages[(size_t) p];
    juce::FloatVectorOperations::clear (b.freezeL, b.numSamples);
    if (b.freezeR != nullptr) juce::FloatVectorOperations::clear (b.freezeR, b.numSamples);

    engine.render (pg, audioPlayhead, snap.waveforms, snap.envelopes, snap.slots,
                   b.freezeL, (b.freezeR != nullptr ? b.freezeR : b.freezeL),
                   b.numSamples, 1.0f, 0.0, true, snap.lutsFor (p), &snap.amplitudeTables,
                   snap.overridesFor (p), &snap.channelMix);

    float gain = 1.0f;
    if (stopAt > 0.0)
    {
        const double rem = stopAt - nowMs;
        // v1.33.4 (L14): the tail length is written by the slider (the
        // message thread) and read here (the audio thread) - it is atomic.
        const int tailMs = scrubTailMs.load (std::memory_order_relaxed);
        gain = (float) juce::jlimit (0.0, 1.0, rem / juce::jmax (1, tailMs));
    }

    const float mg = masterGain.load(std::memory_order_relaxed) * gain * (float) freezeGain;
    for (int i = 0; i < b.numSamples; ++i)
    {
        b.outL[i] += b.freezeL[i] * mg;
        if (b.outR != nullptr)
            b.outR[i] += (b.freezeR != nullptr ? b.freezeR[i] : b.freezeL[i]) * mg;
    }
}

void ApplicationAudio::applyTransportGain (float* const* scoreChannels, int channelCount,
                                       int n, double sr,
                                        bool scoreAudible)
{
    // R6.1: the state is the machine's.
    const auto state = transportMachine.state();

    // The first block after a load (and any block the score fades out of) is
    // silent. Hold the envelope at 0 and let the first audible block start
    // the ramp: spending the fade on silence would make that block begin
    // part-way up and step. The score fade owns the silent block's tail.
    if (state == TransportState::starting && ! scoreAudible)
    {
        transportGain = 0.0f;
        transportRampTotal = 0;
        transportSeenState = -1; // the next block re-evaluates the edge
        return;
    }

    const int fadeSamples = juce::jmax (1, (int) std::lround (kStopFadeSec * sr));

    // A state change starts ONE ramp from wherever the gain is. That is what
    // makes a rapid sequence continuous: Play during Stopping ramps up from
    // the faded value instead of stepping back to 1.0 at the block boundary.
    if ((int) state != transportSeenState)
    {
        transportSeenState = (int) state;
        const float target = (state == TransportState::starting
                           || state == TransportState::playing) ? 1.0f : 0.0f;
        if (! upic::exactlyEqual (target, transportGain))
        {
            transportRampFrom = transportGain;
            transportRampTo = target;
            transportRampPos = 0;
            transportRampTotal = fadeSamples;
        }
        else
        {
            transportRampTotal = 0;
        }
    }

    for (int i = 0; i < n; ++i)
    {
        if (transportRampTotal > 0)
        {
            ++transportRampPos;
            const float k = juce::jmin (1.0f, (float) transportRampPos
                                                / (float) transportRampTotal);
            transportGain = transportRampFrom
                          + (transportRampTo - transportRampFrom) * k;
            if (transportRampPos >= transportRampTotal)
            {
                transportGain = transportRampTo;
                transportRampTotal = 0;
            }
        }
        for (int c = 0; c < channelCount; ++c)
            scoreChannels[c][i] *= transportGain;
    }

    // Complete the two edges. The compare-exchange is the race fix: a Play
    // that cancelled the stop has already stored Playing, and the fade's
    // completion must neither overwrite that nor reset the voices.
    //
    // R6.1: the edges are the machine's - it owns the compare-exchange and
    // says whether this call made the edge.
    if (state == TransportState::starting && transportGain >= 1.0f)
    {
        transportMachine.startCompleted();
    }
    else if (state == TransportState::stopping && transportGain <= 0.0f)
    {
        if (transportMachine.stopCompleted())
        {
            engine.reset();
            // M6: the UI must not be touched from the audio thread. The
            // message goes through the preallocated mailbox - the old path
            // queued a std::function through callAsync, which allocates a
            // message on the audio thread.
            postAudioMessage (AudioMessageKind::stopPlayback,
                                   (int) transportRun.load (std::memory_order_relaxed));
        }
    }
}

//==============================================================================
// v1.15: the score render for one block, into its own buffer - the caller
// fades it, so a block that cannot be rendered is a dip instead of a click.
// v1.18 (wave 15): renders from an immutable snapshot; the audio thread never
// takes dataLock and never touches the message thread's model.
void ApplicationAudio::renderScoreBlock (const ModelSnapshot& snap, float* const* scoreChannels,
                                      int channelCount, int n, double sr)
{
    // v1.33.4 (L14): the rate is handed down from the callback, which read
    // it once for the block (it crosses the thread boundary, so it is
    // atomic).

    const auto publishPlayhead = [this]
    { playheadPublished.store(audioPlayhead, std::memory_order_relaxed); };

    // UI must not be touched from the audio thread. The notification goes
    // through the preallocated mailbox (M6: the old path queued a
    // std::function through callAsync, which allocates a message on the
    // audio thread). The epoch guard drops a late notification if the user
    // picked another page meanwhile.
    const auto notifyPage = [this](int next)
    {
        const int epoch = pageEpoch.load(std::memory_order_relaxed);
        postAudioMessage (AudioMessageKind::pageChanged, epoch, next);
    };

    // Render in sub-chunks split at the page boundary so looping never
    // leaves an unrendered (silent) tail at the seam.
    int offset = 0;
    const auto renderPage = [&] (const upic::Page& page, int samples, double rate)
    {
        std::array<float*, upic::limits::kMaxChannels> outputs {};
        for (int c = 0; c < channelCount; ++c)
            outputs[(size_t) c] = scoreChannels[c] + offset;
        auto* controls = scoreOscSender.begin (audioPage, audioPlayhead, page.tempoBpm, rate, sr, samples);
        engine.render (page, audioPlayhead, snap.waveforms, snap.envelopes,
                       snap.slots, outputs[0], outputs[1], samples, 1.0f, rate,
                       false, snap.lutsFor (audioPage), &snap.amplitudeTables,
                       snap.overridesFor (audioPage), &snap.channelMix,
                       outputs.data(), channelCount, controls);
        if (controls) scoreOscSender.publish();
    };
    while (offset < n)
    {
        if (snap.pages.empty())
        {
            transportMachine.runEnded();
            engine.reset(); publishPlayhead(); return;
        }
        // the message thread may have deleted a page since the last snapshot
        if (audioPage < 0 || audioPage >= (int) snap.pages.size())
            audioPage = juce::jlimit(0, (int) snap.pages.size() - 1, audioPage);
        const auto& pg = snap.pages[(size_t) audioPage];

        // WP4: sequence playback. The clock and the page/position resolution
        // live on the audio thread; the points come from the snapshot. The
        // page's own time map still applies inside the chunk, because the
        // engine is called exactly as the internal transport calls it.
        {
            const bool seqOn = seqPlayActive.load (std::memory_order_relaxed);
            const upic::PerformanceSequence* seq = nullptr;
            if (seqOn)
            {
                const int sid = seqActiveId.load (std::memory_order_relaxed);
                for (auto& s : snap.sequences)
                    if (s.id == sid) { seq = &s; break; }
            }
            if (seqOn && (seq == nullptr || seq->points.size() < 2))
            {
                seqPlayActive.store (false, std::memory_order_relaxed);
            }
            else if (seqOn)
            {
                const double len = seq->lengthSec();
                double t0 = seqClock.load (std::memory_order_relaxed);
                if (seq->loop && len > 1.0e-6)
                    t0 = upic::sequenceLoopTime (t0, len);
                else if (len > 0.0 && t0 >= len)
                {
                    // WP4 fix: do not cut the buffer off in the middle - hand
                    // the last recorded position to the internal path, which
                    // then runs the ordinary end-of-page fade.
                    seqPlayActive.store (false, std::memory_order_relaxed);
                    const auto& last = seq->points.back();
                    audioPage = juce::jlimit (0, (int) snap.pages.size() - 1, last.page);
                    audioPlayhead = juce::jlimit (0.0, snap.pages[(size_t) audioPage].durationSec,
                                                  last.pos);
                    seqClock.store (0.0, std::memory_order_relaxed);
                    continue;
                }

                int chunk = juce::jlimit (1, 256, n - offset);
                // WP4 fix: split the chunk at the next recorded point (and at
                // the loop seam), so a page switch or a wrap lands on the
                // sample it was recorded at instead of up to 5 ms late.
                {
                    const auto nextIt = std::upper_bound (seq->points.begin(), seq->points.end(), t0,
                        [] (double v, const upic::PerformancePoint& p) { return v < p.t; });
                    if (nextIt != seq->points.end() && nextIt->t > t0)
                        chunk = juce::jmin (chunk, juce::jmax (1, (int) std::ceil ((nextIt->t - t0) * sr)));
                    if (seq->loop && len > 1.0e-6 && len > t0)
                        chunk = juce::jmin (chunk, juce::jmax (1, (int) std::ceil ((len - t0) * sr)));
                }
                upic::SequencePosition p0, p1;
                upic::sequencePositionAt (seq->points, t0, p0);
                upic::sequencePositionAt (seq->points, t0 + (double) chunk / sr, p1);

                const int target = juce::jlimit (0, (int) snap.pages.size() - 1, p0.page);
                if (target != audioPage)
                {
                    audioPage = target;
                    engine.reset();
                    notifyPage (audioPage);
                }
                const auto& spg = snap.pages[(size_t) audioPage];
                audioPlayhead = juce::jlimit (0.0, spg.durationSec, p0.pos);

                double seqRate = 1.0;
                if (p0.page == p1.page && p1.page == target)
                {
                    seqRate = (p1.pos - p0.pos) * (double) sr / (double) chunk;
                    seqRate = juce::jlimit (-4.0, 4.0, seqRate);
                    if (std::abs (seqRate) < 1.0e-4) seqRate = 1.0e-4; // a hold
                }
                renderPage (spg, chunk, seqRate);
                offset += chunk;
                const double nextT = t0 + (double) chunk / sr;
                seqClock.store (seq->loop && len > 1.0e-6
                                    ? upic::sequenceLoopTime (nextT, len) : nextT,
                                std::memory_order_relaxed);
                continue;
            }
        }

        if (pg.durationSec < 0.001)
        {
            transportMachine.runEnded();
            engine.reset(); publishPlayhead(); return;
        }

        const double rate = playRate.load(std::memory_order_relaxed) * networkRate.load (std::memory_order_relaxed);
        const bool reverse = rate < 0.0;

        if (reverse ? (audioPlayhead <= 0.0) : (audioPlayhead >= pg.durationSec))
        {
            if (reverse)
            {
                if (snap.seqPages)
                {
                    if (audioPage > 0)
                    {
                        --audioPage; audioPlayhead = snap.pages[(size_t) audioPage].durationSec;
                        engine.reset(); notifyPage(audioPage);
                    }
                    else
                    {
                        audioPlayhead = 0.0;
                        transportMachine.runEnded();
                        playheadAtEnd.store(false, std::memory_order_relaxed);
                        engine.reset(); publishPlayhead();
                        // M6: the preallocated mailbox (no allocation here)
                        postAudioMessage (AudioMessageKind::stopPlayback,
                                   (int) transportRun.load (std::memory_order_relaxed));
                        return;
                    }
                }
                else if (snap.loopPage)
                {
                    if (audioPage > 0)
                    {
                        --audioPage; audioPlayhead = snap.pages[(size_t) audioPage].durationSec;
                        engine.reset(); notifyPage(audioPage);
                    }
                    else
                    {
                        const int last = (int) snap.pages.size() - 1;
                        audioPage = last; audioPlayhead = snap.pages[(size_t) last].durationSec;
                        engine.reset(); notifyPage(audioPage);
                    }
                }
                else if (audioPage > 0)
                {
                    --audioPage; audioPlayhead = snap.pages[(size_t) audioPage].durationSec;
                    engine.reset(); notifyPage(audioPage);
                }
                else
                {
                    audioPlayhead = 0.0;
                    transportMachine.runEnded();
                    playheadAtEnd.store(false, std::memory_order_relaxed);
                    engine.reset(); publishPlayhead();
                    // M6: the preallocated mailbox (no allocation here)
                    postAudioMessage (AudioMessageKind::stopPlayback,
                                   (int) transportRun.load (std::memory_order_relaxed));
                    return;
                }
            }
            else
            {
                if (snap.seqPages)
                {
                    const int next = upic::seqNextPage(audioPage, (int) snap.pages.size(), snap.loopPage);
                    if (next >= 0)
                    {
                        audioPage = next; audioPlayhead = 0.0; engine.reset(); notifyPage(next);
                    }
                    else
                    {
                        audioPlayhead = pg.durationSec;
                        transportMachine.runEnded();
                        playheadAtEnd.store(true, std::memory_order_relaxed);
                        engine.reset(); publishPlayhead();
                        // M6: the preallocated mailbox (no allocation here)
                        postAudioMessage (AudioMessageKind::stopPlayback,
                                   (int) transportRun.load (std::memory_order_relaxed));
                        return;
                    }
                }
                else if (snap.loopPage)
                {
                    audioPlayhead = 0.0; engine.reset();
                }
                else if (audioPage + 1 < (int) snap.pages.size())
                {
                    ++audioPage; audioPlayhead = 0.0; engine.reset(); notifyPage(audioPage);
                }
                else
                {
                    audioPlayhead = pg.durationSec;
                    transportMachine.runEnded();
                    playheadAtEnd.store(true, std::memory_order_relaxed);
                    engine.reset(); publishPlayhead();
                    // M6: the preallocated mailbox (no allocation here)
                    postAudioMessage (AudioMessageKind::stopPlayback,
                                   (int) transportRun.load (std::memory_order_relaxed));
                    return;
                }
            }
            continue;
        }

        // v1.33.4 (H8): the page's own time and the audio time are two
        // views of the same page. The exact map - the same one the export
        // uses - says how much audio the rest of the page needs and where
        // the score lands after this block, so the sound and the playhead
        // stay in step and a warped page is neither cut short nor run past
        // its end.
        const double a0 = pg.audioTimeAtScore (audioPlayhead);
        const double remainAudio = reverse ? a0 : (pg.audioDurationSec() - a0);
        const double absRate = juce::jmax (1.0e-6, std::abs (rate));
        int chunk = (int) std::floor(remainAudio * sr / absRate);
        if (chunk < 1) chunk = 1;
        chunk = juce::jlimit(1, n - offset, chunk);

        // the block's average rate, so the block's content matches the
        // playhead exactly (without a warp it is exactly the old rate)
        const double a1 = a0 + (double) chunk * rate / sr;
        const double s1 = pg.scoreAtAudioTime (a1);
        const double blockRate = rate * pg.averageRate (audioPlayhead, (double) chunk * rate / sr);

        renderPage (pg, chunk, blockRate);

        if (! snap.loopPage && ((reverse && audioPage == 0) || (! reverse && audioPage + 1 >= (int) snap.pages.size())))
        {
            for (int k = 0; k < chunk; ++k)
            {
                const double tEnd = reverse
                    ? (audioPlayhead + (double) k / sr)
                    : (pg.durationSec - (audioPlayhead + (double) k / sr));
                const float g = (float) upic::stopFadeGain(tEnd, kStopFadeSec);
                for (int c = 0; c < channelCount; ++c)
                    scoreChannels[c][offset + k] *= g;
            }
        }

        audioPlayhead = s1;
        offset += chunk;
    }
    publishPlayhead();
}

bool ApplicationAudio::tapLiveInput(const juce::AudioSourceChannelInfo& info)
{
    // v1.33.4 (L14): the rate crosses the thread boundary, so it is read
    // once here (a relaxed atomic load) and used from there on.
    const double sr = audioSampleRate();

    if (capAbortPending.exchange(false)) // device restarted mid-take: drop it
    {
        capDiscard = true;
        capStopReason = 4;
        capStopRequested = true;
    }

    const int nIn = juce::jmin(2, numLiveInputs.load());
    if (nIn <= 0)
    {
        liveTapActive = false; // mode-2 live arcs go silent without input
        if (capturing.load()) { capStopReason = 3; capStopRequested = true; }
        if (capStopRequested.load()) handoffCapture();
        return false;
    }

    auto* buf = info.buffer;
    if (buf->getNumChannels() < 1 || info.numSamples <= 0)
    {
        liveTapActive = false;
        return monitoring.load();
    }

    const int n = info.numSamples;
    // M6: the input scratch is sized on the message thread (prepareAudioBuffers)
    // for the largest block a host may send. It is never grown here: a host
    // that sends a bigger block gets its first samples only - a host that
    // breaks the documented block limit must not make the audio thread
    // allocate (the old code grew the buffer right here).
    const int capacity = inScratch.getNumSamples();
    if (inScratch.getNumChannels() < 2 || capacity < 1)
    {
        liveTapActive = false;
        return monitoring.load();
    }
    const int tapN = juce::jmin (n, capacity);
    const float* in0 = buf->getReadPointer(0, info.startSample);
    const float* in1 = (nIn > 1 && buf->getNumChannels() > 1)
                           ? buf->getReadPointer(1, info.startSample) : in0;
    inScratch.copyFrom(0, 0, in0, tapN);
    inScratch.copyFrom(1, 0, in1, tapN);
    inScratchUsed.store (tapN, std::memory_order_relaxed);

    // v1.5: feed the live ring (mode-2 arcs read it behind this write head)
    if (liveRingSize > 0)
    {
        int at = (int) (liveWritePos % (long long) liveRingSize);
        int off = 0, rem = tapN;
        const float* s0 = inScratch.getReadPointer(0);
        const float* s1 = inScratch.getReadPointer(1);
        while (rem > 0)
        {
            const int w = juce::jmin(rem, liveRingSize - at);
            std::copy(s0 + off, s0 + off + w, liveRingA.begin() + at);
            std::copy(s1 + off, s1 + off + w, liveRingB.begin() + at);
            off += w; rem -= w; at += w;
            if (at >= liveRingSize) at = 0;
        }
        liveWritePos += n;
        liveTapActive = true;
    }
    else
    {
        liveTapActive = false;
    }

    // v1.20 (wave 18): the live reverse capture. The write head moves
    // BACKWARDS, so the buffer holds the last D seconds mirrored in time:
    // reading it forward plays the input backwards - the same trick as the
    // sample path, and the shifter needs no change at all.
    // v1.30: capture continuously, so the global transport reverse can use
    // the mirrored segment immediately (the Live tab's Rev button only sets
    // the arcs' reverse flags; it no longer gates the capture).
    if (revBufFrames.load(std::memory_order_relaxed) > 0)
    {
        const int D = revBufFrames.load(std::memory_order_relaxed);
        if (revRestart.exchange(false, std::memory_order_relaxed))
        {
            // the message thread asked for a fresh start (or a new duration)
            revCapIdx = 0; revPlayIdx = 1;
            revCapCount = 0;
            revCapHead = D - 1;
            // the playback starts after the shifter's lag, so the first read
            // is already inside the segment (every live shifter reads behind
            // the head)
            revPlayHead = juce::jmin(D - 1, (int) std::lround(0.25 * sr));
        }
        if (D > 0 && revBuf[revCapIdx].getNumSamples() >= D)
        {
            auto& cap = revBuf[revCapIdx];
            const float* s0 = inScratch.getReadPointer(0);
            const float* s1 = inScratch.getReadPointer(1);
            const int fadeN = juce::jmax(1, (int) std::lround(0.005 * sr));
            for (int i = 0; i < tapN; ++i)
            {
                revCapHead = (revCapHead - 1 + D) % D;
                float g = 1.0f;
                if (revCapCount < fadeN)
                    g = (float) revCapCount / (float) fadeN;              // oldest end: in
                else if (revCapCount >= D - fadeN)
                    g = (float) (D - revCapCount) / (float) fadeN;        // newest end: out
                cap.setSample(0, revCapHead, s0[i] * g);
                cap.setSample(1, revCapHead, s1[i] * g);
                ++revCapCount;
                if (revCapCount >= D)
                {
                    // the segment is complete: it becomes the playback and
                    // the buffer that was playing becomes the new capture
                    // (nothing is copied, so there is no spike in the audio
                    // thread)
                    revPlayIdx = revCapIdx;
                    revPlayHead = juce::jmin(D - 1, (int) std::lround(0.25 * sr));
                    revCapIdx = 1 - revCapIdx;
                    revCapHead = D - 1;
                    revCapCount = 0;
                    // only re-anchor if something actually reads the reverse
                    // ring; the capture itself now runs continuously.
                    if (revLiveOn.load(std::memory_order_relaxed)
                        || playRate.load(std::memory_order_relaxed) < 0.0)
                        engine.resetLiveVoices(); // the live voices re-anchor
                }
            }
            // the playback head runs at 1x and stops at the segment's end
            revPlayHead = juce::jmin(D, revPlayHead + tapN);
        }
    }

    if (capturing.load() && capMax > 0)
    {
        const int at = capPos.load();
        const int w = juce::jmin(tapN, juce::jmax(0, capMax - at));
        if (w > 0)
        {
            capBuf.copyFrom(0, at, inScratch, 0, 0, w);
            capBuf.copyFrom(1, at, inScratch, 1, 0, w);
            capPos.store(at + w);
        }
        if (capPos.load() >= capMax) { capStopReason = 2; capStopRequested = true; }
    }

    if (capStopRequested.load()) handoffCapture();
    return monitoring.load();
}

void ApplicationAudio::handoffCapture()
{
    capturing = false;
    capStopRequested = false;
    capFinalCount = capPos.load();
    capFinalReason = capStopReason.exchange(0);
    capReady = true;
    // UI must not be touched from the audio thread. The hand-off goes
    // through the preallocated mailbox (M6: the old path queued a
    // std::function through callAsync, which allocates a message on the
    // audio thread).
    postAudioMessage (AudioMessageKind::finalizeCapture);
}

void ApplicationAudio::prepareVocoders (const std::vector<upic::Page>& pages, int currentPage, int sampleMode, int liveMode)
{
    // v1.33.4 (M21): the vocoder's working memory is ~50 KB per voice plus
    // the FFT engine. It is prepared here, on the message thread, before the
    // page that needs it reaches the audio thread - an allocation in the
    // audio thread can block, and a blocked audio thread is a dropout.
    //
    // The message thread knows which arcs could use the vocoder: the tab's
    // setting, or the arc's own override (v1.33.4 / H7).
    bool needSample = false, needLive = false;
    int arcs = 0;
    // the model is the message thread's own (the audio thread reads the
    // snapshot, not these pages), so no lock is needed here - and taking it
    // would deadlock: publishModelSnapshot() is called with the lock held
    if (! pages.empty())
    {
        const auto& page = pages[(size_t) juce::jlimit (0, (int) pages.size() - 1, currentPage)];
        for (auto& a : page.arcs)
        {
            if (a.muted) continue;
            ++arcs;
            if (a.mode == 1 && engine.effectiveMode (a, sampleMode) == 2) needSample = true;
            else if (a.mode == 2 && engine.effectiveMode (a, liveMode) == 2) needLive = true;
        }
    }

    const auto sampleVoices = needSample ? arcs : 0;
    const auto liveVoices = needLive ? arcs : 0;

    // Publish and apply the requirement under one gate. A host-thread
    // preparation may be changing the engine at the same time; whichever
    // side owns the gate last leaves the engine prepared for the latest
    // published requirement.
    juce::ScopedLock engineLock (audioEnginePreparationLock);
    publishedSampleVocoderVoices.store (sampleVoices, std::memory_order_release);
    publishedLiveVocoderVoices.store (liveVoices, std::memory_order_release);

    // the audio thread hands the voice slots out in order, so the first N
    // arcs to sound are the ones that find a prepared voice
    engine.prepareSampleVocoderMemory (sampleVoices);
    engine.prepareLiveVocoderMemory (liveVoices);
    scrubEngine.prepareSampleVocoderMemory (sampleVoices);
    scrubEngine.prepareLiveVocoderMemory (liveVoices);
}

void ApplicationAudio::preparePublishedVocoderMemory()
{
    // The caller owns audioEnginePreparationLock. The message thread
    // published the counts; this path applies them without reading the
    // model or running on the host's setup thread.
    const auto sampleVoices = publishedSampleVocoderVoices.load (
        std::memory_order_acquire);
    const auto liveVoices = publishedLiveVocoderVoices.load (
        std::memory_order_acquire);
    engine.prepareSampleVocoderMemory (sampleVoices);
    engine.prepareLiveVocoderMemory (liveVoices);
    scrubEngine.prepareSampleVocoderMemory (sampleVoices);
    scrubEngine.prepareLiveVocoderMemory (liveVoices);
}

// v1.33.4 (M21): the audio buffers are sized on the message thread, for the
// largest block a host may send. They used to be grown inside the audio
// callback - a malloc on the audio thread.
void ApplicationAudio::prepareAudioBuffers (int samplesPerBlockExpected)
{
    const int n = juce::jmax (kMaxAudioBlock, samplesPerBlockExpected);
    scoreBuf.setSize (pluginMode_ ? upic::limits::kMaxChannels : 2, n, false, false, true);
    freezeBuf.setSize (2, n, false, false, true);
    sampleExtractBuf.setSize (2, n, false, false, true);
    // M6: the input scratch too. The tap used to grow it inside the audio
    // callback (a malloc on the audio thread).
    inScratch.setSize (2, n, false, false, true);
    inScratchUsed.store (0, std::memory_order_relaxed);
}

void ApplicationAudio::prepare (std::uint64_t generation, int samplesPerBlockExpected, double sampleRate)
{
    juce::ScopedLock engineLock (audioEnginePreparationLock);
    if (! audioRuntime.preparationIsCurrent (generation))
        return;

    // v1.33.4 (L14): the rate crosses the thread boundary, so it is an
    // atomic count of frames per second (the audio thread reads it).
    audioSampleRateHz.store ((int) std::lround (sampleRate > 0.0 ? sampleRate : 44100.0),
                             std::memory_order_relaxed);
    engine.prepare(audioSampleRate(), samplesPerBlockExpected);
    audioRuntime.resetDrawingTone();
#if GUERRERO_INTEGRATION
    guerreroRenderer.prepare (audioSampleRate());
#if defined(UPIC_GENDYN_DEVELOPMENT_LIBRARY)
    if (! guerreroRenderer.hasGendynVoices())
        guerreroRenderer.setGendynBackend (upic::openDevelopmentGendynBackend());
    const bool ready = guerreroRenderer.hasGendynVoices();
    if (! ready)
        guerreroRenderer.setGendynBackend (nullptr);
    gendynPlaybackReady.store (ready, std::memory_order_relaxed);
#endif
#endif
    // v1.33.4 (U6-B): the realtime engine bounds its own work; the scrub
    // preview is a single block and stays exact.
    engine.setOverloadGuardEnabled (true);
    scrubEngine.prepare(audioSampleRate(), samplesPerBlockExpected);
    scrubEngine.setScrubPreview(true);
    // WP7: the extraction A/B preview has its own engine. It is prepared on
    // the message thread just like the score and scrub engines, so its first
    // audio block cannot allocate.
    sampleExtractEngine.prepare(audioSampleRate(), samplesPerBlockExpected);
    sampleExtractEngine.setScrubPreview(true);
    // v1.33.4 (M21): the voice pools exist now, so the vocoder's working
    // memory can be prepared from the requirement published by the model.
    preparePublishedVocoderMemory();
    scrubPreviewLen.store (juce::jmax (256, (int) (audioSampleRate() * 0.05)),
                            std::memory_order_relaxed); // ~50 ms
    liveRingSize = juce::jmax(1024, (int) (audioSampleRate() * kLiveRingSec));
    liveRingA.assign((size_t) liveRingSize, 0.0f);
    liveRingB.assign((size_t) liveRingSize, 0.0f);
    liveWritePos = 0;
    liveTapActive = false;
    // v1.20 (wave 18): the live reverse buffers. They are allocated once, at
    // the maximum duration (2 s); the chosen duration only uses the first
    // N frames - so the message thread never reallocates them while the
    // audio thread may be reading.
    {
        const int maxFrames = juce::jmax(1024, (int) std::lround(2.0 * audioSampleRate()));
        for (auto& b : revBuf)
        {
            b.setSize(2, maxFrames, false, false, true);
            b.clear();
        }
        revBufFrames.store(juce::jmax(1024, (int) std::lround(revBufSec * audioSampleRate())));
        revRestart.store(true, std::memory_order_relaxed);
    }
    // F1: a device/host restart is not a transport edge. Keep the state the
    // user asked for, but start the envelope at its target so the first
    // block does not ramp from a stale gain. A fade in progress is over -
    // its audio context is gone.
    //
    // R6.1: the machine settles the two transient states and leaves the
    // steady ones alone.
    {
        const auto s = transportMachine.prepare();
        transportGain = (s == TransportState::playing) ? 1.0f : 0.0f;
        transportRampTotal = 0;
        transportSeenState = (int) s;
    }
    // v1.33.4 (M21): the score and freeze buffers are sized here, on the
    // message thread, for the LARGEST block a host may send. They used to
    // be grown inside the audio callback, which is a malloc on the audio
    // thread (a glitch waiting to happen).
    prepareAudioBuffers (samplesPerBlockExpected);
    scoreGain = 1.0f;
    scoreTail.fill (0.0f);
    masterSmoothed = masterGain.load();
    inGainSmoothed = inputGain.load();
    // Device restarted under a running take: the buffered rate is stale, so
    // the next audio block hands the partial take off for discard.
    if (capturing.load()) capAbortPending = true;

    // Publish only the request that is still current. A release or a newer
    // preparation that arrived while this one was running leaves the
    // requested and published generations different, so the audio callback
    // stays silent until the newest request is applied.
    audioRuntime.publishPreparation (generation);
}

void ApplicationAudio::compilePages (ModelSnapshot& snapshot)
{
    auto* snap = &snapshot;
    snap->channelMix = upic::buildChannelMix (snap->channels);
    // The loader already repairs IDs, but programmatically built pages can
    // bypass it. Resolve before group overrides and voice lookup, off the
    // audio thread. The first occurrence retains all existing references.
    for (auto& page : snap->pages)
        UpicEngine::preparePlaybackIds (page);
    // WP1: compile the drawn frequency tables for the pages that have one.
    // Only the spaces with a curve get a LUT, so a preset-only piece pays
    // nothing for the feature.
    snap->pageLuts.resize (snap->pages.size());
    for (size_t pi = 0; pi < snap->pages.size(); ++pi)
    {
        const upic::Page& page = snap->pages[pi];
        for (int s = 0; s < 4; ++s)
        {
            const upic::FreqSpaceDef& def = page.spaceDefs[(size_t) s];
            if (! (def.editable || def.inverted)) continue;
            auto lut = std::make_shared<upic::FreqLut> (
                upic::buildFreqLut (def, page.pitchLo, page.pitchHi));
            snap->pageLuts[pi].lut[s] = lut.get();
            snap->ownedLuts.push_back (std::move (lut));
        }
    }
    // WP3: resolve the groups once per publication. The audio thread reads
    // one override per arc; solo is already decided here.
    snap->arcOverrides.reserve (snap->pages.size());
    for (auto& page : snap->pages)
        snap->arcOverrides.push_back (page.resolveArcOverrides());

}

int ApplicationAudio::latency (const upic::Page& pg) const
{
    int maxDelayed = 0;
    bool anyZeroDelay = false;
    bool anyArc = false;

    for (const auto& a : pg.arcs)
    {
        if (a.muted || a.points.size() < 2) continue;
        anyArc = true;

        double sec = 0.0;
        if (a.mode == 2) // live input
        {
            // v1.33.4 (M24): the arc's own algorithm wins over the tab's
            // setting - the same rule the DSP uses (UpicEngine::effectiveMode).
            // The old code consulted only the global setting, so a page with
            // a per-arc override reported the wrong latency to the host.
            switch (engine.effectiveMode (a, engine.getLivePitchMode()))
            {
                case 0:  sec = upic::GrainShifter::kLagSec; break;   // 220 ms
                case 1:  sec = 0.5 * (upic::TapeShifter::kLagMinSec
                                    + upic::TapeShifter::kLagMaxSec); break; // 120 ms (the window's middle)
                default: sec = (double) upic::VocoderCore::kPrime / audioSampleRate(); break; // ~21 ms
            }
        }
        else if (a.mode == 1 && engine.effectiveMode (a, engine.getSamplePitchMode()) == 2)
        {
            sec = (double) upic::VocoderCore::kPrime / audioSampleRate(); // the sample vocoder's prime
        }

        if (sec <= 0.0) anyZeroDelay = true;
        else maxDelayed = juce::jmax(maxDelayed, (int) std::ceil(sec * audioSampleRate()));
    }

    if (! anyArc || anyZeroDelay) return 0;
    return maxDelayed;
}
