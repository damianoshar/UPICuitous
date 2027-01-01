#pragma once

//==============================================================================
// The engine's continuity checks (R8.3).
//
// The continuity of the output and the per-arc overrides.
//
// The checks are unchanged; the split only groups them by behaviour.
// The owning .cpp stays the one translation unit the Android source list
// names, so the split is header-only.

#include "SelfTestEngineShared.h"
#include <JuceHeader.h>
#include <algorithm>
#include "../MainComponent.h"
#include "SelfTest.h"
#include "SelfTestAccess.h"
#include <cstdint>
#include <cstring>
#include "../AllocCounter.h"
#include "../PageCodec.h"
#include "../ScoreCoordinateMapper.h"


void upic::runContinuityChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // 19. click hunt: a discontinuity is a step, so it spikes the second
    //     difference; and a glitch that only appears with small buffers
    //     shows up as a difference between two renders of the same page
    //     (the engine must not care how the host splits the stream)
    {
        const int sr = 48000;
        const int total = sr / 2;
        const int from = 4096; // skip the start-up (edges, priming)

        auto spike = [](const std::vector<float>& x, int f0) {
            double m = 0.0; int at = 0;
            for (int i = f0 + 2; i < (int) x.size(); ++i)
            {
                const double d2 = std::abs((double) x[(size_t) i]
                                        - 2.0 * (double) x[(size_t) (i - 1)]
                                        + (double) x[(size_t) (i - 2)]);
                if (d2 > m) { m = d2; at = i; }
            }
            return std::make_pair(m, at);
        };

        // 2 s of 100 Hz in the live ring (continuous in absolute frames)
        const int ringSize = sr * 2;
        std::vector<float> ring((size_t) ringSize, 0.0f);
        for (int i = 0; i < ringSize; ++i)
            ring[(size_t) i] = (float) std::sin(2.0 * juce::MathConstants<double>::pi * 100.0 * i / sr);
        const long long write0 = (long long) sr;

        // 1 s of 220 Hz material (integer cycles -> phase-continuous seam)
        upic::SampleSlot slot;
        slot.id = 1; slot.name = "sine220"; slot.sampleRate = (double) sr;
        {
            juce::AudioBuffer<float> buf(1, sr);
            for (int i = 0; i < sr; ++i)
                buf.setSample(0, i, 0.8f * (float) std::sin(
                    2.0 * juce::MathConstants<double>::pi * 220.0 * i / sr));
            slot.data = std::make_shared<const juce::AudioBuffer<float>>(std::move(buf));
        }
        std::vector<upic::SampleSlot> slots; slots.push_back(slot);
        // a second, non-periodic ramp slot makes the time-domain
        // difference between varispeed and the time-preserving modes
        // obvious (a pure sine can hide it behind phase)
        {
            upic::SampleSlot ramp;
            ramp.id = 2; ramp.name = "ramp"; ramp.sampleRate = (double) sr;
            juce::AudioBuffer<float> buf(1, sr);
            for (int i = 0; i < sr; ++i)
                buf.setSample(0, i, -1.0f + 2.0f * (float) i / (float) (sr - 1));
            ramp.data = std::make_shared<const juce::AudioBuffer<float>>(std::move(buf));
            slots.push_back(ramp);
        }

        auto renderBlocks = [&](const upic::Page& pg, int block, int sampleMode,
                                int liveMode, std::vector<float>& out)
        {
            out.assign((size_t) total, 0.0f);
            auto waves = upic::defaultWaveforms();
            auto envs = upic::defaultEnvelopes();
            UpicEngine e; e.prepare((double) sr, 8192);
            e.setSamplePitchMode(sampleMode);
            e.setLivePitchMode(liveMode);
            const bool live = ! pg.arcs.empty() && pg.arcs[0].mode == 2;
            // M5: the material's Ref is the slot's - the page's arc Ref is
            // the 1x pitch of the material, so it goes on the slot.
            const double ref = (! pg.arcs.empty() && pg.arcs[0].mode == 1)
                                 ? pg.arcs[0].refFreq : 0.0;
            const auto testSlots = withSlotRef (slots, ref);
            int pos = 0;
            while (pos < total)
            {
                // the first block is always the same size, so the live
                // voices anchor at the same spot in both runs
                const int n = (pos == 0) ? juce::jmin(1024, total - pos)
                                         : juce::jmin(block, total - pos);
                if (live) e.setLiveInput(ring.data(), nullptr, ringSize, write0 + pos, true);
                e.render(pg, (double) pos / sr, waves, envs, testSlots,
                         out.data() + pos, nullptr, n, 0.8f);
                pos += n;
            }
        };

        auto makePage = [&](int mode, double freq) {
            upic::Page pg; pg.durationSec = 2.0;
            upic::Arc a; a.id = 1; a.mode = mode; a.intensity = 1.0f; a.refFreq = freq;
            if (mode == 1) a.sampleId = 1;
            a.points = { { 0.0, freq }, { 1.9, freq } };
            pg.arcs.push_back(a);
            return pg;
        };

        struct Case { const char* name; int mode; int sampleMode; int liveMode; };
        const Case cases[] = {
            { "osc",              0, 0, 0 },
            { "sample varispeed", 1, 0, 0 },
            { "sample granular",  1, 1, 0 },
            { "sample vocoder",   1, 2, 0 },
            { "live granular",    2, 0, 0 },
            { "live tape",        2, 0, 1 },
            { "live vocoder",     2, 0, 2 },
        };

        for (const auto& c : cases)
        {
            const auto pg = makePage(c.mode, c.mode == 2 ? 100.0 : 220.0);
            std::vector<float> a, b;
            renderBlocks(pg, 64, c.sampleMode, c.liveMode, a);
            renderBlocks(pg, 1024, c.sampleMode, c.liveMode, b);
            double maxDiff = 0.0;
            for (int i = from; i < total; ++i)
                maxDiff = juce::jmax(maxDiff, (double) std::abs(a[(size_t) i] - b[(size_t) i]));
            const auto sp = spike(a, from);
            check(sp.first < 0.002 && maxDiff < 1e-6,
                  juce::String("click hunt: ") + c.name,
                  "spike " + juce::String(sp.first, 5) + " @" + juce::String(sp.second)
                  + "  blockdiff " + juce::String(maxDiff, 5));
        }

        // v1.26: the sample modes only differ when the arc is transposed.
        // The click-hunt pages above sit at 1x (ref == arc), where every
        // mode is a pass-through by design; this page is at ratio 2.
        {
            upic::Page pg; pg.durationSec = 2.0;
            upic::Arc a; a.id = 1; a.mode = 1; a.intensity = 1.0f;
            a.refFreq = 220.0; a.sampleId = 2;
            a.points = { { 0.0, 440.0 }, { 1.9, 440.0 } };
            pg.arcs.push_back(a);
            check(a.pitchMode == -1, "sample test arc inherits the tab mode",
                  "pitchMode " + juce::String(a.pitchMode));
            check(pg.arcs[0].mode == 1, "sample test arc is a sample arc",
                  "mode " + juce::String(pg.arcs[0].mode));
            check(std::abs(pg.arcs[0].refFreq - 220.0) < 1e-9
                  && std::abs(pg.arcs[0].freqAt(0.5) - 440.0) < 1e-6,
                  "sample test arc is transposed 2x",
                  "ref " + juce::String(pg.arcs[0].refFreq)
                      + " freq " + juce::String(pg.arcs[0].freqAt(0.5)));
            std::vector<float> varispeed, granular;
            renderBlocks(pg, 256, 0, 0, varispeed);
            renderBlocks(pg, 256, 1, 0, granular);
            double diff = 0.0, sigPeak = 0.0;
            for (int i = from; i < total; ++i)
            {
                diff = juce::jmax(diff, (double) std::abs(varispeed[(size_t) i] - granular[(size_t) i]));
                sigPeak = juce::jmax(sigPeak, (double) std::abs(varispeed[(size_t) i]));
            }
            check(sigPeak > 0.05 && diff > 0.01,
                  "sample varispeed and granular differ when transposed",
                  "peak " + juce::String(sigPeak, 4) + " diff " + juce::String(diff, 4));
        }

        // the same, but with a MOVING pitch curve: the ratio changes
        // every sample, so the shifters re-tune (and the granular hop
        // switches between the fixed grain and the shrinking one)
        for (const auto& c : cases)
        {
            upic::Page pg; pg.durationSec = 2.0;
            upic::Arc a; a.id = 1; a.mode = c.mode; a.intensity = 1.0f;
            a.refFreq = 100.0;
            if (c.mode == 1) a.sampleId = 1;
            // 100 Hz -> 800 Hz (ratio 1..8) in 1.8 s: crosses the
            // granular threshold (3.25x) and the tape re-anchor points
            a.points = { { 0.0, 100.0 }, { 1.8, 800.0 } };
            pg.arcs.push_back(a);

            std::vector<float> o;
            renderBlocks(pg, 256, c.sampleMode, c.liveMode, o);
            const auto sp = spike(o, from);
            double pk = 0.0;
            for (int i = from; i < total; ++i)
                pk = juce::jmax(pk, (double) std::abs(o[(size_t) i]));
            // The grain taps integrate the pitch ratio per sample, so a
            // moving pitch curve no longer ticks at the grain boundary -
            // the sweep must stay as clean as the fixed-ratio cases.
            check(sp.first < 0.005, juce::String("click hunt (sweep): ") + c.name,
                  "spike " + juce::String(sp.first, 5) + " @" + juce::String(sp.second)
                  + "  peak " + juce::String(pk, 4));
        }

        // v1.15: engine.reset() must not restart the oscillator phase -
        // that was a click whenever the engine was reset mid-flight
        // (page change, material load, host state load)
        {
            upic::Page pg; pg.durationSec = 1.0;
            upic::Arc a; a.id = 1; a.intensity = 1.0f;
            // 233 Hz is not an integer number of cycles in 0.5 s, so a
            // phase restart at the split is visible in the samples
            a.points = { { 0.0, 233.0 }, { 0.9, 233.0 } };
            pg.arcs.push_back(a);
            auto waves = upic::defaultWaveforms();
            auto envs = upic::defaultEnvelopes();
            std::vector<upic::SampleSlot> noSlots;
            const int n = 44100;
            std::vector<float> ref((size_t) n, 0.0f), split((size_t) n, 0.0f);
            {
                UpicEngine e; e.prepare(44100.0, 8192);
                e.render(pg, 0.0, waves, envs, noSlots, ref.data(), nullptr, n, 1.0f);
            }
            {
                UpicEngine e; e.prepare(44100.0, 8192);
                e.render(pg, 0.0, waves, envs, noSlots, split.data(), nullptr, n / 2, 1.0f);
                e.reset();
                e.render(pg, (double) (n / 2) / 44100.0, waves, envs, noSlots,
                         split.data() + n / 2, nullptr, n - n / 2, 1.0f);
            }
            double maxDiff = 0.0;
            for (int i = 0; i < n; ++i)
                maxDiff = juce::jmax(maxDiff, (double) std::abs(ref[(size_t) i] - split[(size_t) i]));
            check(maxDiff < 1e-4, "engine reset keeps the oscillator phase (no click)",
                  "max diff " + juce::String(maxDiff, 6));
        }

        // U13: a voice is stamped with an arc's id and given back only in bulk, so the next
        // page's arc can wear that id again. The reset a page join runs is what makes that
        // safe - not the piece format's arc cap - and noteOffArc reaching every sounding pool
        // is what would make it safe to release one arc at a time. Neither was tested.
        {
            auto waves = upic::defaultWaveforms();
            auto envs = upic::defaultEnvelopes();
            auto mkArc = [] (int id, int mode) {
                upic::Arc a; a.id = id; a.mode = mode; a.intensity = 1.0f; a.refFreq = 220.0;
                a.points = { { 0.0, 220.0 }, { 0.45, 220.0 } };
                if (mode == 3) a.pmIndex = 3.0;
                if (mode == 5) a.addCount = 8;
                return a;
            };
            // one arc in each sounding pool: sample, phase modulation, additive bank, live
            auto poolPage = [&mkArc] (int sampleId) {
                upic::Page pg; pg.durationSec = 0.5;
                pg.arcs.push_back (mkArc (31, 1)); pg.arcs.back().sampleId = sampleId;
                pg.arcs.push_back (mkArc (32, 3));
                pg.arcs.push_back (mkArc (33, 5));
                pg.arcs.push_back (mkArc (34, 2));
                return pg;
            };
            auto playPage = [&] (UpicEngine& e, const upic::Page& pg, std::vector<float>& out) {
                out.assign ((size_t) total, 0.0f);
                int pos = 0;
                while (pos < total)
                {
                    const int n = juce::jmin (256, total - pos);
                    e.setLiveInput (ring.data(), nullptr, ringSize, write0 + pos, true);
                    e.render (pg, (double) pos / sr, waves, envs, slots,
                              out.data() + pos, nullptr, n, 0.8f);
                    pos += n;
                }
            };

            // Page B asks the sample arc for the ramp material where page A had the sine, so
            // an arc that inherited page A's voice would come out sounding like the sine.
            std::vector<float> afterJoin, fresh;
            {
                UpicEngine e; e.prepare ((double) sr, 8192);
                std::vector<float> heard;
                playPage (e, poolPage (1), heard);
                e.reset();
                playPage (e, poolPage (2), afterJoin);
            }
            {
                UpicEngine e; e.prepare ((double) sr, 8192);
                playPage (e, poolPage (2), fresh);
            }
            double joinDiff = 0.0;
            for (int i = 0; i < total; ++i)
                joinDiff = juce::jmax (joinDiff, (double) std::abs (afterJoin[(size_t) i]
                                                                 - fresh[(size_t) i]));
            check (joinDiff < 1e-6, "U13 a page join leaves the next page no voice to inherit",
                   "max diff " + juce::String (joinDiff, 8));

            // Each id has to hand back its own slot and nothing else's. Before the PM pool
            // had a release by id this opened on the PM arc freeing nothing.
            {
                UpicEngine e; e.prepare ((double) sr, 8192);
                std::vector<float> heard;
                playPage (e, poolPage (1), heard);
                const int held = SelfTestAccess::activeVoiceCount (e);
                const int ids[4] = { 31, 32, 33, 34 };
                int stuck = 0;
                for (const int id : ids)
                {
                    const int before = SelfTestAccess::activeVoiceCount (e);
                    e.noteOffArc (id);
                    if (SelfTestAccess::activeVoiceCount (e) != before - 1) ++stuck;
                }
                check (held == 4 && stuck == 0 && SelfTestAccess::activeVoiceCount (e) == 0,
                       "U13 noteOffArc gives back the voice of every pool it names",
                       juce::String (held) + " held, " + juce::String (stuck)
                           + " pool(s) kept their voice");
            }
        }

        // U14: WP10 fills the pools to the piece format's page cap, which is 96 slots short of
        // the pool's own capacity, so no row had ever driven the engine past the guard. What
        // happens there is only documented ("an arc whose slot cannot be had renders as
        // nothing"), and the transport stays inside the pool by resetting at its boundaries
        // rather than by anything the engine enforces. One PM page, more distinct ids than the
        // pool holds, no reset between them: the pool takes the first free slot, so the ids that
        // lose are the last ones, and that order is what makes the comparison below exact.
        {
            auto waves = upic::defaultWaveforms();
            auto envs = upic::defaultEnvelopes();
            const std::vector<upic::SampleSlot> noSlots;
            const int cap = SelfTestAccess::poolCapacity();
            const int over = 104;                       // ids past what the pool can hold
            const int blk = 512;
            auto pmArc = [] (int id) {
                upic::Arc a;
                a.id = id; a.mode = 3; a.waveformId = 0; a.envelopeId = 0;
                a.pmRatio = 1.5; a.pmIndex = 0.4; a.pmFeedback = 0.1; a.intensity = 0.2f;
                a.points = { { 0.0, 220.0 }, { 10.0, 220.0 } };
                return a;
            };
            auto widePage = [&pmArc] (int count, int firstId) {
                upic::Page pg; pg.durationSec = 10.0;
                for (int i = 0; i < count; ++i) pg.arcs.push_back (pmArc (firstId + i));
                return pg;
            };
            // The guard is about loud pages, not full pools; leaving it on would drop arcs for a
            // reason that has nothing to do with what these rows measure.
            auto rawEngine = [] (UpicEngine& e) {
                e.prepare (48000.0, 8192);
                e.setOverloadGuardEnabled (false);
            };

            std::vector<float> past (blk, 0.0f), at (blk, 0.0f);
            int occupancy = 0, allocations = -1;
            {
                UpicEngine e; rawEngine (e);
                const upic::Page pg = widePage (cap + over, 1);
                upic::allocCount = 0;
                upic::allocCounting = true;
                e.render (pg, 0.0, waves, envs, noSlots, past.data(), nullptr, blk, 0.8f);
                upic::allocCounting = false;
                allocations = upic::allocCount;
                occupancy = SelfTestAccess::activeVoiceCount (e);
            }
            {
                UpicEngine e; rawEngine (e);
                const upic::Page pg = widePage (cap, 1);
                e.render (pg, 0.0, waves, envs, noSlots, at.data(), nullptr, blk, 0.8f);
            }
            double diff = 0.0, peak = 0.0;
            for (int i = 0; i < blk; ++i)
            {
                diff = juce::jmax (diff, (double) std::abs (past[(size_t) i] - at[(size_t) i]));
                peak = juce::jmax (peak, (double) std::abs (past[(size_t) i]));
            }

            check (occupancy == cap,
                   "U14 the pool stops at its capacity and the overflow arcs go unvoiced",
                   juce::String (occupancy) + " voices for " + juce::String (cap + over)
                       + " ids, capacity " + juce::String (cap));
            // Equal to the page that only held the arcs the pool could voice - and audible, or
            // the equality would be two silences agreeing with each other.
            check (diff == 0.0 && peak > 0.001,
                   "U14 an arc that cannot get a voice adds nothing to the page",
                   "max diff " + juce::String (diff, 8) + ", peak " + juce::String (peak, 4));
            check (allocations == 0,
                   "U14 filling the pool past its prebuilt slots costs the thread no allocation",
                   juce::String (allocations) + " allocation(s)");

            // The boundary that protects the transport has to actually give the pool back: the
            // ids that lost the first time must be able to sound after a reset, or capacity is a
            // permanent verdict on the tail of every page rather than a per-run limit.
            {
                UpicEngine e; rawEngine (e);
                std::vector<float> heard (blk, 0.0f);
                const upic::Page wide = widePage (cap + over, 1);
                e.render (wide, 0.0, waves, envs, noSlots, heard.data(), nullptr, blk, 0.8f);
                e.reset();
                const upic::Page starved = widePage (over, cap + 1);
                std::fill (heard.begin(), heard.end(), 0.0f);
                e.render (starved, 0.0, waves, envs, noSlots, heard.data(), nullptr, blk, 0.8f);
                double p = 0.0;
                for (int i = 0; i < blk; ++i)
                    p = juce::jmax (p, (double) std::abs (heard[(size_t) i]));
                check (p > 0.001 && SelfTestAccess::activeVoiceCount (e) == over,
                       "U14 a page join hands the starved arcs their turn",
                       "peak " + juce::String (p, 4) + ", "
                           + juce::String (SelfTestAccess::activeVoiceCount (e)) + " voiced");
            }
        }

        // U15: reset() frees the four sounding pools by id and deliberately leaves the phase pool
        // alone - that is what v1.15 is for - so the two questions nobody had asked are what the
        // survivor costs, and whether the pools it does free really do restart. A bulk release marks
        // a slot free and keeps the voice behind it (UpicEngine.cpp:971-1004), so the answer comes
        // from what the next acquire does with a stamped-but-free slot.
        {
            auto waves = upic::defaultWaveforms();
            auto envs = upic::defaultEnvelopes();
            const std::vector<upic::SampleSlot> noSlots;
            // sr44, not the enclosing scope's sr (48000): these rows prepare the engine at 44.1k,
            // so the playhead arithmetic and the prepared block have to agree on one number.
            const int sr44 = 44100;
            const int half = sr44 / 2;
            const int cap = SelfTestAccess::poolCapacity();

            // 233 Hz is not a whole number of cycles in a half second, so a re-seeded phase is
            // visible in the samples rather than landing back on the same point of the cycle.
            auto bankArc = [] (int id) {
                upic::Arc a;
                a.id = id; a.mode = 5; a.intensity = 1.0f; a.addCount = 8;
                a.points = { { 0.0, 233.0 }, { 1.0, 233.0 } };
                return a;
            };
            auto bankPage = [&bankArc] { upic::Page pg; pg.durationSec = 1.0;
                                         pg.arcs.push_back (bankArc (1)); return pg; };
            // An oscillator arc with its intensity at zero still reaches phaseFor, so it stamps a
            // phase slot without contributing to the output - which is how the last two rows put
            // thousands of ids through the pool while measuring one audible arc.
            auto oscArc = [] (int id, float inten) {
                upic::Arc a;
                a.id = id; a.mode = 0; a.intensity = inten;
                a.points = { { 0.0, 233.0 }, { 2.0, 233.0 } };
                return a;
            };
            // The guard drops arcs from loud pages, which is a different reason than a pool or a
            // phase slot being unavailable, so all four rows take it off.
            auto rawEngine = [] (UpicEngine& e) {
                e.prepare (44100.0, 8192);
                e.setOverloadGuardEnabled (false);
            };
            auto peak = [] (const std::vector<float>& b, int from, int n) {
                double m = 0.0;
                for (int i = from; i < from + n; ++i)
                    m = juce::jmax (m, (double) std::abs (b[(size_t) i]));
                return m;
            };
            // render() returns without writing when the call is wider than the block it was
            // prepared for (UpicEngine.cpp:253), so a half second arrives as blocks the way the
            // audio thread sends them. This is also the shape the held-slot row needs: the
            // question is what survives between calls, and one call answers nothing.
            auto renderHalf = [&] (UpicEngine& e, double from, float* dest) {
                const int blk = 512;
                for (int done = 0; done < half; done += blk)
                {
                    const int n = std::min (blk, half - done);
                    e.render (bankPage(), from + (double) done / sr44, waves, envs, noSlots,
                              dest + done, nullptr, n, 1.0f);
                }
            };

            // One bank, two halves of the same arc, three ways to get to the second half.
            std::vector<float> fresh (half, 0.0f), joined (half, 0.0f), held (half, 0.0f);
            {
                UpicEngine e; rawEngine (e);
                renderHalf (e, (double) half / sr44, fresh.data());
            }
            {
                UpicEngine e; rawEngine (e);
                std::vector<float> first (half, 0.0f);
                renderHalf (e, 0.0, first.data());
                e.reset();
                renderHalf (e, (double) half / sr44, joined.data());
            }
            {
                UpicEngine e; rawEngine (e);
                std::vector<float> first (half, 0.0f);
                renderHalf (e, 0.0, first.data());
                renderHalf (e, (double) half / sr44, held.data());
            }
            double diffJoined = 0.0, diffHeld = 0.0;
            for (int i = 0; i < half; ++i)
            {
                diffJoined = juce::jmax (diffJoined, (double) std::abs (joined[(size_t) i] - fresh[(size_t) i]));
                diffHeld   = juce::jmax (diffHeld,   (double) std::abs (held[(size_t) i]   - fresh[(size_t) i]));
            }
            // Equal to an engine that never heard the first half, because acquiring a released slot
            // invalidates the shape stamp (UpicEngine.cpp:1049) and the bank re-seeds. The comment
            // this unit corrects claimed the opposite.
            check (diffJoined == 0.0 && peak (fresh, 0, half) > 0.001,
                   "U15 a reset re-anchors the bank even when its shape has not changed",
                   "max diff " + juce::String (diffJoined, 8) + ", peak "
                       + juce::String (peak (fresh, 0, half), 4));
            // The control, or the row above would also pass on a bank that never keeps phase at
            // all: with its slot held the same bank does continue, which is the glissando v1.15
            // protects for the oscillator and the shape stamp protects for the bank.
            check (diffHeld > 0.001 && peak (held, 0, half) > 0.001,
                   "U15 the same bank keeps its partial phases while its slot is held",
                   "max diff " + juce::String (diffHeld, 4) + ", peak "
                       + juce::String (peak (held, 0, half), 4));

            // The pool a reset skips: ids are page-local and start again at 1 on every page, so a
            // piece whose pages use disjoint ranges drives their union through it and a join gives
            // none of it back.
            {
                UpicEngine e; rawEngine (e);
                std::vector<float> out (256, 0.0f);
                upic::Page a; a.durationSec = 2.0;
                for (int i = 1; i <= 2200; ++i) a.arcs.push_back (oscArc (i, 0.0f));
                upic::Page b; b.durationSec = 2.0;
                for (int i = 2201; i <= cap + 204; ++i) b.arcs.push_back (oscArc (i, 0.0f));
                e.render (a, 0.0, waves, envs, noSlots, out.data(), nullptr, 256, 1.0f);
                e.reset();
                e.render (b, 0.0, waves, envs, noSlots, out.data(), nullptr, 256, 1.0f);
                const int held2 = SelfTestAccess::phaseOccupancy (e);
                check (held2 == cap && SelfTestAccess::activeVoiceCount (e) == 0,
                       "U15 a page join leaves every id the piece has used in the phase pool",
                       juce::String (held2) + " phase slots for "
                           + juce::String (cap + 204) + " ids across two pages, "
                           + juce::String (SelfTestAccess::activeVoiceCount (e)) + " voices held");
            }

            // And what the overflow costs: phaseFor hands out one shared scratch zeroed on every
            // call, so the arc still sounds but its phase starts again at every block, which is the
            // exact click v1.15 exists to prevent.
            {
                const int n = 1024;
                upic::Page pg; pg.durationSec = 2.0;
                for (int i = 1; i <= cap; ++i) pg.arcs.push_back (oscArc (i, 0.0f));
                pg.arcs.push_back (oscArc (cap + 1, 1.0f));   // the id that cannot get a slot
                std::vector<float> once (n, 0.0f), twice (n, 0.0f);
                {
                    UpicEngine e; rawEngine (e);
                    e.render (pg, 0.0, waves, envs, noSlots, once.data(), nullptr, n, 1.0f);
                }
                {
                    UpicEngine e; rawEngine (e);
                    e.render (pg, 0.0, waves, envs, noSlots, twice.data(), nullptr, n / 2, 1.0f);
                    e.render (pg, (double) (n / 2) / sr44, waves, envs, noSlots,
                              twice.data() + n / 2, nullptr, n - n / 2, 1.0f);
                }
                double d = 0.0;
                for (int i = n / 2; i < n; ++i)
                    d = juce::jmax (d, (double) std::abs (once[(size_t) i] - twice[(size_t) i]));
                check (peak (once, n / 2, n / 2) > 0.001 && d > 0.001,
                       "U15 an arc past the phase pool's reach sounds and restarts every block",
                       "peak " + juce::String (peak (once, n / 2, n / 2), 4) + ", max diff "
                           + juce::String (d, 4));
            }
        }
    }

    // U16: what the phase pool's survivor costs in sound. U15 pinned that reset() leaves the pool's
    // occupancy alone; nobody had pinned that an arc therefore resumes mid-cycle instead of re-seeding,
    // what happens when a *different* arc takes over an id the pool still holds, that the pool is keyed
    // on the id alone, and what the one path that does give a slot back does. All four answers come
    // from phaseFor (UpicEngine.cpp:952): an id hit returns the stored phase, and only a slot that has
    // to be re-taken is zeroed.
    {
        auto waves = upic::defaultWaveforms();
        auto envs = upic::defaultEnvelopes();
        const std::vector<upic::SampleSlot> noSlots;
        const int sr = 44100;
        const int blk = 512;
        const int half = sr / 2;

        // 233 Hz is 116.5 cycles in the half second these rows render before they measure, so an
        // inherited phase sits half a cycle from a re-seeded one rather than landing back on it.
        auto oscArc = [] (int id, double hz, float inten) {
            upic::Arc a;
            a.id = id; a.mode = 0; a.intensity = inten;
            a.points = { { 0.0, hz }, { 1.0, hz } };
            return a;
        };
        // One page per call, built on the message thread, and rendered in blocks: a call wider than
        // the prepared block is refused in silence (UpicEngine.cpp:253, the lesson gate78 learned).
        auto renderArc = [&] (UpicEngine& e, const upic::Arc& a, double from, float* dest, int total) {
            upic::Page pg; pg.durationSec = 1.0; pg.arcs.push_back (a);
            for (int done = 0; done < total; done += blk)
            {
                const int n = std::min (blk, total - done);
                e.render (pg, from + (double) done / sr, waves, envs, noSlots,
                          dest + done, nullptr, n, 1.0f);
            }
        };
        auto raw = [&] (UpicEngine& e) {
            e.prepare ((double) sr, 8192);
            e.setOverloadGuardEnabled (false);
        };
        auto peak = [] (const std::vector<float>& b, int n) {
            double m = 0.0;
            for (int i = 0; i < n; ++i) m = juce::jmax (m, (double) std::abs (b[(size_t) i]));
            return m;
        };
        auto diffOf = [] (const std::vector<float>& x, const std::vector<float>& y, int n) {
            double m = 0.0;
            for (int i = 0; i < n; ++i)
                m = juce::jmax (m, (double) std::abs (x[(size_t) i] - y[(size_t) i]));
            return m;
        };

        // The survivor's sound. v1.15's whole purpose, asserted on samples rather than on a count.
        {
            const upic::Arc a = oscArc (7, 233.0, 1.0f);
            std::vector<float> resumed (half, 0.0f), cold (half, 0.0f);
            {
                UpicEngine e; raw (e);
                std::vector<float> first (half, 0.0f);
                renderArc (e, a, 0.0, first.data(), half);
                e.reset();
                renderArc (e, a, (double) half / sr, resumed.data(), half);
            }
            {
                UpicEngine e; raw (e);
                renderArc (e, a, (double) half / sr, cold.data(), half);
            }
            const double d = diffOf (resumed, cold, half);
            // The opposite of U15's bank row, and that is the point: reset() re-anchors the additive
            // pool and deliberately does not anchor this one. Both sides must be audible or the diff
            // is two silences agreeing.
            check (d > 0.001 && peak (resumed, half) > 0.001 && peak (cold, half) > 0.001,
                   "U16 an arc resumes mid-cycle after a reset rather than re-seeding",
                   "max diff " + juce::String (d, 4) + ", peaks "
                       + juce::String (peak (resumed, half), 4) + " / "
                       + juce::String (peak (cold, half), 4));
        }

        // What the survivor costs an edit: ids are page-local and the pool is not told the arc changed,
        // so an arc drawn over a dead one's id inherits its place in the cycle.
        {
            const upic::Arc gone = oscArc (7, 233.0, 1.0f);
            const upic::Arc born = oscArc (7, 587.0, 1.0f);
            std::vector<float> handed (half, 0.0f), alone (half, 0.0f);
            {
                UpicEngine e; raw (e);
                std::vector<float> first (half, 0.0f);
                renderArc (e, gone, 0.0, first.data(), half);
                renderArc (e, born, (double) half / sr, handed.data(), half);
            }
            {
                UpicEngine e; raw (e);
                renderArc (e, born, (double) half / sr, alone.data(), half);
            }
            const double d = diffOf (handed, alone, half);
            check (d > 0.001 && peak (handed, half) > 0.001 && peak (alone, half) > 0.001,
                   "U16 a new arc in a recycled id inherits the phase the old arc left",
                   "max diff " + juce::String (d, 4) + ", peaks "
                       + juce::String (peak (handed, half), 4) + " / "
                       + juce::String (peak (alone, half), 4));
        }

        // The bound on the accumulation U15 showed: the pool is keyed on the id alone, so a piece whose
        // pages re-use their ids holds one slot per id across the whole performance, not one per
        // page. Rendered without a reset, which is what a page turn is; with a reset both cases read
        // the same number and the row would prove nothing.
        {
            std::vector<float> out (256, 0.0f);
            upic::Page p1; p1.durationSec = 1.0;
            upic::Page p2; p2.durationSec = 1.0;
            for (int i = 1; i <= 1500; ++i)
            {
                p1.arcs.push_back (oscArc (i, 233.0, 0.0f));
                p2.arcs.push_back (oscArc (i, 233.0, 0.0f));
            }
            UpicEngine e; raw (e);
            e.render (p1, 0.0, waves, envs, noSlots, out.data(), nullptr, 256, 1.0f);
            const int afterFirst = SelfTestAccess::phaseOccupancy (e);
            e.render (p2, 0.0, waves, envs, noSlots, out.data(), nullptr, 256, 1.0f);
            const int afterJoin = SelfTestAccess::phaseOccupancy (e);
            check (afterFirst == 1500 && afterJoin == 1500,
                   "U16 a page that re-uses its ids adds nothing to the phase pool",
                   juce::String (afterJoin) + " slots after two pages of " + juce::String (1500)
                       + " ids (" + juce::String (afterFirst) + " after the first)");
        }

        // And the one path that does give a phase slot back, which nothing calls yet: it frees the
        // slot, and because a re-taken slot is zeroed the arc starts again at the origin of its cycle.
        // The pair of clauses is what makes the row mean something - a release that did nothing fails
        // the count, and a release that merely left the id stamped would fail the count too.
        {
            const upic::Arc a = oscArc (11, 196.0, 1.0f);
            const int n = 2048;
            std::vector<float> after (n, 0.0f), fresh (n, 0.0f);
            {
                UpicEngine e; raw (e);
                std::vector<float> heard (n, 0.0f);
                renderArc (e, a, 0.0, heard.data(), n);
                const int held = SelfTestAccess::phaseOccupancy (e);
                e.noteOffArc (11);
                const int freed = SelfTestAccess::phaseOccupancy (e);
                renderArc (e, a, 0.0, after.data(), n);
                check (held == 1 && freed == 0,
                       "U16 noteOffArc is the path that hands a phase slot back",
                       juce::String (held) + " held before the release, "
                           + juce::String (freed) + " after");
            }
            {
                UpicEngine e; raw (e);
                renderArc (e, a, 0.0, fresh.data(), n);
            }
            const double d = diffOf (after, fresh, n);
            check (d == 0.0 && peak (after, n) > 0.001,
                   "U16 an arc released by noteOffArc starts again at the origin of its cycle",
                   "max diff " + juce::String (d, 8) + ", peak " + juce::String (peak (after, n), 4));
        }
    }

    // U17: what a seek does to the sample pool. reset() and noteOffArc are the two transitions U15 and
    // U16 measured; a seek is the third, and the only one the transport performs constantly - render() is
    // simply called with a different time argument and nothing is released. A FRESH voice anchors at the
    // playhead (UpicEngine.cpp:1214, whose comment says "fresh after seek/reset"), but a held one advances
    // its read position one sample at a time with no reference to t (:1350). So the question is where the
    // material is actually being read the second time through the same bars.
    //
    // A one-second ramp answers that with a number rather than a difference: readMaterial is a linear
    // interpolation (:1094) of a material whose frame i is i/(sr-1), and level and gain default to 1
    // (Sample.h:51), so the SUM the arcs leave behind IS the position inside the material, in seconds.
    // What comes out of render() is not that sum: the output stage is a fixed soft clip,
    //   out = tanh (sum * 0.6) * masterGain * 0.9   (:670; :728 with channel routing)
    // so a raw read sits UNDER the position it stands for - 0.6 s reads 0.311, 0.9 s reads 0.443.
    // gate80p booked the positions and got the clipped ones back, which is the difference between a
    // red row and a red fixture: the four readings were the booked three, warped. `at` unwarpes them.
    // For one arc in an otherwise empty page the inverse is exact, and it is the only honest way to
    // read a position out of a waveform that is itself a number.
    {
        auto waves = upic::defaultWaveforms();
        auto envs = upic::defaultEnvelopes();
        const int sr = 44100;
        const int blk = 512;
        const int span = sr / 4;     // a quarter second per pass
        const int probe = sr / 10;   // read 0.1 s into a pass, clear of the 5 ms edge fades

        auto rampSlot = [sr] {
            upic::SampleSlot s;
            s.id = 1; s.name = "ramp1s"; s.sampleRate = (double) sr; s.refFreq = 220.0;
            juce::AudioBuffer<float> buf (1, sr);
            for (int i = 0; i < sr; ++i) buf.setSample (0, i, (float) i / (float) (sr - 1));
            s.data = std::make_shared<const juce::AudioBuffer<float>> (std::move (buf));
            return s;
        };
        // mode 1 is what routes an arc to the sample pool at all (UpicEngine.cpp:460); pitchMode is a
        // SEPARATE field selecting the algorithm inside it (:233), so a row that means varispeed has to
        // say so rather than rely on the tab's setting. 220 Hz on a slot whose REF is 220 makes the ratio
        // exactly 1, so one second of time moves the read exactly one second of material.
        auto sampleArc = [] (int id, int pm) {
            upic::Arc a;
            a.id = id; a.mode = 1; a.sampleId = 1; a.intensity = 1.0f; a.pitchMode = pm;
            a.points = { { 0.0, 220.0 }, { 2.0, 220.0 } };
            return a;
        };
        auto renderAt = [&] (UpicEngine& e, const upic::Arc& a,
                             const std::vector<upic::SampleSlot>& slots,
                             double from, float* dest, int total) {
            upic::Page pg; pg.durationSec = 2.0; pg.arcs.push_back (a);
            for (int done = 0; done < total; done += blk)
            {
                const int n = std::min (blk, total - done);
                e.render (pg, from + (double) done / sr, waves, envs, slots,
                          dest + done, nullptr, n, 1.0f);
            }
        };
        auto raw = [&] (UpicEngine& e) {
            e.prepare ((double) sr, 8192);
            e.setOverloadGuardEnabled (false);
        };
        // The probe sample, read back as the MATERIAL POSITION it stands for - which means undoing the
        // output stage's soft clip. Clamped short of the asymptote rather than trusted: a read at or past
        // 0.9 has no inverse, and a row that lost its sign would report an infinite position instead of
        // failing.
        auto at = [probe] (const std::vector<float>& b) {
            const double clipped = juce::jlimit (-0.899, 0.899, (double) b[(size_t) probe]);
            return std::atanh (clipped / 0.9) / 0.6;
        };
        // Named apart from the U16 block's helpers: the granular row below compares two renders rather
        // than reading a position out of one, so it needs the pair the U16 rows used.
        auto samplePeak = [] (const std::vector<float>& b, int n) {
            double m = 0.0;
            for (int i = 0; i < n; ++i) m = juce::jmax (m, (double) std::abs (b[(size_t) i]));
            return m;
        };
        auto sampleDiff = [] (const std::vector<float>& x, const std::vector<float>& y, int n) {
            double m = 0.0;
            for (int i = 0; i < n; ++i)
                m = juce::jmax (m, (double) std::abs (x[(size_t) i] - y[(size_t) i]));
            return m;
        };

        // The seek's real cost. Render 0.5..0.75, then render 0.5..0.75 AGAIN on the same engine: the
        // arc has not changed, nothing was released, so the score asks for the same quarter second and
        // gets the next one out of the material.
        {
            const std::vector<upic::SampleSlot> slots { rampSlot() };
            const upic::Arc a = sampleArc (7, 0);
            std::vector<float> first (span, 0.0f), again (span, 0.0f);
            UpicEngine e; raw (e);
            renderAt (e, a, slots, 0.5, first.data(), span);
            renderAt (e, a, slots, 0.5, again.data(), span);
            check (std::abs (at (first) - 0.6) < 0.05 && std::abs (at (again) - 0.85) < 0.05,
                   "U17 a sample voice that outlives the seek keeps marching instead of rewinding",
                   "reads " + juce::String (at (first), 3) + " s into the material, then "
                       + juce::String (at (again), 3) + " s for the same span ("
                       + juce::String (at (again) - at (first), 3) + " s of march)");
        }

        // The control that stops the row above being read as "render ignores t": on an engine that has
        // never heard the arc, the anchor follows wherever the playhead landed.
        {
            const std::vector<upic::SampleSlot> slots { rampSlot() };
            const upic::Arc a = sampleArc (7, 0);
            std::vector<float> p1 (span, 0.0f), p2 (span, 0.0f);
            { UpicEngine e; raw (e); renderAt (e, a, slots, 0.5, p1.data(), span); }
            { UpicEngine e; raw (e); renderAt (e, a, slots, 0.8, p2.data(), span); }
            check (std::abs (at (p1) - 0.6) < 0.05 && std::abs (at (p2) - 0.9) < 0.05,
                   "U17 a fresh sample voice anchors where the playhead landed, not at zero",
                   "0.5 s in reads " + juce::String (at (p1), 3) + " s, 0.8 s in reads "
                       + juce::String (at (p2), 3) + " s");
        }

        // The release is what rewinds - U16's last row restated for the sample pool, and the reason the
        // march above is a state question rather than a maths question.
        {
            const std::vector<upic::SampleSlot> slots { rampSlot() };
            const upic::Arc a = sampleArc (7, 0);
            std::vector<float> first (span, 0.0f), again (span, 0.0f);
            UpicEngine e; raw (e);
            renderAt (e, a, slots, 0.5, first.data(), span);
            e.reset();
            renderAt (e, a, slots, 0.5, again.data(), span);
            check (std::abs (at (again) - at (first)) < 0.02 && std::abs (at (again) - 0.6) < 0.05,
                   "U17 a rewind that goes through reset re-anchors the read at the seek target",
                   "reads " + juce::String (at (first), 3) + " s, reset, then "
                       + juce::String (at (again), 3) + " s for the same span");
        }

        // The granular timeline behaves the same way, and that is the mode whose anchor IS the arc's
        // progress, so a seek ought to follow it if any mode should.
        {
            const std::vector<upic::SampleSlot> slots { rampSlot() };
            const upic::Arc a = sampleArc (7, 1);
            std::vector<float> held (span, 0.0f), cold (span, 0.0f);
            {
                UpicEngine e; raw (e);
                std::vector<float> warm (span, 0.0f);
                renderAt (e, a, slots, 0.25, warm.data(), span);
                renderAt (e, a, slots, 0.5, held.data(), span);
            }
            {
                UpicEngine e; raw (e);
                renderAt (e, a, slots, 0.5, cold.data(), span);
            }
            const double d = sampleDiff (held, cold, span);
            check (d > 0.001 && samplePeak (held, span) > 0.001 && samplePeak (cold, span) > 0.001,
                   "U17 the granular read marches across a seek the same way",
                   "max diff " + juce::String (d, 4) + ", peaks "
                       + juce::String (samplePeak (held, span), 4) + " / "
                       + juce::String (samplePeak (cold, span), 4));
        }

        // Where U17 and U16 disagree: the phase pool hands a stored value to whatever arc takes the id,
        // and the sample pool does not - it is keyed on the arc id, so a new arc gets its own anchor.
        {
            const std::vector<upic::SampleSlot> slots { rampSlot() };
            std::vector<float> anchor (span, 0.0f), warm (span, 0.0f), stranger (span, 0.0f);
            UpicEngine e; raw (e);
            // One buffer per pass. render() ADDS into the caller's buffer (:664, "buffer was zeroed by
            // caller"), so two passes written into the same vector come back as the SUM of their two
            // clips, and the inverse then reports a position outside the material - gate80q read 1.904 s
            // on a one-second sample, and the row passed its > 0.7 test on a number that cannot exist.
            renderAt (e, sampleArc (7, 0), slots, 0.5, anchor.data(), span);    // anchors at 0.5
            renderAt (e, sampleArc (7, 0), slots, 0.5, warm.data(), span);      // marched a whole span on
            const double marched = at (warm);
            renderAt (e, sampleArc (8, 0), slots, 0.5, stranger.data(), span);
            check (marched > 0.7 && std::abs (at (stranger) - 0.6) < 0.05,
                   "U17 the sample pool does not hand a read position to a different arc id",
                   "id 7 has marched to " + juce::String (marched, 3) + " s, id 8 reads "
                       + juce::String (at (stranger), 3) + " s");
        }
    }

    // U18: the output stage itself. U17 found it by being fooled by it, and the survey that followed found
    // two rows elsewhere in the suite whose ceilings sit above anything it can produce -
    // SelfTestWP7Realtime.h:87 asks peak <= 1.5, SelfTestEngineDsp.h:136 asks peak <= 1.0 at a master gain
    // of 0.8, where the most the stage can emit is 0.9 * 0.8. Neither row is edited here: a passing row is
    // not a wrong row, it is an untested claim. What these five rows do is measure the claim.
    //   out = tanh (sum * 0.6) * masterGain * 0.9   UpicEngine.cpp:670 (no routing), :747 (routed),
    //   :728 (a host's Main), :738 (once PER host stem), and it ADDS into the caller's buffer (:664, :671).
    // The sum stays knowable without the curve: N copies of one U17 geometry on distinct ids all leave the
    // same position at the probe, so the sum IS N * p. With p = 0.6 that predicts 0.804 out of the file at
    // N = 4 - a number that describes a material position of 2.4 s, which the output alone never says.
    {
        auto waves = upic::defaultWaveforms();
        auto envs = upic::defaultEnvelopes();
        const int sr = 44100;
        const int blk = 512;
        const int span = sr / 4;
        const int probe = sr / 10;

        auto rampSlot = [sr] {
            upic::SampleSlot s;
            s.id = 1; s.name = "ramp1s"; s.sampleRate = (double) sr; s.refFreq = 220.0;
            juce::AudioBuffer<float> buf (1, sr);
            for (int i = 0; i < sr; ++i) buf.setSample (0, i, (float) i / (float) (sr - 1));
            s.data = std::make_shared<const juce::AudioBuffer<float>> (std::move (buf));
            return s;
        };
        // Distinct ids on purpose: the sample pool is keyed on the id (U17's last row), so repeated ids
        // would be one voice reading the material twice rather than N contributions to one sum.
        auto copies = [] (int n, int channelId, float amp, int idBase) {
            std::vector<upic::Arc> out;
            for (int i = 0; i < n; ++i)
            {
                upic::Arc a;
                a.id = idBase + i; a.mode = 1; a.sampleId = 1; a.intensity = amp; a.pitchMode = 0;
                a.channelId = channelId;
                a.points = { { 0.0, 220.0 }, { 2.0, 220.0 } };
                out.push_back (a);
            }
            return out;
        };
        auto prep = [sr] (UpicEngine& e) {
            e.prepare ((double) sr, 8192);
            e.setOverloadGuardEnabled (false);
        };
        // bucket -1 renders the whole mix; a bucket from the mix renders that channel alone (:422). With
        // mix == nullptr routing never switches on (:260), so rows 1-4 go down the :670 path.
        auto renderInto = [&] (UpicEngine& e, const std::vector<upic::Arc>& arcs,
                               const std::vector<upic::SampleSlot>& slots,
                               const std::vector<upic::ChannelMix>* mix, int bucket,
                               float masterGain, float* dest, int total) {
            upic::Page pg; pg.durationSec = 2.0; pg.arcs = arcs;
            e.setChannelFilter (bucket);
            for (int done = 0; done < total; done += blk)
            {
                const int n = std::min (blk, total - done);
                e.render (pg, 0.5 + (double) done / sr, waves, envs, slots, dest + done, nullptr, n,
                          masterGain, 1.0, false, nullptr, nullptr, nullptr, mix);
            }
        };
        auto at = [probe] (const std::vector<float>& b) {
            const double clipped = juce::jlimit (-0.899, 0.899, (double) b[(size_t) probe]);
            return std::atanh (clipped / 0.9) / 0.6;
        };
        auto probeVal = [probe] (const std::vector<float>& b) { return (double) b[(size_t) probe]; };

        // 1. Copies add in the material and the inverse recovers it, at sums the file cannot show. A row
        // that read the raw value would report 0.804 and call the page quiet at four times the level.
        {
            const std::vector<upic::SampleSlot> slots { rampSlot() };
            std::vector<float> n1 (span, 0.0f), n2 (span, 0.0f), n4 (span, 0.0f);
            { UpicEngine e; prep (e); renderInto (e, copies (1, 0, 1.0f, 100), slots, nullptr, -1, 1.0f, n1.data(), span); }
            { UpicEngine e; prep (e); renderInto (e, copies (2, 0, 1.0f, 100), slots, nullptr, -1, 1.0f, n2.data(), span); }
            { UpicEngine e; prep (e); renderInto (e, copies (4, 0, 1.0f, 100), slots, nullptr, -1, 1.0f, n4.data(), span); }
            check (std::abs (at (n1) - 0.6) < 0.05 && std::abs (at (n2) - 1.2) < 0.05
                       && std::abs (at (n4) - 2.4) < 0.10 && probeVal (n4) < 0.9,
                   "U18 copies of an arc add in the material and the inverse reads a sum the file cannot show",
                   "k=1, 2, 4 read " + juce::String (at (n1), 3) + " / " + juce::String (at (n2), 3)
                       + " / " + juce::String (at (n4), 3) + " s of a 1 s material (booked 0.600 / 1.200 /"
                       + " 2.395); the file holds " + juce::String (probeVal (n1), 3) + " / "
                       + juce::String (probeVal (n2), 3) + " / " + juce::String (probeVal (n4), 3)
                       + " (booked 0.311 / 0.555 / 0.804)");
        }

        // 2. Saturation: eight times the arcs is not eight times the sound. The last pair is the row's
        // point - past a certain load the output stops responding to the page at all, so a peak bound above
        // 0.9 is not a guard.
        {
            const std::vector<upic::SampleSlot> slots { rampSlot() };
            std::vector<float> n8 (span, 0.0f), n16 (span, 0.0f), n32 (span, 0.0f);
            { UpicEngine e; prep (e); renderInto (e, copies (8, 0, 1.0f, 200), slots, nullptr, -1, 1.0f, n8.data(), span); }
            { UpicEngine e; prep (e); renderInto (e, copies (16, 0, 1.0f, 200), slots, nullptr, -1, 1.0f, n16.data(), span); }
            { UpicEngine e; prep (e); renderInto (e, copies (32, 0, 1.0f, 200), slots, nullptr, -1, 1.0f, n32.data(), span); }
            const double v8 = probeVal (n8), v16 = probeVal (n16), v32 = probeVal (n32);
            check (std::abs (v8 - 0.894) < 0.008 && std::abs (v16 - 0.9) < 0.002
                       && std::abs (v32 - v16) < 0.0005 && v16 > v8,
                   "U18 twice as many arcs buy nothing once the output stage saturates",
                   "8, 16, 32 copies of the same arc put " + juce::String (v8, 4) + " / "
                       + juce::String (v16, 5) + " / " + juce::String (v32, 5)
                       + " in the buffer (booked 0.8938 / 0.9000 / 0.9000), sums 4.8 / 9.6 / 19.2");
        }

        // 3. The ceiling is a formula, not an observation: 0.9 * masterGain, halved with the gain.
        {
            const std::vector<upic::SampleSlot> slots { rampSlot() };
            const auto arcs = copies (16, 0, 1.0f, 200);
            std::vector<float> full (span, 0.0f), half (span, 0.0f);
            { UpicEngine e; prep (e); renderInto (e, arcs, slots, nullptr, -1, 1.0f, full.data(), span); }
            { UpicEngine e; prep (e); renderInto (e, arcs, slots, nullptr, -1, 0.5f, half.data(), span); }
            check (std::abs (probeVal (full) - 0.9) < 0.002 && std::abs (probeVal (half) - 0.45) < 0.001,
                   "U18 the ceiling of a render is 0.9 times the master gain",
                   "master 1.0 -> " + juce::String (probeVal (full), 4) + ", master 0.5 -> "
                       + juce::String (probeVal (half), 4) + " (booked 0.9000 / 0.4500)");
        }

        // 4. The accumulation, stated as the trap it is. One engine, one buffer, the same span twice: the
        // voice marches (U17) so the second clip is a different height, the two are added, and the inverse
        // then reports 1.9 s inside a one-second material. That is exactly the number gate80q printed
        // before the buffer was split - reproduced here from the booking rather than explained away.
        {
            const std::vector<upic::SampleSlot> slots { rampSlot() };
            const auto arcs = copies (1, 0, 1.0f, 300);
            std::vector<float> fresh (span, 0.0f), dirty (span, 0.0f);
            { UpicEngine e; prep (e); renderInto (e, arcs, slots, nullptr, -1, 1.0f, fresh.data(), span); }
            UpicEngine e; prep (e);
            renderInto (e, arcs, slots, nullptr, -1, 1.0f, dirty.data(), span);
            renderInto (e, arcs, slots, nullptr, -1, 1.0f, dirty.data(), span);
            const double d = probeVal (dirty), r = at (dirty);
            check (std::abs (d - 0.734) < 0.010 && r > 1.8 && r < 2.0 && at (fresh) < 0.7,
                   "U18 render adds into the caller's buffer so a second pass can read a position the material cannot hold",
                   "one second of material, one buffer, two passes: raw " + juce::String (d, 3)
                       + " reads " + juce::String (r, 3) + " s (booked 0.734 / 1.902 = clip(0.600) +"
                       + " clip(0.850) unwrapped); the same span in a fresh buffer reads "
                       + juce::String (at (fresh), 3) + " s");
        }

        // 5. Where the clip sits changes the answer. Whole-mix renders one tanh over the summed buckets
        // (:747); a bucket render clips its own channel before anything is added. tanh is subadditive, so
        // the parts outweigh the whole once a bucket saturates - and agree with it, to nothing, while the
        // signal is small. The quiet control is the assumption the golden M2 row states in a comment
        // (SelfTestEngineGolden.h:657-661) and never measures: it runs at intensity 0.001 for this reason.
        {
            const std::vector<upic::SampleSlot> slots { rampSlot() };
            std::vector<upic::Channel> bank;
            for (int id : { 4, 7 })
            {
                upic::Channel c;
                c.id = id; c.name = "C" + juce::String (id); c.gain = 1.0f;
                bank.push_back (c);
            }
            const auto mix = upic::buildChannelMix (bank);

            auto fixture = [&] (float amp) {
                std::vector<upic::Arc> arcs = copies (2, 0, amp, 400);
                for (auto& a : copies (2, 4, amp, 410)) arcs.push_back (a);
                for (auto& a : copies (2, 7, amp, 420)) arcs.push_back (a);
                return arcs;
            };
            auto quartet = [&] (float amp, std::vector<float>& whole, std::vector<float>& m,
                                std::vector<float>& a, std::vector<float>& b) {
                const auto arcs = fixture (amp);
                { UpicEngine en; prep (en); renderInto (en, arcs, slots, &mix, -1, 1.0f, whole.data(), span); }
                { UpicEngine en; prep (en); renderInto (en, arcs, slots, &mix, 0, 1.0f, m.data(), span); }
                { UpicEngine en; prep (en); renderInto (en, arcs, slots, &mix, mix[0].bucket, 1.0f, a.data(), span); }
                { UpicEngine en; prep (en); renderInto (en, arcs, slots, &mix, mix[1].bucket, 1.0f, b.data(), span); }
            };

            std::vector<float> wHi (span, 0.0f), mHi (span, 0.0f), c4Hi (span, 0.0f), c7Hi (span, 0.0f);
            quartet (1.0f, wHi, mHi, c4Hi, c7Hi);
            std::vector<float> wLo (span, 0.0f), mLo (span, 0.0f), c4Lo (span, 0.0f), c7Lo (span, 0.0f);
            quartet (0.001f, wLo, mLo, c4Lo, c7Lo);

            const double whole = probeVal (wHi);
            const double parts = probeVal (mHi) + probeVal (c4Hi) + probeVal (c7Hi);
            const double wholeQuiet = probeVal (wLo);
            const double partsQuiet = probeVal (mLo) + probeVal (c4Lo) + probeVal (c7Lo);
            check (parts - whole > 0.05 && std::abs (partsQuiet - wholeQuiet) < 1.0e-3
                       && partsQuiet > 0.0,
                   "U18 the mix is not the sum of its buckets once the output stage saturates, and is while it does not",
                   "three buckets of two arcs: summed renders " + juce::String (parts, 3) + " against a"
                       + " whole-mix render of " + juce::String (whole, 3) + " (booked 1.666 / 0.876);"
                       + " at intensity 0.001 they agree at " + juce::String (partsQuiet, 6) + " against "
                       + juce::String (wholeQuiet, 6) + " (spread "
                       + juce::String (partsQuiet - wholeQuiet, 9) + ")");
        }

        // 6. Whose promise the ceiling is. U18's third row says a render tops out at 0.9 x master; this row
        // says where that 0.9 x master is kept. The stage multiplies whatever master it is handed
        // (UpicEngine.cpp:670 has no clamp in it), so the bound the suite's peak rows have been advertising
        // is a decode-time one (PieceCodec.h:522 caps master at kMaxMasterGain) and not an engine property.
        // Hand the engine a master past the slider's top and it renders past it, harmlessly on a float
        // buffer and unguarded on every path that reaches it directly.
        {
            const std::vector<upic::SampleSlot> slots { rampSlot() };
            const auto arcs = copies (16, 0, 1.0f, 500);
            std::vector<float> unity (span, 0.0f), capped (span, 0.0f), uncapped (span, 0.0f);
            { UpicEngine e; prep (e); renderInto (e, arcs, slots, nullptr, -1, 1.0f, unity.data(), span); }
            { UpicEngine e; prep (e); renderInto (e, arcs, slots, nullptr, -1,
                                                  upic::limits::kMaxMasterGain, capped.data(), span); }
            { UpicEngine e; prep (e); renderInto (e, arcs, slots, nullptr, -1, 5.0f, uncapped.data(), span); }
            const double ceiling = 0.9 * upic::limits::clampGain (5.0f);
            check (std::abs (probeVal (unity) - 0.9) < 0.002
                       && std::abs (probeVal (capped) - 1.35) < 0.003
                       && std::abs (probeVal (uncapped) - 4.5) < 0.02
                       && std::abs (ceiling - 1.35) < 1.0e-6,
                   "U19 the ceiling of a render is a decode-time promise rather than a property of render",
                   "the same saturated page at master 1.0 -> " + juce::String (probeVal (unity), 4)
                       + ", at the slider top " + juce::String (upic::limits::kMaxMasterGain, 1) + " -> "
                       + juce::String (probeVal (capped), 4) + ", and handed 5.0 -> "
                       + juce::String (probeVal (uncapped), 4) + " (booked 0.9000 / 1.3500 / 4.5000):"
                       + " clampGain (5.0) = " + juce::String (upic::limits::clampGain (5.0f), 1)
                       + " is what holds the product to 0.9 x 1.5 = " + juce::String (ceiling, 4)
                       + ", and nothing in render enforces it");
        }
    }

    // U20: the routed host output. U18 wrote the output stage's formula and named four places it is applied,
    // including ":728 (a host's Main)" and ":738 (once PER host stem)" - and no row in the suite had ever
    // handed render() a routedOutputs array, so those two lines were described rather than measured. This
    // block renders one page through 0, 2, 3 and 4 host buses and reads what each buffer holds.
    //   routeToHost needs routedChannelCount > 2 (UpicEngine.cpp:665). A channel whose bucket fits the layout
    //   leaves Main and gets its own saturating stage (:738); one past it is folded back into Main's sum
    //   (:724). So the plugin's mix is a function of the bus count the host negotiated, which the golden
    //   M2 row (SelfTestEngineGolden.h:715) assumes away by measuring additivity only at a quiet level.
    {
        auto waves = upic::defaultWaveforms();
        auto envs = upic::defaultEnvelopes();
        const int sr = 44100;
        const int blk = 512;
        const int span = sr / 4;
        const int probe = sr / 10;
        const int kBuses = 4;

        auto rampSlot = [sr] {
            upic::SampleSlot s;
            s.id = 1; s.name = "ramp1s"; s.sampleRate = (double) sr; s.refFreq = 220.0;
            juce::AudioBuffer<float> buf (1, sr);
            for (int i = 0; i < sr; ++i) buf.setSample (0, i, (float) i / (float) (sr - 1));
            s.data = std::make_shared<const juce::AudioBuffer<float>> (std::move (buf));
            return s;
        };
        const std::vector<upic::SampleSlot> slots { rampSlot() };
        // Five buckets, two arcs each. An arc contributes 0.6 at the probe (U18 row 1), so a bucket carries
        // 1.2 raw and the page 6.0: every number below is tanh (S * 0.6) * master * 0.9 with S a multiple of
        // 1.2, which is what makes a disagreement here a routing fact rather than a rendering one.
        auto pageArcs = [] (float amp) {
            std::vector<upic::Arc> out;
            int idBase = 800;
            for (int ch : { 0, 4, 7, 9, 11 })
                for (int i = 0; i < 2; ++i)
                {
                    upic::Arc a;
                    a.id = idBase + i; a.mode = 1; a.sampleId = 1; a.intensity = amp;
                    a.pitchMode = 0; a.channelId = ch;
                    a.points = { { 0.0, 220.0 }, { 2.0, 220.0 } };
                    out.push_back (a);
                    if (i == 1) idBase += 10;
                }
            return out;
        };
        auto makeBank = [] {
            std::vector<upic::Channel> bank;
            for (int id : { 4, 7, 9, 11 })
            {
                upic::Channel c;
                c.id = id; c.name = "C" + juce::String (id); c.gain = 1.0f;
                bank.push_back (c);
            }
            return bank;
        };
        auto mixMuting = [&] (std::initializer_list<int> ids) {
            auto bank = makeBank();
            for (auto& c : bank)
                for (int id : ids) if (c.id == id) c.muted = true;
            return upic::buildChannelMix (bank);
        };
        const auto mix = upic::buildChannelMix (makeBank());
        const auto prep = [sr] (UpicEngine& e) {
            e.prepare ((double) sr, 8192);
            e.setOverloadGuardEnabled (false);
            e.setChannelFilter (-1);
        };
        // `buses` is the negotiated layout handed to render() as routedChannelCount; the buffers beyond it
        // exist so a row can show the engine did not touch them. Each block writes its own offset once, so
        // the caller's zeroing survives (U18 row 4 is what happens when it does not).
        //
        // routedOutputs entries are BLOCK pointers, not channel bases: the stem loop writes dest[n] for
        // n in [0, numSamples) and knows nothing about where in the caller's stream it is, exactly as the
        // plugin builds them (`outputs[c] = scoreChannels[c] + offset`, MainComponentAudio.cpp:1400-1402).
        // Handing it the base instead is silent and awful - every stem keeps block 0 accumulated over all
        // blocks and reads 0.0 from numSamples onward, which is what the first draft of this harness did.
        auto renderBuses = [&] (const std::vector<upic::Arc>& arcs, const std::vector<upic::ChannelMix>& m,
                                int buses, float master, std::vector<std::vector<float>>& outs) {
            outs.assign ((size_t) kBuses, std::vector<float> ((size_t) span, 0.0f));
            std::vector<float*> ptrs ((size_t) kBuses);
            upic::Page pg; pg.durationSec = 2.0; pg.arcs = arcs;
            UpicEngine e; prep (e);
            for (int done = 0; done < span; done += blk)
            {
                const int n = std::min (blk, span - done);
                for (int k = 0; k < kBuses; ++k) ptrs[(size_t) k] = outs[(size_t) k].data() + done;
                e.render (pg, 0.5 + (double) done / sr, waves, envs, slots, ptrs[0],
                          ptrs[1], n, master, 1.0, false, nullptr, nullptr, nullptr,
                          &m, ptrs.data(), buses);
            }
        };
        auto bus = [probe] (const std::vector<std::vector<float>>& outs, int k) {
            return (double) outs[(size_t) k][(size_t) probe];
        };

        std::vector<std::vector<float>> o0, o2, o3, o4, o3m, oq;
        const auto loud = pageArcs (1.0f);
        renderBuses (loud, mix, 0, 1.0f, o0);   // the mix, no layout claimed
        renderBuses (loud, mix, 2, 1.0f, o2);   // a stereo host
        renderBuses (loud, mix, 3, 1.0f, o3);   // Main + two stems
        renderBuses (loud, mix, 4, 1.0f, o4);   // Main + three stems
        renderBuses (loud, mixMuting ({ 7, 9 }), 0, 1.0f, o3m); // the two that got wires, silenced
        renderBuses (pageArcs (0.001f), mix, 3, 1.0f, oq);      // the same layout, unsaturating

        // 1. Main is not the mix with the stems labelled: a channel that has a wire is out of Main's sum.
        {
            const double main3 = bus (o3, 0), whole = bus (o0, 0), control = bus (o3m, 0);
            check (main3 == control && std::abs (main3 - 0.8764) < 0.0015
                       && std::abs (whole - 0.8987) < 0.0015 && main3 < whole,
                   "U20 a host stem is not a mix-down - Main loses every channel the layout gave a wire",
                   "three buses put " + juce::String (main3, 4) + " on Main (booked 0.8764); the same page"
                       " with the two wired channels muted renders " + juce::String (control, 4)
                       + " as a whole mix - equal to the last bit - against an unmuted mix of "
                       + juce::String (whole, 4) + " (booked 0.8987)");
        }

        // 2. The buses together outweigh the mix, because each saturates alone; at a level where the curve is
        // straight they agree, which is the regime every earlier mix row lived in.
        {
            const double sum3 = bus (o3, 0) + bus (o3, 1) + bus (o3, 2);
            const double whole = bus (o0, 0);
            check (sum3 - whole > 0.5 && std::abs (sum3 - 1.9868) < 0.004 && std::abs (whole - 0.8987) < 0.0015,
                   "U20 what a host sums across its buses outweighs what the plugin outputs as a mix",
                   "three buses read " + juce::String (bus (o3, 0), 4) + " + "
                       + juce::String (bus (o3, 1), 4) + " + " + juce::String (bus (o3, 2), 4)
                       + " = " + juce::String (sum3, 4) + " (booked 1.9868) against a whole-mix render of "
                       + juce::String (whole, 4) + ": one tanh over 6.0 is smaller than three over 1.2, so"
                       + " the stems are not a decomposition of the mix");
        }

        // 3. The quiet control for row 2, and the golden M2 row's assumption measured instead of asserted.
        {
            const double sumQ = bus (oq, 0) + bus (oq, 1) + bus (oq, 2);
            std::vector<std::vector<float>> oq0;
            renderBuses (pageArcs (0.001f), mix, 0, 1.0f, oq0);
            const double wQ = bus (oq0, 0);
            check (sumQ > 0.0 && wQ > 0.0 && std::abs (sumQ - wQ) < 1.0e-6,
                   "U20 the buses do add up to the mix while the output stage is still a straight line",
                   "at intensity 0.001 three buses sum to " + juce::String (sumQ, 9) + " against a whole"
                       + " mix of " + juce::String (wQ, 9) + " (spread " + juce::String (sumQ - wQ, 9)
                       + ", booked 1.1e-8) - the additivity SelfTestEngineGolden.h:715 relies on holds"
                       + " only here, not at the levels row 2 measures");
        }

        // 4. Two buses is not a routing request (:665 needs more than two), and a channel past the layout is
        // folded back into Main (:724) - so the negotiated bus count changes the audio, twice over.
        {
            const double stereo = bus (o2, 0), stereoR = bus (o2, 1), untouched = bus (o2, 2);
            const double whole = bus (o0, 0), main3 = bus (o3, 0), main4 = bus (o4, 0);
            const double stem4 = bus (o4, 3), stem4Absent = bus (o3, 3);
            check (stereo == stereoR && stereo == whole && untouched == 0.0
                       && std::abs (main3 - 0.8764) < 0.0015 && std::abs (main4 - 0.8043) < 0.0015
                       && std::abs (stem4 - 0.5552) < 0.0015 && stem4Absent == 0.0,
                   "U20 the mix is a function of the bus count the host negotiated",
                   "two buses: both buffers " + juce::String (stereo, 4) + " (the whole mix, routing needs"
                       + " more than two, and buffer 3 stays " + juce::String (untouched, 1) + "). Three"
                       + " buses: Main " + juce::String (main3, 4) + ", and channel 11 - bucket 4, no wire"
                       + " left - is folded back in. Four buses: Main " + juce::String (main4, 4) + " and"
                       + " channel 11 on its own at " + juce::String (stem4, 4) + " (booked 0.8043 /"
                       + " 0.5552): the same page, the same mixer, a different mix");
        }

        // U21: solo on the routed path, in the same fixture. Solo resolves INSIDE the routing branch
        // (UpicEngine.cpp:682-697): anySolo needs `!c.muted` (:683), it zeroes the weight of every channel
        // that is not soloed (:697), and it drops Main's own bucket from the sum (:721, :743). Existing
        // solo rows live elsewhere - SelfTestEngineGolden.h:225 is the stem-export path and
        // SelfTestModelStructure.h:81,92 are group-level model rows - so the routed semantics were unread.
        // Note which buffer a soloed channel lands in: bucket 1 has no bus of its own (:730 starts at
        // output 1) and returns to Main through :722, so a solo's host-audibility depends on bank position.
        {
            auto mixFlags = [&] (std::initializer_list<int> soloed, std::initializer_list<int> muted) {
                auto bank = makeBank();
                for (auto& c : bank)
                {
                    for (int id : soloed) if (c.id == id) c.solo = true;
                    for (int id : muted) if (c.id == id) c.muted = true;
                }
                return upic::buildChannelMix (bank);
            };

            std::vector<std::vector<float>> s7, s7alone, s4, s7m, m7, all, allAlone;
            renderBuses (loud, mixFlags ({ 7 }, {}), 4, 1.0f, s7);        // a soloed channel WITH a wire
            renderBuses (loud, mixFlags ({ 7 }, {}), 0, 1.0f, s7alone);   // the same solo, no layout
            renderBuses (loud, mixFlags ({ 4 }, {}), 4, 1.0f, s4);        // a soloed channel WITHOUT one
            renderBuses (loud, mixFlags ({ 7 }, { 7 }), 4, 1.0f, s7m);    // soloed and muted
            renderBuses (loud, mixMuting ({ 7 }), 4, 1.0f, m7);           // muted only
            renderBuses (loud, mixFlags ({ 4, 7, 9, 11 }, {}), 4, 1.0f, all);
            renderBuses (loud, mixFlags ({ 4, 7, 9, 11 }, {}), 0, 1.0f, allAlone);

            // 1. A solo is not monitoring on this path. The soloed channel keeps its wire, every other
            // weight is zeroed at :697, and a zeroed weight still writes tanh (0) into its bus (:738), so
            // the host is handed silence on three buses and nothing at all on its stereo pair.
            {
                const double main7 = bus (s7, 0), stem7 = bus (s7, 1);
                const double stem9 = bus (s7, 2), stem11 = bus (s7, 3);
                const double standalone = bus (s7alone, 0);
                check (main7 == 0.0 && stem9 == 0.0 && stem11 == 0.0
                           && std::abs (stem7 - 0.5552) < 0.0015 && stem7 == standalone,
                       "U21 soloing a channel that has its own wire leaves a host's Main at exactly zero",
                       "solo on channel 7, four buses: Main " + juce::String (main7, 4) + " and the two"
                           + " unselected stems " + juce::String (stem9, 4) + " / "
                           + juce::String (stem11, 4) + " - silence, not absence (their weights are 0 at"
                           + " :697 so :738 writes tanh(0)). Channel 7 reads " + juce::String (stem7, 4)
                           + " (booked 0.5552) and equals, to the last bit, the standalone render of the"
                           + " same solo at " + juce::String (standalone, 4) + " - the sound is on a bus"
                           + " a stereo host is not listening to");
            }

            // 2. Which of those two outcomes a solo gives depends on the channel's index in the bank, not
            // its id: bucket 1 maps to output 0, which is Main, and the stem loop starts at 1.
            {
                const double main4 = bus (s4, 0);
                const double main7 = bus (s7, 0);
                check (std::abs (main4 - 0.5552) < 0.0015 && main7 == 0.0
                           && bus (s4, 1) == 0.0 && bus (s4, 2) == 0.0 && bus (s4, 3) == 0.0
                           && std::abs (main4 - bus (s7, 1)) < 0.0015,
                       "U21 which channel a host hears on Main is the channel's place in the bank, not its id",
                       "solo on channel 4 (bucket 1, no bus of its own) puts " + juce::String (main4, 4)
                           + " on Main and 0.0 on all three stems; solo on channel 7 (bucket 2) puts "
                           + juce::String (main7, 4) + " on Main and the same "
                           + juce::String (bus (s7, 1), 4) + " on a stem. Same page, same fixture, same"
                           + " one channel selected - the first channel in the bank is audible to a stereo"
                           + " host and the second is not (booked 0.5552 / 0.0)");
            }

            // 3. Mute outranks solo, and the interaction is invisible: :683 will not engage solo mode for a
            // muted channel, so the render is bit-for-bit the mute on its own across every buffer.
            {
                check (bus (s7m, 0) == bus (m7, 0) && bus (s7m, 1) == bus (m7, 1)
                           && bus (s7m, 2) == bus (m7, 2) && bus (s7m, 3) == bus (m7, 3)
                           && std::abs (bus (m7, 0) - 0.8043) < 0.0015 && bus (m7, 1) == 0.0
                           && std::abs (bus (m7, 2) - 0.5552) < 0.0015
                           && std::abs (bus (m7, 3) - 0.5552) < 0.0015,
                       "U21 a muted solo silences nobody - mute outranks solo and its bus is bit-identical to the mute alone",
                       "channel 7 solo AND muted, four buses: " + juce::String (bus (s7m, 0), 4) + " /"
                           + " " + juce::String (bus (s7m, 1), 4) + " / "
                           + juce::String (bus (s7m, 2), 4) + " / " + juce::String (bus (s7m, 3), 4)
                           + ", equal to the last bit against the mute-only control at booked 0.8043 / 0.0"
                           + " / 0.5552 / 0.5552. Solo mode never engaged (:683 needs !muted), so the other"
                           + " three channels play on - a solo that is muted is not a solo at all");
            }

            // 4. Main is not a channel, so no solo can bring it back: with every channel soloed the mix
            // still loses Main's bucket, on the host path and on the plugin's own.
            {
                const double allMain = bus (all, 0), plainMain = bus (o4, 0);
                const double allStandalone = bus (allAlone, 0), plainAlone = bus (o0, 0);
                check (std::abs (allMain - 0.5552) < 0.0015 && plainMain - allMain > 0.24
                           && std::abs (bus (all, 1) - 0.5552) < 0.0015
                           && std::abs (bus (all, 2) - 0.5552) < 0.0015
                           && std::abs (bus (all, 3) - 0.5552) < 0.0015
                           && std::abs (allStandalone - 0.8943) < 0.0015
                           && std::abs (plainAlone - 0.8987) < 0.0015
                           && plainAlone - allStandalone > 0.002,
                       "U21 soloing every channel deletes Main's own arcs from every path a host can hear",
                       "all four channels soloed, four buses: every buffer reads " + juce::String (allMain, 4)
                           + " (booked 0.5552) because :721 replaced Main's bucket with 0.0f and only the"
                           + " soloed weights survive :697 - against " + juce::String (plainMain, 4)
                           + " unsoloed. Standalone the same two mixes are " + juce::String (allStandalone, 4)
                           + " (four buckets) against " + juce::String (plainAlone, 4) + " (five), booked"
                           + " 0.8943 / 0.8987: the gap tanh compresses to " + juce::String (plainAlone - allStandalone, 4)
                           + ", but it is there, and it is Main's own sound");
            }
        }

        // U22: where the master fader sits. U20 and U21 both ended on this same open item, so this block asks
        // the question they named. The engine multiplies master AFTER the soft clip (UpicEngine.cpp:728, :738,
        // :747) and the plugin renders its score with masterGain = 1.0 (MainComponentAudio.cpp:1404) before
        // mixing the smoothed slider in per sample (:1086). So the fader scales a render that has already been
        // bent. The alternative - gain in front of the curve - is not a quieter version of the same sound, and
        // the level it would produce is one this suite already prints, which is what row 1 compares against.
        {
            std::vector<std::vector<float>> f02, f15, t02, t15;
            renderBuses (loud, mix, 0, 0.2f, f02);   // the mix, fader at a fifth
            renderBuses (loud, mix, 0, 1.5f, f15);   // and past the slider's usual reach
            renderBuses (loud, mix, 3, 0.2f, t02);   // three buses at the same fader
            renderBuses (loud, mix, 3, 1.5f, t15);

            // 1. The fader is a scale. A fifth of the master is a fifth of the number at the probe; a fifth of
            // the DRIVE would have been 0.5552, which is one saturated bucket at unity - three times as loud.
            {
                const double faded = bus (f02, 0), full = bus (o0, 0);
                const double preCurve = bus (o3, 1);
                check (std::abs (faded - 0.1797) < 0.0015 && std::abs (faded - 0.2 * full) < 1.0e-6
                           && std::abs (preCurve - 0.5552) < 0.0015 && preCurve - faded > 0.30,
                       "U22 a fifth of the master is a fifth of the sound, not a fifth of the drive",
                       "mix at master 0.2 reads " + juce::String (faded, 4) + " (booked 0.1797) against "
                           + juce::String (full, 4) + " at unity, and a fifth of that is "
                           + juce::String (0.2 * full, 6) + " - equal to the render to "
                           + juce::String (std::abs (faded - 0.2 * full), 9) + ". Gain in FRONT of the curve"
                           + " would read " + juce::String (preCurve, 4) + ", which is the level :738 already"
                           + " puts on one saturated bucket: a fifth of the drive is "
                           + juce::String (preCurve - faded, 4) + " louder than a fifth of the master");
            }

            // 2. U20's finding is a property of the curve, so it survives the fader: buses-over-mix is the same
            // ratio at 0.2, 1.0 and 1.5. Pulling the fader does not repair the disagreement.
            {
                const double r02 = (bus (t02, 0) + bus (t02, 1) + bus (t02, 2)) / bus (f02, 0);
                const double r10 = (bus (o3, 0) + bus (o3, 1) + bus (o3, 2)) / bus (o0, 0);
                const double r15 = (bus (t15, 0) + bus (t15, 1) + bus (t15, 2)) / bus (f15, 0);
                check (std::abs (r02 - 2.2109) < 0.0015 && std::abs (r10 - 2.2109) < 0.0015
                           && std::abs (r15 - 2.2109) < 0.0015 && std::abs (r02 - r10) < 1.0e-5
                           && std::abs (r15 - r10) < 1.0e-5 && std::abs (bus (f15, 0) - 1.3480) < 0.0015,
                       "U22 the mix the buses disagree with keeps that disagreement at every fader position",
                       "three buses over the mix: " + juce::String (r02, 6) + " at master 0.2, "
                           + juce::String (r10, 6) + " at 1.0 and " + juce::String (r15, 6) + " at 1.5"
                           + " (booked 2.2109 throughout, booked levels 0.3974 / 1.9868 / 2.9802 over 0.1797"
                           + " / 0.8987 / 1.3480). The buses still outweigh the mix by more than a factor of"
                           + " two at any fader position, because the fader is downstream of the bend");
            }

            // 3. The two ways the host path reaches the same number. The engine applies master inside the
            // stage; the plugin multiplies a float in afterwards (:1086). Across every sample of the block the
            // two agree to float rounding - which is what lets the host keep its fader separable from the clip.
            {
                double mixMax = 0.0, stemMax = 0.0;
                int mixAt = 0;
                for (int i = 0; i < span; ++i)
                {
                    const float post = o0[(size_t) 0][(size_t) i] * 0.2f;
                    const double d = std::abs ((double) f02[(size_t) 0][(size_t) i] - (double) post);
                    if (d > mixMax) { mixMax = d; mixAt = i; }
                    const float postStem = o3[(size_t) 1][(size_t) i] * 0.2f;
                    const double ds = std::abs ((double) t02[(size_t) 1][(size_t) i] - (double) postStem);
                    if (ds > stemMax) stemMax = ds;
                }
                check (mixMax < 2.0e-7 && stemMax < 2.0e-7,
                       "U22 the host path's post-stage multiply lands on the number the engine's master argument gives",
                       "over all " + juce::String (span) + " samples the largest gap between a render asked"
                           + " for master 0.2 and a render at unity multiplied by 0.2f is "
                           + juce::String (mixMax, 10) + " (worst at sample " + juce::String (mixAt)
                           + ") on the mix and " + juce::String (stemMax, 10) + " on a stem: the two are the"
                           + " same audio, and neither path needs the other - which is why a clip decision and"
                           + " a fader move are separable here and nowhere else in the engine");
            }

            // 4. What the fader cannot buy. Main sits at 97.4% of its own ceiling at every fader position,
            // because the ceiling is 0.9 x master and the bend happens before the multiply.
            {
                const double c02 = bus (t02, 0) / (0.9 * 0.2);
                const double c10 = bus (o3, 0) / 0.9;
                const double c15 = bus (t15, 0) / (0.9 * 1.5);
                const double h02 = 0.9 * 0.2 - bus (t02, 0);
                const double h10 = 0.9 - bus (o3, 0);
                check (std::abs (c02 - 0.9737) < 0.0015 && std::abs (c10 - 0.9737) < 0.0015
                           && std::abs (c15 - 0.9737) < 0.0015 && std::abs (c02 - c10) < 1.0e-5
                           && std::abs (c15 - c10) < 1.0e-5 && std::abs (h02 / h10 - 0.2) < 1.0e-3
                           && h10 > 0.0234 && h10 < 0.0238,
                       "U22 the fader moves the ceiling with it, so it buys no headroom inside the curve",
                       "Main at three buses is " + juce::String (c02, 6) + " of its ceiling at master 0.2, "
                           + juce::String (c10, 6) + " at 1.0 and " + juce::String (c15, 6)
                           + " at 1.5 (booked 0.973750, which is tanh(2.16) exactly): the fraction of headroom"
                           + " used does not change with the fader. The absolute room does - "
                           + juce::String (h02, 6) + " against " + juce::String (h10, 6)
                           + ", a ratio of " + juce::String (h02 / h10, 4) + " - so a quieter master only"
                           + " protects whatever sits downstream of the plugin, never the curve inside it");
            }
        }
    }

    // 19. v1.16 host latency: the host can only compensate ONE number for
    //     the whole plugin. The score paths have no delay, the live path
    //     has a lot - so the latency is only reported when the page is
    //     made of delayed paths alone.
    {
        auto mcHolder = std::make_unique<MainComponent>();
        auto& mc = *mcHolder;
        mc.setSize(1280, 800);

        auto pieceWith = [&](const juce::String& arcsJson) {
            const juce::String json = "{\"pages\":[{\"duration\":4,\"nextArcId\":9,\"arcs\":["
                                     + arcsJson + "]}]}";
            mc.loadFromVar(juce::JSON::parse(json));
        };

        const juce::String oscArc = "{\"id\":1,\"mode\":0,\"points\":[{\"t\":0,\"f\":220},{\"t\":2,\"f\":220}]}";
        const juce::String liveArc = "{\"id\":2,\"mode\":2,\"points\":[{\"t\":0,\"f\":220},{\"t\":2,\"f\":220}]}";

        pieceWith(oscArc);
        check(mc.liveLatencySamples() == 0, "latency: a score-only page reports 0",
              juce::String(mc.liveLatencySamples()) + " samples");

        pieceWith(liveArc);
        const int liveLat = mc.liveLatencySamples();
        const int wantGranular = (int) std::ceil(upic::GrainShifter::kLagSec * mc.getAudioSampleRate());
        check(liveLat == wantGranular, "latency: a live-only page reports the shifter's delay",
              juce::String(liveLat) + " samples (want " + juce::String(wantGranular) + ")");

        pieceWith(oscArc + "," + liveArc);
        check(mc.liveLatencySamples() == 0,
              "latency: a mixed page reports 0 (the score must stay exact)",
              juce::String(mc.liveLatencySamples()) + " samples");

        // v1.33.4 (M24): the arc's OWN algorithm decides the reported
        // delay - the old code consulted only the tab's global setting,
        // so a page whose arc overrides it (a vocoder arc on a granular
        // page) reported the wrong latency to the host.
        {
            const juce::String liveArcVocoder = "{\"id\":2,\"mode\":2,\"pitchMode\":2,\"points\":[{\"t\":0,\"f\":220},{\"t\":2,\"f\":220}]}";
            pieceWith(liveArcVocoder);
            const int lat = mc.liveLatencySamples();
            const int wantVocoder = upic::VocoderCore::kPrime; // the vocoder's prime, in samples
            check(lat == wantVocoder,
                  "latency: a live arc's own algorithm decides the reported delay",
                  juce::String(lat) + " samples (want " + juce::String(wantVocoder) + ")");
            // without an override the tab's setting still decides
            pieceWith(liveArc);
            check(mc.liveLatencySamples() == wantGranular,
                  "latency: without an override the tab's setting decides",
                  juce::String(mc.liveLatencySamples()) + " samples (want "
                      + juce::String(wantGranular) + ")");
        }
    }

}

void upic::runArcOverrideChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // 6h. v1.21 (wave 19): the per-arc overrides reach the engine - an
    //     arc with its own pitch mode uses it, and an arc with `reversed`
    //     reads the reversed live ring.
    {
        const int sr = 44100;

        // --- the per-arc mode (a sample arc) ---
        {
            upic::SampleSlot s; s.id = 1; s.name = "sine"; s.sampleRate = 44100.0;
            s.refFreq = 220.0;   // M5: the material's Ref is the slot's
            juce::AudioBuffer<float> buf(1, 44100);
            for (int i = 0; i < 44100; ++i)
                buf.setSample(0, i, 0.8f * (float) std::sin(
                    2.0 * juce::MathConstants<double>::pi * 220.0 * i / 44100.0));
            s.data = std::make_shared<const juce::AudioBuffer<float>>(std::move(buf));
            std::vector<upic::SampleSlot> slots { s };

            auto measure = [&](int arcMode, int engineMode) {
                upic::Page pg; pg.durationSec = 4.0;
                upic::Arc a; a.id = 1; a.mode = 1; a.sampleId = 1; a.refFreq = 220.0;
                a.intensity = 1.0f; a.pitchMode = arcMode;
                a.points = { { 0.0, 440.0 }, { 4.0, 440.0 } };
                pg.arcs.push_back(a);
                upic::Envelope flat; flat.presetFlat();
                std::vector<upic::Envelope> envs { flat };
                auto waves = upic::defaultWaveforms();
                juce::AudioBuffer<float> out(2, 44100 * 4);
                out.clear();
                UpicEngine e; e.prepare(44100.0, 8192);
                e.setSamplePitchMode(engineMode);
                e.renderPageOffline(pg, waves, envs, slots, out, 44100.0, 1.0f);
                // the zero crossings over [1s, 2s] => Hz
                float pk = 0.0f;
                for (int i = 44100; i < 88200; ++i)
                    pk = juce::jmax(pk, std::abs(out.getSample(0, i)));
                const float thr = pk * 0.15f;
                int zc = 0; bool high = false;
                for (int i = 44100; i < 88200; ++i)
                {
                    const float v = out.getSample(0, i);
                    if (! high && v > thr) { high = true; ++zc; }
                    else if (high && v < -thr) high = false;
                }
                return (double) zc;
            };
            // varispeed (mode 0) at ratio 2 -> 440 Hz; the granular
            // shifter (mode 1) at ratio 2 -> 440 Hz as well, but the
            // playback length differs - the mode is what we check here by
            // asking for the engine's varispeed and the arc's granular
            const double viaTab = measure(-1, 0);      // the tab's setting
            const double viaArc = measure(1, 0);       // the arc's own
            check(std::abs(viaTab - 440.0) < 25.0,
                  "the arc list: the tab's mode applies when the arc has none",
                  juce::String(viaTab, 1) + " Hz");
            check(std::abs(viaArc - 440.0) < 25.0,
                  "the arc list: the arc's own mode is used",
                  juce::String(viaArc, 1) + " Hz");
        }

        // --- the per-arc reverse (a live arc) ---
        {
            const int D = sr;          // the ring / segment length
            const int total = sr * 2;  // the render

            // the forward ring: the ramp arrives and is written as it
            // comes (the live path). The reversed ring: the frozen
            // segment, mirrored in time, read from a relative head (the
            // app's capture). Same convention for the shifter: the read
            // is behind the head.
            auto slope = [&](bool reversed) {
                upic::Page pg; pg.durationSec = 4.0;
                upic::Arc a; a.id = 1; a.mode = 2; a.intensity = 1.0f;
                a.refFreq = 220.0; a.reversed = reversed;
                a.points = { { 0.0, 220.0 }, { 4.0, 220.0 } };
                pg.arcs.push_back(a);
                upic::Envelope flat; flat.presetFlat();
                std::vector<upic::Envelope> envs { flat };
                auto waves = upic::defaultWaveforms();

                std::vector<float> fwd((size_t) D, 0.0f), rev((size_t) D, 0.0f);
                for (int i = 0; i < D; ++i)
                    rev[(size_t) (D - 1 - i)] = (float) i / (float) (D - 1);

                std::vector<float> L((size_t) total, 0.0f);
                UpicEngine e; e.prepare((double) sr, 8192);
                int fwdHead = 0, revHead = (int) (0.25 * sr);
                long long written = 0;
                for (int pos = 0; pos < total; pos += 512)
                {
                    const int n = juce::jmin(512, total - pos);
                    for (int i = 0; i < n; ++i)
                    {
                        fwd[(size_t) fwdHead] = (float) (written + i) / (float) total;
                        fwdHead = (fwdHead + 1) % D;
                    }
                    written += n;
                    e.setLiveInput(fwd.data(), nullptr, D, written, true);
                    e.setLiveReverse(rev.data(), nullptr, D, revHead, true);
                    e.render(pg, (double) pos / sr, waves, envs, {},
                             L.data() + pos, nullptr, n, 1.0f);
                    revHead += n;
                }
                double first = 0.0, last = 0.0;
                const int q = total / 4;
                for (int i = 0; i < q; ++i) first += L[(size_t) i];
                for (int i = total - q; i < total; ++i) last += L[(size_t) i];
                return (last - first) / (double) q;
            };
            const double up = slope(false);
            const double down = slope(true);
            check(up > 0.01, "the arc list: a live arc reads the live ring by default",
                  juce::String(up, 4));
            check(down < -0.01, "the arc list: the arc's Rev box reads the reversed ring",
                  juce::String(down, 4));
        }
    }

    // --- U31: an offline render on a live engine, and the one-argument prepare() that empties it ---
    // UpicEngine.cpp:788 calls `prepare (rate)` with the block size omitted, :801 saves the phase pool and
    // releases it, :824 writes the save back, and the comment above the save promises "the offline pass
    // cannot touch the realtime voices". The order says otherwise: prepare() has already set every id to -1
    // (:29 -> :974) before the vector is copied, so what comes back is a pool of free slots holding values
    // nothing can name - and phaseFor zeroes a re-taken slot (:957). The export still sounds because
    // renderPageBlocks prepares (sr, 8192) itself at UpicEngine.h:236, which is also the only thing that
    // sizes the two buffers for an engine that never got an explicit block size.
    {
        const double srD = 44100.0;
        const int blk = 2048;
        auto waves = upic::defaultWaveforms();
        auto envs = upic::defaultEnvelopes();
        const std::vector<upic::SampleSlot> noSlots;

        upic::Page pg; pg.durationSec = 1.0;
        upic::Arc a; a.id = 1; a.intensity = 1.0f;
        a.points = { { 0.0, 233.0 }, { 0.9, 233.0 } };   // not an integer number of cycles in the window
        pg.arcs.push_back (a);

        upic::Page opg; opg.durationSec = 0.5;
        upic::Arc oa; oa.id = 7; oa.intensity = 1.0f;
        oa.points = { { 0.0, 330.0 }, { 0.45, 330.0 } };
        opg.arcs.push_back (oa);

        UpicEngine e;
        e.prepare (srD, 8192);
        e.setOverloadGuardEnabled (false);
        std::vector<float> b1 ((size_t) blk, 0.0f), b2 ((size_t) blk, 0.0f);
        e.render (pg, 0.0, waves, envs, noSlots, b1.data(), nullptr, blk, 1.0f);
        e.render (pg, (double) blk / srD, waves, envs, noSlots, b2.data(), nullptr, blk, 1.0f);

        const int heldBefore = SelfTestAccess::phaseOccupancy (e);
        const int sizeBefore = SelfTestAccess::phasePoolSize (e);
        const double walked = SelfTestAccess::phaseValueAt (e, 0);

        juce::AudioBuffer<float> off (2, 22050);
        off.clear();
        e.renderPageOffline (opg, waves, envs, noSlots, off, srD, 1.0f);

        const int heldAfter = SelfTestAccess::phaseOccupancy (e);
        const int sizeAfter = SelfTestAccess::phasePoolSize (e);
        const double kept = SelfTestAccess::phaseValueAt (e, 0);
        const int keptId = SelfTestAccess::phaseIdAt (e, 0);
        double offPeak = 0.0;
        for (int i = 0; i < off.getNumSamples(); ++i)
            offPeak = juce::jmax (offPeak, (double) std::abs (off.getSample (0, i)));

        check (heldBefore == 1 && heldAfter == 0 && sizeAfter == sizeBefore && sizeAfter == 1
                   && offPeak > 0.01,
               "U31 an offline render leaves the realtime engine holding no phase ids",
               juce::String (heldBefore) + " id held before the pass and " + juce::String (heldAfter)
                   + " after, pool size " + juce::String (sizeBefore) + " -> " + juce::String (sizeAfter)
                   + ", the offline page peaked " + juce::String (offPeak, 4));

        check (kept == walked && walked > 0.0 && keptId < 0,
               "U31 the offline pass keeps the phase float and loses the way back to it",
               "slot 0 holds " + juce::String (walked, 8) + " before the pass and " + juce::String (kept, 8)
                   + " after, its id is " + juce::String (keptId));

        // the audible half: the third block after an offline render, against the same third block on an
        // engine that took nothing in between. Same page, same playhead, same call.
        std::vector<float> after ((size_t) blk, 0.0f), ref ((size_t) blk, 0.0f);
        e.render (pg, 2.0 * (double) blk / srD, waves, envs, noSlots, after.data(), nullptr, blk, 1.0f);
        {
            UpicEngine f; f.prepare (srD, 8192); f.setOverloadGuardEnabled (false);
            std::vector<float> warm ((size_t) blk, 0.0f);
            f.render (pg, 0.0, waves, envs, noSlots, warm.data(), nullptr, blk, 1.0f);
            f.render (pg, (double) blk / srD, waves, envs, noSlots, warm.data(), nullptr, blk, 1.0f);
            f.render (pg, 2.0 * (double) blk / srD, waves, envs, noSlots, ref.data(), nullptr, blk, 1.0f);
        }
        int first = -1, diff = 0;
        double maxd = 0.0, pkAfter = 0.0, pkRef = 0.0;
        for (int i = 0; i < blk; ++i)
        {
            const double d = std::abs ((double) after[(size_t) i] - (double) ref[(size_t) i]);
            if (d > 0.0) { if (first < 0) first = i; ++diff; }
            maxd = juce::jmax (maxd, d);
            pkAfter = juce::jmax (pkAfter, (double) std::abs (after[(size_t) i]));
            pkRef = juce::jmax (pkRef, (double) std::abs (ref[(size_t) i]));
        }
        check (diff > 0 && first == 0,
               "U31 the block after an offline render restarts the oscillator at phase 0",
               juce::String (diff) + " of " + juce::String (blk) + " samples differ, from sample "
                   + juce::String (first) + ", max diff " + juce::String (maxd, 4) + ", peaks "
                   + juce::String (pkAfter, 4) + " against " + juce::String (pkRef, 4));

        // the sizing half: the one-argument prepare() runs the releases and skips both sizings, so an
        // engine prepared that way renders nothing at all - and says nothing while doing it.
        UpicEngine g;
        g.prepare (srD);
        const int sc0 = SelfTestAccess::scratchSamples (g);
        const int cb0 = SelfTestAccess::chanBufSamples (g);
        std::vector<float> sentinel (512, 0.25f);
        g.render (pg, 0.0, waves, envs, noSlots, sentinel.data(), nullptr, 512, 1.0f);
        int keptSent = 0;
        for (int i = 0; i < 512; ++i) if (sentinel[(size_t) i] == 0.25f) ++keptSent;
        const int taken = SelfTestAccess::activeVoiceCount (g);
        juce::AudioBuffer<float> off2 (2, 22050);
        off2.clear();
        g.renderPageOffline (opg, waves, envs, noSlots, off2, srD, 1.0f);
        double pk2 = 0.0;
        for (int i = 0; i < off2.getNumSamples(); ++i)
            pk2 = juce::jmax (pk2, (double) std::abs (off2.getSample (0, i)));
        check (sc0 == 0 && cb0 == 0 && keptSent == 512 && taken == 0 && pk2 > 0.01
                   && SelfTestAccess::scratchSamples (g) == 8192
                   && SelfTestAccess::chanBufSamples (g) == 17 * 8192,
               "U31 the defaulted prepare sizes nothing, and the offline pass survives only because the "
               "block loop prepares again",
               "prepare (44100.0) left scratch " + juce::String (sc0) + " and chanBuf " + juce::String (cb0)
                   + "; the refused call kept " + juce::String (keptSent) + " of 512 sentinels and took "
                   + juce::String (taken) + " slots; the offline pass peaks " + juce::String (pk2, 4)
                   + " and leaves " + juce::String (SelfTestAccess::scratchSamples (g)) + " / "
                   + juce::String (SelfTestAccess::chanBufSamples (g)));
    }

    // --- U32: a page drawn past the hour is folded onto the cap, and a folded-flat arc renders nothing ---
    // kMaxPageSeconds is 3600.0 (UpicConstants.h:52) and the codec never refuses a page for exceeding it: it clamps
    // the duration (PageCodec.h:163) and clamps every point's time one at a time (ArcCodec.h:181), so a drawing that
    // runs past the hour is folded onto its last instant. The fold can leave an arc whose first and last point share a
    // time, and UpicEngine.cpp:356 drops such an arc on the span test alone - the size gate at :353 and the overlap
    // test at :316 both let it through. Arc::scaleTime (Arc.h:302-304) clamps the same way and the app's time-scale
    // menu item calls it (MainComponent.cpp:2001), so an arc can be folded by the UI without any crafted file.
    {
        const double srU = 44100.0;
        const int blkU = 512;
        auto waves = upic::defaultWaveforms();
        auto envs = upic::defaultEnvelopes();
        const std::vector<upic::SampleSlot> noSlots;

        const auto folded = upic::pageFromVar (juce::JSON::parse (
            "{\"duration\":7200.0,\"arcs\":[{\"id\":3,\"points\":["
            "{\"t\":5000,\"f\":200},{\"t\":6000,\"f\":400},{\"t\":7000,\"f\":800}]}]}"));
        int atCap = 0;
        for (const auto& p : folded.arcs[0].points)
            if (p.t == upic::kMaxPageSeconds) ++atCap;
        const double foldedSpan = folded.arcs[0].endTime() - folded.arcs[0].startTime();
        check (folded.durationSec == upic::kMaxPageSeconds && atCap == 3 && foldedSpan == 0.0
                   && folded.arcs.size() == 1 && folded.arcs[0].points.size() == 3,
               "U32 a page drawn past the hour is folded onto the cap rather than refused",
               "duration 7200 -> " + juce::String (folded.durationSec, 1) + " s, " + juce::String (atCap)
                   + " of 3 point times stacked on the cap, drawn span 2000.0 -> arc span "
                   + juce::String (foldedSpan, 1) + ", the load returned a page rather than refusing it");

        // The folded page against the same arc that was never folded: same three frequencies, same codec call, and a
        // playhead put just below the cap so the folded arc DOES overlap the block. Then the span test is the only
        // gate left standing between the arc and the mix.
        const double phU = upic::kMaxPageSeconds - 0.001;
        const double blockEndU = phU + (double) blkU / srU;
        const bool sizeGate = folded.arcs[0].points.size() >= 2;
        const bool overlap = folded.arcs[0].endTime() > phU && folded.arcs[0].startTime() < blockEndU;
        const bool spanGate = folded.arcs[0].endTime() > folded.arcs[0].startTime();

        const auto whole = upic::pageFromVar (juce::JSON::parse (
            "{\"duration\":3600.0,\"arcs\":[{\"id\":3,\"points\":["
            "{\"t\":3599.0,\"f\":200},{\"t\":3599.5,\"f\":400},{\"t\":3600,\"f\":800}]}]}"));

        auto renderAt = [&] (const upic::Page& p, std::vector<float>& out)
        {
            UpicEngine e;
            e.prepare (srU, 8192);
            e.setOverloadGuardEnabled (false);
            std::fill (out.begin (), out.end (), 0.25f);
            e.render (p, phU, waves, envs, noSlots, out.data (), nullptr, blkU, 1.0f);
            return SelfTestAccess::activeVoiceCount (e);
        };

        std::vector<float> cut ((size_t) blkU, 0.0f), kept ((size_t) blkU, 0.0f);
        const int voicesCut = renderAt (folded, cut);
        const int voicesKept = renderAt (whole, kept);
        // The booked condition asked for a written zero. There is none: UpicEngine.cpp:664-672 ACCUMULATE into the
        // caller's buffer - `left[n] += tanh (scratch[n] * 0.6) * masterGain * 0.9f` - so an arc the span test drops
        // adds exactly 0.0f and whatever the caller left in place is still there when the block ends. Counting the
        // sentinels that survived is the only probe that separates this from a render that wrote silence.
        double peakCut = 0.0, peakKept = 0.0;
        int sentCut = 0, movedKept = 0;
        for (int i = 0; i < blkU; ++i)
        {
            if (cut[(size_t) i] == 0.25f) ++sentCut;
            if (kept[(size_t) i] != 0.25f) ++movedKept;
            peakCut = juce::jmax (peakCut, (double) std::abs (cut[(size_t) i]));
            peakKept = juce::jmax (peakKept, (double) std::abs (kept[(size_t) i]));
        }
        check (sizeGate && overlap && ! spanGate && sentCut == blkU && peakCut == 0.25 && voicesCut == 0
                   && movedKept > 0 && peakKept > 0.25,
               "U32 a folded-flat arc passes its overlap and size gates and is dropped by the span test",
               "playhead " + juce::String (phU, 3) + " to " + juce::String (blockEndU, 3)
                   + ": 3 points and overlapping, span 0.0 so UpicEngine.cpp:356 drops it - the block kept "
                   + juce::String (sentCut) + " of 512 sentinels at peak " + juce::String (peakCut, 6) + " and took "
                   + juce::String (voicesCut) + " voices, where the unfolded arc moved " + juce::String (movedKept)
                   + " of 512 to a peak of " + juce::String (peakKept, 6) + " on " + juce::String (voicesKept)
                   + " voices");

        upic::Page late; late.durationSec = 3600.0;
        upic::Arc la; la.id = 5; la.intensity = 1.0f;
        la.points = { { 1200.0, 220.0 }, { 1300.0, 275.0 }, { 1400.0, 330.0 },
                      { 1500.0, 385.0 }, { 1600.0, 440.0 } };
        late.arcs.push_back (la);
        upic::Arc& aug = late.arcs[0];
        aug.scaleTime (20.0);
        int capRun = 0, zeroPairs = 0;
        bool ordered = true;
        for (size_t i = 0; i < aug.points.size(); ++i)
        {
            if (aug.points[i].t == upic::kMaxPageSeconds) ++capRun;
            if (i > 0)
            {
                if (aug.points[i].t == aug.points[i - 1].t) ++zeroPairs;
                if (aug.points[i].t < aug.points[i - 1].t) ordered = false;
            }
        }
        check (capRun == 3 && zeroPairs == 2 && ordered && aug.points[0].t == 1200.0
                   && aug.points[1].t == 3200.0 && late.durationSec == 3600.0,
               "U32 augmenting a late arc stacks its tail on the cap and makes zero-length segments",
               "scaleTime (20.0) on a 400.0 s drawn span from t 1200: 1200 and 3200 kept, 5200 / 7200 / 9200 clamped "
               "to the cap - " + juce::String (capRun) + " points on 3600 in " + juce::String (zeroPairs)
                   + " equal-time pairs, order kept, the page's own duration unchanged at "
                   + juce::String (late.durationSec, 1));

        int reachable = 0, nonFinite = 0;
        bool hit[5] = { false, false, false, false, false };
        const double drawn[5] = { 220.0, 275.0, 330.0, 385.0, 440.0 };
        double bestMid = 1e9, bestLast = 1e9;
        for (int k = 0; k <= 10800; ++k)
        {
            const double t = 1000.0 + (double) k * 0.25;
            const double f = aug.freqAt (t);
            if (! std::isfinite (f)) { ++nonFinite; continue; }
            for (int j = 0; j < 5; ++j)
                if (std::abs (f - drawn[j]) / drawn[j] <= 1e-6) hit[j] = true;
            bestMid = juce::jmin (bestMid, std::abs (f - 330.0) / 330.0);
            bestLast = juce::jmin (bestLast, std::abs (f - 385.0) / 385.0);
        }
        for (int j = 0; j < 5; ++j)
            if (hit[j]) ++reachable;
        check (reachable == 3 && nonFinite == 0 && bestMid > 1e-6 && bestLast > 1e-2 && hit[2] == false
                   && hit[3] == false,
               "U32 the frequencies buried inside a stacked run are unreachable at any time",
               "10,801 reads of the folded arc over t 1000-3700 return 3 of its 5 control frequencies: 220 below its "
               "start, 275 at its knot, 440 at the cap (Arc.h:415 takes the last point), while 330 comes within "
                   + juce::String (bestMid, 8) + " relative and 385 within " + juce::String (bestLast, 6)
                   + ", and " + juce::String (nonFinite) + " reads were non-finite");
    }

    // --- U33: the page's rate is score per audio second, and the export asks for audio the page has not got ---
    // Page.h carries four clocks and one comment that names the wrong conservation law. rateAt (Page.h:170) is ds/da -
    // score seconds per audio second - and the map's own slope da/ds is its reciprocal; averageRate (:227)
    // measures the same quantity over a window, and its zero-length branch hands back rateAt, so the two branches
    // agree to the window's second-order term rather than disagreeing. Neither of them is what :168-169 promises: the
    // integral of rateAt over the page is the SCORE duration, while the audio a warped page needs is longer by a
    // factor. The three map functions clamp |warp| to 0.99 (:196, :205, :215) and rateAt clamps nothing, while both
    // of the app's gates stop at 0.9 (FrequencyInspector.h:134, PageCodec.h:232) - so the guard has 0.09 of slack
    // nothing in the app can reach, and an out-of-range warp is a model-only state where the two readings even lose
    // the same sign. Lastly the export's frame count is a ceil (UpicEngine.cpp:1495) and the playback chunk is a
    // floor (MainComponentAudio.cpp:1617), so one of the two paths can map past the end of its own page.
    {
        const double dU = 4.0, wU = 0.9, srU = 44100.0;
        auto wavesU = upic::defaultWaveforms();
        auto envsU = upic::defaultEnvelopes();
        const std::vector<upic::SampleSlot> noSlotsU;

        upic::Page clk; clk.durationSec = dU; clk.warp = wU;
        upic::Arc ca; ca.id = 7; ca.intensity = 1.0f;
        ca.points = { { 0.0, 300.0 }, { 4.0, 300.0 } };
        clk.arcs.push_back (ca);

        // Which way round is the rate? Read it three ways at three interior positions: the function, a short
        // averageRate window, and central differences of each of the two map directions.
        const double r08 = clk.rateAt (0.8), r20 = clk.rateAt (2.0), r32 = clk.rateAt (3.2);
        double maxRateErr = 0.0, maxSlopeErr = 0.0;
        double slope[3] = { 0.0, 0.0, 0.0 };
        const double probe[3] = { 0.8, 2.0, 3.2 };
        for (int k = 0; k < 3; ++k)
        {
            const double s = probe[k];
            const double a = clk.audioTimeAtScore (s);
            const double avg = clk.averageRate (s, 1.0e-4);
            const double dsda = (clk.scoreAtAudioTime (a + 1.0e-5) - clk.scoreAtAudioTime (a - 1.0e-5)) / 2.0e-5;
            const double dads = (clk.audioTimeAtScore (s + 1.0e-5) - clk.audioTimeAtScore (s - 1.0e-5)) / 2.0e-5;
            maxRateErr = juce::jmax (maxRateErr, std::abs (avg - clk.rateAt (s)));
            maxSlopeErr = juce::jmax (maxSlopeErr, std::abs (dsda * dads - 1.0));
            slope[k] = dads;
        }
        check (maxRateErr < 1.0e-3 && maxSlopeErr < 1.0e-3 && r20 == 1.0 && r08 < 1.0 && r32 > 1.0,
               "U33 the page's rate is score per audio second, the reciprocal of its own map",
               "rateAt reads " + juce::String (r08, 6) + " / " + juce::String (r20, 6) + " / "
                   + juce::String (r32, 6) + " at score 0.8 / 2.0 / 3.2 of a 4 s page warped 0.9, averageRate over "
                   + "1e-4 s of audio lands within " + juce::String (maxRateErr, 8) + " of it, and the map's own "
                   + "slope da/ds (" + juce::String (slope[0], 6) + " / " + juce::String (slope[1], 6) + " / "
                   + juce::String (slope[2], 6) + ") multiplies to 1 within " + juce::String (maxSlopeErr, 14)
                   + " - so Page.h:170's rate is score per audio second, not the other way round");

        // The conservation law the comment claims, measured: the integral of rateAt over the page.
        double integral = 0.0;
        const int steps = 100000;
        for (int i = 0; i < steps; ++i)
            integral += clk.rateAt (((double) i + 0.5) * dU / (double) steps) * (dU / (double) steps);
        const double audio = clk.audioDurationSec();
        check (std::abs (integral - dU) < 1.0e-9 && audio > dU && std::abs (audio - 6.543197731) < 1.0e-5
                   && std::abs (audio / integral - 1.635799) < 1.0e-5,
               "U33 a warped page conserves score time, not audio time",
               "the midpoint sum of rateAt across the page is " + juce::String (integral, 12) + " against a "
                   + "durationSec of " + juce::String (dU, 1) + ", while the same page needs "
                   + juce::String (audio, 6) + " s of audio (x" + juce::String (audio / integral, 6) + ") - "
                   + "Page.h:168-169 says the page still lasts as long, and it does, in score time only");

        // The clamp only one of the four functions is missing. Both app gates first, then the model-only state.
        const auto gated = upic::pageFromVar (juce::JSON::parse (
            "{\"duration\":4.0,\"warp\":3.0,\"arcs\":[]}"));
        upic::Page wild; wild.durationSec = dU; wild.warp = 1.5;
        const double wildRate = wild.rateAt (0.0);
        const double wildAudio = wild.audioDurationSec();
        const double wildAvg = wild.averageRate (0.0, 1.0e-4);
        check (gated.warp == upic::frequency_inspector::kMaxWarp
                   && upic::frequency_inspector::kMaxWarp < 0.99 && wildRate < 0.0 && wildAudio > 0.0
                   && wildAvg > 0.0 && std::abs (wildAudio - 10.693545) < 1.0e-4
                   && std::abs (wildAvg - 0.01) < 1.0e-4,
               "U33 rateAt is the only page clock that does not clamp its warp",
               "the slider stops at " + juce::String (upic::frequency_inspector::kMaxWarp, 2)
                   + " (FrequencyInspector.h:134) and a file reading of warp 3.0 comes back "
                   + juce::String (gated.warp, 2) + " (PageCodec.h:232), so the map's 0.99 clamp keeps 0.09 of slack "
                   + "nothing in the app can reach; on a hand-built warp of 1.5 rateAt (0) is "
                   + juce::String (wildRate, 4) + " while the same page's audio length is "
                   + juce::String (wildAudio, 4) + " s and averageRate over 1e-4 s is "
                   + juce::String (wildAvg, 6) + " - one function, two branches, opposite signs");

        // The export asks for ceil frames; the playback path asks for a floor of what is left. Both measured here.
        UpicEngine eU;
        const int framesU = (int) std::ceil (audio * srU);
        int blocksU = 0, lastNU = 0, summedU = 0;
        const bool okU = eU.renderPageBlocks (clk, wavesU, envsU, noSlotsU, nullptr, nullptr, srU, 0.8f,
            framesU,
            [&] (const juce::AudioBuffer<float>&, int n) { ++blocksU; lastNU = n; summedU += n; return true; });
        const double pastEnd = clk.scoreAtAudioTime ((double) framesU / srU) - dU;
        const double ceilAdded = (double) framesU - audio * srU;
        const double a0rt = clk.audioTimeAtScore (0.0);
        const int chunkRt = (int) std::floor ((audio - a0rt) * srU);
        const double a1rt = a0rt + (double) chunkRt / srU;
        check (okU && summedU == framesU && blocksU == 564 && lastNU == 300 && pastEnd > 0.0 && pastEnd < 1.0e-3
                   && ceilAdded > 0.0 && ceilAdded < 1.0 && a1rt <= audio,
               "U33 the export's last block outlasts the page by the frame the ceil added",
               juce::String (framesU) + " frames over " + juce::String (blocksU) + " blocks of 512 (last "
                   + juce::String (lastNU) + ") sum exactly to the ceil at UpicEngine.cpp:1495; the ceil itself adds "
                   + juce::String (ceilAdded, 3) + " of a sample, and mapping that much audio back through the page "
                   + "lands " + juce::String (pastEnd, 7) + " s of score past durationSec because scoreAtAudioTime "
                   + "clamps its warp at :205 and its result nowhere; the playback path floors instead "
                   + "(MainComponentAudio.cpp:1617) and reaches " + juce::String (a1rt, 9) + " of the page's "
                   + juce::String (audio, 9) + " s");
    }

    // U35: the five page clocks do not agree on what "no warp" means. rateAt (Page.h:172) tests the warp against
    // exactly zero; audioDurationSec (:195), scoreAtAudioTime (:204), audioTimeAtScore (:214) and averageRate (:230)
    // each test |warp| < 1.0e-6. Between those two tests is a band a file can name: a page whose rate ramps from
    // 1 - w to 1 + w and whose maps are the identity. The only place the app crosses from averageRate to rateAt is
    // that zero-window branch, and the transport's window is chunk * rate / sr (MainComponentAudio.cpp:1625) with
    // chunk floored at 1 (:1618) and |rate| floored at the jog's 0.05 (MainComponentMidi.cpp:358) - so it is never
    // zero, and it is negative exactly when the page runs backwards, which is the case the branch's own comment
    // names (:221-222) and no row had ever fed.
    {
        const double dU5 = 4.0, srU5 = 44100.0;
        const double probeU5[3] = { 0.8, 2.0, 3.2 };
        const double smallestU5 = 0.05 * 1.0 / srU5;   // chunk 1 at the jog's floor: the narrowest live window
        const double blockU5 = 512.0 / srU5;           // one full callback at playRate 1

        // The band, measured: one page at a warp inside it, and one at the strict test's far side.
        upic::Page dz; dz.durationSec = dU5; dz.warp = 5.0e-7;
        const double dzR0 = dz.rateAt (0.0), dzR1 = dz.rateAt (dU5);
        const bool dzMapsIdle = dz.audioDurationSec() == dU5 && dz.audioTimeAtScore (1.5) == 1.5
                                    && dz.scoreAtAudioTime (1.5) == 1.5 && dz.averageRate (2.0, 1.0e-4) == 1.0;
        upic::Page edge; edge.durationSec = dU5; edge.warp = 1.0e-6;
        const double edgeDev = std::abs (edge.audioTimeAtScore (2.0) - 2.0);
        const double edgeAudio = edge.audioDurationSec();
        const double edgeRateDev = std::abs (edge.rateAt (0.0) - (1.0 - 1.0e-6));
        check (std::abs (dzR0 - (1.0 - 5.0e-7)) < 1.0e-12 && std::abs (dzR1 - (1.0 + 5.0e-7)) < 1.0e-12
                   && dzMapsIdle && edgeDev > 1.0e-8 && edgeDev < 1.0e-4 && edgeRateDev < 1.0e-12,
               "U35 the four time maps call a warp of 5e-7 no warp and rateAt does not",
               "a 4 s page at warp 0.0000005 has rateAt " + juce::String (dzR0, 9) + " at score 0 and "
                   + juce::String (dzR1, 9) + " at score 4, while the same page's audioDurationSec is "
                   + juce::String (dz.audioDurationSec(), 9) + ", its audioTimeAtScore (1.5) and scoreAtAudioTime "
                   + "(1.5) return their arguments unchanged, and its averageRate over 1e-4 s of audio is "
                   + juce::String (dz.averageRate (2.0, 1.0e-4), 9) + ". At the strict test's far side - warp "
                   + "0.000001, where |warp| < 1.0e-6 is false - audioTimeAtScore (2.0) moves off the identity by "
                   + juce::String (edgeDev, 12) + " s while rateAt (0) still reads " + juce::String (edge.rateAt (0.0), 9)
                   + " and audioDurationSec measures " + juce::String (edgeAudio, 12) + ". Four clocks test "
                   + "|warp| < 1e-6 (Page.h:195, :204, :214, :230) and one tests warp == 0.0 (:172), so every warp in "
                   + "(0, 1e-6) is a page that states a ramping rate and never uses it");

        // The branch that hands the point rate over, and the window the app can actually bring to the door.
        upic::Page hot; hot.durationSec = dU5; hot.warp = 0.9;
        bool branchEq = true;
        double smallestGap[3] = { 0.0, 0.0, 0.0 };
        for (int k = 0; k < 3; ++k)
        {
            const double s = probeU5[k];
            branchEq = branchEq && hot.averageRate (s, 0.0) == hot.rateAt (s);
            smallestGap[k] = hot.averageRate (s, smallestU5) - hot.rateAt (s);
        }
        check (branchEq && smallestGap[0] > 0.0 && smallestGap[0] < 1.0e-6 && smallestGap[1] > 0.0
                   && smallestGap[1] < 1.0e-6 && smallestGap[2] > 0.0 && smallestGap[2] < 1.0e-6,
               "U35 nothing in the app reads the page's point rate, because the branch that hands it over cannot fire",
               "averageRate (s, 0.0) returns rateAt (s) at Page.h:229 and equals it bit for bit at score "
                   + juce::String (probeU5[0], 1) + " / " + juce::String (probeU5[1], 1) + " / "
                   + juce::String (probeU5[2], 1) + " of a page warped 0.9 (" + juce::String (hot.rateAt (probeU5[0]), 6)
                   + " / " + juce::String (hot.rateAt (probeU5[1]), 6) + " / " + juce::String (hot.rateAt (probeU5[2]), 6)
                   + "). The narrowest window the transport can hand it is one sample at the jog's floor: "
                   + juce::String (smallestU5, 12) + " s, where the same call is off rateAt by "
                   + juce::String (smallestGap[0], 12) + " / " + juce::String (smallestGap[1], 12) + " / "
                   + juce::String (smallestGap[2], 12) + " - a limit, not a path. grep over Source/ finds rateAt "
                   + "called from Page.h:229 and from the selftests only, so the branch is the app's only route to "
                   + "the point rate and its condition (audioSec == 0.0) is unreachable from a running transport");

        // The backwards block, which is the live case the branch's own comment names.
        double fwdU5[3] = { 0.0, 0.0, 0.0 }, bwdU5[3] = { 0.0, 0.0, 0.0 };
        for (int k = 0; k < 3; ++k)
        {
            fwdU5[k] = hot.averageRate (probeU5[k], blockU5);
            bwdU5[k] = hot.averageRate (probeU5[k], -blockU5);
        }
        const double backScore = hot.scoreAtAudioTime (hot.audioTimeAtScore (0.0) - blockU5);
        const double offEndRate = hot.rateAt (-1.0);
        check (bwdU5[0] > 0.0 && bwdU5[1] > 0.0 && bwdU5[2] > 0.0
                   && bwdU5[0] < hot.rateAt (probeU5[0]) && hot.rateAt (probeU5[0]) < fwdU5[0]
                   && bwdU5[1] < hot.rateAt (probeU5[1]) && hot.rateAt (probeU5[1]) < fwdU5[1]
                   && bwdU5[2] < hot.rateAt (probeU5[2]) && hot.rateAt (probeU5[2]) < fwdU5[2]
                   && fwdU5[0] - bwdU5[0] > 1.0e-4 && fwdU5[2] - bwdU5[2] < 1.0e-1 && backScore < 0.0
                   && offEndRate == hot.rateAt (0.0),
               "U35 a reversed block asks for the average of a window the forward transport never uses",
               "a block of 512 samples is " + juce::String (blockU5, 10) + " s of audio at rate 1, and "
                   + "MainComponentAudio.cpp:1625 gives it a negative sign when the page runs backwards. Over +w the "
                   + "average is " + juce::String (fwdU5[0], 6) + " / " + juce::String (fwdU5[1], 6) + " / "
                   + juce::String (fwdU5[2], 6) + " and over -w it is " + juce::String (bwdU5[0], 6) + " / "
                   + juce::String (bwdU5[1], 6) + " / " + juce::String (bwdU5[2], 6) + " at those three score "
                   + "positions - the backward average is the smaller at every one, straddling rateAt as a rate that "
                   + "rises with the score position predicts, and the pair is "
                   + juce::String (fwdU5[1] - bwdU5[1], 6) + " wide at the page's middle. The two clocks also "
                   + "disagree about being off the page: one block of audio before the start maps back to score "
                   + juce::String (backScore, 9) + " because scoreAtAudioTime clamps its warp and not its result "
                   + "(:206), while rateAt (-1.0) returns " + juce::String (offEndRate, 6) + ", the value at score 0, "
                   + "because :173 clamps its argument first");

        // The same band, arriving from a file rather than from a hand-built page.
        const auto dead = upic::pageFromVar (juce::JSON::parse (
            "{\"duration\":4.0,\"warp\":0.0000005,\"arcs\":[]}"));
        const auto written = upic::pageToVar (dead);
        const int framesDead = (int) std::ceil (dead.audioDurationSec() * srU5);
        const int framesScore = (int) std::ceil (dead.durationSec * srU5);
        check (std::abs (dead.warp - 5.0e-7) < 1.0e-15 && dead.durationSec == dU5 && written.hasProperty ("warp")
                   && dead.audioDurationSec() == dU5 && framesDead == 176400 && framesDead == framesScore
                   && std::abs (dead.rateAt (0.0) - 0.9999995) < 1.0e-12
                   && std::abs (dead.rateAt (dU5) - 1.0000005) < 1.0e-12 && dead.averageRate (2.0, blockU5) == 1.0,
               "U35 a file can name a warp inside the dead zone, and its export is the score's length while its rate "
                   "is not 1",
               "PageCodec.h:232 reads warp through a finite clamp to +-0.9 and :101 writes it back whenever it is not "
                   "exactly zero, so {\"duration\":4.0,\"warp\":0.0000005} decodes to warp "
                   + juce::String (dead.warp, 9) + " on a page of " + juce::String (dead.durationSec, 1)
                   + " s and re-serialises with the property present. That page's audioDurationSec is exactly "
                   + juce::String (dead.audioDurationSec(), 9) + " s, so an export of it is " + juce::String (framesDead)
                   + " frames - the same count the unwarped score of the same length gets - while averageRate over the "
                   + "transport's own block window returns " + juce::String (dead.averageRate (2.0, blockU5), 9)
                   + " and rateAt says " + juce::String (dead.rateAt (0.0), 9) + " and "
                   + juce::String (dead.rateAt (dU5), 9) + " at its two ends. A file on disk can put both answers in "
                   + "the same piece, and no row before this one had asked what the export does with it");
    }

    // U36: op 106 of the transform strip runs Arc::retrograde (MainComponent.cpp:2000), which mirrors every point about
    // the arc's own centre and then reverses the vector (Arc.h:283-290). The comment above it says "It is its own
    // inverse." In binary64 that holds only when each p.t - centre is exact as well, so a drawn arc either comes back to
    // its stored bits or sits a representable neighbour away for good. The mirror maps the far end onto the near slot,
    // so what always inverts is the values and not the clock - and at a staircase corner, where two points share a time
    // and the codec says their order is the direction of the jump (ArcCodec.h:186-188), the arc changes what it sounds
    // at that instant while moving nothing at all.
    {
        auto mkArcU6 = [] (std::initializer_list<std::pair<double, double>> tf)
        {
            upic::Arc a;
            for (const auto& q : tf)
            {
                upic::ArcPoint p;
                p.t = q.first; p.freq = q.second; p.i = 1.0f;
                a.points.push_back (p);
            }
            return a;
        };
        auto bitsU6 = [] (double v) { juce::uint64 b = 0; std::memcpy (&b, &v, sizeof (b)); return b; };
        auto driftU6 = [] (const upic::Arc& x, const upic::Arc& y)   // widest per-slot time move, in seconds
        {
            double d = 0.0;
            for (size_t k = 0; k < x.points.size() && k < y.points.size(); ++k)
                d = jmax (d, std::abs (x.points[k].t - y.points[k].t));
            return d;
        };
        auto ulpsU6 = [&bitsU6] (const upic::Arc& x, const upic::Arc& y)   // ... and in representable neighbours
        {
            int d = 0;
            for (size_t k = 0; k < x.points.size() && k < y.points.size(); ++k)
            {
                const juce::uint64 a = bitsU6 (x.points[k].t), b = bitsU6 (y.points[k].t);
                d = jmax (d, (int) (a > b ? a - b : b - a));
            }
            return d;
        };
        auto timesHoldU6 = [&bitsU6] (const upic::Arc& x, const upic::Arc& y)
        {
            if (x.points.size() != y.points.size()) return false;
            for (size_t k = 0; k < x.points.size(); ++k)
                if (bitsU6 (x.points[k].t) != bitsU6 (y.points[k].t)) return false;
            return true;
        };
        auto samePtsU6 = [] (const upic::Arc& x, const upic::Arc& y)
        {
            if (x.points.size() != y.points.size()) return false;
            for (size_t k = 0; k < x.points.size(); ++k)
                if (! (x.points[k] == y.points[k])) return false;
            return true;
        };
        auto inPageU6 = [] (const upic::Arc& a)
        {
            for (const auto& p : a.points)
                if (! (p.t >= 0.0 && p.t <= 3600.0)) return false;
            return true;
        };

        // One pass, two fixtures whose centres are both exactly representable. Only the dyadic one comes home.
        upic::Arc eU6 = mkArcU6 ({ { 0.5, 300.0 }, { 2.0, 600.0 } });
        const double ceU6 = (eU6.points.front().t + eU6.points.back().t) * 0.5;
        upic::Arc eR = eU6; eR.retrograde();
        upic::Arc hU6 = mkArcU6 ({ { 1.0 / 3.0, 333.0 }, { 2.0 / 3.0, 555.0 } });
        const double chU6 = (hU6.points.front().t + hU6.points.back().t) * 0.5;
        upic::Arc hR = hU6; hR.retrograde();
        check (driftU6 (eU6, eR) == 0.0 && ulpsU6 (eU6, eR) == 0 && eR.points[0].freq == 600.0
                   && eR.points[1].freq == 300.0 && chU6 == 0.5 && driftU6 (hU6, hR) > 0.0
                   && driftU6 (hU6, hR) < 1.0e-15 && ulpsU6 (hU6, hR) == 1 && hR.points[0].freq == 555.0
                   && hR.points[1].freq == 333.0,
               "U36 the retrograde mirrors an arc about its own centre and the mirror holds only when the offsets from it are exact",
               "the dyadic arc (0.5, 2.0) mirrors about " + juce::String (ceU6, 3) + " and keeps both times bit for bit "
                   "- drift " + juce::String (driftU6 (eU6, eR), 17) + ", " + juce::String (ulpsU6 (eU6, eR))
                   + " neighbours moved - while the same two-point shape drawn at thirds mirrors about "
                   + juce::String (chU6, 17) + ", an exactly representable centre, and leaves "
                   + juce::String (hR.points[1].t, 16) + " where " + juce::String (hU6.points[1].t, 16)
                   + " was stored: " + juce::String (driftU6 (hU6, hR), 17) + " s and "
                   + juce::String (ulpsU6 (hU6, hR)) + " neighbour. A representable centre is not enough, because the "
                     "arithmetic is centre - (p.t - centre) and 1/3 - 0.5 is not exact either. Both arcs put the far "
                     "pitch in the near slot, so a two-point retrograde is never the identity while the two pitches "
                     "differ, whatever the times do.");

        // Two passes: the tenth arc never returns and never wanders; the arc near the page's end alternates.
        upic::Arc oU6 = mkArcU6 ({ { 0.1, 300.0 }, { 0.3, 600.0 } });
        upic::Arc o1 = oU6; o1.retrograde();
        upic::Arc o2 = o1;  o2.retrograde();
        upic::Arc o3 = o2;  o3.retrograde();
        upic::Arc o4 = o3;  o4.retrograde();
        upic::Arc zU6 = mkArcU6 ({ { 1800.0, 300.0 }, { 1800.0001, 600.0 } });
        upic::Arc z1 = zU6; z1.retrograde();
        upic::Arc z2 = z1;  z2.retrograde();
        const double odU6 = driftU6 (oU6, o1);
        check (odU6 > 0.0 && bitsU6 (odU6) == bitsU6 (driftU6 (oU6, o2))
                   && bitsU6 (odU6) == bitsU6 (driftU6 (oU6, o3)) && bitsU6 (odU6) == bitsU6 (driftU6 (oU6, o4))
                   && ulpsU6 (oU6, o1) == 2 && bitsU6 (o2.points[0].t) != bitsU6 (oU6.points[0].t)
                   && o2.points[0].freq == 300.0 && o2.points[1].freq == 600.0 && ulpsU6 (zU6, z1) == 1
                   && driftU6 (zU6, z1) > 0.0 && driftU6 (zU6, z2) == 0.0 && timesHoldU6 (zU6, z2)
                   && inPageU6 (o1) && inPageU6 (o4) && inPageU6 (z1),
               "U36 two retrogrades return some arcs to their stored bits and leave others a neighbour away for good",
               "the arc (0.1, 0.3) is " + juce::String (odU6, 17) + " s off its stored times after one retrograde - "
                   + juce::String (ulpsU6 (oU6, o1)) + " neighbours at 0.1 and one at 0.3 - and the same figure after "
                   "two, three and four, so it neither returns nor wanders. Its pitches are home by the second pass ("
                   + juce::String (o2.points[0].freq, 1) + " then " + juce::String (o2.points[1].freq, 1)
                   + ") while its times are not: " + juce::String (o2.points[0].t, 17) + " and "
                   + juce::String (o2.points[1].t, 17) + ", a span of "
                   + juce::String (o2.points[1].t - o2.points[0].t, 17) + " against "
                   + juce::String (oU6.points[1].t - oU6.points[0].t, 17) + " stored. The arc at the page's far end "
                   "moves " + juce::String (driftU6 (zU6, z1), 17) + " s - " + juce::String (ulpsU6 (zU6, z1))
                   + " neighbour - at every odd application and " + juce::String (driftU6 (zU6, z2), 17)
                   + " at every even one, so reversing it twice is a state the app alternates between rather than a way "
                     "back. No time in either arc reaches 0 or 3600, so the clamp at Arc.h:289 causes none of this.");

        // The clock over the value: a grid arc keeps its times and its centre pitch and trades only its ends.
        upic::Arc sU6 = mkArcU6 ({ { 0.0, 200.0 }, { 0.2, 400.0 }, { 0.4, 800.0 } });
        upic::Arc sR = sU6; sR.retrograde();
        const double midB = sU6.freqAt (0.2), midA = sR.freqAt (0.2);
        upic::Arc nU6;
        nU6.retrograde();
        upic::Arc pU6 = mkArcU6 ({ { 3.0, 500.0 } });
        const double ptU6 = pU6.points[0].t, pfU6 = pU6.points[0].freq;
        pU6.retrograde();
        check (timesHoldU6 (sU6, sR) && ulpsU6 (sU6, sR) == 0 && bitsU6 (midB) == bitsU6 (midA)
                   && sR.points[0].freq == 800.0 && sR.points[1].freq == 400.0 && sR.points[2].freq == 200.0
                   && sU6.freqAt (0.0) == 200.0 && sU6.freqAt (0.4) == 800.0 && sR.freqAt (0.0) == 800.0
                   && sR.freqAt (0.4) == 200.0 && sR.points[1].t == sU6.points[1].t && nU6.points.size() == 0
                   && pU6.points.size() == 1 && pU6.points[0].t == ptU6 && pU6.points[0].freq == pfU6,
               "U36 the reversal moves no clock and inverts the contour, and the arc's own centre time is fixed by it",
               "three points on the app's own 0.1 s grid keep all three times bit for bit ("
                   + juce::String (sR.points[0].t, 17) + ", " + juce::String (sR.points[1].t, 17) + ", "
                   + juce::String (sR.points[2].t, 17) + " - " + juce::String (ulpsU6 (sU6, sR))
                   + " neighbours moved) and reverse their three pitches, so the line's shape flips inside a span that "
                     "does not move. freqAt at the centre time is " + juce::String (midB, 14) + " before and "
                   + juce::String (midA, 14) + " after, the same bits and not a close pair, because the mirror fixes "
                   "that time and the two ends trade places: " + juce::String (sU6.freqAt (0.0), 1) + " and "
                   + juce::String (sU6.freqAt (0.4), 1) + " at the ends become " + juce::String (sR.freqAt (0.0), 1)
                   + " and " + juce::String (sR.freqAt (0.4), 1) + ". An arc of no points and an arc of one come back "
                     "untouched, sizes " + juce::String ((int) nU6.points.size()) + " and "
                   + juce::String ((int) pU6.points.size()) + ", so the guard at Arc.h:284 is the only thing that keeps "
                     "those shapes still. transformPage counts a visited arc as a changed one (MainComponent.cpp:2004) "
                     "without looking at what its switch did, so op 106 over a page of one-point arcs opens the "
                     "revision \"Transform the page\" (:1985) and marks the model dirty for nothing; that clause is "
                     "read at the line and not measured here. The reason booked for declining it was false, and U42 found it: a "
                     "MainComponent row prints in both build shapes (gate108: SelfTestFiles.cpp:308 prints one "
                     "undo step row in each sheet), so the clause was measurable and was simply not booked.");

        // The corner: no time moves, the order does, and the pitch heard at that instant goes with it.
        upic::Arc dU6 = mkArcU6 ({ { 1.0, 440.0 }, { 1.0, 880.0 } });
        upic::Arc dR = dU6; dR.retrograde();
        const double tdB = dU6.freqAt (1.0), tdA = dR.freqAt (1.0);
        upic::Arc cU6 = mkArcU6 ({ { 0.0, 220.0 }, { 1.0, 440.0 }, { 1.0, 880.0 }, { 2.0, 220.0 } });
        upic::Arc cR = cU6; cR.retrograde();
        const double cnB = cU6.freqAt (1.0), cnA = cR.freqAt (1.0);
        upic::Arc cBack = upic::arcFromVar (upic::arcToVar (cR));
        check (timesHoldU6 (dU6, dR) && ulpsU6 (dU6, dR) == 0 && dR.points[0].freq == 880.0 && tdB == 440.0
                   && tdA == 880.0 && timesHoldU6 (cU6, cR) && ulpsU6 (cU6, cR) == 0
                   && bitsU6 (cnB) != bitsU6 (cnA) && std::abs (cnA - 880.0) < 880.0e-9 && samePtsU6 (cBack, cR),
               "U36 a staircase corner keeps every time bit for bit and still sounds a different pitch there",
               "the tied pair keeps both times (" + juce::String (dR.points[0].t, 17) + " and "
                   + juce::String (dR.points[1].t, 17) + ", " + juce::String (ulpsU6 (dU6, dR))
                   + " neighbours moved) and only the order of the two points changes, so freqAt (1.0) reads "
                   + juce::String (tdB, 1) + " before and " + juce::String (tdA, 1) + " after - the stored endpoint "
                     "itself, because Arc.h:407 answers from the front once the reversed list opens at the other pitch "
                     "and UpicMath.h:70-76 resolves a tie to the earlier of the equal points. Which of two points "
                     "shares an instant is therefore audible state. The staircase (0, 1, 1, 2) moves none of its four "
                     "times and its corner pitch at t = 1 goes from " + juce::String (cnB, 13) + " to "
                   + juce::String (cnA, 13) + " - a neighbour above 880, arriving through pow and log2, so the row "
                     "asserts the two bits differ and bounds the second by 880 to within 880e-9 rather than calling it "
                     "880. arcToVar and arcFromVar hand the reversed staircase back point for point, because "
                     "ArcCodec.h:188 is a stable_sort on x.t < y.t and equal keys keep the written order "
                     "(ArcCodec.h:186-187): a tie's order survives a file.");
    }


    // U37: U36's second open item asks whether the bit the mirror moved survives a file. It goes through
    // upic::arcToVar, juce::JSON::toString, juce::JSON::parse and upic::arcFromVar, so it is the same shape in both
    // builds. JSON writes a double as serialiseDouble (d, opt.getMaxDecimalPlaces()) (juce_JSON.cpp:506) and
    // FormatOptions::maxDecimalPlaces defaults to 15 (juce_JSON.h:167), which bypasses the digit ladder inside
    // serialiseDouble (juce_String.cpp:2288-2289) and prints every finite non-integral double at fifteen fixed places
    // before reduceLengthOfFloatString trims the zeros (:2316). A fifteen-place step is 1e-15, so whether a one-bit
    // motion reaches the text depends on ULP(x) against that step, not on the arc and not on the operation - and the
    // reader normalises to nineteen significant digits and calls _strtod_l (juce_CharacterFunctions.h:407-410), so it
    // rounds correctly rather than approximately. Three arcs U36 already produced give three different answers.
    // Two entry points read that text back and they are not the same: JSON::parse goes to parseObjectOrArray, which
    // throws "Expected '{' or '['" on a bare number (juce_JSON.cpp:576 and :88) and leaves a void var that casts to
    // 0.0, while JSON::fromString goes to parseAny (:555 and :216) and runs the scanner the file's own numbers use
    // (:270). juce_JSON.h:66 says to use fromString for a primitive. Rows one to three read through fromString;
    // row five prints the difference, because the first gate100 was red on exactly this.
    {
        auto mkArcU7 = [] (std::initializer_list<std::pair<double, double>> tf)
        {
            upic::Arc a;
            for (const auto& q : tf)
            {
                upic::ArcPoint p;
                p.t = q.first; p.freq = q.second; p.i = 1.0f;
                a.points.push_back (p);
            }
            return a;
        };
        auto bitsU7 = [] (double v) { juce::uint64 b = 0; std::memcpy (&b, &v, sizeof (b)); return b; };
        auto stepsU7 = [&bitsU7] (double a, double b)   // representable neighbours between two values
        {
            const juce::uint64 x = bitsU7 (a), y = bitsU7 (b);
            return (int) (y > x ? y - x : x - y);
        };
        auto writeU7 = [] (double v) { return juce::JSON::toString (juce::var (v)); };
        auto readU7 = [] (const juce::String& s) { return static_cast<double> (juce::JSON::fromString (s)); };
        auto thruFileU7 = [] (const upic::Arc& a)
        {
            return upic::arcFromVar (juce::JSON::parse (juce::JSON::toString (upic::arcToVar (a))));
        };
        auto timesHoldU7 = [&bitsU7] (const upic::Arc& x, const upic::Arc& y)
        {
            if (x.points.size() != y.points.size()) return false;
            for (size_t k = 0; k < x.points.size(); ++k)
                if (bitsU7 (x.points[k].t) != bitsU7 (y.points[k].t)) return false;
            return true;
        };

        // One: the thirds arc. The mirror moved slot 1 by one neighbour; the file writes both of them as the same
        // decimal and that decimal is a third value sitting above both, which it then stays.
        upic::Arc hU7 = mkArcU7 ({ { 1.0 / 3.0, 333.0 }, { 2.0 / 3.0, 555.0 } });
        upic::Arc hR = hU7; hR.retrograde();
        const double hsU7 = hU7.points[1].t, hdU7 = hR.points[1].t;
        const juce::String htU7 = writeU7 (hsU7), hxU7 = writeU7 (hdU7);
        const double hbU7 = readU7 (htU7);
        check (stepsU7 (hsU7, hdU7) == 1 && htU7 == hxU7 && hbU7 != hsU7 && hbU7 != hdU7
                   && hbU7 > hdU7 && stepsU7 (hsU7, hbU7) == 3 && stepsU7 (hdU7, hbU7) == 2
                   && writeU7 (hbU7) == htU7 && readU7 (writeU7 (hbU7)) == hbU7,
               "U37 a piece file writes two neighbouring times as one decimal and reads it back as a third value above both",
               "the retrograde of the thirds arc leaves slot 1 one neighbour up - " + juce::String (bitsU7 (hdU7) - bitsU7 (hsU7))
                   + " step, " + juce::String (hdU7 - hsU7, 20) + " s - and the file writes the stored "
                   + juce::String (hsU7, 17) + " and the drifted " + juce::String (hdU7, 17)
                   + " as the one text \"" + htU7 + "\", so the two are no longer distinguishable. Reading that text back "
                   "gives " + juce::String (hbU7, 17) + ", which is neither: " + juce::String (stepsU7 (hsU7, hbU7))
                   + " neighbours above the stored value and " + juce::String (stepsU7 (hdU7, hbU7))
                   + " above the drift, because the print step is 1e-15 and an ulp here is "
                   + juce::String (hdU7 - hsU7, 20)
                   + " s, so the text is coarser than the bits it carries. Writing the value it read gives \""
                   + writeU7 (hbU7) + "\" again, so the snap happens once and then holds.");

        // Two: the tenth-of-a-second arc. The same map collapses a pair two neighbours apart, but here the decimal it
        // collapses them onto is the stored value's own, so the file undoes U36's drift instead of keeping it.
        upic::Arc oU7 = mkArcU7 ({ { 0.1, 300.0 }, { 0.3, 600.0 } });
        upic::Arc oR = oU7; oR.retrograde();
        const double osU7 = oU7.points[0].t, odU7 = oR.points[0].t;
        const juce::String otU7 = writeU7 (osU7), oxU7 = writeU7 (odU7);
        check (stepsU7 (osU7, odU7) == 2 && otU7 == oxU7 && readU7 (oxU7) == osU7
                   && odU7 - osU7 < 1.0e-15 && ! otU7.contains ("00000") && otU7.containsChar ('.'),
               "U37 another pair of neighbours writes as one decimal too and reads back home, so this file repairs what it collapsed",
               "slot 0 of the retrograde of (0.1, 0.3) is " + juce::String (odU7 - osU7, 20)
                   + " s above its stored value - " + juce::String (stepsU7 (osU7, odU7))
                   + " neighbours - and both write as \"" + otU7 + "\", so the collapse is the same as the thirds arc's. It "
                   "lands differently: reading \"" + oxU7 + "\" back gives " + juce::String (readU7 (oxU7), 20)
                   + ", the stored bits again, because the fifteen-place text of 0.1 trims its zeros and the decimal left "
                   "over is the one 0.1 is nearest to. An undo on the save button: the drift U36 booked for this arc does "
                   "not survive writing the piece, so the same op 106 that moved it is erased by a save and a load.");

        // Three: the far end of the page. The same one-neighbour motion is coarser than the print step at this
        // magnitude, so both texts stay distinct and each parses back to its own bits - the drift survives here.
        upic::Arc zU7 = mkArcU7 ({ { 1800.0, 300.0 }, { 1800.0001, 600.0 } });
        upic::Arc zR = zU7; zR.retrograde();
        const double zsU7 = zU7.points[1].t, zdU7 = zR.points[1].t;
        const juce::String ztU7 = writeU7 (zsU7), zxU7 = writeU7 (zdU7);
        upic::Arc zF = thruFileU7 (zR);
        check (stepsU7 (zsU7, zdU7) == 1 && ztU7 != zxU7 && readU7 (ztU7) == zsU7 && readU7 (zxU7) == zdU7
                   && zdU7 - zsU7 > 1.0e-15 && timesHoldU7 (zF, zR) && osU7 != odU7 && odU7 - osU7 < 1.0e-15,
               "U37 the same one-neighbour drift survives the file at one magnitude and is erased at another, and the cut is the fifteenth decimal",
               "at 1800 s one neighbour is " + juce::String (zdU7 - zsU7, 20)
                   + " s, which is coarser than the 1e-15 print step, so the stored time writes \"" + ztU7 + "\" and the "
                   "drifted one \"" + zxU7 + "\", two texts that parse back to their own bits: "
                   + juce::String (readU7 (ztU7), 20) + " and " + juce::String (readU7 (zxU7), 20)
                   + ", and a whole arc sent through toString and parse keeps its time "
                   + juce::String (zF.points[1].t, 20) + " against the drifted " + juce::String (zdU7, 20) + " s"
                   + ". At 0.1 s the same single step is " + juce::String (odU7 - osU7, 20)
                   + " s, finer than the step, and it vanishes; at 2/3 s it is finer still and the text itself is the "
                   "wrong number. The cut between the three is the size of an ulp against 1e-15, so the file keeps a "
                   "drift at one end of the page and loses it at the other, and a save re-quantises every time in the "
                   "piece to the decimal grid whether or not anything moved it.");

        // Four: the corner. Both times are integral so they take the one-decimal branch, the keys stay equal, and the
        // order the reversed list was written in is what the loaded arc reads - the tie's audible answer is stored.
        upic::Arc dU7 = mkArcU7 ({ { 1.0, 440.0 }, { 1.0, 880.0 } });
        upic::Arc dR = dU7; dR.retrograde();
        upic::Arc dF = thruFileU7 (dR);
        upic::Arc sF = thruFileU7 (dU7);
        const juce::String dtU7 = writeU7 (dR.points[0].t);
        check (dtU7 == writeU7 (dR.points[1].t) && dF.points.size() == 2 && dF.points[0].freq == 880.0
                   && dF.points[1].freq == 440.0 && dF.points[0].t == 1.0 && dF.points[1].t == 1.0
                   && dF.freqAt (1.0) == 880.0 && sF.freqAt (1.0) == 440.0,
               "U37 a shared instant crosses the file with its order, so which point is first is stored and not remembered",
               "both tied times write as the one text \"" + dtU7
                   + "\", because an exactly integral double takes the one-decimal branch at juce_String.cpp:2283 rather "
                   "than the fifteen-place one, so the keys stay equal through the round trip. ArcCodec.h:188 is a "
                   "stable_sort on x.t < y.t, so equal keys keep the order the text lists them in, and the loaded arc "
                   "reads " + juce::String (dF.points[0].freq, 1) + " then " + juce::String (dF.points[1].freq, 1)
                   + " where the stored order loads as " + juce::String (sF.points[0].freq, 1) + " then "
                   + juce::String (sF.points[1].freq, 1) + ". freqAt (1.0) answers " + juce::String (dF.freqAt (1.0), 1)
                   + " for the saved retrograde and " + juce::String (sF.freqAt (1.0), 1)
                   + " for the saved original, so U36's corner - no time moved, a different pitch sounds - is not an "
                     "accident of memory order that a save resets. It is in the file, and reopening the piece plays the "
                     "same wrong note.");

        // Five: the trap this block fell into. The file writes a time as a decimal and that decimal, on its own, is not
        // a JSON document. parse answers a void var and nothing errors - the time simply becomes zero.
        const juce::String qT = writeU7 (hsU7);
        const juce::var qBare = juce::JSON::parse (qT);
        const juce::var qWrap = juce::JSON::parse (juce::String ("[") + qT + "]");
        check (qBare.isVoid() && ! qBare.isDouble() && static_cast<double> (qBare) == 0.0
                   && qWrap.isArray() && qWrap[0].isDouble() && static_cast<double> (qWrap[0]) == readU7 (qT)
                   && readU7 (qT) != 0.0 && stepsU7 (readU7 (qT), hdU7) == 2,
               "U37 the same decimal read bare is void and reads as zero, so a file number only survives a reader that expects a container",
               "\"" + qT + "\" is the text the file writes for the stored 2/3. Sent to JSON::parse by itself it comes back "
                   "void - isVoid " + juce::String (qBare.isVoid() ? "yes" : "no") + ", isDouble "
                   + juce::String (qBare.isDouble() ? "yes" : "no") + ", cast to double "
                   + juce::String (static_cast<double> (qBare), 1)
                   + " - and the very same text inside an array reads as "
                   + juce::String (static_cast<double> (qWrap[0]), 17) + ", which is row one's third value, "
                   + juce::String (stepsU7 (readU7 (qT), hdU7))
                   + " neighbours above the drift. So the loss is not in the decimal and not in the arc: a caller that "
                   "reads one stored time through the top-level entry point gets no failure and no time either.");
    }

    // U38: U37 measured one step of the grid and left its shape unmeasured. A fifteen-place decimal is an absolute step
    // of 1e-15 s, while the distance between representable times is proportional to the time, so the text a page
    // moment gets stands for more doubles the nearer that moment is to zero. And juce_String.cpp:2278 hands
    // |x| <= 1e-5 to a relative step instead, which turns the slope into a cliff three neighbours wide - the cliff sits
    // directly under the shortest events a transformation can hold. The trimer is part of the story too:
    // reduceLengthOfFloatString (:2201-2270) deletes an exponent made of zeros (:2247-2248) and leaves one fraction
    // digit when it trims a tail (:2222-2223), so 0.0 reaches the file as "0.0" and 1e-5 as "1.0e-5". Row four closes
    // U37's hand-off about the arc path at a third; row five joins the codec's own fallback zero to that lost scalar.
    // Nothing here reads the engine or the flag, so the five rows must print identically in both builds.
    {
        auto mkArcU8 = [] (std::initializer_list<std::pair<double, double>> tf)
        {
            upic::Arc a;
            for (const auto& q : tf)
            {
                upic::ArcPoint p;
                p.t = q.first; p.freq = q.second; p.i = 1.0f;
                a.points.push_back (p);
            }
            return a;
        };
        auto bitsU8 = [] (double v) { juce::uint64 b = 0; std::memcpy (&b, &v, sizeof (b)); return b; };
        auto stepsU8 = [&bitsU8] (double a, double b)   // representable neighbours between two values
        {
            const juce::uint64 x = bitsU8 (a), y = bitsU8 (b);
            return (int) (y > x ? y - x : x - y);
        };
        auto upU8 = [&bitsU8] (double v, int k)         // the k-th neighbour above, by bit pattern
        {
            double r = 0;
            const juce::uint64 n = bitsU8 (v) + (juce::uint64) k;
            std::memcpy (&r, &n, sizeof (r));
            return r;
        };
        auto writeU8 = [] (double v) { return juce::JSON::toString (juce::var (v)); };
        auto readU8 = [] (const juce::String& s) { return static_cast<double> (juce::JSON::fromString (s)); };
        auto thruFileU8 = [] (const upic::Arc& a)
        {
            return upic::arcFromVar (juce::JSON::parse (juce::JSON::toString (upic::arcToVar (a))));
        };
        // How many neighbours upward share one text. Capped so a wrong model of the writer cannot hang the suite; the
        // cap is well above every figure this unit prints, and the cap is reported when a walk reaches it.
        auto crowdU8 = [&writeU8, &upU8] (double v)
        {
            const juce::String w = writeU8 (v);
            int k = 1;
            while (k < 400000 && writeU8 (upU8 (v, k)) == w) ++k;
            return k;
        };

        // One: the ladder. The coverage of one decimal against the time it stands for, at six page moments a
        // transformation actually holds.
        const int gA = crowdU8 (1.5e-4), gB = crowdU8 (1.5e-3), gC = crowdU8 (1.5e-2);
        const int gD = crowdU8 (0.15), gE = crowdU8 (1.25), gF = crowdU8 (1800.5);
        check (gA > 5000 && gA > 3 * gB && gB > 3 * gC && gC > 3 * gD && gD > gE && gE >= 2 && gF == 1,
               "U38 the file's decimal covers more doubles the nearer a time is to zero, and the coverage grows about eightfold per decade down",
               "the file writes 150 us as \"" + writeU8 (1.5e-4) + "\", a text " + juce::String (gA)
                   + " representable times share; 1.5 ms as \"" + writeU8 (1.5e-3) + "\" with " + juce::String (gB)
                   + "; 15 ms \"" + writeU8 (1.5e-2) + "\" with " + juce::String (gC) + "; 150 ms \"" + writeU8 (0.15)
                   + "\" with " + juce::String (gD) + "; 1.25 s \"" + writeU8 (1.25) + "\" with " + juce::String (gE)
                   + "; and 1800.5 s \"" + writeU8 (1800.5) + "\" with " + juce::String (gF)
                   + ". So the grid is not a constant error: fifteen decimal places is 1e-15 s absolutely while ULP(x)"
                     " grows with x, which is why each decade down multiplies the crowd by roughly eight here, and why"
                     " the earliest events on a page are the ones a save cannot tell apart.");

        // Two: the cliff. The branch that was written to keep tiny numbers readable moves the coverage by five orders
        // of magnitude across three neighbours, and it moves it the wrong way for the larger half of the pair.
        const double bU8 = 1.0e-5, bUp = upU8 (bU8, 3);
        const juce::String bT = writeU8 (bU8), uT = writeU8 (bUp);
        const int bC = crowdU8 (bU8), uC = crowdU8 (bUp);
        check (bT == "1.0e-5" && bC == 1 && readU8 (bT) == bU8 && uC > 100000 && ! uT.contains ("e")
                   && stepsU8 (bU8, bUp) == 3 && bUp > bU8,
               "U38 the writer's escape hatch is a cliff: at 1e-5 a text covers one double and three neighbours above it covers hundreds of thousands",
               "\"" + bT + "\" is the file's text for one hundred microseconds, because juce_String.cpp:2278 sends"
                   " |x| <= 1e-5 to std::scientific, where the step is relative rather than absolute; "
                   + juce::String (bC) + " double writes it and it reads back to " + juce::String (readU8 (bT), 17)
                   + ". Three neighbours up, at " + juce::String (bUp, 17) + ", the value clears the branch by "
                   + juce::String (bUp - bU8, 22) + " s and the fixed fifteen places give \"" + uT + "\", a text "
                   + juce::String (uC) + " doubles share. One branch is exact, the other is coarse by a factor of "
                   + juce::String ((double) uC / (double) (bC > 0 ? bC : 1), 0)
                   + ", and the two are three bits apart - the file's precision is not a monotone function of time.");

        // Three: what the cliff costs a page. Two events a microsecond apart near the start, and the same pair a
        // thousand times later, both sent through the whole arc path rather than a bare double.
        const double xU8 = 1.5e-4, yU8 = upU8 (xU8, 1);
        const upic::Arc pU8 = thruFileU8 (mkArcU8 ({ { xU8, 440.0 }, { 1.0, 880.0 } }));
        const upic::Arc qU8 = thruFileU8 (mkArcU8 ({ { yU8, 440.0 }, { 1.0, 880.0 } }));
        const double rU8 = 1800.5, sU8 = upU8 (rU8, 1);
        const upic::Arc rU8F = thruFileU8 (mkArcU8 ({ { rU8, 440.0 }, { 1801.0, 880.0 } }));
        const upic::Arc sU8F = thruFileU8 (mkArcU8 ({ { sU8, 440.0 }, { 1801.0, 880.0 } }));
        check (stepsU8 (xU8, yU8) == 1 && writeU8 (xU8) == writeU8 (yU8) && pU8.points.size() == 2
                   && qU8.points.size() == 2 && bitsU8 (pU8.points[0].t) == bitsU8 (qU8.points[0].t)
                   && pU8.points[0].t == xU8 && crowdU8 (xU8) > 1000
                   && bitsU8 (rU8F.points[0].t) != bitsU8 (sU8F.points[0].t) && rU8F.points[0].t == rU8
                   && sU8F.points[0].t == sU8,
               "U38 a save merges two neighbouring events near the start of a page and keeps two a second apart, so what the file loses is sub-millisecond timing",
               "two arcs differing only in their first time, " + juce::String (xU8, 17) + " and its next neighbour "
                   + juce::String (yU8, 17) + " - " + juce::String (yU8 - xU8, 22) + " s apart - both write \""
                   + writeU8 (xU8) + "\" at ArcCodec.h:91, so after arcToVar, toString, parse and arcFromVar the two"
                     " loaded arcs hold the same first time " + juce::String (pU8.points[0].t, 17) + " and the merge"
                     " lands on the lower of the pair. The same single-neighbour pair at 1800.5 s writes \""
                   + writeU8 (rU8) + "\" and \"" + writeU8 (sU8) + "\", and each loaded arc keeps its own bits ("
                   + juce::String (bitsU8 (rU8F.points[0].t)) + " against " + juce::String (bitsU8 (sU8F.points[0].t))
                   + "). So the save does not lose time uniformly: it loses it where the times are short, which is"
                     " where a page's transients are.");

        // Four: U37's hand-off, asked of the whole arc rather than of one double.
        upic::Arc tU8 = mkArcU8 ({ { 1.0 / 3.0, 333.0 }, { 2.0 / 3.0, 555.0 } });
        upic::Arc tR = tU8; tR.retrograde();
        const upic::Arc tF = thruFileU8 (tR);
        const double tsU8 = tU8.points[1].t, tdU8 = tR.points[1].t, tfU8 = tF.points[1].t;
        check (stepsU8 (tsU8, tdU8) == 1 && bitsU8 (tfU8) != bitsU8 (tsU8) && bitsU8 (tfU8) != bitsU8 (tdU8)
                   && stepsU8 (tsU8, tfU8) == 3 && stepsU8 (tdU8, tfU8) == 2 && tfU8 == readU8 (writeU8 (tdU8))
                   && writeU8 (tfU8) == writeU8 (tdU8),
               "U38 the third value survives the whole arc path too, so the time shown after reopening is neither the stored one nor the drift",
               "the retrograde leaves slot 1 at " + juce::String (tdU8, 17) + ", one neighbour above the stored "
                   + juce::String (tsU8, 17) + "; sent through arcToVar, toString, parse and arcFromVar the loaded slot"
                     " 1 is " + juce::String (tfU8, 17) + " - " + juce::String (stepsU8 (tsU8, tfU8))
                   + " neighbours above the stored value and " + juce::String (stepsU8 (tdU8, tfU8))
                   + " above the drift, equal to neither, and re-writing it gives \"" + writeU8 (tfU8)
                   + "\" again, so the file snaps the pair onto a third value once and keeps it. It is the same double"
                     " the single value reaches through toString and fromString, which is what ArcCodec.h:91 and :181"
                     " promise: the arc stores the time as a var holding a double and reads it back through the same"
                     " serialiseDouble, so the arc adds no formatting step of its own and no rescue either.");

        // Five: the two zeros. The trimer collapses an all-zero exponent, and the codec's fallback for a missing time
        // is the same number - so a lost time is not an error in this format, it is the start of the page.
        const juce::String zT = writeU8 (0.0);
        const int zC = crowdU8 (0.0);
        const upic::Arc zF = thruFileU8 (mkArcU8 ({ { 0.0, 220.0 }, { 0.25, 440.0 } }));
        const upic::Arc zM = upic::arcFromVar (juce::JSON::parse (
            "{\"points\":[{\"t\":0.0,\"freq\":220.0},{\"freq\":440.0}]}"));
        check (zT == "0.0" && ! zT.contains ("e") && bitsU8 (readU8 (zT)) == 0 && zC == 1
                   && zF.points.size() == 2 && bitsU8 (zF.points[0].t) == 0
                   && zM.points.size() == 2 && bitsU8 (zM.points[1].t) == 0,
               "U38 a time of zero takes the scientific branch whose exponent the trimer deletes, so the page start writes as 0.0 and cannot be told from a lost time",
               "0.0 satisfies |x| <= 1e-5 at juce_String.cpp:2278, so std::scientific writes \"0.000000000000000e+00\""
                   " and reduceLengthOfFloatString drops the exponent because it is all zeros (:2247-2248) and one"
                     " fraction digit remains because of :2222-2223, leaving \"" + zT + "\" - " + juce::String (zC)
                   + " double writes it, and it reads back to bits " + juce::String (bitsU8 (readU8 (zT)))
                   + ". An arc whose first point really is 0.0 loads with bits " + juce::String (bitsU8 (zF.points[0].t))
                   + ", and a point whose \"t\" is missing altogether loads through pv.getProperty (\"t\", 0) at"
                     " ArcCodec.h:181 with bits " + juce::String (bitsU8 (zM.points[1].t))
                   + ". Three different facts - a real page start, a value the grid rounded down to it, and a time that"
                     " is not in the file - arrive as one number, and clampFinite cannot object because zero is inside"
                     " the legal range. U37 row five's silent zero is therefore invisible here rather than an error.");
    }

    // U39: U38's hand-off asked the one question its rows could not: is any of that collapse audible? The engine
    // answers in two halves. UpicEngine.cpp:367-370 takes the arc's sample window as i0 = ceil ((arcStart - playhead)
    // * sampleRate / rate) and i1 = floor (...), so the onset is quantised to WHOLE SAMPLES by a ceiling - a
    // discontinuous function of exactly the number the file rewrites. And UpicEngine.cpp:500 derives each sample's
    // page time from the block index (t = playhead + n * step), not from the arc's start, so a saved time shifts
    // nothing but the window - and the window drives the phase, because the loop at :565 runs n = i0..i1 and advances
    // the wavetable phase once per iteration at :651-653. A ceiling that flips therefore re-phases EVERY sample after
    // it by one increment of freq / sampleRate = 0.005283 cycles at 233 Hz, worth at most 2 * sin (pi * 0.005283) =
    // 0.0332 and measured at 0.0179. The fade bound in the draft of this comment (1.25e-13 for a 1e-15 s shift, from
    // the 12 ms smoothstep at :1059-1064 whose derivative is at most 1.5 per unit) is row one's case, not row two's:
    // a flipped ceiling does not shift t, which :500 keeps on the block index, it shifts the window the phase is
    // accumulated over. Row two counts how often a boundary time merges across a sample edge; rows three to five pin
    // the sizes.
    {
        const double srU9 = 44100.0;
        const int blkU9 = 512;
        const int lenU9 = 8820;                     // 0.2 s of audio, an onset at sample 6615 inside it
        const auto wavesU9 = upic::defaultWaveforms();
        const auto envsU9 = upic::defaultEnvelopes();
        const std::vector<upic::SampleSlot> noSlotsU9;

        auto bitsU9 = [] (double v) { juce::uint64 b = 0; std::memcpy (&b, &v, sizeof (b)); return b; };
        auto upU9 = [&bitsU9] (double v, int k) { double r = 0; const juce::uint64 n = bitsU9 (v) + (juce::uint64) k;
            std::memcpy (&r, &n, sizeof (r)); return r; };
        auto writeU9 = [] (double v) { return juce::JSON::toString (juce::var (v)); };
        auto readU9 = [] (const juce::String& s) { return static_cast<double> (juce::JSON::fromString (s)); };
        auto canonU9 = [&writeU9, &readU9] (double v) { return readU9 (writeU9 (v)); };
        auto ceilU9 = [srU9] (double t) { return (juce::int64) std::ceil (t * srU9); };
        auto crowdU9 = [&writeU9, &upU9] (double v) { const juce::String w = writeU9 (v); int k = 1;
            while (k < 200000 && writeU9 (upU9 (v, k)) == w) ++k; return k; };
        // The engine's own arithmetic, quoted as a string: an amplitude printed as 1e-28 needs its exponent, and the
        // fixed formatter the series usually uses cannot show it.
        auto magU9 = [] (double v) { return v > 0.0 ? juce::String ("1e") + juce::String (std::log10 (v), 1)
                                                    : juce::String ("exactly 0"); };

        auto mkArcU9 = [] (double s, double e, double hz)
        {
            upic::Arc a;
            a.id = 3901; a.mode = 0; a.waveformId = 0; a.envelopeId = 0; a.intensity = 1.0f;
            a.points = { { s, hz }, { e, hz } };
            return a;
        };
        auto renderU9 = [&] (const upic::Arc& a, std::vector<float>& dest)
        {
            upic::Page pg; pg.durationSec = 1.0; pg.arcs.push_back (a);
            UpicEngine e;
            e.prepare (srU9, 8192);
            e.setOverloadGuardEnabled (false);       // the clock must not decide a comparison (UpicEngine.h:433)
            for (int done = 0; done < lenU9; done += blkU9)
            {
                const int n = std::min (blkU9, lenU9 - done);
                e.render (pg, (double) done / srU9, wavesU9, envsU9, noSlotsU9,
                          dest.data() + done, nullptr, n, 1.0f);
            }
        };
        auto peakU9 = [] (const std::vector<float>& b) { double m = 0.0;
            for (size_t i = 0; i < b.size(); ++i) m = juce::jmax (m, (double) std::abs (b[i])); return m; };
        auto diffU9 = [] (const std::vector<float>& x, const std::vector<float>& y) { double m = 0.0;
            for (size_t i = 0; i < x.size(); ++i) m = juce::jmax (m, (double) std::abs (x[i] - y[i])); return m; };
        auto ndiffU9 = [] (const std::vector<float>& x, const std::vector<float>& y) { int n = 0;
            for (size_t i = 0; i < x.size(); ++i) if (x[i] != y[i]) ++n; return n; };

        // One: the collapse, heard. A start time and the double the file gives back for it.
        const double vU9 = upU9 (6615.0 / srU9, -7);
        const double cU9 = canonU9 (vU9);
        std::vector<float> bStored (lenU9, 0.0f), bLoaded (lenU9, 0.0f);
        renderU9 (mkArcU9 (vU9, vU9 + 0.05, 233.0), bStored);
        renderU9 (mkArcU9 (cU9, cU9 + 0.05, 233.0), bLoaded);
        const double dU9 = diffU9 (bStored, bLoaded);
        const int nU9 = ndiffU9 (bStored, bLoaded);
        check (writeU9 (vU9) == writeU9 (cU9) && bitsU9 (vU9) != bitsU9 (cU9) && std::abs (vU9 - cU9) < 1.1e-15
                   && dU9 < 1e-9 && nU9 <= 8 && peakU9 (bStored) > 0.001 && peakU9 (bLoaded) > 0.001,
               "U39 a saved start that shares its text with its neighbour renders the same sound",
               "\"" + writeU9 (vU9) + "\" stands for both " + juce::String (vU9, 17) + " and "
                   + juce::String (cU9, 17) + " - " + juce::String (std::abs (vU9 - cU9) * 1e15, 3)
                   + " femtoseconds apart, and both peaks are audible (" + juce::String (peakU9 (bStored), 4) + " / "
                   + juce::String (peakU9 (bLoaded), 4) + ") - yet the two 8,820-sample renders differ by "
                   + magU9 (dU9) + " over " + juce::String (nU9) + " sample(s). edgeFade's slope is 1.5 per unit of"
                     " t/0.012, so a 1e-15 s shift is worth 1.25e-13 and t itself comes from the block index at"
                     " UpicEngine.cpp:500, not from the arc's start.");

        // Two: the ceiling. Times that land on a sample edge are the ones a save can move a whole sample, and a page
        // holds those times because the app computes them as k / sampleRate.
        int hitsU9 = 0, totU9 = 0;
        int hitK = 0, hitDiff = 0;
        double hitV = 0.0, hitC = 0.0;
        for (int k = 6000; k < 6128; ++k)
        {
            for (int j = 1; j <= 24; ++j)
            {
                const double v = upU9 ((double) k / srU9, (j & 1) ? j : -j);
                const double c = canonU9 (v);
                ++totU9;
                if (ceilU9 (c) == ceilU9 (v)) continue;
                ++hitsU9;
                if (hitsU9 == 1) { hitK = k; hitV = v; hitC = c; hitDiff = (int) (ceilU9 (c) - ceilU9 (v)); }
            }
        }
        std::vector<float> bHitA (lenU9, 0.0f), bHitB (lenU9, 0.0f);
        if (hitsU9 > 0)
        {
            renderU9 (mkArcU9 (hitV, hitV + 0.05, 233.0), bHitA);
            renderU9 (mkArcU9 (hitC, hitC + 0.05, 233.0), bHitB);
        }
        const double dCliff = diffU9 (bHitA, bHitB);
        const int nCliff = ndiffU9 (bHitA, bHitB);
        check (hitsU9 > 100 && hitsU9 < totU9 && hitK > 0 && std::abs (hitDiff) == 1
                   && dCliff > 5e-3 && dCliff < 8e-2 && nCliff >= 2000 && nCliff <= lenU9,
               "U39 the ceiling at an arc's start makes a save move the onset by a whole sample, and it happens often",
               juce::String (hitsU9) + " of " + juce::String (totU9) + " times near a sample edge merge onto a saved"
                   " double whose ceil ((start - playhead) * sampleRate) at UpicEngine.cpp:369 is one away - here the"
                     " first one is k " + juce::String (hitK) + ", saved " + juce::String (hitDiff)
                   + " sample(s): " + juce::String (hitV, 17) + " (" + juce::String (ceilU9 (hitV)) + ") against "
                   + juce::String (hitC, 17) + " (" + juce::String (ceilU9 (hitC)) + "). That costs "
                   + magU9 (dCliff) + " over " + juce::String (nCliff)
                   + " sample(s), which is the whole arc, and the reason is not the fade but the accumulator: the loop"
                     " at UpicEngine.cpp:565 runs n = i0..i1 and advances ph once per iteration at :651-653, so moving"
                     " i0 by one re-phases every sample after it by one increment of freq/sampleRate = 0.005283 cycles"
                     " at 233 Hz, and a sine moved by one increment differs by at most 2*sin(pi*0.005283) = 0.0332.");

        // Three: the control, so the two rows above are not measuring a harness that cannot hear a sample.
        const double vShift = (double) (6616) / srU9;
        std::vector<float> bShift (lenU9, 0.0f);
        renderU9 (mkArcU9 (vShift, vShift + 0.05, 233.0), bShift);
        const double dStep = diffU9 (bStored, bShift);
        const int nStep = ndiffU9 (bStored, bShift);
        check (dStep > 1e-2 && dStep < 1e-1 && nStep >= 2000 && nStep <= lenU9 && peakU9 (bShift) > 0.001,
               "U39 one sample of onset is worth a thousandth of the signal, so the harness would have seen it",
               "the same arc moved by exactly one sample period (" + juce::String (vU9, 17) + " to "
                   + juce::String (vShift, 17) + ", " + juce::String (std::abs (vShift - vU9) * srU9, 6)
                   + " samples) differs by " + juce::String (dStep, 6) + " over " + juce::String (nStep)
                   + " samples - the same one-increment re-phasing as row two, against the 0.0332 that"
                     " 2*sin(pi*233/44100) predicts, and NOT the 1.5 * (1/44100) / 0.012 = 2.8e-3 that edgeFade's"
                     " slope alone would allow (UpicEngine.cpp:1059-1064): the fade is not the limit. That is "
                   + (dStep > 0.0 && dU9 > 0.0 ? juce::String (dStep / dU9, 0) : juce::String ("more than 1e12"))
                   + " times the whole save's worst error, and the export that follows quantises at 3.05e-5.");

        // Four: where the collapse can live at all. A fixed 1e-15 s step is finer than the double grid above about
        // four seconds, so a long page time and every audible frequency round-trip bit-exactly.
        double bU9 = 0.0;
        const double candU9[7] = { 1.0, 1.5, 2.0, 3.0, 4.0, 6.0, 9.0 };
        for (int i = 0; i < 7; ++i)
            if (bU9 == 0.0 && crowdU9 (candU9[i]) == 1) bU9 = candU9[i];
        const double fU9 = 220.1;
        const double fcU9 = canonU9 (fU9);
        std::vector<float> bDetA (lenU9, 0.0f), bDetB (lenU9, 0.0f);
        renderU9 (mkArcU9 (0.15, 0.20, fU9), bDetA);
        renderU9 (mkArcU9 (0.15, 0.20, fU9), bDetB);
        check (bU9 >= 2.0 && bU9 <= 9.0 && crowdU9 (1.25) >= 2 && bitsU9 (fcU9) == bitsU9 (fU9)
                   && crowdU9 (fU9) == 1 && diffU9 (bDetA, bDetB) == 0.0,
               "U39 the merge lives below four seconds and never touches a frequency, and the engine is deterministic",
               "the first of 1, 1.5, 2, 3, 4, 6, 9 s whose text stands for one double only is "
                   + juce::String (bU9, 1) + " (at 1.25 s the crowd is " + juce::String (crowdU9 (1.25))
                   + "), because ULP crosses the writer's absolute 1e-15 step between 2 and 4 s. A frequency of "
                   + juce::String (fU9, 17) + " writes \"" + writeU9 (fU9) + "\" and comes back as the SAME BITS ("
                   + juce::String (bitsU9 (fU9)) + "): the file cannot merge a frequency the ear can hear, and a whole"
                     " hour at 220 Hz drifts only 1e-15 * 220 * 3600 = 4e-10 cycles. Two renders of one page differ by"
                     " exactly " + magU9 (diffU9 (bDetA, bDetB)) + ", which is what makes the bands above mean"
                     " something.");

        // Five: the artifact a save can produce, measured in the file the user keeps. 16-bit at UpicEngine.cpp:1510.
        const juce::File tmpU9 = juce::File::getSpecialLocation (juce::File::tempDirectory);
        const juce::File fA = tmpU9.getChildFile ("upic_u39_stored.wav");
        const juce::File fB = tmpU9.getChildFile ("upic_u39_loaded.wav");
        fA.deleteFile();
        fB.deleteFile();
        upic::Page pA; pA.durationSec = 0.2; pA.arcs.push_back (mkArcU9 (hitV, hitV + 0.1, 233.0));
        upic::Page pB; pB.durationSec = 0.2; pB.arcs.push_back (mkArcU9 (hitC, hitC + 0.1, 233.0));
        const bool wA = writePageToWavFile (fA, pA, wavesU9, envsU9, noSlotsU9, srU9, 0.5f, 0, 0, 0,
                                           nullptr, nullptr, -1, [] (int) { return true; }, true);
        const bool wB = writePageToWavFile (fB, pB, wavesU9, envsU9, noSlotsU9, srU9, 0.5f, 0, 0, 0,
                                           nullptr, nullptr, -1, [] (int) { return true; }, true);
        auto bytesU9 = [] (const juce::File& f, juce::MemoryBlock& out)
        {
            juce::FileInputStream in (f);
            if (! in.openedOk()) return false;
            out.setSize (0, false);
            for (;;)
            {
                juce::uint8 chunk[65536];
                const int got = in.read (chunk, sizeof (chunk));
                if (got <= 0) break;
                out.append (chunk, (size_t) got);
            }
            return true;
        };
        juce::MemoryBlock mA, mB;
        const bool rA = bytesU9 (fA, mA);
        const bool rB = bytesU9 (fB, mB);
        const juce::int64 szU9 = (juce::int64) mA.getSize();
        const bool sameU9 = mA == mB;
        juce::int64 diffBytesU9 = 0;
        if (mA.getSize() == mB.getSize())
        {
            const juce::uint8* pA9 = static_cast<const juce::uint8*> (mA.getData());
            const juce::uint8* pB9 = static_cast<const juce::uint8*> (mB.getData());
            for (juce::int64 iU9 = 0; iU9 < szU9; ++iU9)
                if (pA9[iU9] != pB9[iU9]) ++diffBytesU9;
        }
        check (hitsU9 > 0 && wA && wB && rA && rB && fA.getSize() == fB.getSize() && szU9 > 8000
                   && !sameU9 && diffBytesU9 > 0 && diffBytesU9 < szU9 / 2,
               "U39 the 16-bit export keeps the re-phasing: the page before a save and the page after it are different files",
               "the two pages of row two's straddling pair export to " + juce::String (szU9) + " bytes each, written"
                   " by writePageToWavFile at .withBitsPerSample (16) (UpicEngine.cpp:1508-1510) with the guard off"
                     " (:1512, UpicEngine.h:433), and " + juce::String (diffBytesU9) + " of them DIFFER - the file a"
                     " user keeps is not the same file after a save and a reload. One LSB there is 3.05e-5 against a"
                   + " worst sample of " + magU9 (dCliff) + ", which is "
                   + juce::String (dCliff / 3.0517578125e-5, 0) + " LSB, so the re-phasing is about six hundred times"
                     " the quantum the export uses - three orders, not the four an earlier draft of this row claimed -"
                     " and cannot be blamed on rounding. The bound booked here is only that"
                     " the header and the silent margins still match, i.e. well under half the file.");
        fA.deleteFile();
        fB.deleteFile();
    }

    // U40: U39's scope section left one question open - does any production path yield a page time that the file
    // rewrites ACROSS a sample edge? Yes, and the importer is the path that does it. The live route is
    // GuerreroProjection.cpp's beatsToSeconds, called at :124 for curve knots and :388/:390 for events, whose :94/:99
    // compute (position - previous) * 60.0L / bpm and narrow at :100. A time like (1 * 60.0) / 42.0 = 10/7 s is
    // exactly 63,000 samples; the nearest double sits ABOVE the exact value and the writer keeps 15 PLACES after the
    // point (serialiseDouble, juce_String.cpp:2286-2314), so the text rounds past the edge and its own ceiling is
    // 63,001. That is the file's boundary, not the engine's: UpicEngine.cpp:367-369 takes i0 = ceil ((arcStart -
    // playhead) * sampleRate / rate) with playhead = done / sampleRate, a subtraction of two nearby doubles whose
    // rounding is the same size as the shift, so only part of the text's straddles ever move a window.
    // Page::beatsToSeconds (Page.h:337-340) computes beat * (60.0 / bpm), which groups differently and straddles too,
    // but it has no caller in the audio path (booked in the tree at SelfTestSnapshotPublisher.cpp:1306-1309), so it
    // is not the reachable route. Row one sizes the live grid; row two shows the canvas cannot do it; row three runs
    // the straddle through the arc transforms; row four rules out the long double and finds a redundant tempo marker
    // moving an onset; row five counts which straddles survive the block arithmetic and hears one of those.
    {
        const double srU0 = 44100.0;
        const int blkU0 = 512;
        const int lenU0 = 198450;                   // 4.5 s, so the survivor's onset at sample 157,500 fits
        const auto wavesU0 = upic::defaultWaveforms();
        const auto envsU0 = upic::defaultEnvelopes();
        const std::vector<upic::SampleSlot> noSlotsU0;

        auto bitsU0 = [] (double v) { juce::uint64 b = 0; std::memcpy (&b, &v, sizeof (b)); return b; };
        auto writeU0 = [] (double v) { return juce::JSON::toString (juce::var (v)); };
        auto readU0 = [] (const juce::String& s) { return static_cast<double> (juce::JSON::fromString (s)); };
        auto canonU0 = [&writeU0, &readU0] (double v) { return readU0 (writeU0 (v)); };
        auto ceilU0 = [srU0] (double t) { return (juce::int64) std::ceil (t * srU0); };
        // UpicEngine.cpp:367-369, on the block that holds the onset: subtract the block's own start time first.
        auto engI0U0 = [srU0, blkU0] (double t) -> juce::int64
        {
            const juce::int64 absU0 = (juce::int64) std::ceil (t * srU0);
            const juce::int64 doneU0 = (absU0 / blkU0) * blkU0;
            return doneU0 + (juce::int64) std::ceil ((t - (double) doneU0 / srU0) * srU0);
        };
        auto stradU0 = [&canonU0, &ceilU0] (double t) { return ceilU0 (canonU0 (t)) != ceilU0 (t); };
        // 60 * (k / 4) * 44100 = 661,500 * k, so a quarter-beat time is an exact sample count iff bpm divides that.
        auto idealU0 = [] (int bpm, int k) -> long long
        {
            const long long num = 661500LL * k;
            return (num % bpm == 0) ? (num / bpm) : -1;
        };

        auto mkArcU0 = [] (double s, double e, double hz)
        {
            upic::Arc a;
            a.id = 4001; a.mode = 0; a.waveformId = 0; a.envelopeId = 0; a.intensity = 1.0f;
            a.points = { { s, hz }, { e, hz } };
            return a;
        };
        auto renderU0 = [&] (const upic::Arc& a, std::vector<float>& dest)
        {
            upic::Page pg; pg.durationSec = 4.6; pg.arcs.push_back (a);
            UpicEngine e;
            e.prepare (srU0, 8192);
            e.setOverloadGuardEnabled (false);       // the clock must not decide a comparison (UpicEngine.h:433)
            for (int done = 0; done < lenU0; done += blkU0)
            {
                const int n = std::min (blkU0, lenU0 - done);
                e.render (pg, (double) done / srU0, wavesU0, envsU0, noSlotsU0,
                          dest.data() + done, nullptr, n, 1.0f);
            }
        };
        auto peakU0 = [] (const std::vector<float>& b) { double m = 0.0;
            for (size_t i = 0; i < b.size(); ++i) m = juce::jmax (m, (double) std::abs (b[i])); return m; };
        auto diffU0 = [] (const std::vector<float>& x, const std::vector<float>& y) { double m = 0.0;
            for (size_t i = 0; i < x.size(); ++i) m = juce::jmax (m, (double) std::abs (x[i] - y[i])); return m; };
        auto ndiffU0 = [] (const std::vector<float>& x, const std::vector<float>& y) { int n = 0;
            for (size_t i = 0; i < x.size(); ++i) if (x[i] != y[i]) ++n; return n; };

        // One: the live grid. The importer's own division, over the whole legal tempo range and the quarter-beat grid
        // to 16 beats, with the exact-sample test done in integers so no floating point decides which times count.
        int totU0 = 0, exactU0 = 0, hitsU0 = 0, tempiU0 = 0, survU0 = 0;
        int firstBpmU0 = 0, firstKU0 = 0, firstCeilVU0 = 0, firstCeilCU0 = 0;
        int firstSurvBpmU0 = 0, firstSurvKU0 = 0;
        long long firstIdealU0 = -1, survCeilVU0 = 0, survCeilCU0 = 0;
        double firstVU0 = 0.0, firstCU0 = 0.0, survVU0 = 0.0, survCU0 = 0.0;
        for (int bpm = 40; bpm <= 240; ++bpm)
        {
            int h = 0;
            for (int k = 1; k <= 64; ++k)
            {
                ++totU0;
                const long long ideal = idealU0 (bpm, k);
                if (ideal < 0) continue;
                ++exactU0;
                const double v = ((double) k / 4.0 * 60.0) / (double) bpm;    // GuerreroProjection.cpp:99
                const double c = canonU0 (v);
                if (ceilU0 (c) == ceilU0 (v)) continue;
                ++h; ++hitsU0;
                if (firstBpmU0 == 0)
                {
                    firstBpmU0 = bpm; firstKU0 = k; firstIdealU0 = ideal;
                    firstVU0 = v; firstCU0 = c;
                    firstCeilVU0 = (int) ceilU0 (v); firstCeilCU0 = (int) ceilU0 (c);
                }
                if (engI0U0 (v) != engI0U0 (c))
                {
                    ++survU0;
                    if (firstSurvBpmU0 == 0)
                    {
                        firstSurvBpmU0 = bpm; firstSurvKU0 = k;
                        survVU0 = v; survCU0 = c;
                        survCeilVU0 = engI0U0 (v); survCeilCU0 = engI0U0 (c);
                    }
                }
            }
            if (h > 0) ++tempiU0;
        }
        check (exactU0 == 2340 && hitsU0 == 240 && tempiU0 == 38 && survU0 == 127
                   && totU0 == 12864
                   && firstBpmU0 == 42 && firstKU0 == 4 && firstIdealU0 == 63000
                   && firstCeilVU0 == 63000 && firstCeilCU0 == 63001 && bitsU0 (firstVU0) != bitsU0 (firstCU0),
               "U40 the tempo map lands a page time one ulp off a whole sample count, and the ceiling takes the sample",
               "over bpm 40..240 x the quarter-beat grid to 16 beats (" + juce::String (totU0) + " times) the"
                   " importer writes " + juce::String (exactU0) + " that are exact whole sample counts, and "
                   + juce::String (hitsU0) + " of them come back from the file as a double whose own ceil"
                     " (t * sampleRate) is a DIFFERENT sample - row five counts how many of those also move the"
                     " engine's window at UpicEngine.cpp:367-369 - across "
                   + juce::String (tempiU0) + " of the 201 tempi. The first is " + juce::String (firstBpmU0)
                   + " bpm at beat " + juce::String ((double) firstKU0 / 4.0, 2) + ": that beat times 60.0 over "
                   + juce::String (firstBpmU0) + " is exactly " + juce::String ((double) firstIdealU0, 0)
                   + " samples, held as " + juce::String (firstVU0, 17) + " (ceil " + juce::String (firstCeilVU0)
                   + ") and written as \"" + writeU0 (firstVU0) + "\" (ceil " + juce::String (firstCeilCU0) + ", "
                   + juce::String (std::abs (firstVU0 - firstCU0) * 1e15, 3) + " fs apart). Nothing was manufactured"
                     " here: the nearest double to a repeating decimal lies above the exact time, and the writer's 15"
                     " places after the point round past the edge. The Page helper's beat * (60.0 / bpm) gives"
                     " 0.30000000000000004 where this gives 0.3 at 150 bpm, but it has no caller in the audio path"
                     " (SelfTestSnapshotPublisher.cpp:1308).");

        // Two: the contrast. The canvas writes times too, and it is far more non-canonical than the tempo map, yet it
        // never crosses a sample edge - because it is nowhere near one.
        upic::score_coordinates::ScoreCoordinateMapper mpU0;
        mpU0.plot = juce::Rectangle<float> (0.0f, 0.0f, 2000.0f, 600.0f);
        mpU0.durationSec = 30.0;
        mpU0.timeZoom = 1.0;
        mpU0.timeOffset = 0.0;
        int totCanvasU0 = 0, noncanonU0 = 0, stradCanvasU0 = 0;
        bool inPageU0 = true;
        double edgeU0 = 1e30;
        for (int x = 0; x <= 2000; ++x)
        {
            const double t = mpU0.xToTime ((float) x);       // ScoreCoordinateMapper.h:57-61
            ++totCanvasU0;
            if (! (t >= 0.0 && t <= 30.0)) inPageU0 = false;
            const double c = canonU0 (t);
            if (bitsU0 (c) != bitsU0 (t))
            {
                ++noncanonU0;
                const double eU0 = t * srU0;
                edgeU0 = juce::jmin (edgeU0, std::abs (eU0 - (double) std::llround (eU0)));
            }
            if (ceilU0 (c) != ceilU0 (t)) ++stradCanvasU0;
        }
        check (stradCanvasU0 == 0 && noncanonU0 == 220 && totCanvasU0 == 2001
                   && inPageU0 && edgeU0 >= 1e-6 && edgeU0 <= 1e-2,
               "U40 a time read off the canvas never does it, because a float cursor is far wider than the ceiling's edge",
               juce::String (noncanonU0) + " of the " + juce::String (totCanvasU0)
                   + " cursor times through ScoreCoordinateMapper::xToTime are not the nearest double to their own"
                     " text - about a tenth of the drawn cursor - and NOT ONE of them changes the"
                     " ceiling: " + juce::String (stradCanvasU0) + " straddles. The closest a non-canonical cursor"
                     " time comes to a sample edge is " + juce::String (edgeU0, 8) + " of a sample, while the writer"
                     " rewrites times to within about 4.4e-11 of one (1e-15 s at 44,100 Hz). One pixel of a 2,000-px"
                     " plot of 30 s is 661.5 samples, so the drawn cursor cannot reach the edge the tempo map lands"
                     " on. Non-canonicity is not the trigger; sitting on an edge is.");

        // Three: the transforms the editor offers, applied to the grid that straddles. A stretch and a mirror both
        // move the times, so both must be counted; the earlier guess was that mirroring symmetries them away.
        upic::Arc gridU0, stretchU0, mirrorU0;
        for (int k = 1; k <= 64; ++k)
            gridU0.points.push_back ({ ((double) k / 4.0 * 60.0) / 42.0, 233.0 });
        stretchU0 = gridU0;
        mirrorU0 = gridU0;
        stretchU0.scaleTime (1.5);                           // Arc.h:299-307
        mirrorU0.retrograde();                               // Arc.h:283-291
        auto straddleInArcU0 = [&stradU0] (const upic::Arc& a)
        {
            int n = 0;
            for (size_t i = 0; i < a.points.size(); ++i) if (stradU0 (a.points[i].t)) ++n;
            return n;
        };
        const int stPlainU0 = straddleInArcU0 (gridU0);
        const int stStretchU0 = straddleInArcU0 (stretchU0);
        const int stMirrorU0 = straddleInArcU0 (mirrorU0);
        check (stPlainU0 == 3 && stStretchU0 == 3 && stMirrorU0 == 0
                   && (int) stretchU0.points.size() == 64 && (int) mirrorU0.points.size() == 64,
               "U40 the transforms do not clean the page, and the retrograde erases the straddle outright",
               "the bpm-42 grid holds " + juce::String (stPlainU0) + " straddling times; after Arc::scaleTime (1.5)"
                   " (Arc.h:303, t0 + (t - t0) * factor) it holds " + juce::String (stStretchU0) + ", and after"
                   " Arc::retrograde () (Arc.h:287, the mirror about the arc's own centre) it holds "
                   + juce::String (stMirrorU0) + ". The stretch keeps all three, so the editor's time control does"
                     " not clean the page; the mirror loses all three, because flipping the arc about its own centre"
                     " moves every one of them off the whole sample count they used to be. The booking of this row"
                     " changed twice before the gate - first erasing, then (on a wrong model of the writer, corrected"
                     " in the ledger's THIRD CORRECTION) adding - and the tree's writer says erase: 3 in, 3 after the"
                     " stretch, 0 after the mirror.");

        // Four: why the extra precision in the projection is no rescue, and what a redundant tempo marker costs.
        const double singleU0 = (0.75 * 60.0) / 150.0;       // one region: :99 with previous = 0
        long double elapsedU0 = 0.0L;                        // :81
        {
            long double prevU0 = 0.0L;                       // :82
            const long double bpmU0 = 150.0L;                // :83, tempoMap.front().bpm
            const long double markerU0 = 0.25L;              // :88, the second marker's beat position
            const long double targetU0 = 0.75L;              // :80
            elapsedU0 += (markerU0 - prevU0) * 60.0L / bpmU0;   // :94
            prevU0 = markerU0;
            elapsedU0 += (targetU0 - prevU0) * 60.0L / bpmU0;   // :99
        }
        const double addedU0 = (double) elapsedU0;           // :100
        int twoExactU0 = 0, twoHitsU0 = 0;
        const long long bpmSetU0[10] = { 60, 72, 88, 100, 120, 140, 150, 180, 200, 240 };
        for (int a = 0; a < 10; ++a)
        {
            for (int b = 0; b < 10; ++b)
            {
                const long long B0 = bpmSetU0[a], B1 = bpmSetU0[b];
                for (int m = 1; m <= 64; ++m)
                {
                    for (int n = m + 1; n <= 64; ++n)       // the knot must lie past the marker to reach :99
                    {
                        const long long num = (15LL * m * B1 + 15LL * (n - m) * B0) * 44100LL;
                        const long long den = B0 * B1;
                        if (num % den != 0) continue;
                        ++twoExactU0;
                        const double v = ((double) m / 4.0 * 60.0) / (double) B0
                                       + ((double) (n - m) / 4.0 * 60.0) / (double) B1;
                        if (stradU0 (v)) ++twoHitsU0;
                    }
                }
            }
        }
        check (sizeof (long double) == sizeof (double) && bitsU0 (singleU0) == bitsU0 (0.3)
                   && ceilU0 (singleU0) == 13230 && bitsU0 (addedU0) != bitsU0 (canonU0 (addedU0))
                   && ceilU0 (addedU0) == 13231 && ceilU0 (canonU0 (addedU0)) == 13230
                   && twoExactU0 == 98914 && twoHitsU0 == 4444,
               "U40 on this compiler the projection's extended precision is the double's, so nothing rescues the tempo grid",
               "sizeof (long double) == sizeof (double) == " + juce::String ((int) sizeof (long double))
                   + ", so the long double accumulation at GuerreroProjection.cpp:81-99 is the double's arithmetic"
                     " and the narrowing at :100 loses nothing. It still matters which term is divided first: one"
                     " region gives (0.75 * 60.0) / 150.0 = " + juce::String (singleU0, 17) + " (the nearest double"
                     " to 0.3, ceil " + juce::String ((int) ceilU0 (singleU0)) + "), while a second marker at beat"
                     " 0.25 makes it add 0.1 + 0.2 = " + juce::String (addedU0, 17) + " (ceil "
                   + juce::String ((int) ceilU0 (addedU0)) + ", written \"" + writeU0 (addedU0) + "\" which reads"
                     " back as ceil " + juce::String ((int) ceilU0 (canonU0 (addedU0))) + "). A redundant tempo"
                     " marker - same bpm, changes nothing musically - moves the onset by a sample and then a save"
                     " moves it back. Over two-region maps on the quarter grid the same test finds "
                   + juce::String (twoHitsU0) + " straddling times among " + juce::String (twoExactU0)
                   + " that are exact sample counts.");

        // Five: the survivor. A text straddle only matters where the engine's own window moves with it.
        const double vU0 = survVU0;
        const double cU0 = survCU0;
        std::vector<float> wA (lenU0, 0.0f), wB (lenU0, 0.0f);
        renderU0 (mkArcU0 (vU0, vU0 + 0.05, 233.0), wA);
        renderU0 (mkArcU0 (cU0, cU0 + 0.05, 233.0), wB);
        const double dU0 = diffU0 (wA, wB);
        const int nU0 = ndiffU0 (wA, wB);
        check (survU0 == 127 && hitsU0 == 240 && firstSurvBpmU0 == 42 && firstSurvKU0 == 10
                   && survCeilVU0 == 157500 && survCeilCU0 == 157501 && bitsU0 (vU0) != bitsU0 (cU0)
                   && ceilU0 (vU0) != ceilU0 (cU0) && engI0U0 (vU0) != engI0U0 (cU0)
                   && dU0 > 5e-3 && dU0 < 8e-2 && nU0 >= 1500 && nU0 <= 2210
                   && peakU0 (wA) > 0.001 && peakU0 (wB) > 0.001,
               "U40 half of those straddles are eaten by the engine's block arithmetic, and the survivor is heard",
               juce::String (hitsU0) + " of the grid's times come back from the file on the far side of a sample"
                   " edge and only " + juce::String (survU0) + " of them move the engine's i0 as well; the first is "
                   + juce::String (firstSurvBpmU0) + " bpm at beat " + juce::String ((double) firstSurvKU0 / 4.0, 2)
                   + " = " + juce::String (vU0, 17) + ", which the file writes as \"" + writeU0 (vU0) + "\" and reads"
                     " back as " + juce::String (cU0, 17) + ": " + juce::String (survCeilVU0) + " against "
                   + juce::String (survCeilCU0) + " under UpicEngine.cpp:367-369. The same 0.05 s arc at 233 Hz"
                     " rendered from the two differs by " + juce::String (dU0, 6) + " over " + juce::String (nU0)
                   + " of its " + juce::String (lenU0) + " samples, peaks " + juce::String (peakU0 (wA), 4) + " / "
                   + juce::String (peakU0 (wB), 4) + ". The window moved as a whole: the loop at :565 runs"
                     " n = i0..i1 and advances the phase at :651-653, so every sample after the onset is one"
                     " increment late, which is the 0.0179 U39 row two measured rather than a fade artefact. The 113 that do"
                     " NOT survive prove the distinction this row is about: a straddle in the text is not a straddle"
                     " in the window, and the block-relative subtraction at :367 decides which is which. Unlike U39"
                     " no ULP was manufactured - the value came from the projection's own division.");
    }

    // ------------------------------------------------------------------- U41: the millisecond field writes back
    // U40 proved a save moves an onset by a sample. The view bar's numeric time field moves it further and it is a
    // write path, not a read path: ScoreViewBar.h:160 shows the selected point as juce::String (tSec * 1000.0, 1),
    // :80-81 fire commitTime on Return AND on focus loss, and :378 parses that text with getDoubleValue() / 1000.0.
    // MainComponentLayout.cpp:518-525 (wired at :684) hands it to ScoreEditor::setSelectionTime at
    // ScoreEditor.cpp:899-921, which refuses std::abs (dt) < 1e-9 at :905 and otherwise moves EVERY selected point by
    // dt under jlimit (0.0, page->durationSec, p.t + dt) at :913, then stable_sorts them. So clicking into the box and
    // clicking out re-quantises the arc to the 0.1 ms grid, which is 4.41 samples at 44,100 Hz - a thousand times
    // coarser than the file's 15 places. Row one sweeps the U40 grid through the field; row two proves the identity
    // behind it and finds that the engine's ceiling over-reads a sample for 126 of the grid's times, 33 of them
    // survivors the field does not touch at all; row three drives the real editor and shows the visit is one-shot;
    // row four finds the page cap clipping a tail; row five hears it and sets it against the save on the same time.
    {
        const double srU1 = 44100.0;
        const int blkU1 = 512;
        const int lenU1 = 198450;                   // 4.5 s, so the worst case onset at 35,000 fits
        const auto wavesU1 = upic::defaultWaveforms();
        const auto envsU1 = upic::defaultEnvelopes();
        const std::vector<upic::SampleSlot> noSlotsU1;

        auto bitsU1 = [] (double v) { juce::uint64 b = 0; std::memcpy (&b, &v, sizeof (b)); return b; };
        auto ceilU1 = [srU1] (double t) { return (juce::int64) std::ceil (t * srU1); };
        auto sampU1 = [srU1] (double t) { return (juce::int64) std::llround (t * srU1); };
        auto engI0U1 = [srU1, blkU1] (double t) -> juce::int64
        {
            const juce::int64 absU1 = (juce::int64) std::ceil (t * srU1);
            const juce::int64 doneU1 = (absU1 / blkU1) * blkU1;
            return doneU1 + (juce::int64) std::ceil ((t - (double) doneU1 / srU1) * srU1);
        };
        auto writeU1 = [] (double v) { return juce::JSON::toString (juce::var (v)); };
        auto readU1 = [] (const juce::String& s) { return static_cast<double> (juce::JSON::fromString (s)); };
        // the widget's own two expressions, verbatim from ScoreViewBar.h:160 and :378
        auto msTextU1 = [] (double t) { return juce::String (t * 1000.0, 1); };
        auto fieldU1 = [&msTextU1] (double t) { return msTextU1 (t).getDoubleValue () / 1000.0; };
        auto mkArcU1 = [] (double s, double e, double hz, int id)
        {
            upic::Arc a;
            a.id = id; a.mode = 0; a.waveformId = 0; a.envelopeId = 0; a.intensity = 1.0f;
            a.points = { { s, hz }, { e, hz } };
            return a;
        };
        auto renderU1 = [&] (const upic::Arc& a, std::vector<float>& dest)
        {
            upic::Page pg; pg.durationSec = 4.6; pg.arcs.push_back (a);
            UpicEngine e;
            e.prepare (srU1, 8192);
            e.setOverloadGuardEnabled (false);       // the clock must not decide a comparison (UpicEngine.h:433)
            for (int done = 0; done < lenU1; done += blkU1)
            {
                const int n = std::min (blkU1, lenU1 - done);
                e.render (pg, (double) done / srU1, wavesU1, envsU1, noSlotsU1,
                          dest.data() + done, nullptr, n, 1.0f);
            }
        };
        auto peakU1 = [] (const std::vector<float>& b) { double m = 0.0;
            for (size_t i = 0; i < b.size(); ++i) m = juce::jmax (m, (double) std::abs (b[i])); return m; };
        auto diffU1 = [] (const std::vector<float>& a, const std::vector<float>& b) { double m = 0.0;
            for (size_t i = 0; i < a.size(); ++i) m = juce::jmax (m, (double) std::abs (a[i] - b[i])); return m; };
        auto ndiffU1 = [] (const std::vector<float>& a, const std::vector<float>& b) { int c = 0;
            for (size_t i = 0; i < a.size(); ++i) if (a[i] != b[i]) ++c; return c; };

        int totU1 = 0, keptU1 = 0, movedU1 = 0, movedI0U1 = 0, movedModU1 = 0;
        int keptIntU1 = 0, keptCeilU1 = 0, ceilOverU1 = 0, ceilOverKeptU1 = 0;
        const double exU1 = (9 / 4.0 * 60.0) / 50.0;      // 2.7 s at bpm 50 beat 2.25, n = 119,070
        double maxShU1 = 0.0, minShU1 = 1e30, firstShU1 = 0.0;
        int maxBpmU1 = 0, maxKU1 = 0, firstBpmU1 = 0, firstKU1 = 0;
        double firstTU1 = 0.0, firstFU1 = 0.0;
        bool keptExactU1 = true, insideHalfU1 = true;
        for (int bpm = 40; bpm <= 240; ++bpm)
        {
            for (int k = 1; k <= 64; ++k)
            {
                if ((661500LL * k) % bpm) continue;
                const double tv = (k / 4.0 * 60.0) / bpm;
                const double fv = fieldU1 (tv);
                ++totU1;
                if (ceilU1 (tv) != sampU1 (tv)) ++ceilOverU1;
                if (bitsU1 (fv) == bitsU1 (tv))
                {
                    ++keptU1;
                    if (sampU1 (tv) % 441 == 0) ++keptIntU1;      // 441 samples = 10 ms = a hundred grid steps
                    if (ceilU1 (tv) % 441 == 0) ++keptCeilU1;
                    if (ceilU1 (tv) != sampU1 (tv)) ++ceilOverKeptU1;
                    if (fv != tv) keptExactU1 = false;
                    continue;
                }
                ++movedU1;
                if (sampU1 (tv) % 441 != 0) ++movedModU1;
                const double sh = (fv - tv) * srU1;
                if (std::abs (sh) > maxShU1) { maxShU1 = std::abs (sh); maxBpmU1 = bpm; maxKU1 = k; }
                if (std::abs (sh) < minShU1) minShU1 = std::abs (sh);
                if (std::abs (sh) > srU1 / 20000.0) insideHalfU1 = false;   // 2.205 samples = half a grid step
                if (engI0U1 (fv) != engI0U1 (tv)) ++movedI0U1;
                if (firstBpmU1 == 0) { firstBpmU1 = bpm; firstKU1 = k; firstTU1 = tv; firstFU1 = fv; firstShU1 = sh; }
            }
        }

        check (totU1 == 2340 && keptU1 == 940 && movedU1 == 1400 && movedI0U1 == 1170
                   && maxBpmU1 == 189 && maxKU1 == 10 && (int) std::lround (maxShU1 * 1000.0) == 2170
                   && firstBpmU1 == 42 && firstKU1 == 1 && (int) std::lround (firstShU1 * 1000.0) == -1890,
               "U41 the millisecond field is a 0.1 ms grid, so 1400 of the exact times move and 1170 move the window",
               juce::String (totU1) + " of the grid's times are exact whole sample counts; " + juce::String (movedU1)
                   + " of them are not a whole number of 0.1 ms steps, so the field moves them and "
                   + juce::String (keptU1) + " are and the editor refuses the write. " + juce::String (movedI0U1)
                   + " of the moved ones also move the engine's i0. The largest shift is "
                   + juce::String (maxShU1, 3) + " samples at " + juce::String (maxBpmU1) + " bpm beat "
                   + juce::String ((double) maxKU1 / 4.0, 2) + "; the first in sweep order is "
                   + juce::String (firstBpmU1) + " bpm beat " + juce::String ((double) firstKU1 / 4.0, 2) + " = "
                   + juce::String (firstTU1, 17) + ", shown as " + msTextU1 (firstTU1) + ", which writes back "
                   + juce::String (firstFU1, 17) + ".");

        check (keptU1 == keptIntU1 && keptIntU1 == 940 && keptCeilU1 == 907 && ceilOverU1 == 126
                   && ceilOverKeptU1 == 33 && keptU1 - keptCeilU1 == ceilOverKeptU1
                   && movedModU1 == movedU1 && movedU1 == 1400 && keptExactU1 && insideHalfU1
                   && (int) std::lround (minShU1 * 1000.0) == 70 && std::abs (srU1 / 10000.0 - 4.41) < 1e-12
                   && (int) std::lround (srU1 / 10000.0 * 100.0) == 441
                   && bitsU1 (fieldU1 (exU1)) == bitsU1 (exU1) && sampU1 (exU1) == 119070
                   && ceilU1 (exU1) == 119071 && engI0U1 (exU1) == 119071 && msTextU1 (exU1) == "2700.0",
               "U41 a time survives the field exactly when its sample count is a multiple of 441, and the ceiling "
               "over-reads 33 of them",
               juce::String (keptU1) + " survive by bit identity and " + juce::String (keptIntU1)
                   + " by the rounded sample count, counted the two ways inside this row; " + juce::String (movedModU1)
                   + " move and none of them is a multiple of 441. The engine's own ceiling finds only "
                   + juce::String (keptCeilU1) + " survivors because ceil (t * sr) sits one past llround (t * sr) for "
                   + juce::String (ceilOverU1) + " of the grid's times, " + juce::String (ceilOverKeptU1)
                   + " of them survivors: bpm 50 beat 2.25 is shown as 2700.0 and written back unchanged, yet its true "
                   "sample " + juce::String (sampU1 (exU1)) + " is one below the window start "
                   + juce::String (engI0U1 (exU1)) + ". 0.1 ms is " + juce::String (srU1 / 10000.0, 2)
                   + " samples, so no shift can exceed half of it: the biggest is " + juce::String (maxShU1, 3)
                   + " and the smallest nonzero is " + juce::String (minShU1, 3) + ".");

        // row three drives the real editor, so the guard at :905 and the write at :913 are the production ones
        {
            upic::Page pgU1; pgU1.durationSec = 4.6;
            upic::Arc aU1;
            aU1.id = 4101; aU1.mode = 0; aU1.waveformId = 0; aU1.envelopeId = 0; aU1.intensity = 1.0f;
            const double t0U1 = (10 / 4.0 * 60.0) / 189.0;      // the worst case row one found, n = 35,000
            aU1.points = { { t0U1, 233.0 }, { t0U1 + 0.5, 300.0 } };
            pgU1.arcs.push_back (aU1);
            std::vector<upic::Waveform> wvU1;
            double phU1 = 0.0;
            juce::CriticalSection lkU1;
            ScoreEditor edU1;
            edU1.setModelLock (&lkU1);
            edU1.bind (&pgU1, &wvU1, &phU1, nullptr);
            edU1.setSize (1000, 400);
            edU1.setSelectedArcs ({ 4101 });

            double anU1 = 0.0, afU1 = 0.0;
            const bool anchoredU1 = edU1.selectionAnchor (anU1, afU1) && bitsU1 (anU1) == bitsU1 (t0U1);
            const double shownU1 = fieldU1 (t0U1);
            const bool wroteU1 = edU1.setSelectionTime (shownU1);
            const double afterU1 = pgU1.arcs[0].points[0].t;
            const bool sameAsFieldU1 = std::abs (afterU1 - shownU1) < 1e-15;
            const bool fixedU1 = bitsU1 (fieldU1 (afterU1)) == bitsU1 (afterU1);
            const bool refusedU1 = ! edU1.setSelectionTime (fieldU1 (afterU1));
            const bool unchangedU1 = bitsU1 (pgU1.arcs[0].points[0].t) == bitsU1 (afterU1)
                                         && std::abs (pgU1.arcs[0].points[1].t - (afterU1 + 0.5)) < 1e-12;
            check (anchoredU1 && wroteU1 && sameAsFieldU1 && fixedU1 && refusedU1 && unchangedU1
                       && msTextU1 (afterU1) == msTextU1 (t0U1),
                   "U41 the visit writes once: the field then prints what it wrote, and a second commit is refused",
                   juce::String (t0U1, 17) + " is shown as " + msTextU1 (t0U1) + ", which parses back to "
                       + juce::String (shownU1, 17) + "; setSelectionTime accepted it ("
                       + juce::String (wroteU1 ? "yes" : "no") + ") and the point is now " + juce::String (afterU1, 17)
                       + ". The field reprints that as " + msTextU1 (afterU1) + ", which is a fixed point, so the "
                       "next commit is refused by the 1e-9 guard at ScoreEditor.cpp:905 and nothing moves.");
        }

        // row four: the tail is inside the page cap, so the same dt cannot be paid in full
        {
            upic::Page pgU2; pgU2.durationSec = 4.6;
            upic::Arc aU2;
            aU2.id = 4102; aU2.mode = 0; aU2.waveformId = 0; aU2.envelopeId = 0; aU2.intensity = 1.0f;
            const double t0U2 = (10 / 4.0 * 60.0) / 189.0;
            aU2.points = { { t0U2, 233.0 }, { 4.55, 300.0 }, { 4.6, 330.0 } };
            pgU2.arcs.push_back (aU2);
            std::vector<upic::Waveform> wvU2;
            double phU2 = 0.0;
            juce::CriticalSection lkU2;
            ScoreEditor edU2;
            edU2.setModelLock (&lkU2);
            edU2.bind (&pgU2, &wvU2, &phU2, nullptr);
            edU2.setSize (1000, 400);
            edU2.setSelectedArcs ({ 4102 });

            const double dtU2 = fieldU1 (t0U2) - t0U2;
            const bool wroteU2 = edU2.setSelectionTime (fieldU1 (t0U2));
            const double p0U2 = pgU2.arcs[0].points[0].t;
            const double p1U2 = pgU2.arcs[0].points[1].t;
            const double p2U2 = pgU2.arcs[0].points[2].t;
            const double gap1U2 = p1U2 - p0U2;
            const double gap2U2 = p2U2 - p1U2;
            check (wroteU2 && bitsU1 (p2U2) == bitsU1 (4.6) && std::abs (p1U2 - (4.55 + dtU2)) < 1e-12
                       && std::abs (p0U2 - (t0U2 + dtU2)) < 1e-12
                       && (int) std::lround ((0.05 - gap2U2) * srU1 * 100.0) == 217
                       && std::abs ((gap1U2 - (4.55 - t0U2)) * srU1) < 0.01
                       && p0U2 < p1U2 && p1U2 < p2U2,
                   "U41 at the page cap the shift is clipped, so the tail loses what the head gained",
                   "the arc ends exactly on durationSec = 4.6, so the +" + juce::String (dtU2 * srU1, 3)
                       + " sample move the head paid is refused for the tail: jlimit pins it back to "
                       + juce::String (p2U2, 17) + ". The middle point still moved by dt, so the last gap went from "
                       "0.05 s to " + juce::String (gap2U2 * srU1, 2) + " samples - it lost "
                       + juce::String ((0.05 - gap2U2) * srU1, 3) + " - while the first gap kept its length to "
                       "within " + juce::String (std::abs ((gap1U2 - (4.55 - t0U2)) * srU1), 6) + " of a sample.");
        }

        // row five: the same time through the file and through the field, heard
        {
            const double tA = (10 / 4.0 * 60.0) / 189.0;
            const double tSave = readU1 (writeU1 (tA));
            const double tField = fieldU1 (tA);
            const int i0A = (int) engI0U1 (tA), i0S = (int) engI0U1 (tSave), i0F = (int) engI0U1 (tField);
            std::vector<float> wA1 ((size_t) lenU1, 0.0f), wB1 ((size_t) lenU1, 0.0f), wC1 ((size_t) lenU1, 0.0f);
            renderU1 (mkArcU1 (tA, tA + 0.05, 233.0, 4103), wA1);
            renderU1 (mkArcU1 (tSave, tSave + 0.05, 233.0, 4103), wB1);
            renderU1 (mkArcU1 (tField, tField + 0.05, 233.0, 4103), wC1);
            const double dSaveU1 = diffU1 (wA1, wB1), dFieldU1 = diffU1 (wA1, wC1);
            const int nSaveU1 = ndiffU1 (wA1, wB1), nFieldU1 = ndiffU1 (wA1, wC1);
            check (ceilU1 (tA) == 35000 && ceilU1 (tSave) == 35001 && ceilU1 (tField) == 35003
                       && i0S != i0A && i0F != i0A && dFieldU1 > dSaveU1 && dFieldU1 > 0.02 && dFieldU1 < 0.12
                       && nFieldU1 >= nSaveU1 && nSaveU1 >= 1500 && nFieldU1 <= 2210
                       && peakU1 (wA1) > 0.001 && peakU1 (wC1) > 0.001,
                   "U41 and the field is louder than the file: the same time moves 1 sample through a save, 2.17 "
                   "through a click",
                   juce::String (ceilU1 (tA)) + " samples is exactly 100/126 s at bpm 189 beat 2.50. The file writes "
                       + writeU1 (tA) + ", which reads back as " + juce::String (tSave, 17) + " and takes "
                       + juce::String (ceilU1 (tSave)) + "; the field shows " + msTextU1 (tA) + ", which writes "
                       + juce::String (tField, 17) + " and takes " + juce::String (ceilU1 (tField)) + ". Rendered, "
                       "the save differs by " + juce::String (dSaveU1, 6) + " over " + juce::String (nSaveU1)
                       + " samples and the field by " + juce::String (dFieldU1, 6) + " over " + juce::String (nFieldU1)
                       + " of " + juce::String (lenU1) + ", peaks " + juce::String (peakU1 (wA1), 4) + " / "
                       + juce::String (peakU1 (wC1), 4) + ". Both move i0 (" + juce::String (i0A) + " to "
                       + juce::String (i0S) + " and " + juce::String (i0F) + "), and the field is the one the user "
                       "touches by accident.");
        }

        // ---- U42: what the history does with a click the model refused, and what it gives back
        // MainComponentLayout.cpp:518-525 opens the transaction before ScoreEditor.cpp:905 decides to refuse the commit,
        // so a no-op click is settled by CommandDispatcher.h:97-121's demotion and DocumentSession.h:157-171's dirty
        // restore rather than by any guard at the field itself. The precision question is the other half: the undo's
        // restore door is loadFromVar (pieceToVar (model)) (MainComponentJobs.cpp:346) and pieceToVar carries a point
        // time as a var double (ArcCodec.h:91), never as text - so the history can give back the ulp-off double the
        // field destroyed, which the file door cannot (juce_String.cpp:2286-2314 prints it first). Row one counts the
        // steps, row two reads the precision, row three the unsaved flag, row four the page cap collapsing a pair of
        // points onto one double, row five proves on the whole grid that a visit books at most one step.
        {
            const double t0U2 = (10 / 4.0 * 60.0) / 189.0;          // n = 35,000, U41's worst case
            const double t1U2 = fieldU1 (t0U2);
            const double dtU2 = t1U2 - t0U2;

            auto atU2 = [] (const std::vector<double>& v, size_t i)
            { return i < v.size () ? v[i] : -1.0; };
            auto mkRigU2 = [] (const std::vector<std::pair<double, double>>& pts, double dur)
            {
                const juce::String json = "{\"pages\":[{\"duration\":" + juce::String (dur, 17)
                    + ",\"nextArcId\":4210,\"arcs\":[{\"id\":4209,\"mode\":0,\"points\":[{\"t\":0,\"f\":233},"
                      "{\"t\":1,\"f\":300}]}]}]}";
                auto holder = std::make_unique<MainComponent> (true);
                holder->loadFromVar (juce::JSON::parse (json));
                SelfTestAccess::setCurArcPoints (*holder, pts);
                SelfTestAccess::selectArcs (*holder, { SelfTestAccess::lastArcOnPage (*holder).id });
                return holder;
            };

            // row one: the accepted commit is one step, the refused one is none, and neither leaves a command open
            {
                auto mcU2 = mkRigU2 ({ { t0U2, 233.0 }, { t0U2 + 0.5, 300.0 } }, 4.6);
                auto& shU2 = *mcU2;
                shU2.markPieceSaved();
                const int d0U2 = SelfTestAccess::undoDepth (shU2);
                const int rd0U2 = SelfTestAccess::redoDepthOf (shU2);
                const std::uint64_t r0U2 = SelfTestAccess::documentRevision (shU2);
                const bool open0U2 = SelfTestAccess::commandOpen (shU2);
                const bool savedU2 = ! SelfTestAccess::pieceDirty (shU2);
                const auto startU2 = SelfTestAccess::pointTimes (shU2);

                SelfTestAccess::fieldEditTime (shU2, t1U2);
                const auto wroteU2 = SelfTestAccess::pointTimes (shU2);
                const int d1U2 = SelfTestAccess::undoDepth (shU2);
                const int rd1U2 = SelfTestAccess::redoDepthOf (shU2);
                const std::uint64_t r1U2 = SelfTestAccess::documentRevision (shU2);
                const bool dirty1U2 = SelfTestAccess::pieceDirty (shU2);
                const bool open1U2 = SelfTestAccess::commandOpen (shU2);
                const juce::String labU2 = shU2.undoLabel();

                SelfTestAccess::fieldEditTime (shU2, fieldU1 (t1U2));
                const auto refU2 = SelfTestAccess::pointTimes (shU2);
                const int d2U2 = SelfTestAccess::undoDepth (shU2);
                const int rd2U2 = SelfTestAccess::redoDepthOf (shU2);
                const std::uint64_t r2U2 = SelfTestAccess::documentRevision (shU2);
                const bool dirty2U2 = SelfTestAccess::pieceDirty (shU2);
                const bool open2U2 = SelfTestAccess::commandOpen (shU2);

                check (startU2.size() == 2 && bitsU1 (atU2 (startU2, 0)) == bitsU1 (t0U2) && ! open0U2 && savedU2
                           && wroteU2.size() == 2 && bitsU1 (atU2 (wroteU2, 0)) == bitsU1 (t1U2)
                           && d1U2 == d0U2 + 1 && rd1U2 == rd0U2 && r1U2 == r0U2 + 1 && dirty1U2 && ! open1U2
                           && labU2 == "Move the point"
                           && d2U2 == d1U2 && rd2U2 == rd1U2 && r2U2 == r1U2 && dirty2U2 == dirty1U2 && ! open2U2
                           && refU2.size() == 2 && bitsU1 (atU2 (refU2, 0)) == bitsU1 (atU2 (wroteU2, 0))
                           && bitsU1 (atU2 (refU2, 1)) == bitsU1 (atU2 (wroteU2, 1)),
                       "U42 the field's write books one step and its refusal books none, and no transaction is left open",
                       juce::String (d0U2) + " -> " + juce::String (d1U2) + " -> " + juce::String (d2U2)
                           + " steps, revision " + juce::String ((long long) r0U2) + " -> "
                           + juce::String ((long long) r1U2) + " -> " + juce::String ((long long) r2U2)
                           + ", unsaved " + juce::String (savedU2 ? "no" : "yes") + "/"
                           + juce::String (dirty1U2 ? "yes" : "no") + "/" + juce::String (dirty2U2 ? "yes" : "no")
                           + ". The accepted commit moved the head "
                           + juce::String (dtU2 * srU1, 3) + " samples to " + juce::String (atU2 (wroteU2, 0), 17)
                           + " under the label \"" + labU2 + "\"; the visit's second commit is the one the editor refuses "
                           "because " + msTextU1 (t1U2) + " is the millisecond text that value already prints, and it "
                           "changed nothing at all - no step, no revision, no dirty move, both times bit-identical - so "
                           "Ctrl+Z after it finds the write, not the refusal.");
            }

            // row two: the undo gives back the double the field destroyed, which the save cannot
            {
                auto mcU2 = mkRigU2 ({ { t0U2, 233.0 }, { t0U2 + 0.5, 300.0 } }, 4.6);
                auto& shU2 = *mcU2;
                const auto startU2 = SelfTestAccess::pointTimes (shU2);
                const int d0U2 = SelfTestAccess::undoDepth (shU2);
                const int rd0U2 = SelfTestAccess::redoDepthOf (shU2);
                SelfTestAccess::fieldEditTime (shU2, t1U2);
                const auto wroteU2 = SelfTestAccess::pointTimes (shU2);
                const int d1U2 = SelfTestAccess::undoDepth (shU2);

                SelfTestAccess::undoPiece (shU2);
                const auto backU2 = SelfTestAccess::pointTimes (shU2);
                const int d2U2 = SelfTestAccess::undoDepth (shU2);
                const int rd2U2 = SelfTestAccess::redoDepthOf (shU2);
                const juce::String rlU2 = shU2.redoLabel();

                SelfTestAccess::redoPiece (shU2);
                const auto againU2 = SelfTestAccess::pointTimes (shU2);
                const int d3U2 = SelfTestAccess::undoDepth (shU2);

                const double viaFileU2 = readU1 (writeU1 (t0U2));
                check (bitsU1 (atU2 (wroteU2, 0)) == bitsU1 (t1U2) && d1U2 == d0U2 + 1
                           && backU2.size() == 2 && bitsU1 (atU2 (backU2, 0)) == bitsU1 (atU2 (startU2, 0))
                           && bitsU1 (atU2 (backU2, 1)) == bitsU1 (atU2 (startU2, 1)) && d2U2 == d0U2 && rd2U2 == rd0U2 + 1
                           && rlU2 == "Move the point" && bitsU1 (atU2 (againU2, 0)) == bitsU1 (atU2 (wroteU2, 0))
                           && d3U2 == d1U2 && bitsU1 (viaFileU2) != bitsU1 (t0U2),
                       "U42 undo gives back the double the field destroyed, because the snapshot carries a double and "
                       "not the field's text",
                       "the click put " + juce::String (atU2 (wroteU2, 0), 17) + " in the head and undo put back "
                           + juce::String (atU2 (backU2, 0), 17) + " - bit-identical to the "
                           + juce::String (atU2 (startU2, 0), 17) + " the arc started with, at depth "
                           + juce::String (d0U2) + "/" + juce::String (d1U2)
                           + "/" + juce::String (d2U2) + " with the redo labelled \"" + rlU2 + "\". The same value sent "
                           "through the file comes back as " + juce::String (viaFileU2, 17) + ", one step off: the "
                           "history's restore door is loadFromVar (pieceToVar (model)) and pieceToVar writes the time as "
                           "a var double, so nothing prints it on the way, while the save prints 15 places first.");
            }

            // row three: undoing the click leaves the piece asking for a save it does not need
            {
                auto mcU2 = mkRigU2 ({ { t0U2, 233.0 }, { t0U2 + 0.5, 300.0 } }, 4.6);
                auto& shU2 = *mcU2;
                shU2.markPieceSaved();
                const auto savedU2 = SelfTestAccess::pointTimes (shU2);
                const std::uint64_t r0U2 = SelfTestAccess::documentRevision (shU2);
                const int d0U2 = SelfTestAccess::undoDepth (shU2);
                SelfTestAccess::fieldEditTime (shU2, t1U2);
                const std::uint64_t rClickU2 = SelfTestAccess::documentRevision (shU2);
                const bool dirtyClickU2 = shU2.pieceHasUnsavedChanges ();
                SelfTestAccess::undoPiece (shU2);
                const auto backU2 = SelfTestAccess::pointTimes (shU2);
                const std::uint64_t r1U2 = SelfTestAccess::documentRevision (shU2);
                const bool dirtyUndoU2 = shU2.pieceHasUnsavedChanges ();

                check (dirtyClickU2 && backU2.size() == 2 && savedU2.size() == 2
                           && bitsU1 (atU2 (backU2, 0)) == bitsU1 (atU2 (savedU2, 0))
                           && bitsU1 (atU2 (backU2, 1)) == bitsU1 (atU2 (savedU2, 1)) && dirtyUndoU2
                           && rClickU2 == r0U2 + 1 && r1U2 == rClickU2 + 3 && r1U2 == r0U2 + 4
                           && SelfTestAccess::undoDepth (shU2) == d0U2,
                       "U42 undoing the click leaves the piece unsaved although every time matches the saved file",
                       "saved, clicked, undone: both point times are bit-identical to what the piece held when it was "
                           "marked saved (" + juce::String (atU2 (backU2, 0), 17) + ", "
                           + juce::String (atU2 (backU2, 1), 17) + "), yet the unsaved flag is up"
                           + " and the revision moved four times - "
                           + juce::String ((long long) r0U2) + " to " + juce::String ((long long) rClickU2)
                           + " to " + juce::String ((long long) r1U2)
                           + ": once for the click and three times for the undo, because loadFromVar's commitPieceModel "
                           "marks the model changed once for the replaced piece (MainComponentPiece.cpp:169) and once "
                           "more for the carried pitch modes (:225), and restorePieceModel marks it a third time "
                           "unconditionally (MainComponentJobs.cpp:353). An undo is a change even when it restores the "
                           "saved state exactly.");
            }

            // row four: the cap collapses two points onto one double and undo separates them again
            {
                auto mcU2 = mkRigU2 ({ { t0U2, 233.0 }, { 4.59999, 300.0 }, { 4.6, 330.0 } }, 4.6);
                auto& shU2 = *mcU2;
                const auto startU2 = SelfTestAccess::pointTimes (shU2);
                const double durU2 = SelfTestAccess::pageDuration (shU2);
                const int d0U2 = SelfTestAccess::undoDepth (shU2);
                SelfTestAccess::fieldEditTime (shU2, t1U2);
                const auto wroteU2 = SelfTestAccess::pointTimes (shU2);
                SelfTestAccess::undoPiece (shU2);
                const auto backU2 = SelfTestAccess::pointTimes (shU2);
                const int d1U2 = SelfTestAccess::undoDepth (shU2);
                const int rd1U2 = SelfTestAccess::redoDepthOf (shU2);
                SelfTestAccess::redoPiece (shU2);
                const auto againU2 = SelfTestAccess::pointTimes (shU2);
                const double gapBeforeU2 = (atU2 (startU2, 2) - atU2 (startU2, 1)) * srU1;
                const double gapAfterU2 = (atU2 (wroteU2, 2) - atU2 (wroteU2, 1)) * srU1;
                const double gapBackU2 = (atU2 (backU2, 2) - atU2 (backU2, 1)) * srU1;

                check (startU2.size() == 3 && wroteU2.size() == 3 && bitsU1 (atU2 (startU2, 2)) == bitsU1 (durU2)
                           && bitsU1 (atU2 (wroteU2, 0)) == bitsU1 (t1U2)
                           && bitsU1 (atU2 (wroteU2, 1)) == bitsU1 (durU2) && bitsU1 (atU2 (wroteU2, 2)) == bitsU1 (durU2)
                           && std::abs (gapBeforeU2 - 0.441) < 0.001 && gapAfterU2 == 0.0
                           && backU2.size() == 3 && bitsU1 (atU2 (backU2, 0)) == bitsU1 (atU2 (startU2, 0))
                           && bitsU1 (atU2 (backU2, 1)) == bitsU1 (atU2 (startU2, 1))
                           && bitsU1 (atU2 (backU2, 2)) == bitsU1 (atU2 (startU2, 2))
                           && atU2 (backU2, 0) < atU2 (backU2, 1) && atU2 (backU2, 1) < atU2 (backU2, 2)
                           && std::abs (gapBackU2 - gapBeforeU2) < 1e-9
                           && d1U2 == d0U2 && rd1U2 >= 1 && againU2.size() == 3
                           && bitsU1 (atU2 (againU2, 1)) == bitsU1 (atU2 (againU2, 2)),
                       "U42 the cap can collapse two points onto one time and undo separates them again",
                       "the arc's last two points were " + juce::String (atU2 (startU2, 1), 17) + " and "
                           + juce::String (atU2 (startU2, 2), 17) + ", " + juce::String (gapBeforeU2, 3)
                           + " samples apart. One click moves both by the same dt, so both pass durationSec = "
                           + juce::String (durU2, 17) + " and jlimit hands each of them back the cap itself: the arc "
                           "ends with two points at one time, " + juce::String (atU2 (wroteU2, 1), 17) + " and "
                           + juce::String (atU2 (wroteU2, 2), 17) + ", a gap of " + juce::String (gapAfterU2, 3)
                           + " samples. The sort cannot be blamed - a translation never reorders - and the collapse is "
                           "the field's own doing. One Ctrl+Z separates them to their original bits and the gap "
                           "returns to " + juce::String (gapBackU2, 3) + "; the redo collapses them to one double "
                           "again, so what the history stores is the collapsed arc, not the intended one.");
            }

            // row five: over the whole grid a visit books at most one step, so the refusal in row one is the rule
            {
                int need0U2 = 0, need1U2 = 0, need2U2 = 0, totU2 = 0;
                double worstU2 = 0.0;
                int worstBpmU2 = 0, worstKU2 = 0;
                bool reprintsU2 = true;
                for (int bpmU2 = 40; bpmU2 <= 240; ++bpmU2)
                {
                    for (int kU2 = 1; kU2 <= 64; ++kU2)
                    {
                        if ((661500 * kU2) % bpmU2) continue;
                        ++totU2;
                        const double tU2 = (kU2 / 4.0 * 60.0) / bpmU2;
                        const double aU2 = fieldU1 (tU2);
                        const double bU2 = fieldU1 (aU2);
                        const double cU2 = fieldU1 (bU2);
                        if (bitsU1 (aU2) == bitsU1 (tU2)) ++need0U2;
                        else if (bitsU1 (bU2) == bitsU1 (aU2)) ++need1U2;
                        else ++need2U2;
                        const double tenthsU2 = std::floor (msTextU1 (aU2).getDoubleValue() * 10.0 + 0.5);
                        const double errU2 = std::abs (aU2 * 1000.0 - tenthsU2 / 10.0);
                        if (errU2 > worstU2) { worstU2 = errU2; worstBpmU2 = bpmU2; worstKU2 = kU2; }
                        if (msTextU1 (bU2) != msTextU1 (aU2) || bitsU1 (cU2) != bitsU1 (bU2)) reprintsU2 = false;
                    }
                }
                // booked margin: the iterate never comes within 1e-9 ms of the tenth it printed (measured 1.82e-12),
                // which is what lets the C++ widget and the exact-rational route classify the same grid the same way.
                check (totU2 == 2340 && need0U2 == 940 && need1U2 == 1400 && need2U2 == 0
                           && need0U2 + need1U2 + need2U2 == totU2 && reprintsU2 && worstU2 < 1e-9
                           && bitsU1 (t0U2 + dtU2) == bitsU1 (t1U2),
                       "U42 the field is idempotent on the whole grid: 940 times need no click, 1400 need one, none "
                       "need two",
                       juce::String (totU2) + " grid times: " + juce::String (need0U2) + " are already fixed points of "
                           "the field and book nothing, " + juce::String (need1U2) + " move once and land on a tenth of a "
                           "millisecond, and " + juce::String (need2U2) + " need a second accepted click - none, so one "
                           "visit is at most one undo step however the arc is placed. Every first image reprints its own "
                           "text, the worst of them by " + juce::String (worstU2, 15) + " ms of error at bpm "
                           + juce::String (worstBpmU2) + " beat " + juce::String (worstKU2 / 4.0, 2) + ", ten orders "
                           "inside half a grid step, which is why this route and the exact one cannot disagree.");
            }
        }

    // --- U43: the shared-arc-id oscillator phase ---------------------------------
    // The oscillator phase pool keys one double per arc.id (UpicEngine.cpp:598
    // `double& ph = phaseFor (arc.id)`, phaseFor at :952-971, phaseSlotFor at :922-926,
    // releasePhaseSlot at :976-979). Two arcs sharing one id on one page therefore bind
    // the same accumulator: A leaves its phase to B and B leaves its phase to the next
    // block's A. A loaded piece cannot bring that page to the engine - pageFromVar runs
    // uniquifyIds (PageCodec.h:182, Ids.h:28-57) and keeps the first id, renaming a
    // duplicate - but a directly built Page reaches render without that door. These
    // five rows measure the consequence and the door.
    {
        const double srU = 44100.0;
        const int blkU = 1024;
        const int halfU = 512;
        auto wavesU = upic::defaultWaveforms();
        auto envsU = upic::defaultEnvelopes();
        const std::vector<upic::SampleSlot> noSlotsU;

        auto arcU = [] (int id, double freq)
        {
            upic::Arc a;
            a.id = id;
            a.mode = 0;
            a.waveformId = 0;
            a.envelopeId = 0;
            a.intensity = 1.0f;
            a.points = { { 0.0, freq }, { 1.0, freq } };
            return a;
        };
        const upic::Arc a233 = arcU (7, 233.0);
        const upic::Arc b587Same = arcU (7, 587.0);
        const upic::Arc b587 = arcU (8, 587.0);

        auto pageU = [&] (const upic::Arc& first, const upic::Arc& second)
        {
            upic::Page p;
            p.durationSec = 1.0;
            p.arcs = { first, second };
            return p;
        };
        auto prepU = [&] (UpicEngine& e)
        {
            e.prepare (srU, 8192);
            e.setOverloadGuardEnabled (false);
        };
        auto peakU = [] (const std::vector<float>& x)
        {
            double pk = 0.0;
            for (float v : x) pk = juce::jmax (pk, (double) std::abs (v));
            return pk;
        };
        auto maxDiffU = [] (const std::vector<float>& x, const std::vector<float>& y)
        {
            double m = 0.0;
            for (size_t i = 0; i < x.size(); ++i)
                m = juce::jmax (m, std::abs ((double) x[i] - (double) y[i]));
            return m;
        };

        // one 1024-sample block each: the shared id 7 twice, then distinct ids 7 and 8
        const upic::Page pgSharedU = pageU (a233, b587Same);
        const upic::Page pgDistinctU = pageU (a233, b587);
        UpicEngine eSharedU, eDistinctU;
        prepU (eSharedU);
        prepU (eDistinctU);
        std::vector<float> sharedU ((size_t) blkU, 0.0f);
        std::vector<float> distinctU ((size_t) blkU, 0.0f);
        eSharedU.render (pgSharedU, 0.0, wavesU, envsU, noSlotsU,
                         sharedU.data(), nullptr, blkU, 1.0f);
        eDistinctU.render (pgDistinctU, 0.0, wavesU, envsU, noSlotsU,
                           distinctU.data(), nullptr, blkU, 1.0f);

        const int shOccU = SelfTestAccess::phaseOccupancy (eSharedU);
        const int dsOccU = SelfTestAccess::phaseOccupancy (eDistinctU);
        const double shPeakU = peakU (sharedU);
        const double dsPeakU = peakU (distinctU);
        const double shVsDsU = maxDiffU (sharedU, distinctU);
        check (shOccU == 1 && dsOccU == 2 && shPeakU > 0.001 && dsPeakU > 0.001
                   && shVsDsU > 0.001,
               "U43 two arcs carrying one id share one phase slot and render apart from distinct ids",
               "phase occupancy " + juce::String (shOccU) + " for the shared id against "
                   + juce::String (dsOccU) + " for the distinct pair; peaks "
                   + juce::String (shPeakU, 4) + " / " + juce::String (dsPeakU, 4)
                   + ", max sample difference " + juce::String (shVsDsU, 4));

        // R2: reverse the arc order. Distinct ids keep their own slots and the two finite
        // samples add commutatively, so the sum is bit-identical; one shared slot makes
        // each arc start from the other's leftover phase.
        UpicEngine eSharedRevU, eDistinctRevU;
        prepU (eSharedRevU);
        prepU (eDistinctRevU);
        std::vector<float> sharedRevU ((size_t) blkU, 0.0f);
        std::vector<float> distinctRevU ((size_t) blkU, 0.0f);
        eSharedRevU.render (pageU (b587Same, a233), 0.0, wavesU, envsU, noSlotsU,
                            sharedRevU.data(), nullptr, blkU, 1.0f);
        eDistinctRevU.render (pageU (b587, a233), 0.0, wavesU, envsU, noSlotsU,
                              distinctRevU.data(), nullptr, blkU, 1.0f);
        const double shOrderU = maxDiffU (sharedU, sharedRevU);
        const double dsOrderU = maxDiffU (distinctU, distinctRevU);
        const double shRevPeakU = peakU (sharedRevU);
        const double dsRevPeakU = peakU (distinctRevU);
        check (shOrderU > 0.001 && dsOrderU == 0.0
                   && shPeakU > 0.001 && dsPeakU > 0.001
                   && shRevPeakU > 0.001 && dsRevPeakU > 0.001,
               "U43 a duplicate id makes the sum depend on arc order, where distinct ids add to the same bits",
               "shared-order max diff " + juce::String (shOrderU, 4) + ", distinct-order max diff "
                   + juce::String (dsOrderU, 4) + " (exact), peaks "
                   + juce::String (shPeakU, 4) + " / " + juce::String (shRevPeakU, 4) + " and "
                   + juce::String (dsPeakU, 4) + " / " + juce::String (dsRevPeakU, 4));

        // R3: split the same 1024 samples at 512. A distinct id continues its own phase
        // across the call; a shared id hands the pool's one double from A to B inside each
        // block, so the split changes when the hand-off happens.
        UpicEngine eSharedSplitU, eDistinctSplitU;
        prepU (eSharedSplitU);
        prepU (eDistinctSplitU);
        std::vector<float> sharedSplitU ((size_t) blkU, 0.0f);
        std::vector<float> distinctSplitU ((size_t) blkU, 0.0f);
        const double tHalfU = (double) halfU / srU;
        eSharedSplitU.render (pgSharedU, 0.0, wavesU, envsU, noSlotsU,
                              sharedSplitU.data(), nullptr, halfU, 1.0f);
        eSharedSplitU.render (pgSharedU, tHalfU, wavesU, envsU, noSlotsU,
                              sharedSplitU.data() + halfU, nullptr, halfU, 1.0f);
        eDistinctSplitU.render (pgDistinctU, 0.0, wavesU, envsU, noSlotsU,
                                distinctSplitU.data(), nullptr, halfU, 1.0f);
        eDistinctSplitU.render (pgDistinctU, tHalfU, wavesU, envsU, noSlotsU,
                                distinctSplitU.data() + halfU, nullptr, halfU, 1.0f);
        const double shSplitDiffU = maxDiffU (sharedU, sharedSplitU);
        const double dsSplitDiffU = maxDiffU (distinctU, distinctSplitU);
        const double shSplitPeakU = peakU (sharedSplitU);
        const double dsSplitPeakU = peakU (distinctSplitU);
        check (shSplitDiffU > 0.001 && dsSplitDiffU < 1e-4
                   && shPeakU > 0.001 && dsPeakU > 0.001
                   && shSplitPeakU > 0.001 && dsSplitPeakU > 0.001,
               "U43 a duplicate id makes the render depend on the block split, where distinct ids agree across it",
               "shared single-vs-split max diff " + juce::String (shSplitDiffU, 4)
                   + ", distinct " + juce::String (dsSplitDiffU, 12) + " (bound 1e-4), peaks "
                   + juce::String (shSplitPeakU, 4) + " / " + juce::String (dsSplitPeakU, 4));

        // R4: the stored state after the block. Predicted from double arithmetic:
        // shared 0.04036281179138923 (B's 587 Hz continues A's leftover),
        // distinct 0.41024943310659845 (233 Hz) in slot 0 and 0.6301133786847921 (587 Hz) in slot 1.
        const int shId0U = SelfTestAccess::phaseIdAt (eSharedU, 0);
        const double shPh0U = SelfTestAccess::phaseValueAt (eSharedU, 0);
        eSharedU.noteOffArc (7);
        const int shOccAfterU = SelfTestAccess::phaseOccupancy (eSharedU);

        const int dsId0U = SelfTestAccess::phaseIdAt (eDistinctU, 0);
        const int dsId1U = SelfTestAccess::phaseIdAt (eDistinctU, 1);
        const double dsPh0U = SelfTestAccess::phaseValueAt (eDistinctU, 0);
        const double dsPh1U = SelfTestAccess::phaseValueAt (eDistinctU, 1);
        eDistinctU.noteOffArc (7);
        const int dsOccAfterU = SelfTestAccess::phaseOccupancy (eDistinctU);
        const int dsId0AfterU = SelfTestAccess::phaseIdAt (eDistinctU, 0);
        const int dsId1AfterU = SelfTestAccess::phaseIdAt (eDistinctU, 1);
        const double dsPh1AfterU = SelfTestAccess::phaseValueAt (eDistinctU, 1);
        const double wantShU = 0.04036281179138923;
        const double wantDs0U = 0.41024943310659845;
        const double wantDs1U = 0.6301133786847921;
        check (shOccU == 1 && shId0U == 7 && std::abs (shPh0U - wantShU) <= 1e-9
                   && shOccAfterU == 0
                   && dsOccU == 2 && dsId0U == 7 && dsId1U == 8
                   && std::abs (dsPh0U - wantDs0U) <= 1e-9
                   && std::abs (dsPh1U - wantDs1U) <= 1e-9
                   && dsOccAfterU == 1 && dsId0AfterU == -1 && dsId1AfterU == 8
                   && std::abs (dsPh1AfterU - wantDs1U) <= 1e-9,
               "U43 one shared slot holds the last arc's phase and one release frees both arcs",
               "shared slot 0 id " + juce::String (shId0U) + " holds "
                   + juce::String (shPh0U, 17) + " (booked " + juce::String (wantShU, 17)
                   + "), noteOffArc(7) leaves occupancy " + juce::String (shOccAfterU)
                   + "; distinct slots hold ids " + juce::String (dsId0U) + "/" + juce::String (dsId1U)
                   + " and " + juce::String (dsPh0U, 17) + " / " + juce::String (dsPh1U, 17)
                   + " (booked " + juce::String (wantDs0U, 17) + " / " + juce::String (wantDs1U, 17)
                   + "), noteOffArc(7) leaves occupancy " + juce::String (dsOccAfterU)
                   + " with slot 0 id " + juce::String (dsId0AfterU) + " and slot 1 unchanged at "
                   + juce::String (dsPh1AfterU, 17));

        // R5: the file door. pageFromVar calls uniquifyIds on the arcs, which keeps the
        // first id and hands the duplicate the first free id (here 1, since nextArcId 1
        // is only a suggestion and the loaded page derives nextArcId from the arcs).
        int renamedU = 0;
        const upic::Page loadedU = upic::pageFromVar (juce::JSON::parse (
            "{\"duration\":1,\"nextArcId\":1,\"arcs\":["
            "{\"id\":7,\"mode\":0,\"waveformId\":0,\"envelopeId\":0,\"intensity\":1,"
            "\"points\":[{\"t\":0,\"f\":233},{\"t\":1,\"f\":233}]},"
            "{\"id\":7,\"mode\":0,\"waveformId\":0,\"envelopeId\":0,\"intensity\":1,"
            "\"points\":[{\"t\":0,\"f\":587},{\"t\":1,\"f\":587}]}]}"), &renamedU);
        UpicEngine eLoadedU;
        prepU (eLoadedU);
        std::vector<float> loadedAudioU ((size_t) blkU, 0.0f);
        eLoadedU.render (loadedU, 0.0, wavesU, envsU, noSlotsU,
                         loadedAudioU.data(), nullptr, blkU, 1.0f);
        const int loadedOccU = SelfTestAccess::phaseOccupancy (eLoadedU);
        const double loadedPeakU = peakU (loadedAudioU);
        const double loadedDiffU = maxDiffU (distinctU, loadedAudioU);
        const bool loadedIdsU = loadedU.arcs.size() == 2
                                && loadedU.arcs[0].id == 7 && loadedU.arcs[1].id == 1
                                && loadedU.nextArcId == 8;
        check (renamedU == 1 && loadedIdsU && loadedOccU == 2
                   && loadedPeakU > 0.001 && loadedDiffU < 1e-4,
               "U43 the file door separates a duplicate id before the engine can see it",
               "pageFromVar renamed " + juce::String (renamedU) + " id(s), arcs came back as "
                   + (loadedU.arcs.size() >= 2
                          ? juce::String (loadedU.arcs[0].id) + " and " + juce::String (loadedU.arcs[1].id)
                          : juce::String ("? (only ") + juce::String ((int) loadedU.arcs.size()) + ")")
                   + ", nextArcId " + juce::String (loadedU.nextArcId)
                   + "; rendering the loaded page takes " + juce::String (loadedOccU)
                   + " phase slots, peaks " + juce::String (loadedPeakU, 4)
                   + " and differs from the distinct-id control by " + juce::String (loadedDiffU, 12)
                   + " (bound 1e-4). Ids.h:28-57 and PageCodec.h:176-192 close this door for "
                     "loaded pieces; only a Page built directly in memory reaches the collision.");
    }

    // --- U44: the other id-keyed pools (sample, PM, additive, live) ---------------
    // U43 measured the oscillator phase pool's id key; the same lookup shape keys
    // the four sounding pools (sampleSlotFor, pmSlotFor, additiveSlotFor, liveSlotFor,
    // UpicEngine.cpp:928-950). Each render loop takes its slot by arc.id alone
    // (:462-464 sample, :483-485 PM, :536-538 additive, :1375-1379 live), so two arcs
    // on one page carrying the same id share one voice state: the second continues the
    // first's instead of anchoring fresh. noteOffArc (arcId) calls all five releases
    // by id (:117-124), so one release frees the shared id from every pool that holds
    // it. The pools are separate containers, so arcs of different modes carrying one
    // id do not collide with each other; R5 measures all four at once.
    {
        const double srU44 = 44100.0;
        const int srIntU44 = 44100;
        const int blkU44 = 1024;
        auto wavesU44 = upic::defaultWaveforms();
        auto envsU44 = upic::defaultEnvelopes();

        // the 1-second ramp material U17's rows read; its Ref is 220, so the arc's
        // own pitch is the playback ratio against it
        upic::SampleSlot rampU44;
        rampU44.id = 1; rampU44.name = "ramp1s";
        rampU44.sampleRate = srU44; rampU44.refFreq = 220.0;
        {
            juce::AudioBuffer<float> bufU44 (1, srIntU44);
            for (int i = 0; i < srIntU44; ++i)
                bufU44.setSample (0, i, (float) i / (float) (srIntU44 - 1));
            rampU44.data = std::make_shared<const juce::AudioBuffer<float>> (std::move (bufU44));
        }
        const std::vector<upic::SampleSlot> slotsU44 { rampU44 };

        // 2 s of 100 Hz sine in a ring, published one second in as the live rows do
        const int ringSizeU44 = 2 * srIntU44;
        std::vector<float> ringU44 ((size_t) ringSizeU44, 0.0f);
        for (int i = 0; i < ringSizeU44; ++i)
            ringU44[(size_t) i] = (float) std::sin (
                2.0 * juce::MathConstants<double>::pi * 100.0 * i / srU44);

        auto prepU44 = [srU44] (UpicEngine& e)
        {
            e.prepare (srU44, 8192);
            e.setOverloadGuardEnabled (false);
        };
        auto peakU44 = [] (const std::vector<float>& x)
        {
            double pk = 0.0;
            for (float v : x) pk = juce::jmax (pk, (double) std::abs (v));
            return pk;
        };
        auto maxDiffU44 = [] (const std::vector<float>& x, const std::vector<float>& y)
        {
            double m = 0.0;
            const size_t nU44 = juce::jmin (x.size(), y.size());
            for (size_t i = 0; i < nU44; ++i)
                m = juce::jmax (m, std::abs ((double) x[i] - (double) y[i]));
            return m;
        };
        auto publishLiveU44 = [&] (UpicEngine& e, const upic::Page& pg)
        {
            for (const auto& a : pg.arcs)
                if (a.mode == 2)
                {
                    e.setLiveInput (ringU44.data(), nullptr, ringSizeU44,
                                    (long long) srIntU44, true);
                    return;
                }
        };

        // one arc builder per pool: the pair differs only in pitch, so the shared-id
        // pair and the distinct-id pair hold the same two voices either way
        auto sampleArcU44 = [] (int id, double hz)
        {
            upic::Arc a;
            a.id = id; a.mode = 1; a.sampleId = 1;
            a.intensity = 1.0f; a.pitchMode = 0;
            a.points = { { 0.0, hz }, { 1.0, hz } };
            return a;
        };
        auto pmArcU44 = [] (int id, double hz)
        {
            upic::Arc a;
            a.id = id; a.mode = 3; a.waveformId = 0; a.envelopeId = 0;
            a.intensity = 0.5f;
            a.pmRatio = 1.5; a.pmIndex = 0.4; a.pmFeedback = 0.1;
            a.points = { { 0.0, hz }, { 1.0, hz } };
            return a;
        };
        auto additiveArcU44 = [] (int id, double hz)
        {
            upic::Arc a;
            a.id = id; a.mode = 5; a.waveformId = 0; a.envelopeId = 0;
            a.intensity = 1.0f; a.addCount = 8;
            a.points = { { 0.0, hz }, { 1.0, hz } };
            return a;
        };
        auto liveArcU44 = [] (int id, double hz)
        {
            upic::Arc a;
            a.id = id; a.mode = 2; a.pitchMode = 0; a.refFreq = 220.0;
            a.intensity = 1.0f;
            a.points = { { 0.0, hz }, { 1.0, hz } };
            return a;
        };

        // R1: sample. The ramp's value is the read position, so the shared voice's
        // second arc continues where the first stopped instead of starting at 0.
        {
            upic::Page pgSharedU44; pgSharedU44.durationSec = 1.0;
            pgSharedU44.arcs = { sampleArcU44 (7, 220.0), sampleArcU44 (7, 440.0) };
            upic::Page pgDistinctU44; pgDistinctU44.durationSec = 1.0;
            pgDistinctU44.arcs = { sampleArcU44 (7, 220.0), sampleArcU44 (8, 440.0) };
            UpicEngine eSharedU44, eDistinctU44;
            prepU44 (eSharedU44); prepU44 (eDistinctU44);
            std::vector<float> sharedU44 ((size_t) blkU44, 0.0f);
            std::vector<float> distinctU44 ((size_t) blkU44, 0.0f);
            eSharedU44.render (pgSharedU44, 0.0, wavesU44, envsU44, slotsU44,
                               sharedU44.data(), nullptr, blkU44, 1.0f);
            eDistinctU44.render (pgDistinctU44, 0.0, wavesU44, envsU44, slotsU44,
                                 distinctU44.data(), nullptr, blkU44, 1.0f);
            const int shOccU44 = SelfTestAccess::sampleOccupancy (eSharedU44);
            const int dsOccU44 = SelfTestAccess::sampleOccupancy (eDistinctU44);
            const double shPeakU44 = peakU44 (sharedU44);
            const double dsPeakU44 = peakU44 (distinctU44);
            const double diffU44 = maxDiffU44 (sharedU44, distinctU44);
            check (shOccU44 == 1 && dsOccU44 == 2
                       && shPeakU44 > 0.001 && dsPeakU44 > 0.001 && diffU44 > 0.001,
                   "U44 two sample arcs carrying one id share one sample voice and render apart from distinct ids",
                   "sample occupancy " + juce::String (shOccU44) + " for the shared id against "
                       + juce::String (dsOccU44) + " for the distinct pair; peaks "
                       + juce::String (shPeakU44, 4) + " / " + juce::String (dsPeakU44, 4)
                       + ", max output difference " + juce::String (diffU44, 4));
        }

        // R2: PM. The voice's operator phases and feedback sample continue from the
        // first arc; the distinct pair's second voice starts from zero.
        {
            upic::Page pgSharedU44; pgSharedU44.durationSec = 1.0;
            pgSharedU44.arcs = { pmArcU44 (7, 233.0), pmArcU44 (7, 587.0) };
            upic::Page pgDistinctU44; pgDistinctU44.durationSec = 1.0;
            pgDistinctU44.arcs = { pmArcU44 (7, 233.0), pmArcU44 (8, 587.0) };
            UpicEngine eSharedU44, eDistinctU44;
            prepU44 (eSharedU44); prepU44 (eDistinctU44);
            std::vector<float> sharedU44 ((size_t) blkU44, 0.0f);
            std::vector<float> distinctU44 ((size_t) blkU44, 0.0f);
            eSharedU44.render (pgSharedU44, 0.0, wavesU44, envsU44, slotsU44,
                               sharedU44.data(), nullptr, blkU44, 1.0f);
            eDistinctU44.render (pgDistinctU44, 0.0, wavesU44, envsU44, slotsU44,
                                 distinctU44.data(), nullptr, blkU44, 1.0f);
            const int shOccU44 = SelfTestAccess::pmOccupancy (eSharedU44);
            const int dsOccU44 = SelfTestAccess::pmOccupancy (eDistinctU44);
            const double shPeakU44 = peakU44 (sharedU44);
            const double dsPeakU44 = peakU44 (distinctU44);
            const double diffU44 = maxDiffU44 (sharedU44, distinctU44);
            check (shOccU44 == 1 && dsOccU44 == 2
                       && shPeakU44 > 0.001 && dsPeakU44 > 0.001 && diffU44 > 0.001,
                   "U44 two PM arcs carrying one id share one PM voice and render apart from distinct ids",
                   "PM occupancy " + juce::String (shOccU44) + " for the shared id against "
                       + juce::String (dsOccU44) + " for the distinct pair; peaks "
                       + juce::String (shPeakU44, 4) + " / " + juce::String (dsPeakU44, 4)
                       + ", max output difference " + juce::String (diffU44, 4));
        }

        // R3: additive. The bank's partial phases continue from the first arc; the
        // distinct pair's second bank starts from its own seeded phases.
        {
            upic::Page pgSharedU44; pgSharedU44.durationSec = 1.0;
            pgSharedU44.arcs = { additiveArcU44 (7, 233.0), additiveArcU44 (7, 587.0) };
            upic::Page pgDistinctU44; pgDistinctU44.durationSec = 1.0;
            pgDistinctU44.arcs = { additiveArcU44 (7, 233.0), additiveArcU44 (8, 587.0) };
            UpicEngine eSharedU44, eDistinctU44;
            prepU44 (eSharedU44); prepU44 (eDistinctU44);
            std::vector<float> sharedU44 ((size_t) blkU44, 0.0f);
            std::vector<float> distinctU44 ((size_t) blkU44, 0.0f);
            eSharedU44.render (pgSharedU44, 0.0, wavesU44, envsU44, slotsU44,
                               sharedU44.data(), nullptr, blkU44, 1.0f);
            eDistinctU44.render (pgDistinctU44, 0.0, wavesU44, envsU44, slotsU44,
                                 distinctU44.data(), nullptr, blkU44, 1.0f);
            const int shOccU44 = SelfTestAccess::additiveOccupancy (eSharedU44);
            const int dsOccU44 = SelfTestAccess::additiveOccupancy (eDistinctU44);
            const double shPeakU44 = peakU44 (sharedU44);
            const double dsPeakU44 = peakU44 (distinctU44);
            const double diffU44 = maxDiffU44 (sharedU44, distinctU44);
            check (shOccU44 == 1 && dsOccU44 == 2
                       && shPeakU44 > 0.001 && dsPeakU44 > 0.001 && diffU44 > 0.001,
                   "U44 two additive arcs carrying one id share one bank and render apart from distinct ids",
                   "additive occupancy " + juce::String (shOccU44) + " for the shared id against "
                       + juce::String (dsOccU44) + " for the distinct pair; peaks "
                       + juce::String (shPeakU44, 4) + " / " + juce::String (dsPeakU44, 4)
                       + ", max output difference " + juce::String (diffU44, 4));
        }

        // R4: live. The shifter's grain state continues from the first arc; the
        // distinct pair's second shifter re-anchors at the published write head.
        {
            upic::Page pgSharedU44; pgSharedU44.durationSec = 1.0;
            pgSharedU44.arcs = { liveArcU44 (7, 220.0), liveArcU44 (7, 440.0) };
            upic::Page pgDistinctU44; pgDistinctU44.durationSec = 1.0;
            pgDistinctU44.arcs = { liveArcU44 (7, 220.0), liveArcU44 (8, 440.0) };
            UpicEngine eSharedU44, eDistinctU44;
            prepU44 (eSharedU44); prepU44 (eDistinctU44);
            publishLiveU44 (eSharedU44, pgSharedU44);
            publishLiveU44 (eDistinctU44, pgDistinctU44);
            std::vector<float> sharedU44 ((size_t) blkU44, 0.0f);
            std::vector<float> distinctU44 ((size_t) blkU44, 0.0f);
            eSharedU44.render (pgSharedU44, 0.0, wavesU44, envsU44, slotsU44,
                               sharedU44.data(), nullptr, blkU44, 1.0f);
            eDistinctU44.render (pgDistinctU44, 0.0, wavesU44, envsU44, slotsU44,
                                 distinctU44.data(), nullptr, blkU44, 1.0f);
            const int shOccU44 = SelfTestAccess::liveOccupancy (eSharedU44);
            const int dsOccU44 = SelfTestAccess::liveOccupancy (eDistinctU44);
            const double shPeakU44 = peakU44 (sharedU44);
            const double dsPeakU44 = peakU44 (distinctU44);
            const double diffU44 = maxDiffU44 (sharedU44, distinctU44);
            check (shOccU44 == 1 && dsOccU44 == 2
                       && shPeakU44 > 0.001 && dsPeakU44 > 0.001 && diffU44 > 0.001,
                   "U44 two live arcs carrying one id share one live voice and render apart from distinct ids",
                   "live occupancy " + juce::String (shOccU44) + " for the shared id against "
                       + juce::String (dsOccU44) + " for the distinct pair; peaks "
                       + juce::String (shPeakU44, 4) + " / " + juce::String (dsPeakU44, 4)
                       + ", max output difference " + juce::String (diffU44, 4));
        }

        // R5: all four pools at once, and what one noteOffArc does to them. The
        // shared page's eight arcs (two per pool, all id 7) hold one slot per pool;
        // the distinct control's eight arcs (ids 7 and 8 in every pool) hold two.
        {
            upic::Page pgSharedU44; pgSharedU44.durationSec = 1.0;
            pgSharedU44.arcs = { sampleArcU44 (7, 220.0), sampleArcU44 (7, 440.0),
                                 pmArcU44 (7, 233.0),     pmArcU44 (7, 587.0),
                                 additiveArcU44 (7, 233.0), additiveArcU44 (7, 587.0),
                                 liveArcU44 (7, 220.0),   liveArcU44 (7, 440.0) };
            upic::Page pgDistinctU44; pgDistinctU44.durationSec = 1.0;
            pgDistinctU44.arcs = { sampleArcU44 (7, 220.0), sampleArcU44 (8, 440.0),
                                   pmArcU44 (7, 233.0),     pmArcU44 (8, 587.0),
                                   additiveArcU44 (7, 233.0), additiveArcU44 (8, 587.0),
                                   liveArcU44 (7, 220.0),   liveArcU44 (8, 440.0) };
            UpicEngine eSharedU44, eDistinctU44;
            prepU44 (eSharedU44); prepU44 (eDistinctU44);
            publishLiveU44 (eSharedU44, pgSharedU44);
            publishLiveU44 (eDistinctU44, pgDistinctU44);
            std::vector<float> sharedU44 ((size_t) blkU44, 0.0f);
            std::vector<float> distinctU44 ((size_t) blkU44, 0.0f);
            eSharedU44.render (pgSharedU44, 0.0, wavesU44, envsU44, slotsU44,
                               sharedU44.data(), nullptr, blkU44, 1.0f);
            eDistinctU44.render (pgDistinctU44, 0.0, wavesU44, envsU44, slotsU44,
                                 distinctU44.data(), nullptr, blkU44, 1.0f);
            const int shSmpU44 = SelfTestAccess::sampleOccupancy (eSharedU44);
            const int shPmU44  = SelfTestAccess::pmOccupancy (eSharedU44);
            const int shAddU44 = SelfTestAccess::additiveOccupancy (eSharedU44);
            const int shLivU44 = SelfTestAccess::liveOccupancy (eSharedU44);
            const int shVoicesU44 = SelfTestAccess::activeVoiceCount (eSharedU44);
            eSharedU44.noteOffArc (7);
            const int shSmpAfterU44 = SelfTestAccess::sampleOccupancy (eSharedU44);
            const int shPmAfterU44  = SelfTestAccess::pmOccupancy (eSharedU44);
            const int shAddAfterU44 = SelfTestAccess::additiveOccupancy (eSharedU44);
            const int shLivAfterU44 = SelfTestAccess::liveOccupancy (eSharedU44);
            const int shVoicesAfterU44 = SelfTestAccess::activeVoiceCount (eSharedU44);

            const int dsSmpU44 = SelfTestAccess::sampleOccupancy (eDistinctU44);
            const int dsPmU44  = SelfTestAccess::pmOccupancy (eDistinctU44);
            const int dsAddU44 = SelfTestAccess::additiveOccupancy (eDistinctU44);
            const int dsLivU44 = SelfTestAccess::liveOccupancy (eDistinctU44);
            const int dsVoicesU44 = SelfTestAccess::activeVoiceCount (eDistinctU44);
            eDistinctU44.noteOffArc (7);
            const int dsSmpAfterU44 = SelfTestAccess::sampleOccupancy (eDistinctU44);
            const int dsPmAfterU44  = SelfTestAccess::pmOccupancy (eDistinctU44);
            const int dsAddAfterU44 = SelfTestAccess::additiveOccupancy (eDistinctU44);
            const int dsLivAfterU44 = SelfTestAccess::liveOccupancy (eDistinctU44);
            const int dsVoicesAfterU44 = SelfTestAccess::activeVoiceCount (eDistinctU44);
            const bool sharedAudibleU44 = peakU44 (sharedU44) > 0.001;
            const bool distinctAudibleU44 = peakU44 (distinctU44) > 0.001;
            check (shSmpU44 == 1 && shPmU44 == 1 && shAddU44 == 1 && shLivU44 == 1
                       && shVoicesU44 == 4
                       && shSmpAfterU44 == 0 && shPmAfterU44 == 0
                       && shAddAfterU44 == 0 && shLivAfterU44 == 0
                       && shVoicesAfterU44 == 0
                       && dsSmpU44 == 2 && dsPmU44 == 2 && dsAddU44 == 2 && dsLivU44 == 2
                       && dsVoicesU44 == 8
                       && dsSmpAfterU44 == 1 && dsPmAfterU44 == 1
                       && dsAddAfterU44 == 1 && dsLivAfterU44 == 1
                       && dsVoicesAfterU44 == 4
                       && sharedAudibleU44 && distinctAudibleU44,
                   "U44 one noteOffArc frees the shared id from every pool it is holding, and leaves the distinct partner in each",
                   "the shared page holds sample/PM/additive/live occupancy "
                       + juce::String (shSmpU44) + "/" + juce::String (shPmU44) + "/"
                       + juce::String (shAddU44) + "/" + juce::String (shLivU44)
                       + ", activeVoiceCount " + juce::String (shVoicesU44)
                       + "; noteOffArc(7) leaves every pool 0 and activeVoiceCount "
                       + juce::String (shVoicesAfterU44) + "; the distinct control holds "
                       + juce::String (dsSmpU44) + "/" + juce::String (dsPmU44) + "/"
                       + juce::String (dsAddU44) + "/" + juce::String (dsLivU44)
                       + ", activeVoiceCount " + juce::String (dsVoicesU44)
                       + ", and noteOffArc(7) leaves every pool " + juce::String (dsSmpAfterU44)
                       + " and activeVoiceCount " + juce::String (dsVoicesAfterU44));
        }
    }
    }

}


