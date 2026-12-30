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

}

