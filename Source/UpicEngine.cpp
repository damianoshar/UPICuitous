#include "ExactValue.h"
#include "UpicEngine.h"

//==============================================================================
// The engine's implementation. It used to live in the header; moving it
// here keeps the header (and every translation unit that includes
// MainComponent.h) from parsing the render path's bodies. The
// renderPageBlocks template stays in the header - a template has to be
// visible where it is used.
//==============================================================================

// WP2: the amplitude conversion table an arc names. -1 means "none", and a
// missing id is treated as none rather than falling back to another table:
// an amplitude table changes the level, so the wrong one would be audible.
static const upic::Envelope* findAmpTable (const std::vector<upic::Envelope>* tables, int id)
{
    if (tables == nullptr || id < 0) return nullptr;
    for (const auto& t : *tables)
        if (t.id == id) return &t;
    return nullptr;
}

void UpicEngine::prepare(double sampleRate_, int blockSize)
{
        sampleRate = sampleRate_ > 0 ? sampleRate_ : 44100.0;
        // v1.33.4 (M21): the pools are emptied here (the message thread), and
        // their storage is reserved once, so the audio thread never grows
        // them. The voices keep their buffers: a slot that is taken again
        // reuses the vocoder memory it already has.
        releasePhaseSlots();
        releaseSampleSlots();
        releaseLiveSlots();
        releasePmSlots();
        releaseAdditiveSlots();
        if (blockSize > 0)
        {
            // v1.33.4 (M21): the accumulation buffer is sized here (the
            // message thread), for the largest block a host may send, so the
            // audio thread never grows it
            const int n = juce::jmax (blockSize, kMaxBlockSize);
            if (scratch.capacity() < (size_t) n) scratch.reserve ((size_t) n);
            if (scratch.size() < (size_t) n) scratch.resize ((size_t) n);

            // WP6.3: the channel buckets have the same rule. They are sized
            // here, on the message thread, so the render path never grows
            // them (and never allocates) on the audio thread. The count is
            // the bank's channels PLUS the implicit Main bucket.
            const size_t channelNeed = (size_t) kChannelBuckets * (size_t) n;
            if (chanBuf.capacity() < channelNeed) chanBuf.reserve (channelNeed);
            if (chanBuf.size() < channelNeed) chanBuf.resize (channelNeed);
        }
        // v1.33.4 (M21): the first slots of the voice pools are built here,
        // on the message thread. A sample voice and a live voice hold the
        // vocoder's buffers, and a std::vector allocates a little
        // bookkeeping block of its own in a debug build - so the audio
        // thread must not be the one that constructs them.
        phases.reserve (kPoolCapacity);
        sampleVoices.reserve (kPoolCapacity);
        liveShift.reserve (kPoolCapacity);
        pmVoices.reserve (kPoolCapacity);
        additiveVoices.reserve (kPoolCapacity);
        if (sampleVoices.size() < (size_t) kPrebuiltVoices) sampleVoices.resize ((size_t) kPrebuiltVoices);
        if (liveShift.size() < (size_t) kPrebuiltVoices) liveShift.resize ((size_t) kPrebuiltVoices);

        // v1.33.4 (U6-B): the overload guard's table and scratch, sized here
        // (the message thread) so the audio thread never allocates them.
        guardTable.assign ((size_t) kGuardTableSize, GuardSlot{});
        if (guardLevels.capacity() < (size_t) kGuardMaxArcs)
            guardLevels.reserve ((size_t) kGuardMaxArcs);
        guardLevels.clear();
        guardUsed = 0;
        guardFading = 0;
        guardLoad = 0.0f;
        // the limit and the adaptive flag survive a prepare: they are the
        // engine's learned state, and a device change must not forget them.
        // The table is cleared, so no gain from the old rate survives.
        guardSilenced = 0;
        guardThreshold = -1.0f;
        guardOffline = false;
    }

void UpicEngine::prepareSampleVocoderMemory(int voices)
{
        const int n = juce::jmin (voices, (int) sampleVoices.size());
        for (int i = 0; i < n; ++i)
            sampleVoices[(size_t) i].voice.prepareVocoderMemory (sampleRate);
    }

void UpicEngine::prepareLiveVocoderMemory(int voices)
{
        const int n = juce::jmin (voices, (int) liveShift.size());
        for (int i = 0; i < n; ++i)
            liveShift[(size_t) i].shifter.prepareVocoderMemory (sampleRate);
    }

void UpicEngine::reset()
{ releaseSampleSlots(); releaseLiveSlots(); releasePmSlots(); releaseAdditiveSlots(); }

void UpicEngine::resetLiveVoices()
{ releaseLiveSlots(); }

void UpicEngine::copyOscillatorPhasesFrom(const UpicEngine& other)
{
        // v1.33.4 (M21): the phase slots are copied, not the map's nodes.
        // This handoff now runs on the audio thread, where both pools are
        // private. The destination capacity was reserved during prepare(); the
        // guard makes that invariant explicit and keeps the copy allocation-free
        // even if a future pool size changes.
        const auto count = other.phases.size();
        if (phases.capacity() < count)
            return;

        phases.resize (count);
        for (size_t i = 0; i < count; ++i)
            phases[i] = other.phases[i];
    }

void UpicEngine::noteOffArc(int arcId)
{
        releasePhaseSlot (arcId);
        releaseSampleSlot (arcId);
        releasePmSlot (arcId);
        releaseLiveSlot (arcId);
        releaseAdditiveSlot (arcId);
    }

void UpicEngine::setScrubPreview(bool on)
{ scrubPreview = on; }

double UpicEngine::scrubMaterialPos(const upic::Arc& arc, double t, double ref, double matDur, const upic::Page::SpaceMap& map)
{
        return pitchScaledPos(arc, t, ref, matDur, map);
    }

double UpicEngine::arcPitch(const upic::Arc& arc, double t, upic::Page::SpaceMap map, double modFactor)
{
        double drawn = arc.freqAt (t) * modFactor;
        // U9: the page's pitch grain steps the drawn read-out BEFORE the space
        // maps it, so a grain and a stepped space compose the way two tempera-
        // ments do - the drawing keeps the curve as it was drawn, the read-out
        // walks it in the page's steps.
        if (map.pitchGrainDivisions > 0)
            drawn = upic::applyTemperament (drawn, map.pitchGrainDivisions,
                                            upic::kDefaultRefFreq);
        double f = map.apply (drawn);
        // WP1: a stepped space quantises after its curve; an arc's own
        // temperament then divides whichever space it landed in.
        if (map.stepDivisions > 0)
            f = upic::applyTemperament (f, map.stepDivisions, upic::kDefaultRefFreq);
        if (arc.stepDivisions > 0)
            f = upic::applyTemperament (f, arc.stepDivisions, upic::kDefaultRefFreq);
        // WP3: the group transpose is the LAST pitch operation (space ->
        // temperament -> transpose), so a tempered or drawn space is
        // transposed as a whole rather than before its quantisation.
        if (! upic::exactlyEqual (map.transposeSemis, 0.0))
            f = juce::jlimit (upic::kMinFreq, upic::kMaxFreq,
                              f * std::exp2 (map.transposeSemis / 12.0));
        return f;
    }

double UpicEngine::arcPitch(const upic::Arc& arc, double t, upic::Page::SpaceMap map, upic::Arc::PitchCursor& cursor, double modFactor)
{
        double drawn = arc.freqAt (t, cursor) * modFactor;
        if (map.pitchGrainDivisions > 0)
            drawn = upic::applyTemperament (drawn, map.pitchGrainDivisions,
                                            upic::kDefaultRefFreq);
        double f = map.apply (drawn);
        if (map.stepDivisions > 0)
            f = upic::applyTemperament (f, map.stepDivisions, upic::kDefaultRefFreq);
        if (arc.stepDivisions > 0)
            f = upic::applyTemperament (f, arc.stepDivisions, upic::kDefaultRefFreq);
        if (! upic::exactlyEqual (map.transposeSemis, 0.0))
            f = juce::jlimit (upic::kMinFreq, upic::kMaxFreq,
                              f * std::exp2 (map.transposeSemis / 12.0));
        return f;
    }

double UpicEngine::sampleArcTimeScale(int mode, bool scrub, double rate, double matDur, double arcDur)
{
        const double arcScale = std::abs(rate) * matDur / juce::jmax(1.0e-6, arcDur);
        if (mode == 1) return arcScale;
        if (mode == 2) return scrub ? arcScale : 1.0;
        return 1.0;
    }

void UpicEngine::setSampleGrainMs(int ms)
{ sampleGrainMs.store(juce::jlimit(5, 500, ms), std::memory_order_relaxed); }

void UpicEngine::setScrubGrainMs(int ms)
{ scrubGrainMs.store(juce::jlimit(5, 500, ms), std::memory_order_relaxed); }

void UpicEngine::setLiveGrainMs(int ms)
{ liveGrainMs.store(juce::jlimit(5, 500, ms), std::memory_order_relaxed); }

void UpicEngine::setLiveInput(const float* ringA, const float* ringB, int size, long long writeEnd, bool active)
{
        liveRingA = ringA;
        liveRingB = ringB;
        liveRingSize = size;
        liveWriteEnd = writeEnd;
        liveActive = active;
    }

void UpicEngine::setLiveReverse(const float* ringA, const float* ringB, int size, long long writeEnd, bool active)
{
        revRingA = ringA;
        revRingB = ringB;
        revRingSize = size;
        revWriteEnd = writeEnd;
        revActive = active;
    }

upic::LiveInputView UpicEngine::liveInputView (bool reverse) const noexcept
{
    if (reverse && revActive && revRingA != nullptr && revRingSize >= 64)
        return {revRingA, revRingB, revRingSize, revWriteEnd, true};
    if (liveActive)
        return {liveRingA, liveRingB, liveRingSize, liveWriteEnd, false};
    return {};
}

void UpicEngine::setLivePitchMode(int mode)
{ livePitchMode.store(juce::jlimit(0, 2, mode)); }

int UpicEngine::getLivePitchMode() const
{ return livePitchMode.load(std::memory_order_relaxed); }

void UpicEngine::setSamplePitchMode(int mode)
{ samplePitchMode.store(juce::jlimit(0, 3, mode)); }

int UpicEngine::getSamplePitchMode() const
{ return samplePitchMode.load(std::memory_order_relaxed); }

int UpicEngine::effectiveMode(const upic::Arc& arc, int globalMode) const
{
        return arc.pitchMode >= 0 ? arc.pitchMode : globalMode;
    }

void UpicEngine::addToMix (int n, float v)
{
    if (chanRoutingActive && mixChannel >= 0 && mixChannel < kChannelBuckets)
        chanBuf[(size_t) mixChannel * (size_t) chanStride + (size_t) n] += v;
    else
        scratch[(size_t) n] += v;
}

void UpicEngine::render(const upic::Page& page, double playhead, const std::vector<upic::Waveform>& waves, const std::vector<upic::Envelope>& envs, const std::vector<upic::SampleSlot>& slots, float* left, float* right, int numSamples, float masterGain, double rate, bool freeze, const upic::PageLutSet* luts, const std::vector<upic::Envelope>* ampTables, const std::vector<upic::ArcRenderOverride>* overrides, const std::vector<upic::ChannelMix>* mix, float* const* routedOutputs, int routedChannelCount, upic::scoreOsc::Block* controls)
{
        if (numSamples <= 0) return;
        // The render path is realtime-safe: prepare() sized these buffers on
        // the message thread. A host that breaks the documented block limit
        // gets silence for the oversized request instead of an allocation.
        if (scratch.size() < (size_t) numSamples)
        {
            // Output pointers can alias the first two routed channels.
            if (left) std::fill_n (left, numSamples, 0.0f);
            if (right) std::fill_n (right, numSamples, 0.0f);
            if (routedOutputs)
                for (int c = 0; c < routedChannelCount; ++c)
                    if (auto* out = routedOutputs[c])
                        if (out != left && out != right) std::fill_n (out, numSamples, 0.0f);
            return;
        }
        if (! freeze && std::abs(rate) < 1e-6) return;
        std::fill(scratch.begin(), scratch.begin() + numSamples, 0.0f);

        // WP6.4: channel routing only when the piece has channels. The mix
        // is the RESOLVED bank - the gains, the mute/solo flags and the
        // gain curve already sampled into a 64-point LUT - so the audio
        // thread never walks a point list.
        chanRoutingActive = (mix != nullptr && ! mix->empty());
        chanStride = numSamples;
        mixChannel = 0;
        if (chanRoutingActive)
        {
            const size_t need = (size_t) kChannelBuckets * (size_t) numSamples;
            if (chanBuf.size() < need) return;
            std::fill (chanBuf.begin(), chanBuf.begin() + (std::ptrdiff_t) need, 0.0f);
        }

        // a shifter-mode change drops the live voices so each re-anchors
        const int pitchMode = livePitchMode.load(std::memory_order_relaxed);
        if (pitchMode != livePitchModeApplied)
        {
            livePitchModeApplied = pitchMode;
            releaseLiveSlots(); // v1.33.4 (M21): mark them free, do not free them
        }

        // same for the sample pitch mode (varispeed / granular / vocoder)
        const int smpMode = samplePitchMode.load(std::memory_order_relaxed);
        if (smpMode != samplePitchModeApplied)
        {
            samplePitchModeApplied = smpMode;
            releaseSampleSlots(); // v1.33.4 (M21): mark them free, do not free them
        }

        const double invSr = 1.0 / sampleRate;
        const double step = freeze ? 0.0 : rate * invSr;

        // v1.33.4 (U6-B): the overload guard. The clock runs whenever the
        // guard can measure (an idle engine pays only for two timer reads);
        // the per-arc work starts when there is a limit or a fade to finish.
        const bool guardMeasure = guardEnabled && ! freeze && ! guardOffline
                                  && ! guardTable.empty();
        const bool guardOn = guardMeasure && (guardMaxArcs > 0 || guardFading > 0);
        const juce::int64 guardT0 = guardMeasure ? juce::Time::getHighResolutionTicks() : 0;

        // The priority pass: an arc's level is what it contributes now (its
        // drawn intensity, its envelope and its edge), so the quietest arcs
        // are the ones that go first. A page with fewer arcs than the limit
        // keeps them all (the threshold stays -1).
        guardSilenced = 0;
        guardThreshold = -1.0f;
        if (guardOn && guardMaxArcs > 0)
        {
            guardLevels.clear();
            const double blockEndTime = playhead + (double) numSamples * std::abs (step);
            for (size_t gai = 0; gai < page.arcs.size(); ++gai)
            {
                const upic::Arc& arc = page.arcs[gai];
                const upic::ArcRenderOverride* gov = (overrides != nullptr
                                                      && gai < overrides->size())
                                                         ? &(*overrides)[gai] : nullptr;
                float level = 0.0f;
                if (! arc.muted && ! (gov != nullptr && gov->muted) && arc.points.size() >= 2
                    && arc.endTime() > arc.startTime()
                    && arc.endTime() > playhead && arc.startTime() < blockEndTime)
                {
                    const int geid = (gov != nullptr && gov->envelopeId >= 0)
                                         ? gov->envelopeId : arc.envelopeId;
                    const int gaid = (gov != nullptr && gov->amplitudeTableId >= 0)
                                         ? gov->amplitudeTableId : arc.amplitudeTableId;
                    const upic::Envelope* e = findEnv (envs, geid);
                    const upic::Envelope* gt = findAmpTable (ampTables, gaid);
                    const double t = juce::jlimit (arc.startTime(), arc.endTime(), playhead);
                    float ev = e != nullptr ? e->valueAt (arc.lifeAt (t)) : 1.0f;
                    // WP2: the guard ranks arcs by what they contribute, so
                    // the amplitude table counts here too.
                    if (gt != nullptr) ev = gt->valueAt (juce::jlimit (0.0f, 1.0f, ev));
                    level = arc.intensity * (gov != nullptr ? gov->gain : 1.0f)
                            * ev * arc.intensityAt (t);
                }
                guardLevels.push_back (level);
            }
            if ((int) guardLevels.size() > guardMaxArcs)
            {
                std::nth_element (guardLevels.begin(),
                                  guardLevels.begin() + (guardMaxArcs - 1),
                                  guardLevels.end(),
                                  [] (float a, float b) { return a > b; });
                guardThreshold = guardLevels[(size_t) guardMaxArcs - 1];
            }
        }

        int rendered = 0;
        for (size_t ai = 0; ai < page.arcs.size(); ++ai)
        {
            const upic::Arc& arc = page.arcs[ai];
            // WP3: the group's resolved attributes (null when the arc has no
            // group). The audio thread only indexes a table built on the
            // message thread.
            const upic::ArcRenderOverride* ov = (overrides != nullptr && ai < overrides->size())
                                                    ? &(*overrides)[ai] : nullptr;
            if (arc.muted || (ov != nullptr && ov->muted) || arc.points.size() < 2) continue;

            const double arcStart = arc.startTime(), arcEnd = arc.endTime();
            if (arcEnd <= arcStart) continue;

            int i0, i1;
            if (freeze)
            {
                if (playhead < arcStart || playhead > arcEnd) continue;
                i0 = 0;
                i1 = numSamples - 1;
            }
            else
            {
                const double nA = (arcStart - playhead) * sampleRate / rate;
                const double nB = (arcEnd   - playhead) * sampleRate / rate;
                i0 = (int) std::ceil(juce::jmin(nA, nB));
                i1 = (int) std::floor(juce::jmax(nA, nB));
                i0 = juce::jmax(0, i0);
                i1 = juce::jmin(numSamples - 1, i1);
                if (i0 > i1) continue;
            }

            // the effective material: the group's override wins when it has
            // one, otherwise the arc's own
            const int waveformId = (ov != nullptr && ov->waveformId >= 0)
                                       ? ov->waveformId : arc.waveformId;
            const int envelopeId = (ov != nullptr && ov->envelopeId >= 0)
                                       ? ov->envelopeId : arc.envelopeId;
            const int ampTableId = (ov != nullptr && ov->amplitudeTableId >= 0)
                                       ? ov->amplitudeTableId : arc.amplitudeTableId;
            const upic::Envelope* e = findEnv(envs, envelopeId);
            const upic::Envelope* ampT = findAmpTable (ampTables, ampTableId);
            const float intensity = arc.intensity * (ov != nullptr ? ov->gain : 1.0f);

            // v1.33: the frequency space this arc is played in (the UPIC's
            // four tables). The mapping is computed once per arc, not per
            // sample.
            const upic::FreqLut* lut = (luts != nullptr)
                ? luts->lut[(size_t) juce::jlimit (0, 3, arc.space)] : nullptr;
            upic::Page::SpaceMap map = page.spaceMap (arc.space, lut);
            if (ov != nullptr) map.transposeSemis = ov->transposeSemitones;

            // WP5: the resolved modulator (null when the arc has none).
            ModContext mod;
            if (ov != nullptr && ov->modIndex >= 0 && ov->modIndex < (int) page.arcs.size())
            {
                mod.arc = &page.arcs[(size_t) ov->modIndex];
                const upic::FreqLut* mlut = (luts != nullptr)
                    ? luts->lut[(size_t) juce::jlimit (0, 3, mod.arc->space)] : nullptr;
                mod.map = page.spaceMap (mod.arc->space, mlut);
                mod.target = ov->modTarget;
                mod.depth = ov->modDepth;
                mod.lo = ov->modLoLog2;
                mod.hi = ov->modHiLog2;
                mod.align = ov->modAlign;
            }

            // WP6.3: the arc's channel (group override, then its own id).
            const int effCh = (ov != nullptr && ov->channelId >= 1) ? ov->channelId
                                                                    : arc.channelId;
            // WP6.4: the arc names the channel by its id; the mix carries
            // the engine's bucket for it. The bank's order can change and
            // its ids do not have to be without holes, so the bucket comes
            // from the mix and not from the list's index.
            mixChannel = 0;
            if (chanRoutingActive && effCh > 0)
                for (const auto& c : *mix)
                    if (c.id == effCh) { mixChannel = c.bucket; break; }
            if (channelFilter >= 0 && chanRoutingActive && mixChannel != channelFilter)
                continue;

            if (freeze && arc.mode == 2) continue; // live input cannot be frozen

            // v1.33.4 (U6-B): the guard's per-arc gain. A dropped arc fades
            // out over 5 ms inside this block (so it cannot click) and is
            // skipped once silent; a returning arc fades back in the same
            // way. The gain is kept by arc id across blocks.
            float g0 = 1.0f, gStep = 0.0f;
            if (guardOn)
            {
                const bool keep = guardMaxArcs == 0
                                  || (ai < guardLevels.size()
                                        ? guardLevels[ai] >= guardThreshold
                                        : true);
                const float target = keep ? 1.0f : 0.0f;
                const float start = guardGainOf (arc.id);
                if (upic::exactlyEqual (start, 0.0f) && upic::exactlyEqual (target, 0.0f))
                {
                    ++guardSilenced;
                    continue;   // already silent: the saving
                }
                if (! upic::exactlyEqual (start, target))
                {
                    const int arcSamples = i1 - i0 + 1;
                    const int fadeSamples = juce::jlimit (1, arcSamples,
                                                         (int) (sampleRate * 0.005));
                    g0 = start;
                    gStep = (target - start) / (float) juce::jmax (1, fadeSamples);
                    guardSetGain (arc.id, target);
                    if (target < 0.5f) ++guardFading;
                    else guardFading = juce::jmax (0, guardFading - 1);
                }
            }
            ++rendered;

            // Sample the effective score before synthesis. A live or sample arc
            // can drive external excitation even without local audio input.
            if (controls != nullptr)
                for (int tick = 0; tick < controls->size; ++tick)
                {
                    auto& frame = controls->frames[(size_t) tick];
                    const double time = frame.position;
                    if (time < arcStart || time >= arcEnd || frame.count >= (int) frame.voices.size()) continue;
                    float level = e ? e->valueAt (arc.lifeAt (time)) : 1.0f;
                    if (ampT) level = ampT->valueAt (juce::jlimit (0.0f, 1.0f, level));
                    double factor = 1.0;
                    if (mod.arc)
                    {
                        const double mt = mod.align == 1 ? time - arcStart + mod.arc->startTime() : time;
                        double normal = 1;
                        factor = upic::modulationFactor (arcPitch (*mod.arc, mt, mod.map),
                                                         mod.lo, mod.hi, mod.depth, &normal);
                        if (mod.target == 1) level *= (float) (1.0 - mod.depth * (1.0 - normal));
                    }
                    double hz = arcPitch (arc, time, map, factor);
                    if (arc.mode == 0 && arc.waveUse != upic::Arc::waveAsOscillator && arc.modDepth > 0)
                        if (const auto* wave = findWave (waves, waveformId))
                        {
                            const double depth = arc.modDepth * wave->valueAt (std::fmod (time * arc.modRate, 1.0));
                            if (arc.waveUse == upic::Arc::waveAlsoAmplitude)
                                level *= (float) juce::jmax (0.0, 1.0 + depth);
                            else hz *= std::exp2 (depth);
                        }
                    frame.voices[(size_t) frame.count++] = { arc.id,
                        (float) juce::jlimit (upic::kMinFreq, upic::kMaxFreq, hz),
                        juce::jlimit (0.0f, 1.0f, level) };
                }

            // ---- mode 1: pitch-shifted sample material (see samplePitchMode) ----
            if (arc.mode == 1)
            {
                const upic::SampleSlot* smp = findSlot(slots, arc.sampleId);
                if (smp == nullptr) continue;
                renderSampleArc(arc, *smp, playhead, i0, i1, invSr, e, ampT, mod, map, rate, freeze,
                                g0, gStep);
                continue;
            }

            // ---- mode 2: live input, pitch follows the arc in realtime ----
            if (arc.mode == 2)
            {
                renderLiveArc(arc, playhead, i0, i1, invSr, e, ampT, mod, map, rate, g0, gStep);
                continue;
            }
            // ---- mode 3: phase modulation (PM). pmOps operators (2 or 4),
            //     serial chain: mod_top -> ... -> mod_1 -> carrier. ----
            if (arc.mode == 3)
            {
                const upic::Envelope* idxEnv = (arc.pmIndexEnv > 0)
                    ? findEnv (envs, arc.pmIndexEnv) : e;
                // v1.33.4 (M21): the PM voice comes from the pool - no map
                // node is allocated in the audio thread
                PmSlot* pslot = pmSlotFor (pmVoices, arc.id);
                if (pslot == nullptr) pslot = acquirePmSlot (arc.id);
                if (pslot == nullptr) continue; // the pool is full: this arc sounds as nothing
                auto& voice = pslot->voice;
                const auto settings = upic::phase_modulation::voiceSettings (
                    arc.pmOps, arc.pmFeedback, arc.pmRatio, arc.pmR2, arc.pmR3,
                    arc.pmIndex, arc.pmI2, arc.pmI3);
                const upic::Waveform* carW = findWave (waves, waveformId);
                const auto* routing = upic::phase_modulation::routingForId (arc.pmRouting);
                const auto* matrix = arc.pmRouting == upic::phase_modulation::kMatrixRoutingId && arc.pmMatrix
                    ? &*arc.pmMatrix : nullptr;
                float outputSum = 0.0f;
                if (matrix != nullptr)
                    for (const float level : matrix->output)
                        outputSum += level;
                const float outputScale = 1.0f / std::max (1.0f, outputSum);
                const auto carrierSample = [carW] (float phase)
                {
                    if (carW == nullptr)
                        return std::sin (phase);
                    const double turns = phase / juce::MathConstants<double>::twoPi;
                    return carW->valueAt (turns - std::floor (turns));
                };
                std::array<const upic::Envelope*, 4> stageEnvelopes {};
                if (routing != nullptr || matrix != nullptr)
                    for (size_t stage = 0; stage < stageEnvelopes.size(); ++stage)
                        if (arc.pmStageEnvelopes[stage] > 0)
                            stageEnvelopes[stage] = findEnv (envs, arc.pmStageEnvelopes[stage]);

                const auto extended = upic::phase_modulation::voiceSettings (
                    arc.pmOps, { arc.pmRatio, arc.pmR2, arc.pmR3, arc.pmR4 },
                    { arc.pmIndex, arc.pmI2, arc.pmI3, arc.pmI4 }, arc.pmFeedback);
                std::array<upic::SegmentCursor, 4> stageCursors {};
                std::array<upic::SegmentCursor, 5> localCursors {};

                // v1.33.4 (U6-C): the cursors. The loop walks the samples in
                // order, so the arc's segment and the two envelopes' segments
                // can be followed instead of searched for every sample.
                upic::Arc::PitchCursor pc, mpc;
                upic::SegmentCursor ec, iec, atc;

                for (int n = i0; n <= i1; ++n)
                {
                    const double t = playhead + (double) n * step;
                    const float g = guardGainAt (g0, gStep, n - i0);
                    double modF = 1.0;
                    float trem = 1.0f;
                    if (mod.arc != nullptr)
                    {
                        const double mt = (mod.align == 1)
                            ? t - arcStart + mod.arc->startTime() : t;
                        double n01 = 1.0;
                        modF = upic::modulationFactor (arcPitch (*mod.arc, mt, mod.map, mpc),
                                                       mod.lo, mod.hi, mod.depth, &n01);
                        if (mod.target == 1) trem = (float) (1.0 - mod.depth * (1.0 - n01));
                    }
                    const double cFreq = juce::jlimit (upic::kMinFreq, upic::kMaxFreq, arcPitch (arc, t, map, pc, modF));
                    float env = e != nullptr ? e->valueAt (arc.lifeAt (t), ec) : 1.0f;
                    if (ampT != nullptr) env = ampT->valueAt (juce::jlimit (0.0f, 1.0f, env), atc);
                    env *= trem;
                    const float idxE = (idxEnv != nullptr ? idxEnv->valueAt (arc.lifeAt (t), iec) : 1.0f);
                    const float edge = edgeFade (t, arcStart, arcEnd);

                    float osc;
                    if (routing != nullptr || matrix != nullptr)
                    {
                        std::array<float, 4> gains;
                        gains.fill (idxE);
                        for (size_t stage = 0; stage < gains.size(); ++stage)
                            if (const auto* envelope = stageEnvelopes[stage])
                                gains[stage] = envelope->valueAt (arc.lifeAt (t), stageCursors[stage]);
                        for (size_t op = 1; op < arc.pmLocal.size(); ++op)
                            if (! arc.pmLocal[op].empty())
                                gains[op - 1] = arc.localPmGain (op, arc.lifeAt (t), localCursors[op]);
                        const float carrierGain = arc.localPmGain (0, arc.lifeAt (t), localCursors[0]);
                        osc = matrix != nullptr
                            ? upic::phase_modulation::nextMatrixSample (pslot->voice, *matrix, cFreq,
                                                                        invSr, gains, outputScale, [&] (float phase) { return carrierGain * carrierSample (phase); })
                            : carrierGain * carrierSample (upic::phase_modulation::nextRoutedCarrierPhase (
                                voice, extended, *routing, cFreq, invSr, gains));
                    }
                    else
                    {
                        osc = voice.nextSample (settings, cFreq, invSr, idxE, carW);
                    }

                    addToMix (n, osc * env * edge * (float) arc.intensity * arc.intensityAt (t, pc) * g);
                }
                continue;
            }

            // ---- mode 5: the additive bank (U9). One VoiceState per arc, taken from
            //     the pool like the PM voice, so neither the live block nor the offline
            //     pass allocates. The partials are sines on purpose: the arc's own
            //     wavetable is what mode 0 reads, and shaping every partial with it
            //     would apply the same curve twice - here the bank's spectrum is the
            //     timbre, and it moves with the drawn pitch instead of being frozen
            //     into a cycle the way WaveformShapes.h bakes one. ----
            if (arc.mode == 5)
            {
                AdditiveSlot* aslot = additiveSlotFor (additiveVoices, arc.id);
                if (aslot == nullptr) aslot = acquireAdditiveSlot (arc.id);
                if (aslot == nullptr) continue; // the pool is full: this arc sounds as nothing
                auto& voice = aslot->voice;
                const upic::additive::Preset bank { "", arc.addCount, arc.addRatioBase,
                                                    arc.addRolloff, arc.addOddOnly,
                                                    arc.addNormalise };
                const auto settings = upic::additive::voiceSettings (bank);

                // A slot is anchored when the bank it holds is not the bank this arc now
                // asks for; a held bank keeps its phases, so a glissando does not restart.
                const bool sameBank = aslot->shapeCount == arc.addCount
                                   && upic::exactlyEqual (aslot->shapeRatioBase, arc.addRatioBase)
                                   && upic::exactlyEqual (aslot->shapeRolloff, arc.addRolloff)
                                   && aslot->shapeOdd == arc.addOddOnly
                                   && aslot->shapeNormalise == arc.addNormalise;
                if (! sameBank)
                {
                    voice.reset (settings);
                    aslot->shapeCount = arc.addCount;
                    aslot->shapeRatioBase = arc.addRatioBase;
                    aslot->shapeRolloff = arc.addRolloff;
                    aslot->shapeOdd = arc.addOddOnly;
                    aslot->shapeNormalise = arc.addNormalise;
                }

                const upic::Waveform* noShape = nullptr;
                upic::Arc::PitchCursor pc, mpc;
                upic::SegmentCursor ec, atc;

                for (int n = i0; n <= i1; ++n)
                {
                    const double t = playhead + (double) n * step;
                    const float g = guardGainAt (g0, gStep, n - i0);
                    double modF = 1.0;
                    float trem = 1.0f;
                    if (mod.arc != nullptr)
                    {
                        const double mt = (mod.align == 1)
                            ? t - arcStart + mod.arc->startTime() : t;
                        double n01 = 1.0;
                        modF = upic::modulationFactor (arcPitch (*mod.arc, mt, mod.map, mpc),
                                                       mod.lo, mod.hi, mod.depth, &n01);
                        if (mod.target == 1) trem = (float) (1.0 - mod.depth * (1.0 - n01));
                    }
                    const double cFreq = juce::jlimit (upic::kMinFreq, upic::kMaxFreq, arcPitch (arc, t, map, pc, modF));
                    float env = e != nullptr ? e->valueAt (arc.lifeAt (t), ec) : 1.0f;
                    if (ampT != nullptr) env = ampT->valueAt (juce::jlimit (0.0f, 1.0f, env), atc);
                    env *= trem;
                    const float edge = edgeFade (t, arcStart, arcEnd);

                    const float osc = voice.nextSample (settings, cFreq, invSr, noShape);

                    addToMix (n, osc * env * edge * (float) arc.intensity * arc.intensityAt (t, pc) * g);
                }
                continue;
            }

            // ---- mode 0: wavetable oscillator ----
            const upic::Waveform* w = findWave(waves, waveformId);
            if (w == nullptr) continue;

            auto* phase = phaseFor (arc.id, page);
            if (! phase) continue;
            double& ph = *phase; // 0..1, kept across blocks for continuity

            // v1.33.4 (U6-C): the cursors - the arc's segment and the
            // envelope's segment are followed, not searched.
            upic::Arc::PitchCursor pc, mpc;
            upic::SegmentCursor ec, atc;

            for (int n = i0; n <= i1; ++n)
            {
                const double t = playhead + (double) n * step;
                const float g = guardGainAt (g0, gStep, n - i0);

                double modF = 1.0;
                float trem = 1.0f;
                if (mod.arc != nullptr)
                {
                    const double mt = (mod.align == 1) ? t - arcStart + mod.arc->startTime() : t;
                    double n01 = 1.0;
                    modF = upic::modulationFactor (arcPitch (*mod.arc, mt, mod.map, mpc),
                                                   mod.lo, mod.hi, mod.depth, &n01);
                    if (mod.target == 1) trem = (float) (1.0 - mod.depth * (1.0 - n01));
                }

                float env = e != nullptr ? e->valueAt(arc.lifeAt(t), ec) : 1.0f;
                if (ampT != nullptr) env = ampT->valueAt (juce::jlimit (0.0f, 1.0f, env), atc);
                env *= trem;
                const float edge = edgeFade(t, arcStart, arcEnd);

                float freq = (float) juce::jlimit(upic::kMinFreq, upic::kMaxFreq,
                                                  arcPitch (arc, t, map, pc, modF));

                // v1.31 (U1): the polyagogy - the arc's own wave can also
                // be a control signal. The curve is read at its own rate
                // (the LFO's), so it is a shape over the arc's life at rate
                // 1 and a free-running LFO above it.
                if (arc.waveUse != upic::Arc::waveAsOscillator && arc.modDepth > 0.0)
                {
                    const double m = w->valueAt (std::fmod (t * arc.modRate, 1.0));
                    if (arc.waveUse == upic::Arc::waveAlsoAmplitude)
                    {
                        // the amplitude follows the curve (envelope shaping)
                        env *= (float) juce::jmax (0.0, 1.0 + arc.modDepth * m);
                    }
                    else
                    {
                        // the pitch follows the curve (a fixed pitch or a
                        // glissando) - the depth is in semitones
                        const double semis = arc.modDepth * 12.0 * m;
                        freq = (float) juce::jlimit (upic::kMinFreq, upic::kMaxFreq,
                            freq * std::pow (2.0, semis / 12.0));
                    }
                }

                const float osc = w->valueAt(ph);
                ph += freq * invSr;
                if (ph >= 1.0) ph -= std::floor(ph);

                // U9: the amplitude grain steps the drawn level (the pen's
                // pressure curve) before it multiplies in; with no grain the
                // product is bit-for-bit what it was.
                const float amp = upic::applyAmplitudeGrain (arc.intensityAt (t, pc),
                                                             map.ampGrainLevels);
                addToMix (n, osc * env * edge * intensity * amp * g);
            }
        }

        // soft clip + master gain, accumulate into output (buffer was zeroed by caller)
        const bool routeToHost = routedOutputs != nullptr && routedChannelCount > 2;
        if (! chanRoutingActive)
        {
            for (int n = 0; n < numSamples; ++n)
            {
                const float out = (float) std::tanh(scratch[(size_t) n] * 0.6) * masterGain * 0.9f;
                left[n] += out;
                if (! routeToHost && right != nullptr) right[n] += out;
            }
        }
        else
        {
            // WP6.4: bucket 0 is Main (unity, no curve); the bank's channel
            // i is bucket i+1 (the mix carries the bucket). Mute and solo
            // resolve here, and the gain curve is sampled ONCE per block
            // from the mix's 64-point LUT - the plan's block-quantised rule
            // (the error is at most one block's worth of curve).
            bool anySolo = false;
            for (auto& c : *mix) if (c.solo && ! c.muted) { anySolo = true; break; }
            const double dur = juce::jmax (1.0e-6, page.durationSec);
            const float chX = (float) juce::jlimit (0.0, 1.0, playhead / dur);
            // the channels that take part in the mix: their bucket and
            // their weight for this block (the gain, the mute/solo and the
            // curve's value at the block's page position)
            int mixBuckets[upic::limits::kMaxChannels];
            float weights[upic::limits::kMaxChannels];
            int mixCount = 0;
            for (int ci = 0; ci < (int) mix->size() && ci < upic::limits::kMaxChannels; ++ci)
            {
                const upic::ChannelMix& c = (*mix)[(size_t) ci];
                if (c.bucket <= 0 || c.bucket >= kChannelBuckets) continue;
                float g = c.gain;
                if (c.muted || (anySolo && ! c.solo)) g = 0.0f;
                if (g > 0.0f)
                    g *= c.curveAt (chX);
                mixBuckets[mixCount] = c.bucket;
                weights[mixCount] = g;
                ++mixCount;
            }
            if (routeToHost)
            {
                // Output 1 carries Main and any mixer channels beyond the
                // negotiated layout. Each available mixer channel has its
                // own output in bank order, independent of its saved ID.
                std::array<const float*, upic::limits::kMaxChannels> source {};
                std::array<float, upic::limits::kMaxChannels> gain {};
                for (int ci = 0; ci < mixCount; ++ci)
                {
                    const int output = mixBuckets[ci] - 1;
                    if (output >= routedChannelCount)
                        continue;
                    source[(size_t) output] = chanBuf.data() + mixBuckets[ci] * chanStride;
                    gain[(size_t) output] = weights[ci];
                }
                for (int n = 0; n < numSamples; ++n)
                {
                    float main = anySolo ? 0.0f : chanBuf[(size_t) n];
                    if (source[0] != nullptr)
                        main += source[0][n] * gain[0];
                    for (int ci = 0; ci < mixCount; ++ci)
                        if (mixBuckets[ci] > routedChannelCount)
                            main += chanBuf[(size_t) mixBuckets[ci] * (size_t) chanStride + (size_t) n]
                                  * weights[ci];
                    left[n] += (float) std::tanh(main * 0.6) * masterGain * 0.9f;
                }
                for (int output = 1; output < routedChannelCount; ++output)
                {
                    if (source[(size_t) output] == nullptr)
                        continue;
                    const auto* samples = source[(size_t) output];
                    const float weight = gain[(size_t) output];
                    auto* dest = routedOutputs[output];
                    for (int n = 0; n < numSamples; ++n)
                        dest[n] += (float) std::tanh(samples[n] * weight * 0.6) * masterGain * 0.9f;
                }
            }
            else for (int n = 0; n < numSamples; ++n)
            {
                float acc = anySolo ? 0.0f : chanBuf[(size_t) n];
                for (int ci = 0; ci < mixCount; ++ci)
                    acc += chanBuf[(size_t) mixBuckets[ci] * (size_t) chanStride + (size_t) n]
                         * weights[ci];
                const float out = (float) std::tanh(acc * 0.6) * masterGain * 0.9f;
                left[n] += out;
                if (right != nullptr) right[n] += out;
            }
        }

        // v1.33.4 (U6-B): the load and the adaptive limit. Over 90% of the
        // block time the guard sheds arcs (15% of the limit per block);
        // under 50% it lets them back in (15% per block), and once the
        // limit passes the piece cap the guard rests until the next
        // overload. The thresholds have hysteresis, so the limit does not
        // oscillate every block.
        if (guardMeasure)
        {
            const double elapsed = (double) (juce::Time::getHighResolutionTicks() - guardT0)
                                   / (double) juce::Time::getHighResolutionTicksPerSecond();
            const double blockSec = (double) numSamples / sampleRate;
            const float load = blockSec > 0.0 ? (float) (elapsed / blockSec) : 0.0f;
            guardLoad = 0.9f * guardLoad + 0.1f * load;
            if (guardAdaptive)
            {
                if (guardMaxArcs == 0)
                {
                    // the first overload: the last block's arc count is the
                    // starting point (the guard has no count of its own yet)
                    if (guardLoad > 0.9f)
                        guardMaxArcs = juce::jmax (16, (int) ((float) juce::jmax (1, rendered) * 0.8f));
                }
                else if (guardLoad > 0.9f)
                    guardMaxArcs = juce::jmax (16, (int) ((float) guardMaxArcs * 0.85f));
                else if (guardLoad < 0.5f)
                {
                    guardMaxArcs = (int) ((float) guardMaxArcs * 1.15f) + 1;
                    if (guardMaxArcs >= kGuardMaxArcs) guardMaxArcs = 0;  // the guard can rest
                }
            }
        }
    }

void UpicEngine::renderPageOffline(const upic::Page& page, const std::vector<upic::Waveform>& waves, const std::vector<upic::Envelope>& envs, const std::vector<upic::SampleSlot>& slots, juce::AudioBuffer<float>& dest, double destSampleRate, float masterGain)
{
        const int total = dest.getNumSamples();
        int pos = 0;
        renderPageBlocks (page, waves, envs, slots, nullptr, nullptr,
                          destSampleRate > 0 ? destSampleRate : 44100.0, masterGain, total,
                          [&] (const juce::AudioBuffer<float>& block, int n)
                          {
                              // the render adds into the destination, so the
                              // region it covers is cleared first
                              juce::FloatVectorOperations::clear (dest.getWritePointer (0) + pos, n);
                              juce::FloatVectorOperations::copy (dest.getWritePointer (0) + pos,
                                                                 block.getReadPointer (0), n);
                              if (dest.getNumChannels() > 1)
                              {
                                  juce::FloatVectorOperations::clear (dest.getWritePointer (1) + pos, n);
                                  juce::FloatVectorOperations::copy (dest.getWritePointer (1) + pos,
                                                                     block.getReadPointer (1), n);
                              }
                              pos += n;
                              return true;
                          });


    }

UpicEngine::GuardState UpicEngine::guardState() const noexcept
{
        return { guardLoad, guardMaxArcs, guardSilenced };
    }

void UpicEngine::setOverloadGuardEnabled(bool on) noexcept
{ guardEnabled = on; }

unsigned UpicEngine::guardHash(int id) noexcept
{
        return (unsigned) id * 2654435761u;
    }

float UpicEngine::guardGainOf(int id) const noexcept
{
        if (guardTable.empty()) return 1.0f;
        const unsigned mask = (unsigned) kGuardTableSize - 1u;
        unsigned i = guardHash (id) & mask;
        for (int probes = 0; probes < kGuardTableSize; ++probes)
        {
            const auto& s = guardTable[(size_t) i];
            if (! s.used) return 1.0f;       // an empty slot ends the chain
            if (s.id == id) return s.gain;
            i = (i + 1) & mask;
        }
        return 1.0f;
    }

void UpicEngine::guardRemoveAt(unsigned i) noexcept
{
        const unsigned mask = (unsigned) kGuardTableSize - 1u;
        --guardUsed;
        for (;;)
        {
            guardTable[(size_t) i].used = false;
            unsigned j = i;
            for (;;)
            {
                j = (j + 1) & mask;
                if (! guardTable[(size_t) j].used) return;
                const unsigned home = guardHash (guardTable[(size_t) j].id) & mask;
                // does the slot's home lie cyclically in (i, j]?  If it
                // does, moving it would break its own chain.
                const bool between = (i <= j) ? (i < home && home <= j)
                                              : (i < home || home <= j);
                if (! between) break;
            }
            guardTable[(size_t) i] = guardTable[(size_t) j];
            i = j;
        }
    }

void UpicEngine::guardSetGain(int id, float gain) noexcept
{
        if (guardTable.empty()) return;
        const unsigned mask = (unsigned) kGuardTableSize - 1u;
        unsigned i = guardHash (id) & mask;
        for (int probes = 0; probes < kGuardTableSize; ++probes)
        {
            auto& s = guardTable[(size_t) i];
            if (! s.used)
            {
                if (gain < 1.0f)
                {
                    s.used = true;
                    s.id = id;
                    s.gain = gain;
                    ++guardUsed;
                }
                return;
            }
            if (s.id == id)
            {
                if (gain >= 1.0f) guardRemoveAt (i);  // back to normal: forget it
                else s.gain = gain;
                return;
            }
            i = (i + 1) & mask;
        }
    }

float UpicEngine::guardGainAt(float g0, float gStep, int n) noexcept
{
        return upic::exactlyEqual (gStep, 0.0f) ? g0 : juce::jlimit (0.0f, 1.0f, g0 + gStep * (float) n);
    }

UpicEngine::PhaseSlot* UpicEngine::phaseSlotFor(std::vector<PhaseSlot>& pool, int id)
{
        for (auto& s : pool) if (s.id == id) return &s;
        return nullptr;
    }

UpicEngine::SampleSlot* UpicEngine::sampleSlotFor(std::vector<SampleSlot>& pool, int id)
{
        for (auto& s : pool) if (s.id == id) return &s;
        return nullptr;
    }

UpicEngine::PmSlot* UpicEngine::pmSlotFor(std::vector<PmSlot>& pool, int id)
{
        for (auto& s : pool) if (s.id == id) return &s;
        return nullptr;
    }

UpicEngine::AdditiveSlot* UpicEngine::additiveSlotFor(std::vector<AdditiveSlot>& pool, int id)
{
        for (auto& s : pool) if (s.id == id) return &s;
        return nullptr;
    }

UpicEngine::LiveSlot* UpicEngine::liveSlotFor(std::vector<LiveSlot>& pool, int id)
{
        for (auto& s : pool) if (s.id == id) return &s;
        return nullptr;
    }

double* UpicEngine::phaseFor(int id, const upic::Page& page)
{
        if (auto* s = phaseSlotFor (phases, id)) return &s->phase;
        // a free slot first - the pool only grows when every slot is taken
        for (auto& s : phases)
            if (s.id < 0) { s.id = id; s.phase = 0.0; return &s.phase; }
        if (phases.size() < (size_t) kPoolCapacity)
        {
            phases.emplace_back();
            auto& s = phases.back();
            s.id = id; s.phase = 0.0;
            return &s.phase;
        }
        // Different pages can use disjoint ID ranges. On a full pool,
        // reclaim absent IDs once, preserving every phase on this page.
        // Fixed storage keeps this exceptional path allocation-free.
        if (page.arcs.size() <= (size_t) kPoolCapacity)
        {
            std::array<int, kPoolCapacity> ids;
            auto last = ids.begin();
            for (const auto& arc : page.arcs) *last++ = arc.id;
            std::sort (ids.begin(), last);
            PhaseSlot* freeSlot = nullptr;
            for (auto& slot : phases)
                if (! std::binary_search (ids.begin(), last, slot.id))
                {
                    slot.id = -1;
                    if (! freeSlot) freeSlot = &slot;
                }
            if (freeSlot)
            {
                freeSlot->id = id;
                freeSlot->phase = 0.0;
                return &freeSlot->phase;
            }
        }
        // First admitted voices keep their state. Overflow is silent in
        // every pool, with no shared or restarted oscillator phase.
        return reportVoiceDrop();
    }

void UpicEngine::releasePhaseSlots()
{ for (auto& s : phases) s.id = -1; }

void UpicEngine::releasePhaseSlot(int id)
{
        if (auto* s = phaseSlotFor (phases, id)) s->id = -1;
    }

void UpicEngine::releaseSampleSlots()
{ for (auto& s : sampleVoices) s.id = -1; }

void UpicEngine::releaseSampleSlot(int id)
{
        if (auto* s = sampleSlotFor (sampleVoices, id)) s->id = -1;
    }

void UpicEngine::releaseLiveSlots()
{ for (auto& s : liveShift) s.id = -1; }

void UpicEngine::releaseLiveSlot(int id)
{
        if (auto* s = liveSlotFor (liveShift, id)) s->id = -1;
    }

void UpicEngine::releasePmSlots()
{ for (auto& s : pmVoices) s.id = -1; }

void UpicEngine::releasePmSlot(int id)
{
        if (auto* s = pmSlotFor (pmVoices, id)) s->id = -1;
    }

void UpicEngine::releaseAdditiveSlots()
{ for (auto& s : additiveVoices) s.id = -1; }

void UpicEngine::releaseAdditiveSlot(int id)
{
        if (auto* s = additiveSlotFor (additiveVoices, id)) s->id = -1;
    }

UpicEngine::SampleSlot* UpicEngine::acquireSampleSlot(int id)
{
        for (auto& s : sampleVoices)
            if (s.id < 0) { s.id = id; return &s; }
        if (sampleVoices.size() >= (size_t) kPoolCapacity) return reportVoiceDrop();
        sampleVoices.emplace_back();
        auto& s = sampleVoices.back();
        s.id = id;
        return &s;
    }

UpicEngine::LiveSlot* UpicEngine::acquireLiveSlot(int id)
{
        for (auto& s : liveShift)
            if (s.id < 0) { s.id = id; return &s; }
        if (liveShift.size() >= (size_t) kPoolCapacity) return reportVoiceDrop();
        liveShift.emplace_back();
        auto& s = liveShift.back();
        s.id = id;
        return &s;
    }

UpicEngine::PmSlot* UpicEngine::acquirePmSlot(int id)
{
        for (auto& s : pmVoices)
            if (s.id < 0) { s.id = id; s.voice = upic::phase_modulation::VoiceState {}; return &s; }
        if (pmVoices.size() >= (size_t) kPoolCapacity) return reportVoiceDrop();
        pmVoices.emplace_back();
        auto& s = pmVoices.back();
        s.id = id;
        return &s;
    }

UpicEngine::AdditiveSlot* UpicEngine::acquireAdditiveSlot(int id)
{
        for (auto& s : additiveVoices)
            // The stamp is what decides a re-anchor, so an invalid one is how a recycled slot
            // says it holds no bank: the arc that takes it seeds its own partials below.
            if (s.id < 0) { s.id = id; s.shapeCount = -1; return &s; }
        if (additiveVoices.size() >= (size_t) kPoolCapacity) return reportVoiceDrop();
        additiveVoices.emplace_back();
        auto& s = additiveVoices.back();
        s.id = id;
        return &s;
    }

float UpicEngine::edgeFade(double t, double arcStart, double arcEnd)
{
        double edge = juce::jmin(t - arcStart, arcEnd - t) / 0.012;
        edge = juce::jlimit(0.0, 1.0, edge);
        return (float) (edge * edge * (3.0 - 2.0 * edge));
    }

double UpicEngine::pitchScaledPos(const upic::Arc& arc, double t, double ref, double matDur, const upic::Page::SpaceMap& map)
{
        const double start = arc.startTime();
        const double end = juce::jmin(t, arc.endTime());
        if (end <= start) return 0.0;
        double pos = 0.0;
        const auto& pts = arc.points;
        for (size_t i = 1; i < pts.size(); ++i)
        {
            const double a = juce::jmax(start, pts[i - 1].t);
            const double b = juce::jmin(end, pts[i].t);
            if (b <= a) continue;
            const int steps = 8;
            const double dt = (b - a) / (double) steps;
            for (int k = 0; k < steps; ++k)
            {
                const double t0 = a + dt * (double) k;
                const double t1 = t0 + dt;
                const double f0 = juce::jlimit(upic::kMinFreq, upic::kMaxFreq, arcPitch (arc, t0, map));
                const double f1 = juce::jlimit(upic::kMinFreq, upic::kMaxFreq, arcPitch (arc, t1, map));
                const double r0 = juce::jlimit(1.0 / 16.0, 16.0, f0 / ref);
                const double r1 = juce::jlimit(1.0 / 16.0, 16.0, f1 / ref);
                pos += 0.5 * (r0 + r1) * dt;
            }
        }
        return std::fmod(pos, matDur);
    }

float UpicEngine::readMaterial(const upic::SampleSlot& smp, double pos, bool mirrored)
{
        if (smp.data == nullptr) return 0.0f;
        const auto& buf = *smp.data;
        const int nFrames = buf.getNumSamples();
        if (nFrames <= 0) return 0.0f;
        const double matDur = smp.durationSec();
        const double matSr = smp.sampleRate;
        const int nCh = juce::jmin(2, buf.getNumChannels());

        // SECURITY (S-03): a zero or negative duration (a crafted sample rate
        // or frame count) would make the wrap loops below spin forever, and a
        // NaN position would fall straight through into the index maths.
        // Both are rejected here - the audio thread must never block or index
        // out of range.
        if (! std::isfinite (pos)) return 0.0f;
        if (! std::isfinite (matDur) || matDur <= 1.0e-6) return 0.0f;
        if (! std::isfinite (matSr) || matSr <= 0.0) return 0.0f;

        while (pos >= matDur) pos -= matDur;
        while (pos < 0.0) pos += matDur;

        // M5: the loop region (the trim). The material plays only this
        // part of it, and the position is measured from the region's
        // first frame.
        const int rStart = smp.regionStart();
        const int rEnd = smp.regionEnd();
        const double x = (double) rStart + pos * matSr;
        int ia = (int) x;
        float fr = (float) (x - (double) ia);
        if (ia >= nFrames) ia = nFrames - 1;
        if (ia < 0) ia = 0;
        int ib = ia + 1; if (ib >= nFrames) ib = 0;

        if (mirrored && nFrames > 1)
        {
            // The mirrored read: the frame before the region's first one
            // (the region's last) comes first and the region's first is the
            // interpolation partner. The fraction runs the other way, so the
            // read moves backwards inside the REGION - and it stays
            // continuous over the loop seam (a seamless material ends where
            // it starts). M5: the mirror is the region's, not the whole
            // material's - the frames outside the trim are not played.
            const int rel = juce::jlimit (0, rEnd - rStart - 1, ia - rStart);
            const int ra = rEnd - 1 - rel;
            const int rb = (ra + 1 < rEnd) ? (ra + 1) : rStart;
            ia = ra; ib = rb;
            fr = 1.0f - fr;
        }

        float v = buf.getSample(0, ia) * (1.0f - fr) + buf.getSample(0, ib) * fr;
        if (nCh > 1)
        {
            const float v1 = buf.getSample(1, ia) * (1.0f - fr) + buf.getSample(1, ib) * fr;
            v = 0.5f * (v + v1);
        }

        // M5: the fades at the two ends of the region. The gain follows
        // the position inside the region, so a faded loop does not click
        // at the seam (the fade is heard on every pass of the loop).
        if (smp.fadeInSec > 0.0 || smp.fadeOutSec > 0.0)
        {
            const double u = pos / matDur;          // 0..1 inside the region
            double fg = 1.0;
            if (smp.fadeInSec > 0.0)
                fg *= juce::jlimit (0.0, 1.0, (u * matDur) / smp.fadeInSec);
            if (smp.fadeOutSec > 0.0)
                fg *= juce::jlimit (0.0, 1.0, ((1.0 - u) * matDur) / smp.fadeOutSec);
            v *= (float) fg;
        }
        return v;
    }

void UpicEngine::renderSampleArc(const upic::Arc& arc, const upic::SampleSlot& smp, double playhead, int i0, int i1, double invSr, const upic::Envelope* e, const upic::Envelope* ampTable, const ModContext& mod, const upic::Page::SpaceMap& map, double rate, bool freeze, float g0, float gStep)
{
        const int nFrames = smp.data != nullptr ? smp.data->getNumSamples() : 0;
        const double matDur = smp.durationSec();
        // SECURITY (S-03): a non-finite or non-positive duration would make
        // the fmod() wraps below produce NaN, and NaN would reach the shifter
        // and from there the buffer index maths.
        if (nFrames < 2 || ! std::isfinite (matDur) || matDur <= 0.0) return;
        if (! std::isfinite (playhead) || ! std::isfinite (rate)) return;
        const double arcStart = arc.startTime(), arcEnd = arc.endTime();
        const double arcDur = juce::jmax(1.0e-6, arcEnd - arcStart);
        // M5: the material's Ref is the SLOT's (the UPIC's per-slot REF):
        // the ratio is arcPitch / slotRef, so the material has ONE unity
        // point. An arc that carries a Ref of its own (a piece written
        // before M5) does not get a second one - the loader gives the
        // slot the Ref of the first arc that uses it and says so when an
        // arc had one of its own.
        const double slotRef = juce::jmax(1.0, smp.refFreq);
        const double ref = (smp.refFreq > 0.0) ? slotRef : juce::jmax(1.0, arc.refFreq);
        // M5: the slot's level and the material's own gain (what
        // Normalize sets).
        const float slotGain = juce::jlimit (0.0f, 64.0f, smp.level * smp.gain);
        // v1.21 (wave 19): the arc's own pitch mode, or the tab's setting
        // v1.33.4 (M24): the same rule the latency reporting uses
        int mode = effectiveMode (arc, samplePitchModeApplied);
        if (freeze) mode = 1; // granular grain-hold for a stable freeze
        const bool mirrored = smp.reversed != (rate < 0.0);
        const double step = rate * invSr;
        // Granular (stretch) maps the whole sample onto the arc's x-axis in
        // both playback and scrub. Granular (no stretch) and the vocoder keep
        // the slot's original length during playback; the vocoder only maps
        // onto the arc in the scrub preview. Direction is handled by the
        // mirrored read.
        const double timeScale = sampleArcTimeScale(mode, scrubPreview, rate, matDur, arcDur);
        // v1.33.4 (M21): the voice comes from the pool - no map node is
        // allocated in the audio thread
        SampleSlot* slot = sampleSlotFor (sampleVoices, arc.id);
        const bool freshVoice = (slot == nullptr);
        if (freshVoice)
        {
            slot = acquireSampleSlot (arc.id);
            if (slot == nullptr) return; // the pool is full: this arc sounds as nothing
            // voice created on first contact (fresh after seek/reset): anchor
            // at the arc's start - varispeed at the integrated pitch-scaled
            // position, granular (stretch) at the arc progress, granular
            // (no stretch) and the vocoder at the slot's own elapsed time;
            // the scrub preview maps the vocoder onto the arc too
            const double t0 = playhead + (double) i0 * step;
            const double elapsed = juce::jmax(0.0, t0 - arcStart);
            upic::SampleVoice& v = slot->voice;
            // v1.33.4 (M21): the vocoder's ~50 KB of working memory is only
            // allocated when the arc really plays through the vocoder
            v.prepare(sampleRate, mode == 2);
            const double progress = juce::jlimit(0.0, 1.0, elapsed / arcDur);
            double anchorPos;
            if (mode == 0)
                anchorPos = pitchScaledPos(arc, t0, ref, matDur, map);
            else if (mode == 1)
                anchorPos = progress * matDur; // stretch granular maps the slot to the arc
            else if (mode == 2)
                anchorPos = scrubPreview ? progress * matDur : elapsed;
            else
                anchorPos = elapsed; // no-stretch granular keeps the slot's own timeline
            const double anchor = mirrored
                ? std::fmod(matDur - anchorPos, matDur)
                : std::fmod(anchorPos, matDur);
            v.reset(anchor);
            v.lastMode = mode;
            if (scrubPreview && mode == 2)
            {
                // A fresh VocoderCore needs two analysis windows before it
                // emits its first sample. Pre-roll the scrub voice so the
                // first short preview block is audible instead of silent;
                // the first read is one kPrime behind the write tail, so the
                // output still starts close to the dragged anchor.
                double pp = anchor;
                const int primeSamples = 2 * upic::VocoderCore::kFftSize;
                for (int k = 0; k < primeSamples; ++k)
                {
                    const double pt = t0 + (double) k * step;
                    const double freq = juce::jlimit(upic::kMinFreq, upic::kMaxFreq, arcPitch (arc, pt, map));
                    const double primeRatio = juce::jlimit(1.0 / 16.0, 16.0,
                        freq / ref / juce::jmax(1.0e-6, timeScale));
                    v.voc.next(readMaterial(smp, pp, mirrored), primeRatio);
                    pp += invSr * timeScale;
                    pp = std::fmod(pp, matDur);
                    if (pp < 0.0) pp += matDur;
                }
                v.vocInPos = pp;
            }
        }
        else if (slot->voice.lastMode != mode)
        {
            // v1.21: the arc's own mode changed - the voice's shifter state
            // (the grain taps, the vocoder's overlap-add) belongs to the old
            // algorithm, so it has to re-anchor
            slot->voice.grain = {};
            // v1.33.4 (M21): reset() clears the vocoder's state without
            // freeing its buffers; the old "voc = {}" freed them and the
            // prepare() below allocated them again - in the audio thread
            slot->voice.voc.reset();
            slot->voice.grain.prepare(upic::GrainCore::kHopSec, 1.0 / sampleRate);
            // v1.33.4 (M21): the vocoder's working memory is normally already
            // there (the message thread prepared it before the page started);
            // this call only covers the case where it is not
            if (mode == 2)
                slot->voice.prepareVocoderMemory (sampleRate);
            slot->voice.reset(slot->voice.pos);
            slot->voice.lastMode = mode;
        }
        auto& v = slot->voice;
        v.grain.setTimeScale(timeScale);
        const int grainMs = freeze ? scrubGrainMs.load(std::memory_order_relaxed)
                                   : sampleGrainMs.load(std::memory_order_relaxed);
        v.grain.setHop(juce::jmax(0.005, (double) grainMs / 1000.0));

        // v1.33.4 (U6-C): the cursors - the arc's segment and the envelope's
        // segment are followed, not searched.
        upic::Arc::PitchCursor pc, mpc;
        upic::SegmentCursor ec, atc;

        for (int n = i0; n <= i1; ++n)
        {
            const double t = playhead + (double) n * step;
            const float g = guardGainAt (g0, gStep, n - i0);

            double modF = 1.0;
            float trem = 1.0f;
            if (mod.arc != nullptr)
            {
                const double mt = (mod.align == 1) ? t - arcStart + mod.arc->startTime() : t;
                double n01 = 1.0;
                modF = upic::modulationFactor (arcPitch (*mod.arc, mt, mod.map, mpc),
                                               mod.lo, mod.hi, mod.depth, &n01);
                if (mod.target == 1) trem = (float) (1.0 - mod.depth * (1.0 - n01));
            }

            const double freq = juce::jlimit(upic::kMinFreq, upic::kMaxFreq,
                                             arcPitch (arc, t, map, pc, modF));
            const double ratio = juce::jlimit(1.0 / 16.0, 16.0, freq / ref);

            float env = e != nullptr ? e->valueAt(arc.lifeAt(t), ec) : 1.0f;
            if (ampTable != nullptr) env = ampTable->valueAt (juce::jlimit (0.0f, 1.0f, env), atc);
            env *= trem;
            const float edge = edgeFade(t, arcStart, arcEnd);

            float s;
            if (mode == 1)
            {
                // granular: the grain-start timeline follows the arc x-axis;
                // the reads inside the grains run at `ratio` for pitch
                const float wA = v.grain.crossfadeWeight();
                const double pa = v.grain.tapA();
                const double pb = v.grain.tapB();
                if (freeze) v.grain.advanceHold(ratio); else v.grain.advance(ratio);
                s = wA * readMaterial(smp, pa, mirrored) + (1.0f - wA) * readMaterial(smp, pb, mirrored);
            }
            else if (mode == 2)
            {
                // phase vocoder: the material stream follows the arc x-axis
                const float in = readMaterial(smp, v.vocInPos, mirrored);
                v.vocInPos += invSr * timeScale;
                v.vocInPos = std::fmod(v.vocInPos, matDur);
                if (v.vocInPos < 0.0) v.vocInPos += matDur;
                const double vocRatio = juce::jlimit(1.0 / 16.0, 16.0,
                    ratio / juce::jmax(1.0e-6, timeScale));
                s = v.voc.next(in, vocRatio);
            }
            else if (mode == 3)
            {
                // granular (no stretch): the grain-start timeline advances at
                // the slot's own speed, while the reads inside the grains run
                // at the pitch ratio - the slot keeps its length and only the
                // pitch shifts. It never maps the slot onto the arc.
                const float wA = v.grain.crossfadeWeight();
                const double pa = v.grain.tapA();
                const double pb = v.grain.tapB();
                if (freeze) v.grain.advanceHold(ratio); else v.grain.advance(ratio);
                s = wA * readMaterial(smp, pa, mirrored)
                    + (1.0f - wA) * readMaterial(smp, pb, mirrored);
            }
            else
            {
                s = readMaterial(smp, v.pos, mirrored);
                v.pos += invSr * ratio * (scrubPreview ? std::abs(rate) : 1.0);
                v.pos = std::fmod(v.pos, matDur);
                if (v.pos < 0.0) v.pos += matDur;
            }

            addToMix (n, s * env * edge * arc.intensity * arc.intensityAt(t, pc) * g * slotGain);
        }
    }

void UpicEngine::renderLiveArc(const upic::Arc& arc, double playhead, int i0, int i1, double invSr, const upic::Envelope* e, const upic::Envelope* ampTable, const ModContext& mod, const upic::Page::SpaceMap& map, double rate, float g0, float gStep)
{
        // the arc's own mode, or the tab's setting
        // v1.33.4 (M24): the same rule the latency reporting uses
        const int mode = effectiveMode (arc, livePitchMode.load(std::memory_order_relaxed));
        // the arc reads the reversed ring when it asks for it - or when the
        // global transport is reversing (v1.30: global reverse forces the
        // live input backwards too, independent of the per-arc Rev box)
        const auto input = liveInputView (rate < 0.0 || arc.reversed);
        if (! input.available()) return;
        const double arcStart = arc.startTime(), arcEnd = arc.endTime();
        const double ref = juce::jmax(1.0, arc.refFreq);

        // v1.33.4 (M21): the live voice comes from the pool - no map node is
        // allocated in the audio thread
        LiveSlot* slot = liveSlotFor (liveShift, arc.id);
        if (slot == nullptr)
        {
            slot = acquireLiveSlot (arc.id);
            if (slot == nullptr) return; // the pool is full: this arc sounds as nothing
            upic::LiveShifter& ls = slot->shifter;
            // v1.33.4 (M21): the vocoder's working memory is only allocated
            // when the arc really plays through the vocoder
            ls.prepare(sampleRate, mode == 2);
            ls.setMode((upic::LiveShifter::Mode) mode);
            ls.reset(input.writeEnd);
        }
        auto& ls = slot->shifter;
        ls.setMode((upic::LiveShifter::Mode) mode); // the arc's own mode wins
        // v1.33.4 (M21): the arc switched to the vocoder - its working
        // memory is normally already there (the message thread prepared it
        // before the page started); this call only covers the case where it
        // is not
        if (mode == 2)
            ls.prepareVocoderMemory (sampleRate);
        ls.setGrainMs((double) liveGrainMs.load(std::memory_order_relaxed));

        // v1.33.4 (U6-C): the cursors - the arc's segment and the envelope's
        // segment are followed, not searched.
        upic::Arc::PitchCursor pc, mpc;
        upic::SegmentCursor ec, atc;

        for (int n = i0; n <= i1; ++n)
        {
            const double t = playhead + (double) n * (rate * invSr);
            const float g = guardGainAt (g0, gStep, n - i0);

            double modF = 1.0;
            float trem = 1.0f;
            if (mod.arc != nullptr)
            {
                const double mt = (mod.align == 1) ? t - arcStart + mod.arc->startTime() : t;
                double n01 = 1.0;
                modF = upic::modulationFactor (arcPitch (*mod.arc, mt, mod.map, mpc),
                                               mod.lo, mod.hi, mod.depth, &n01);
                if (mod.target == 1) trem = (float) (1.0 - mod.depth * (1.0 - n01));
            }

            const double freq = juce::jlimit(upic::kMinFreq, upic::kMaxFreq,
                                             arcPitch (arc, t, map, pc, modF));
            const double ratio = juce::jlimit(upic::kLiveMinRatio,
                                              upic::kLiveMaxRatio, freq / ref);

            float env = e != nullptr ? e->valueAt(arc.lifeAt(t), ec) : 1.0f;
            if (ampTable != nullptr) env = ampTable->valueAt (juce::jlimit (0.0f, 1.0f, env), atc);
            env *= trem;
            const float edge = edgeFade(t, arcStart, arcEnd);

            // v1.14: the live ring is filled per block, so the write head
            // only advances every block. A shifter that reads AT the write
            // head would see the same frame for the whole block (a
            // staircase) - the vocoder re-synthesises that as a buzz at the
            // block rate. The per-sample frame keeps the read continuous.
            const std::int64_t frameNow = input.writeEnd - (std::int64_t) (i1 - n) - 1;

            const float v = ls.next(input.left, input.right, input.size, frameNow, ratio);

            addToMix (n, v * env * edge * arc.intensity * arc.intensityAt(t) * g);
        }
    }

const upic::Waveform* UpicEngine::findWave(const std::vector<upic::Waveform>& v, int id)
{
        for (auto& w : v) if (w.id == id) return &w;
        return v.empty() ? nullptr : &v.front();
    }

const upic::Envelope* UpicEngine::findEnv(const std::vector<upic::Envelope>& v, int id)
{
        for (auto& e : v) if (e.id == id) return &e;
        return v.empty() ? nullptr : &v.front();
    }

const upic::SampleSlot* UpicEngine::findSlot(const std::vector<upic::SampleSlot>& v, int id)
{
        const upic::SampleSlot* first = nullptr;
        for (auto& s : v)
        {
            if (! s.loaded()) continue;
            if (s.id == id) return &s;
            if (first == nullptr) first = &s;
        }
        return first;
    }

bool writeWavFile(const juce::File& target, const juce::AudioBuffer<float>& buf, double sr)
{
    if (target == juce::File() || sr <= 0.0 || buf.getNumChannels() < 1) return false;

    juce::TemporaryFile temp (target);
    std::unique_ptr<juce::OutputStream> out = temp.getFile().createOutputStream();
    if (out == nullptr) return false;

    juce::WavAudioFormat fmt;
    auto w = fmt.createWriterFor (out, juce::AudioFormatWriterOptions{}
                                           .withSampleRate (sr)
                                           .withNumChannels (buf.getNumChannels())
                                           .withBitsPerSample (16));
    if (w == nullptr) return false;

    const bool wrote = w->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples());
    w.reset(); // flushes and closes the file
    if (! wrote) return false;

    return temp.overwriteTargetFileWithTemporary();
}

bool writePageToWavFile(const juce::File& target, const upic::Page& page, const std::vector<upic::Waveform>& waves, const std::vector<upic::Envelope>& envs, const std::vector<upic::SampleSlot>& slots, double sr, float masterGain, int samplePitchMode, int sampleGrainMs, int liveGrainMs, const std::vector<upic::Envelope>* ampTables, const std::vector<upic::Channel>* channels, int channelBucket, const std::function<bool (int percent)>& progress, bool mono)
{
    if (target == juce::File() || sr <= 0.0 || page.durationSec <= 0.0) return false;

    // The page's own time decides the length: a warped page needs more
    // audio than it has score. WP10: an hour at a high rate can pass a WAV
    // file's 4 GB, so the length is checked BEFORE anything is written - a
    // file that cannot be described by its own header is never started.
    const double framesD = std::ceil (page.audioDurationSec() * sr);
    if (! wavLengthFits (framesD, mono ? 1 : 2, 16)) return false;
    const int frames = (int) framesD;

    juce::TemporaryFile temp (target);
    std::unique_ptr<juce::OutputStream> out = temp.getFile().createOutputStream();
    if (out == nullptr) return false;

    juce::WavAudioFormat fmt;
    auto w = fmt.createWriterFor (out, juce::AudioFormatWriterOptions{}
                                           .withSampleRate (sr)
                                           .withNumChannels (mono ? 1 : 2)
                                           .withBitsPerSample (16));
    if (w == nullptr) return false;

    UpicEngine eng;
    if (samplePitchMode >= 0) eng.setSamplePitchMode (samplePitchMode);
    if (sampleGrainMs > 0) eng.setSampleGrainMs (sampleGrainMs);
    if (liveGrainMs > 0) eng.setLiveGrainMs (liveGrainMs);

    // the page's own time decides the length (checked above, before the
    // file was opened)
    int done = 0;
    eng.setChannelFilter (channelBucket);
    // WP6.4: a mono file (a mixer channel is a mono bus). The mix is mono,
    // so the left channel is the whole signal; the copy is made here, on the
    // worker thread, block by block.
    juce::AudioBuffer<float> monoBuf (mono ? 1 : 0,
                                       mono ? juce::jmax (1, juce::jmin (frames, 8192)) : 0);
    // WP6.4: the mix is resolved HERE, on the export's worker thread (not
    // on the audio thread): the gain curve becomes a 64-point LUT and the
    // engine samples it once per block.
    const std::vector<upic::Channel> emptyBank;
    const auto mix = upic::buildChannelMix (channels != nullptr ? *channels : emptyBank);
    const bool ok = eng.renderPageBlocks (page, waves, envs, slots, ampTables,
                                          mix.empty() ? nullptr : &mix, sr, masterGain, frames,
        [&] (const juce::AudioBuffer<float>& block, int n)
        {
            if (mono)
            {
                monoBuf.copyFrom (0, 0, block, 0, 0, n);
                if (! w->writeFromAudioSampleBuffer (monoBuf, 0, n)) return false;
            }
            else if (! w->writeFromAudioSampleBuffer (block, 0, n)) return false;
            done += n;
            if (progress)
            {
                const int pct = frames > 0 ? (int) (100.0 * (double) done / (double) frames) : 100;
                if (! progress (juce::jlimit (0, 100, pct))) return false;
            }
            return true;
        });

    w.reset(); // flushes and closes the file (the WAV header is patched here)
    if (! ok) return false;

    return temp.overwriteTargetFileWithTemporary();
}

StemExport renderStems(const upic::Page& page, const std::vector<upic::Waveform>& waves, const std::vector<upic::Envelope>& envs, const std::vector<upic::SampleSlot>& slots, const juce::File& outDir, const juce::String& prefix, double sr, float masterGain, int samplePitchMode, int sampleGrainMs, int liveGrainMs, const std::vector<upic::Envelope>* ampTables, const std::vector<upic::Channel>* channels, int onlyChannel, const std::function<bool (int percent)>& progress)
{
    StemExport result;
    if (page.arcs.empty() || sr <= 0.0 || prefix.isEmpty()) return result;

    // WP6.4 (audit M1): `onlyChannel` is honoured. It names ONE mixer
    // channel by its id (0 = Main, > 0 = the channel's id); -1 (the default)
    // exports everything: the per-voice stems AND one stem per mixer
    // channel. The parameter used to be ignored, so a caller could never ask
    // for a single channel.
    const bool oneChannel = onlyChannel >= 0;

    // mirror of engine slot lookup: is there any material for this slot id?
    auto slotUsable = [&](int sid) {
        bool any = false;
        for (auto& s : slots)
        {
            if (! s.loaded()) continue;
            if (s.id == sid) return true;
            any = true;
        }
        return any;
    };

    std::vector<int> wIds, sIds;
    // v1.33.4 (M23): the PM arcs are grouped by their PM voice (the
    // operators, the ratio, the index and the envelope), so a PM-only page
    // exports its stems too - the old grouping knew only the wavetable and
    // the sample modes, and a PM page produced no files at all.
    auto samePmVoice = [] (const upic::Arc& a, const upic::Arc& b)
    {
        return a.pmRouting == b.pmRouting && a.pmStageEnvelopes == b.pmStageEnvelopes
            && upic::exactlyEqual (a.pmR4, b.pmR4) && upic::exactlyEqual (a.pmI4, b.pmI4) && a.pmMatrix == b.pmMatrix
            && a.pmLocal == b.pmLocal && a.pmOps == b.pmOps && upic::exactlyEqual (a.pmRatio, b.pmRatio) && upic::exactlyEqual (a.pmIndex, b.pmIndex)
            && a.pmIndexEnv == b.pmIndexEnv && upic::exactlyEqual (a.pmFeedback, b.pmFeedback)
            && upic::exactlyEqual (a.pmR2, b.pmR2) && upic::exactlyEqual (a.pmR3, b.pmR3)
            && upic::exactlyEqual (a.pmI2, b.pmI2) && upic::exactlyEqual (a.pmI3, b.pmI3);
    };
    std::vector<upic::Arc> pmVoices;   // one representative per PM voice
    // U9: the additive arcs are grouped by the bank they carry, the same rule the
    // PM voices use - two arcs with one bank shape are one voice, not two stems.
    auto sameAddBank = [] (const upic::Arc& a, const upic::Arc& b)
    {
        return a.addCount == b.addCount && upic::exactlyEqual (a.addRatioBase, b.addRatioBase)
            && upic::exactlyEqual (a.addRolloff, b.addRolloff) && a.addOddOnly == b.addOddOnly
            && a.addNormalise == b.addNormalise;
    };
    std::vector<upic::Arc> addBanks;   // one representative per additive bank
    int liveArcs = 0;
    for (auto& a : page.arcs)
    {
        if (a.muted || a.points.size() < 2) continue;
        if (a.mode == 1)
        {
            if (! slotUsable(a.sampleId)) continue;
            if (std::find(sIds.begin(), sIds.end(), a.sampleId) == sIds.end())
                sIds.push_back(a.sampleId);
        }
        else if (a.mode == 0 && std::find(wIds.begin(), wIds.end(), a.waveformId) == wIds.end())
        {
            wIds.push_back(a.waveformId);
        }
        else if (a.mode == 3)
        {
            bool known = false;
            for (auto& v : pmVoices)
                if (samePmVoice (v, a)) { known = true; break; }
            if (! known) pmVoices.push_back (a);
        }
        else if (a.mode == 5)
        {
            bool known = false;
            for (auto& v : addBanks)
                if (sameAddBank (v, a)) { known = true; break; }
            if (! known) addBanks.push_back (a);
        }
        else if (a.mode == 2)
        {
            // the live input is realtime-only: the offline render has no
            // microphone, so these arcs are not exported
            ++liveArcs;
        }
    }
    if (wIds.empty() && sIds.empty() && pmVoices.empty() && addBanks.empty())
    {
        // v1.33.4 (M23): a page that holds only live material says so
        // instead of quietly producing nothing.
        if (liveArcs > 0)
            result.note = "the page holds only live material ("
                          + juce::String (liveArcs) + " live arc(s)) - there is nothing to export";
    return result;
    }
    if (liveArcs > 0)
        result.note = juce::String (liveArcs) + " live arc(s) were not exported (they need the microphone)";

    // WP6.4: the mixer channels that get a stem. A muted channel has no
    // stem (it is silent in the mix too), and a single-channel export only
    // takes the channel that was asked for.
    std::vector<int> stemChannels;
    if (channels != nullptr && ! channels->empty())
        for (int ci = 0; ci < (int) channels->size(); ++ci)
        {
            const auto& c = (*channels)[(size_t) ci];
            if (c.muted) continue;
            if (oneChannel && c.id != onlyChannel) continue;
            stemChannels.push_back (ci);
        }
    // Main's own stem: the arcs that are on no channel at all.
    const bool mainStem = oneChannel && onlyChannel == 0;
    if (oneChannel && stemChannels.empty() && ! mainStem)
    {
        result.note = "there is no mixer channel " + juce::String (onlyChannel) + " to export";
        return result;
    }

    // Check the widest requested file before creating any of the stems.
    const bool stereo = ! oneChannel && (! wIds.empty() || ! sIds.empty()
                                      || ! pmVoices.empty() || ! addBanks.empty());
    if (! wavLengthFits (std::ceil (page.audioDurationSec() * sr), stereo ? 2 : 1, 16))
    {
        result.note = "RIFF WAV size limit exceeded. Lower the sample rate or shorten the page. No files written.";
        return result;
    }
    outDir.createDirectory();

    // v1.33.4 (M28): the progress runs over the voices, and the cancel stops
    // the render (the files that were already written stay).
    int totalVoices = oneChannel ? 0 : (int) (wIds.size() + sIds.size() + pmVoices.size() + addBanks.size());
    totalVoices += (int) stemChannels.size() + (mainStem ? 1 : 0);
    int voicesDone = 0;
    bool cancelled = false;

    auto renderOne = [&] (const upic::Page& one, const juce::File& f,
                          int channelBucket, bool mono) {
        if (cancelled) return;
        ++result.attempted;
        // v1.33.4 (H8): the stem is rendered straight into the file, block
        // by block, and it is as long as the page's own time needs (a warped
        // page used to be cut off at the end)
        const bool ok = writePageToWavFile (f, one, waves, envs, slots, sr, masterGain,
                                samplePitchMode, sampleGrainMs, liveGrainMs, ampTables, channels,
                                channelBucket,
                                [&] (int percent)
                                {
                                    if (! progress) return true;
                                    const int overall = totalVoices > 0
                                        ? (int) (100.0 * ((double) voicesDone
                                                          + (double) percent / 100.0)
                                                 / (double) totalVoices)
                                        : 100;
                                    if (! progress (juce::jlimit (0, 100, overall)))
                                    {
                                        cancelled = true;
                                        return false;
                                    }
                                    return true;
                                },
                                mono);
        if (ok) result.written.push_back (f);
        else if (! cancelled) ++result.failed;
        ++voicesDone;
    };

    // WP6.4: the per-voice stems only belong to the whole export: a single
    // channel's export is that channel's stem.
    if (! oneChannel)
    {
        for (int id : wIds)
        {
            upic::Page one = page;
            one.arcs.clear();
            for (auto& a : page.arcs)
                if (! a.muted && a.mode == 0 && a.waveformId == id) one.arcs.push_back(a);
            renderOne(one, outDir.getChildFile(prefix + "_wave" + juce::String(id) + ".wav"), -1, false);
        }
        for (int id : sIds)
        {
            upic::Page one = page;
            one.arcs.clear();
            for (auto& a : page.arcs)
                if (! a.muted && a.mode == 1 && a.sampleId == id) one.arcs.push_back(a);
            renderOne(one, outDir.getChildFile(prefix + "_sample" + juce::String(id) + ".wav"), -1, false);
        }
        // v1.33.4 (M23): the PM voices get a stem each
        for (size_t vi = 0; vi < pmVoices.size(); ++vi)
        {
            upic::Page one = page;
            one.arcs.clear();
            for (auto& a : page.arcs)
                if (! a.muted && a.mode == 3 && samePmVoice (pmVoices[vi], a))
                    one.arcs.push_back(a);
            renderOne(one, outDir.getChildFile(prefix + "_pm" + juce::String ((int) vi + 1) + ".wav"), -1, false);
        }
        // U9: the additive banks get a stem each, beside the PM voices'
        for (size_t vi = 0; vi < addBanks.size(); ++vi)
        {
            upic::Page one = page;
            one.arcs.clear();
            for (auto& a : page.arcs)
                if (! a.muted && a.mode == 5 && sameAddBank (addBanks[vi], a))
                    one.arcs.push_back(a);
            renderOne(one, outDir.getChildFile(prefix + "_bank" + juce::String ((int) vi + 1) + ".wav"), -1, false);
        }
    }
    // WP6.4: one stem per mixer channel (Main is part of the mix, not a
    // channel stem). The channel gain, curve, mute and solo apply through
    // the same mixer the session uses. A channel stem is MONO: the channel
    // is a mono bus (the plan's "mono WAV per channel").
    for (int ci : stemChannels)
    {
        const auto& c = (*channels)[(size_t) ci];
        renderOne (page, outDir.getChildFile (prefix + "_ch" + juce::String (c.id) + ".wav"),
                  ci + 1, true);
    }
    // Main's own stem: the arcs that are on no channel at all.
    if (mainStem)
        renderOne (page, outDir.getChildFile (prefix + "_main.wav"), 0, true);
    return result;
}
