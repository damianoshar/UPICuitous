#pragma once

//==============================================================================
// The audio path's transport checks (R8.3).
//
// The transport (the signed playhead and the tape) and its state machine.
//
// The checks are unchanged; the split only groups them by behaviour.
// The owning .cpp stays the one translation unit the Android source list
// names, so the split is header-only.

#include "HostTestAccess.h"
#include "../ExactValue.h"
#include <JuceHeader.h>
#include <algorithm>
#include <limits>
#include "../MainComponent.h"
#include "SelfTest.h"
#include "SelfTestAccess.h"
#include "../AllocCounter.h"
#include "../PageCodec.h"
#include "../SampleCodec.h"


void upic::runTransportChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // 24. v1.25 (wave 22): the signed playhead. Playing backwards (rate -1)
    //     renders the material in reverse without reversing the slot, and
    //     the oscillator contour runs backwards too.
    {
        const int N = 44100;
        auto waves = upic::defaultWaveforms();
        upic::Envelope flat; flat.presetFlat();
        std::vector<upic::Envelope> envs { flat };
        upic::Page pg; pg.durationSec = 1.0;
        upic::Arc a; a.id = 1; a.mode = 1; a.sampleId = 1; a.refFreq = 220.0;
        a.intensity = 1.0f;
        a.points = { { 0.0, 220.0 }, { 1.0, 220.0 } };
        pg.arcs.push_back(a);

        auto rampSlot = [=]() {
            upic::SampleSlot s;
            s.id = 1; s.name = "ramp"; s.sampleRate = 44100.0;
            s.refFreq = 220.0;   // M5: the material's Ref is the slot's
            s.reversed = false;
            juce::AudioBuffer<float> buf(1, N);
            for (int i = 0; i < N; ++i)
                buf.setSample(0, i, (float) i / (float) (N - 1));
            s.data = std::make_shared<const juce::AudioBuffer<float>>(std::move(buf));
            return s;
        };

        std::vector<float> fwd, bwd;
        fwd.assign((size_t) N, 0.0f);
        bwd.assign((size_t) N, 0.0f);
        {
            std::vector<upic::SampleSlot> slots { rampSlot() };
            UpicEngine e; e.prepare(44100.0, 8192);
            e.render(pg, 0.0, waves, envs, slots, fwd.data(), nullptr, N, 1.0f, 1.0);
        }
        {
            std::vector<upic::SampleSlot> slots { rampSlot() };
            UpicEngine e; e.prepare(44100.0, 8192);
            e.render(pg, 1.0, waves, envs, slots, bwd.data(), nullptr, N, 1.0f, -1.0);
        }

        double mirrorDiff = 0.0;
        for (int i = 2000; i < N - 2000; ++i)
            mirrorDiff = juce::jmax(mirrorDiff, (double) std::abs(
                bwd[(size_t) i] - fwd[(size_t) (N - 1 - i)]));
        check(mirrorDiff < 1e-3,
              "the signed playhead renders the material in reverse",
              "max diff " + juce::String(mirrorDiff, 6));
    }

    // 24b. v1.28: tape re-anchors on the integrated pitch position, not
    //      ratio * elapsed, so a falling pitch curve cannot flip direction.
    {
        const int N = 8000;
        auto waves = upic::defaultWaveforms();
        upic::Envelope flat; flat.presetFlat();
        std::vector<upic::Envelope> envs { flat };
        upic::Page pg; pg.durationSec = 4.0;
        upic::Arc a; a.id = 1; a.mode = 1; a.pitchMode = 0;
        a.sampleId = 1; a.refFreq = 220.0;
        a.intensity = 1.0f;
        a.points = { { 0.0, 880.0 }, { 0.9, 880.0 }, { 1.0, 55.0 }, { 4.0, 55.0 } };
        pg.arcs.push_back(a);

        upic::SampleSlot s;
        s.id = 1; s.name = "ramp"; s.sampleRate = 1000.0; s.reversed = false;
        s.refFreq = 220.0;   // M5: the material's Ref is the slot's
        juce::AudioBuffer<float> buf(1, N);
        for (int i = 0; i < N; ++i)
            buf.setSample(0, i, (float) i / (float) (N - 1));
        s.data = std::make_shared<const juce::AudioBuffer<float>>(std::move(buf));
        std::vector<upic::SampleSlot> slots { std::move(s) };

        auto firstSample = [&](double timeSec, bool scrub) {
            UpicEngine e; e.prepare(44100.0, 8192);
            e.setScrubPreview(scrub);
            float out = 0.0f;
            e.render(pg, timeSec, waves, envs, slots, &out, nullptr, 1, 1.0f, 1.0);
            return out;
        };
        const float early = firstSample(0.5, true);
        const float late  = firstSample(1.0, true);
        check(late > early + 0.02f,
              "a falling tape pitch keeps the scrub moving forward",
              juce::String(early, 3) + " -> " + juce::String(late, 3));
        const float earlyN = firstSample(0.5, false);
        const float lateN  = firstSample(1.0, false);
        check(lateN > earlyN + 0.02f,
              "a falling tape pitch keeps playback moving forward",
              juce::String(earlyN, 3) + " -> " + juce::String(lateN, 3));
    }

    // The worst case the piece limits allow: the maximum number of arcs
    // on a page, every one of them sounding at the same time (a
    // crafted piece can do that; a legitimate cluster can too). The
    // audio thread must not be handed more than a few times the block
    // budget, or the app stutters.
    //
    // Measured on the release build (48 kHz, 512-sample blocks), before
    // and after the cursor render path (v1.33.4, U6 option C):
    //   500 arcs x  20 points -> 16.4 ms/block  (154% of the budget)
    //                                           -> 7.4 ms/block  (69%)
    //   500 arcs x 1000 points -> 26.1 ms/block  (244%)
    //                                           -> 7.6 ms/block  (71%)
    // The cap is the UPIC's 4000 arcs (WP10), so this check renders 4000
    // arcs: the release build measured ~2.5x the block budget with 2024
    // arcs, so 4000 arcs are ~5x of it. The guard (option B) is off in
    // this raw engine: the check measures the render path itself, not the
    // guard.
    // The cursor follows the arc's segment instead of searching for it
    // in every sample, so the point count barely costs anything now -
    // the arc count is the term that matters.
    //
    // The threshold is deliberately loose: it catches a real slowdown of
    // the render path, not a slow machine.
    {
        const int sr = 48000, blk = 512;
        const int arcs = upic::limits::kMaxArcsPerPage;
        auto waves = upic::defaultWaveforms();
        auto envs  = upic::defaultEnvelopes();
        std::vector<upic::SampleSlot> noSlots;

        // The reference page: a tenth of the arcs, the same points per arc.
        // The two pages are measured in the same process, a second apart, so
        // the machine's speed is the same for both - and the speed cancels
        // out of the ratio between them.
        const int refArcs = arcs / 10;

        auto makePage = [] (int count, int pts)
        {
            upic::Page pg;
            pg.durationSec = 10.0;
            for (int i = 0; i < count; ++i)
            {
                upic::Arc a;
                a.id = i + 1;
                for (int k = 0; k < pts; ++k)
                    a.points.push_back ({ (double) k / (double) pts * pg.durationSec,
                                         100.0 * std::pow (2.0, (double) (k % 40) / 12.0) });
                pg.arcs.push_back (a);
            }
            return pg;
        };

        for (int pts : { 20, 1000 })
        {
            const auto pg = makePage (arcs, pts);
            const auto pgRef = makePage (refArcs, pts);
            UpicEngine e; e.prepare (sr, blk);
            UpicEngine eRef; eRef.prepare (sr, blk);
            juce::AudioBuffer<float> buf (2, blk);
            e.render (pg, 0.0, waves, envs, noSlots, buf.getWritePointer(0),
                      buf.getWritePointer(1), blk, 0.8f, 1.0, false);
            eRef.render (pgRef, 0.0, waves, envs, noSlots, buf.getWritePointer(0),
                         buf.getWritePointer(1), blk, 0.8f, 1.0, false);

            // Measure a few batches and keep the fastest one. A developer
            // machine can be descheduled for one batch while it is running
            // the rest of the selftest; that is host noise, not a render
            // regression. A sustained slowdown still misses every batch.
            const int blocks = 20;
            auto measureFastestRound = [&] (const upic::Page& page, UpicEngine& eng)
            {
                double usPerBlock = std::numeric_limits<double>::max();
                for (int sample = 0; sample < 3; ++sample)
                {
                    const auto t0 = juce::Time::getHighResolutionTicks();
                    for (int b = 0; b < blocks; ++b)
                        eng.render (page, (double) b * blk / sr, waves, envs, noSlots,
                                    buf.getWritePointer(0), buf.getWritePointer(1), blk, 0.8f, 1.0, false);
                    const double secs = (double) (juce::Time::getHighResolutionTicks() - t0)
                                         / (double) juce::Time::getHighResolutionTicksPerSecond();
                    usPerBlock = juce::jmin (usPerBlock, secs * 1e6 / blocks);
                }
                return usPerBlock;
            };
            const double usPerBlock = measureFastestRound (pg, e);
            const double usRefBlock = measureFastestRound (pgRef, eRef);
            const double budgetUs = blk * 1e6 / sr;

            // The check is calibrated: the worst-case page is compared with
            // a tenth of itself, measured in the same conditions.
            //
            // The absolute number cannot be the check. The selftest usually
            // runs right after a build, when the machine is still busy with
            // the compiler's workers and with the antivirus scan of the
            // fresh binaries: the same tree measures 11.9x of the block
            // budget on an idle machine and 15-17x straight after a build,
            // so a wall-clock threshold turns the gate red for a machine
            // that is busy, not for a render path that got slower.
            //
            // The ratio between the two pages is a property of the code, not
            // of the machine: ten times the arcs must not cost ten times
            // more than one - it may cost a little more, because the block's
            // fixed overhead is paid once, and because a busy machine holds
            // less of the big page in its cache. The measured ratio is 10.1x
            // on an idle machine and 11.3x with the machine loaded (six
            // busy loops), so the allowance (13x) leaves room for that drift
            // and still fails a per-arc slowdown of more than 30% - which is
            // about as sensitive as the old wall-clock threshold was over
            // its own baseline.
            const double ratio = usPerBlock / juce::jmax (1.0, usRefBlock);
            const double allowedRatio = 13.0;

            // The absolute number is still logged, and it still has a last
            // -resort cap: a pathologically slow render (an accidental
            // quadratic loop) must not slip through because the machine is
            // quick.
            #if defined(__SANITIZE_ADDRESS__) || defined(_SANITIZE_ADDRESS)
                // The sanitizer instruments every stack and heap access in
                // the render path. Its timing is a memory-safety check, not
                // a performance measurement, so give that build enough
                // headroom to finish without turning instrumentation cost
                // into a false regression. (MSVC defines _SANITIZE_ADDRESS
                // for /fsanitize=address; the GCC/Clang build defines
                // __SANITIZE_ADDRESS__.)
                const double allowedAbsolute = 80.0;
            #elif JUCE_DEBUG
                // The debug build is ~4.5x slower than the release one: the
                // measured baseline is 11.9x of the budget on an idle
                // machine, so 60x leaves room for a busy machine and for a
                // real regression to be caught.
                const double allowedAbsolute = 60.0;
            #else
                // The release build is the one that matters: its baseline is
                // 2.5x of the budget (the 0.35.0 release benchmark measured
                // 2.52x and 2.56x), so 20x is a catastrophe, not a rounding.
                const double allowedAbsolute = 20.0;
            #endif

            t.note ("BENCH  " + juce::String (arcs) + " simultaneous arcs x "
                    + juce::String (pts) + " points: "
                    + juce::String (usPerBlock / 1000.0, 2) + " ms/block ("
                    + juce::String (usPerBlock / budgetUs * 100.0, 0) + "% of the "
                    + juce::String (budgetUs / 1000.0, 2) + " ms budget), "
                    + juce::String (refArcs) + " arcs: "
                    + juce::String (usRefBlock / 1000.0, 2)
                    + " ms/block, ratio " + juce::String (ratio, 2) + "x");
            check (ratio < allowedRatio,
                   "the worst-case page costs no more per arc than a tenth of the page",
                   juce::String (ratio, 2) + "x (allowed "
                   + juce::String (allowedRatio, 0) + "x)");
            check (usPerBlock < budgetUs * allowedAbsolute,
                   "the worst-case page stays within the realtime budget",
                   juce::String (usPerBlock / budgetUs, 2) + "x (allowed "
                   + juce::String (allowedAbsolute, 0) + "x)");
        }
    }

    // WP10 (part 1): the envelope bank grows to 128 envelopes, and the
    // engine looks an envelope up by a linear scan. The sweep measures what
    // the deepest lookup costs: the same worst-case page, with every arc on
    // the LAST envelope of a 128-envelope bank, against the same page with
    // every arc on the FIRST one.
    //
    // The check is calibrated the same way as the benchmark above: the two
    // pages are measured in the same process, so the machine's speed is the
    // same for both and cancels out of the ratio. A scan of 128 envelopes
    // per arc per block is a small part of the render, so the ratio must
    // stay close to 1: the allowance (1.25x) catches a lookup that has
    // become a real cost, and it does not turn the gate red for a machine
    // that is busy.
    {
        const int sr = 48000, blk = 512;
        const int arcs = upic::limits::kMaxArcsPerPage;
        const int pts = 20;
        auto waves = upic::defaultWaveforms();

        // the bank: 128 envelopes, the first and the last named apart
        std::vector<upic::Envelope> envs;
        envs.reserve ((size_t) upic::limits::kMaxEnvelopes);
        for (int i = 0; i < upic::limits::kMaxEnvelopes; ++i)
        {
            upic::Envelope e (i, "Env " + juce::String (i), upic::paletteColour (i));
            e.presetFlat();
            envs.push_back (e);
        }
        const int firstId = envs.front().id;
        const int lastId  = envs.back().id;

        auto makePage = [&] (int envId)
        {
            upic::Page pg;
            pg.durationSec = 10.0;
            for (int i = 0; i < arcs; ++i)
            {
                upic::Arc a;
                a.id = i + 1;
                a.envelopeId = envId;
                a.intensity = 0.8f;
                for (int k = 0; k < pts; ++k)
                    a.points.push_back ({ (double) k / (double) pts * pg.durationSec,
                                          100.0 * std::pow (2.0, (double) (k % 40) / 12.0) });
                pg.arcs.push_back (a);
            }
            return pg;
        };

        const auto pgFirst = makePage (firstId);
        const auto pgLast  = makePage (lastId);
        std::vector<upic::SampleSlot> noSlots;
        juce::AudioBuffer<float> buf (2, blk);

        // One batch: four blocks of one page. The engine is built once and
        // kept, so the batch measures the steady state and not the first
        // block's setup.
        UpicEngine eng; eng.prepare (sr, blk);
        const int blocks = 4;
        auto measureBatch = [&] (const upic::Page& page)
        {
            const auto t0 = juce::Time::getHighResolutionTicks();
            for (int b = 0; b < blocks; ++b)
                eng.render (page, (double) b * blk / sr, waves, envs, noSlots,
                            buf.getWritePointer (0), buf.getWritePointer (1), blk, 0.8f, 1.0, false);
            const double secs = (double) (juce::Time::getHighResolutionTicks() - t0)
                                 / (double) juce::Time::getHighResolutionTicksPerSecond();
            return secs * 1e6 / blocks;
        };

        // Five rounds, and each round measures the two pages one after the
        // other, so the machine's speed is the same for both. The check is
        // the MEDIAN of the per-round ratios: a round in which the machine
        // was busy for a moment (the selftest usually runs right after a
        // build, with the compiler's workers and the antivirus still
        // working) moves one round and not the median, and a page that
        // happened to be measured while the machine was fast cannot pull
        // the median down either.
        const int rounds = 5;
        std::vector<double> ratios;
        double usFirstBest = std::numeric_limits<double>::max();
        double usLastBest  = std::numeric_limits<double>::max();
        for (int round = 0; round < rounds; ++round)
        {
            const double usFirst = measureBatch (pgFirst);
            const double usLast  = measureBatch (pgLast);
            usFirstBest = juce::jmin (usFirstBest, usFirst);
            usLastBest  = juce::jmin (usLastBest, usLast);
            ratios.push_back (usLast / juce::jmax (1.0, usFirst));
        }
        std::sort (ratios.begin(), ratios.end());
        const double ratio = ratios[(size_t) (rounds / 2)];
        const double allowedRatio = 1.25;

        t.note ("BENCH  " + juce::String (arcs) + " arcs on the last of "
                + juce::String (envs.size()) + " envelopes: "
                + juce::String (usLastBest / 1000.0, 2) + " ms/block, on the first: "
                + juce::String (usFirstBest / 1000.0, 2) + " ms/block, median ratio "
                + juce::String (ratio, 3) + "x");
        check (ratio < allowedRatio,
               "the deepest envelope lookup costs no more than the shallowest",
               juce::String (ratio, 3) + "x (allowed "
               + juce::String (allowedRatio, 2) + "x)");
    }

    // WP10 (part 3): a wavetable may hold up to 4096 samples, so the
    // oscillator may read four times as many samples per cycle. The sweep
    // measures what that costs: the same page, with every arc on a
    // 4096-sample sine, against the same page on the default 1024-sample
    // one.
    //
    // The check is calibrated the same way as the two above: one process,
    // paired rounds, the median of the per-round ratios. A table read is a
    // few instructions per sample and does not depend on the length, so the
    // ratio stays close to 1; the allowance catches a read that has become
    // a scan (or a copy) of the table instead of a lookup.
    {
        const int sr = 48000, blk = 512;
        const int arcs = 1000;
        const int pts = 20;
        const auto envs = upic::defaultEnvelopes();

        auto makeWave = [] (int n)
        {
            upic::Waveform w (0, "Wave " + juce::String (n), juce::Colours::white);
            w.samples.assign ((size_t) n, 0.0f);
            for (int i = 0; i < n; ++i)
                w.samples[(size_t) i] = (float) std::sin (2.0 * juce::MathConstants<double>::pi
                                                          * i / (double) n);
            return w;
        };
        const std::vector<upic::Waveform> wavesShort { makeWave (upic::kWaveSize) };
        const std::vector<upic::Waveform> wavesLong  { makeWave (upic::kMaxWaveSize) };

        upic::Page pg;
        pg.durationSec = 10.0;
        for (int i = 0; i < arcs; ++i)
        {
            upic::Arc a;
            a.id = i + 1;
            a.mode = 0; a.waveformId = 0; a.envelopeId = 0;
            a.intensity = 0.8f;
            for (int k = 0; k < pts; ++k)
                a.points.push_back ({ (double) k / (double) pts * pg.durationSec,
                                      100.0 * std::pow (2.0, (double) (k % 40) / 12.0) });
            pg.arcs.push_back (a);
        }

        const std::vector<upic::SampleSlot> noSlots;
        juce::AudioBuffer<float> buf (2, blk);

        // One batch: four blocks of the page. The engine is built once and
        // kept, so the batch measures the steady state and not the first
        // block's setup.
        UpicEngine eng; eng.prepare (sr, blk);
        const int blocks = 4;
        auto measureBatch = [&] (const std::vector<upic::Waveform>& waves)
        {
            const auto t0 = juce::Time::getHighResolutionTicks();
            for (int b = 0; b < blocks; ++b)
                eng.render (pg, (double) b * blk / sr, waves, envs, noSlots,
                            buf.getWritePointer (0), buf.getWritePointer (1), blk, 0.8f, 1.0, false);
            const double secs = (double) (juce::Time::getHighResolutionTicks() - t0)
                                 / (double) juce::Time::getHighResolutionTicksPerSecond();
            return secs * 1e6 / blocks;
        };

        // Five rounds, each measuring the two tables one after the other,
        // and the check is the median of the per-round ratios (see the
        // envelope sweep above).
        const int rounds = 5;
        std::vector<double> ratios;
        double usShortBest = std::numeric_limits<double>::max();
        double usLongBest  = std::numeric_limits<double>::max();
        for (int round = 0; round < rounds; ++round)
        {
            const double usShort = measureBatch (wavesShort);
            const double usLong  = measureBatch (wavesLong);
            usShortBest = juce::jmin (usShortBest, usShort);
            usLongBest  = juce::jmin (usLongBest, usLong);
            ratios.push_back (usLong / juce::jmax (1.0, usShort));
        }
        std::sort (ratios.begin(), ratios.end());
        const double ratio = ratios[(size_t) (rounds / 2)];
        const double allowedRatio = 1.25;

        t.note ("BENCH  " + juce::String (arcs) + " arcs on a "
                + juce::String (upic::kMaxWaveSize) + "-sample wavetable: "
                + juce::String (usLongBest / 1000.0, 2) + " ms/block, on the "
                + juce::String (upic::kWaveSize) + "-sample one: "
                + juce::String (usShortBest / 1000.0, 2) + " ms/block, median ratio "
                + juce::String (ratio, 3) + "x");
        check (ratio < allowedRatio,
               "the wide wavetable costs no more per block than the default one",
               juce::String (ratio, 3) + "x (allowed "
               + juce::String (allowedRatio, 2) + "x)");
    }

    // v1.33.4 (U6-B): the overload guard. The engine measures every block;
    // when the load stays over the budget it fades out the quietest sounding
    // arcs - over 5 ms, inside the block, so nothing clicks - and skips them
    // once silent; when the load drops they fade back in the same way. The
    // adaptive policy depends on the machine's speed, so the test drives the
    // limit directly (SelfTestAccess::setGuardLimit) and reads the gains back.
    {
        const int sr = 48000, blk = 512;
        auto waves = upic::defaultWaveforms();
        auto envs  = upic::defaultEnvelopes();
        std::vector<upic::SampleSlot> noSlots;

        upic::Page pg;
        pg.durationSec = 10.0;
        // two steady arcs at well-separated pitches (so the RMS of the sum
        // is stable over any block, not a function of their phase): the
        // loud one and the quiet one
        for (int i = 0; i < 2; ++i)
        {
            upic::Arc a;
            a.id = i + 1;
            a.intensity = (i == 0) ? 1.0f : 0.5f;
            const double f = (i == 0) ? 220.0 : 1000.0;
            a.points.push_back ({ 0.0, f });
            a.points.push_back ({ 10.0, f });
            pg.arcs.push_back (a);
        }

        UpicEngine e;
        e.prepare (sr, blk);
        e.setOverloadGuardEnabled (true);
        juce::AudioBuffer<float> buf (2, blk);
        auto renderAt = [&] (double timeSec)
        {
            buf.clear();
            e.render (pg, timeSec, waves, envs, noSlots, buf.getWritePointer (0),
                      buf.getWritePointer (1), blk, 0.8f, 1.0, false);
        };
        auto maxStep = [&] ()
        {
            float m = 0.0f;
            const float* d = buf.getReadPointer (0);
            for (int n = 1; n < blk; ++n)
                m = juce::jmax (m, std::abs (d[n] - d[n - 1]));
            return m;
        };
        const double dt = (double) blk / (double) sr;

        // past the arcs' 12 ms edge fade, so the blocks compare
        SelfTestAccess::setGuardLimit (e, 0);
        renderAt (1.0);
        const float both = buf.getRMSLevel (0, 0, blk);
        const float stepRef = maxStep();

        // a limit of one: the quiet arc fades out, the loud one stays
        SelfTestAccess::setGuardLimit (e, 1);
        renderAt (1.0 + dt);
        const float stepFade = maxStep();
        check (upic::exactlyEqual (SelfTestAccess::guardGain (e, 2), 0.0f) && upic::exactlyEqual (SelfTestAccess::guardGain (e, 1), 1.0f),
               "the overload guard fades the quietest arc out and keeps the loud one",
               "gains " + juce::String (SelfTestAccess::guardGain (e, 1), 2) + " / "
               + juce::String (SelfTestAccess::guardGain (e, 2), 2));
        check (stepFade < stepRef + 0.05f,
               "the guard's fade is click-light",
               "step " + juce::String (stepFade, 3) + " vs " + juce::String (stepRef, 3));

        // the next block skips the silent arc entirely
        renderAt (1.0 + 2.0 * dt);
        check (e.guardState().silenced == 1, "the silent arc is skipped",
               juce::String (e.guardState().silenced));
        const float one = buf.getRMSLevel (0, 0, blk);
        check (one < both * 0.95f, "the guard removes the arc's energy",
               juce::String (one, 3) + " vs " + juce::String (both, 3));

        // the limit off: the arc fades back in and the energy returns
        SelfTestAccess::setGuardLimit (e, 0);
        renderAt (1.0 + 3.0 * dt);
        check (upic::exactlyEqual (SelfTestAccess::guardGain (e, 2), 1.0f), "the guard lets the arc back in",
               juce::String (SelfTestAccess::guardGain (e, 2), 2));
        renderAt (1.0 + 4.0 * dt);
        const float back = buf.getRMSLevel (0, 0, blk);
        check (std::abs (back - both) < both * 0.05f,
               "the restored page matches the reference",
               juce::String (back, 3) + " vs " + juce::String (both, 3));

        // an export is exact: the offline render never sheds an arc, even
        // with a limit that would drop the quiet one in realtime. Both
        // engines start the offline pass with empty phase pools, so the
        // two files are sample-for-sample identical.
        SelfTestAccess::setGuardLimit (e, 1);
        juce::AudioBuffer<float> off (2, (int) (0.5 * sr));
        e.renderPageOffline (pg, waves, envs, noSlots, off, sr, 0.8f);
        UpicEngine ref;
        juce::AudioBuffer<float> refBuf (2, (int) (0.5 * sr));
        ref.renderPageOffline (pg, waves, envs, noSlots, refBuf, sr, 0.8f);
        float maxDiff = 0.0f;
        for (int n = 0; n < refBuf.getNumSamples(); ++n)
            maxDiff = juce::jmax (maxDiff, std::abs (off.getReadPointer (0)[n]
                                                     - refBuf.getReadPointer (0)[n]));
        check (maxDiff < 1.0e-6f, "the offline render ignores the guard",
               juce::String (maxDiff, 6));
    }

}

//==============================================================================
// F1 (2026-11-17): the transport state machine. The four states and their
// legal transitions are Stopped -> Starting (Play) -> Playing -> Stopping
// (Stop) -> Stopped. Play inside Starting/Playing and Stop inside Stopped/
// Stopping are no-ops; Play inside Stopping cancels the fade with the same
// 30 ms gain envelope. The envelope belongs to the score only, so a live
// microphone is not faded by the transport. The stop leaves the voice pool
// empty and the playhead where the fade ended; the double-click rewind is
// kept, but only for a real double click.
void upic::runTransportStateChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    using TS = MainComponent::TransportState;

    // A 1 Hz square is a constant for the ~100 ms these checks span (the
    // first half-cycle is 0.5 s), so every change in the output is the
    // transport's gain envelope, not the waveform.
    const juce::String squarePiece =
        "{\"master\":1,\"pages\":[{\"duration\":4,\"nextArcId\":2,\"arcs\":["
        "{\"id\":1,\"mode\":0,\"waveformId\":2,\"envelopeId\":0,\"intensity\":1,"
        "\"points\":[{\"t\":0,\"f\":1},{\"t\":4,\"f\":1}]}]}]}";

    auto mcHolder = std::make_unique<MainComponent>(true);
    auto& mc = *mcHolder;
    mc.setSize (1280, 800);
    mc.prepareToPlay (512, 44100.0);

    juce::AudioBuffer<float> out (2, 512);
    juce::AudioSourceChannelInfo info (&out, 0, out.getNumSamples());

    auto render = [&] (float* first = nullptr, float* last = nullptr) -> float
    {
        out.clear();
        mc.getNextAudioBlock (info);
        if (first != nullptr) *first = out.getSample (0, 0);
        if (last != nullptr)  *last  = out.getSample (0, out.getNumSamples() - 1);
        float peak = 0.0f;
        for (int c = 0; c < out.getNumChannels(); ++c)
            for (int i = 0; i < out.getNumSamples(); ++i)
                peak = juce::jmax (peak, std::abs (out.getSample (c, i)));
        return peak;
    };

    auto tailPeak = [&] (int n)
    {
        float peak = 0.0f;
        const int start = juce::jmax (0, out.getNumSamples() - n);
        for (int c = 0; c < out.getNumChannels(); ++c)
            for (int i = start; i < out.getNumSamples(); ++i)
                peak = juce::jmax (peak, std::abs (out.getSample (c, i)));
        return peak;
    };

    // Every state must agree with the three questions the rest of the code
    // asks of it: active, stopping, and neither.
    auto stateIsLegal = [&mc] (TS s)
    {
        switch (s)
        {
            case TS::stopped:  return ! SelfTestAccess::isPlaying (mc) && ! SelfTestAccess::stopPending (mc);
            case TS::starting:
            case TS::playing:  return SelfTestAccess::isPlaying (mc) && ! SelfTestAccess::stopPending (mc);
            case TS::stopping: return SelfTestAccess::isPlaying (mc) && SelfTestAccess::stopPending (mc);
        }
        return false;
    };

    auto stateName = [] (TS s)
    {
        switch (s)
        {
            case TS::stopped:  return juce::String ("Stopped");
            case TS::starting: return juce::String ("Starting");
            case TS::playing:  return juce::String ("Playing");
            case TS::stopping: return juce::String ("Stopping");
        }
        return juce::String ("?");
    };

    // --- the state machine, one block at a time -------------------------
    {
        check (mc.loadFromVar (juce::JSON::parse (squarePiece)),
               "F1: the square test piece loads");

        // absorb the load's model-change block while stopped
        render();

        check (SelfTestAccess::transportState (mc) == TS::stopped
               && ! SelfTestAccess::isPlaying (mc) && ! SelfTestAccess::stopPending (mc),
               "F1: the transport starts stopped",
               stateName (SelfTestAccess::transportState (mc)));

        const int reset0 = SelfTestAccess::engineResetCount (mc);

        SelfTestAccess::clickPlay (mc);
        check (SelfTestAccess::transportState (mc) == TS::starting
               && SelfTestAccess::isPlaying (mc) && ! SelfTestAccess::stopPending (mc),
               "F1: Play enters Starting",
               stateName (SelfTestAccess::transportState (mc)));
        check (SelfTestAccess::engineResetCount (mc) == reset0 + 1,
               "F1: a fresh Play re-anchors the voices",
               juce::String (SelfTestAccess::engineResetCount (mc) - reset0) + " reset(s)");

        SelfTestAccess::clickPlay (mc);
        check (SelfTestAccess::transportState (mc) == TS::starting
               && SelfTestAccess::engineResetCount (mc) == reset0 + 1,
               "F1: a second Play while Starting is a no-op",
               juce::String (SelfTestAccess::engineResetCount (mc) - reset0) + " reset(s)");

        float first = 0.0f, last = 0.0f;
        const float peak0 = render (&first, &last);
        check (std::abs (first) < 0.01f,
               "F1: the start fade begins at silence",
               juce::String (first, 4));
        check (peak0 > 0.1f && last > 0.1f,
               "F1: the start fade rises",
               "peak " + juce::String (peak0, 3));

        // The fade is one sample-by-sample ramp: a block boundary must not
        // step more than one fade step (plus the waveform's own slope).
        float prevLast = last;
        float maxStep = 0.0f;
        for (int b = 0; b < 2; ++b)
        {
            render (&first, &last);
            maxStep = juce::jmax (maxStep, std::abs (first - prevLast));
            prevLast = last;
        }
        check (maxStep < 0.05f,
               "F1: the start fade has no step at a block boundary",
               juce::String (maxStep, 4));
        check (SelfTestAccess::transportState (mc) == TS::playing,
               "F1: Starting becomes Playing when the fade completes",
               stateName (SelfTestAccess::transportState (mc)));

        SelfTestAccess::clickPlay (mc);
        check (SelfTestAccess::transportState (mc) == TS::playing
               && SelfTestAccess::engineResetCount (mc) == reset0 + 1,
               "F1: a second Play while Playing is a no-op",
               juce::String (SelfTestAccess::engineResetCount (mc) - reset0) + " reset(s)");

        SelfTestAccess::stopPlayback (mc);
        check (SelfTestAccess::transportState (mc) == TS::stopping
               && SelfTestAccess::isPlaying (mc) && SelfTestAccess::stopPending (mc),
               "F1: Stop enters Stopping",
               stateName (SelfTestAccess::transportState (mc)));

        SelfTestAccess::stopPlayback (mc);
        check (SelfTestAccess::transportState (mc) == TS::stopping,
               "F1: a second Stop while Stopping is a no-op",
               stateName (SelfTestAccess::transportState (mc)));

        // 3 blocks cover the 30 ms ramp (1323 samples at 44.1 kHz)
        render(); render(); render();
        check (SelfTestAccess::transportState (mc) == TS::stopped
               && ! SelfTestAccess::isPlaying (mc) && ! SelfTestAccess::stopPending (mc),
               "F1: Stopping becomes Stopped when the fade completes",
               stateName (SelfTestAccess::transportState (mc)));

        const float silentPeak = render();
        check (silentPeak < 1.0e-6f && tailPeak (256) < 1.0e-6f,
               "F1: the stop fade reaches silence",
               "peak " + juce::String (silentPeak, 6));

        const int seeksAtIdle = SelfTestAccess::seekCount (mc);
        SelfTestAccess::stopPlayback (mc);
        check (SelfTestAccess::transportState (mc) == TS::stopped
               && SelfTestAccess::seekCount (mc) == seeksAtIdle,
               "F1: Stop while Stopped is a no-op",
               stateName (SelfTestAccess::transportState (mc)));
    }

    // --- Play during Stopping cancels the fade, continuously -------------
    {
        SelfTestAccess::clickPlay (mc);
        for (int b = 0; b < 3; ++b) render();
        check (SelfTestAccess::transportState (mc) == TS::playing,
               "F1: the transport plays again for the cancel check",
               stateName (SelfTestAccess::transportState (mc)));

        // The un-faded level, measured rather than assumed. This fixture is master 1 with one arc of
        // constant 1 Hz square, so its sum is 1 and the stage gives tanh(0.6) * 1 * 0.9 = 0.483. The bound
        // the two rows below used to carry was 0.95 - nearly DOUBLE that - so a block with no fade in it at
        // all passed a row named "the stop fade is under way". Every comparison here is a cut on the
        // plateau the same fixture just produced.
        float plateau = 0.0f;
        for (int b = 0; b < 4; ++b) plateau = juce::jmax (plateau, render());
        check (plateau > 0.05f && plateau <= 0.9f,
               "F1: the playing level is measured before the fade is judged",
               "plateau " + juce::String (plateau, 3) + " (stage ceiling 0.9 x master 1; booked 0.483"
                   + " from tanh(0.6) of a unit sum)");

        SelfTestAccess::stopPlayback (mc);
        float stopLast = 0.0f;
        render (nullptr, &stopLast);
        check (stopLast > plateau * 0.1f && stopLast < plateau * 0.9f,
               "F1: the stop fade is below the level it starts from",
               juce::String (stopLast, 3) + " against a plateau of " + juce::String (plateau, 3)
                   + " (one 11.6 ms block into a 30 ms ramp predicts "
                   + juce::String (plateau * (1.0 - 11.6 / 30.0), 3) + "; the retired bound 0.95 sat"
                   + " above the plateau, so it proved nothing)");

        SelfTestAccess::clickPlay (mc);
        check (SelfTestAccess::transportState (mc) == TS::playing
               && ! SelfTestAccess::stopPending (mc),
               "F1: Play during Stopping cancels the fade",
               stateName (SelfTestAccess::transportState (mc)));

        float resumeFirst = 0.0f;
        render (&resumeFirst);
        check (std::abs (resumeFirst - stopLast) < 0.02f,
               "F1: the cancelled fade is continuous",
               juce::String (stopLast, 3) + " -> " + juce::String (resumeFirst, 3));
        check (resumeFirst > plateau * 0.1f && resumeFirst < plateau * 0.95f,
               "F1: the cancelled fade resumes inside the fade rather than at either end",
               juce::String (stopLast, 3) + " -> " + juce::String (resumeFirst, 3) + " inside a plateau"
                   + " of " + juce::String (plateau, 3) + " (not silence, which would mean the stop had"
                   + " already run, and not the un-faded level, which would mean the cancel snapped)");

        for (int b = 0; b < 2; ++b) render();
        check (SelfTestAccess::transportState (mc) == TS::playing,
               "F1: the cancelled fade ramps back to Playing",
               stateName (SelfTestAccess::transportState (mc)));

        SelfTestAccess::stopPlayback (mc);
        for (int b = 0; b < 4; ++b) render();
        check (SelfTestAccess::transportState (mc) == TS::stopped,
               "F1: the transport settles after the cancel",
               stateName (SelfTestAccess::transportState (mc)));
    }

    // --- the voice pool: no stuck voice after the stop -------------------
    {
        const juce::String pmPiece =
            "{\"master\":1,\"pages\":[{\"duration\":4,\"nextArcId\":2,\"arcs\":["
            "{\"id\":1,\"mode\":3,\"intensity\":1,\"pmRatio\":1,\"pmIndex\":1,"
            "\"points\":[{\"t\":0,\"f\":220},{\"t\":4,\"f\":220}]}]}]}";
        check (mc.loadFromVar (juce::JSON::parse (pmPiece)),
               "F1: the PM test piece loads");
        render(); // absorb the load

        SelfTestAccess::clickPlay (mc);
        render();
        check (SelfTestAccess::activeVoiceCount (mc) > 0,
               "F1: playing allocates a PM voice",
               juce::String (SelfTestAccess::activeVoiceCount (mc)) + " voice(s)");

        SelfTestAccess::stopPlayback (mc);
        for (int b = 0; b < 4; ++b) render();
        check (SelfTestAccess::activeVoiceCount (mc) == 0,
               "F1: Stopped leaves the voice pool empty",
               juce::String (SelfTestAccess::activeVoiceCount (mc)) + " voice(s)");
    }

    // --- 100 rapid clicks with blocks interleaved ------------------------
    {
        check (mc.loadFromVar (juce::JSON::parse (squarePiece)),
               "F1: the stress piece loads");
        render(); // absorb the load

        int illegal = 0;
        bool finite = true;
        for (int i = 0; i < 100; ++i)
        {
            if (i % 2 == 0) SelfTestAccess::clickPlay (mc);
            else            SelfTestAccess::stopPlayback (mc);

            if (! stateIsLegal (SelfTestAccess::transportState (mc)))
                ++illegal;

            if (i % 3 == 0)
            {
                out.clear();
                mc.getNextAudioBlock (info);
                for (int c = 0; c < out.getNumChannels(); ++c)
                    for (int k = 0; k < out.getNumSamples(); ++k)
                        if (! std::isfinite (out.getSample (c, k)))
                            finite = false;
            }
        }

        // end on a Stop and let the last fade (and any start ramp) settle
        SelfTestAccess::stopPlayback (mc);
        for (int b = 0; b < 8; ++b) render();

        check (illegal == 0,
               "F1: 100 rapid Play/Stop clicks keep a legal state",
               juce::String (illegal) + " illegal state(s)");
        check (SelfTestAccess::transportState (mc) == TS::stopped
               && SelfTestAccess::activeVoiceCount (mc) == 0,
               "F1: 100 rapid clicks leave no stuck voice",
               stateName (SelfTestAccess::transportState (mc)) + ", "
                   + juce::String (SelfTestAccess::activeVoiceCount (mc)) + " voice(s)");
        check (finite,
               "F1: the stress run produced no NaN or infinity");
    }

    // --- Play at the end of a page ---------------------------------------
    {
        const juce::String shortPiece =
            "{\"master\":1,\"pages\":[{\"duration\":0.1,\"nextArcId\":2,\"arcs\":["
            "{\"id\":1,\"mode\":0,\"waveformId\":2,\"envelopeId\":0,\"intensity\":1,"
            "\"points\":[{\"t\":0,\"f\":1},{\"t\":0.1,\"f\":1}]}]}]}";
        check (mc.loadFromVar (juce::JSON::parse (shortPiece)),
               "F1: the short page loads");

        // the loop is a component setting, not a piece field: turn it off
        // and publish, or the page would loop instead of ending
        std::function<juce::Component*(juce::Component&, const juce::String&)> findByName =
            [&findByName] (juce::Component& c, const juce::String& n) -> juce::Component*
            {
                if (c.getName() == n) return &c;
                for (int i = 0; i < c.getNumChildComponents(); ++i)
                    if (auto* r = findByName (*c.getChildComponent (i), n)) return r;
                return nullptr;
            };
        auto* loopBtn = dynamic_cast<juce::ToggleButton*> (findByName (mc, "loopBtn"));
        if (loopBtn != nullptr)
        {
            loopBtn->setToggleState (false, juce::dontSendNotification);
            if (loopBtn->onClick) loopBtn->onClick();
        }
        mc.timerCallback(); // publish the new loopPage to the audio snapshot
        render();           // absorb the change

        SelfTestAccess::clickPlay (mc);
        int blocks = 0;
        while (SelfTestAccess::transportState (mc) != TS::stopped && blocks < 40)
        {
            render();
            ++blocks;
        }
        check (SelfTestAccess::transportState (mc) == TS::stopped,
               "F1: the page end stops the transport",
               stateName (SelfTestAccess::transportState (mc)) + " after "
                   + juce::String (blocks) + " block(s)");
        check (SelfTestAccess::publishedPlayhead (mc) >= 0.099,
               "F1: the page end leaves the playhead at the end",
               juce::String (SelfTestAccess::publishedPlayhead (mc), 4));

        const int seeksAtEnd = SelfTestAccess::seekCount (mc);
        SelfTestAccess::clickPlay (mc);
        check (SelfTestAccess::transportState (mc) == TS::starting
               && SelfTestAccess::seekCount (mc) == seeksAtEnd + 1,
               "F1: Play at the end of a page rewinds",
               juce::String (SelfTestAccess::seekCount (mc) - seeksAtEnd) + " seek(s)");
        check (upic::exactlyEqual (SelfTestAccess::playhead (mc), 0.0),
               "F1: the rewind moves the message playhead to 0",
               juce::String (SelfTestAccess::playhead (mc), 4));

        render();
        check (SelfTestAccess::publishedPlayhead (mc) < 0.05,
               "F1: the rewind renders from the page start",
               juce::String (SelfTestAccess::publishedPlayhead (mc), 4));

        SelfTestAccess::stopPlayback (mc);
        for (int b = 0; b < 4; ++b) render();
    }

    // --- page-end behaviour under each transport mode ----------------------
    // The Guerrero recipe dialog binds an edit to the page it was opened on, and
    // its guard assumes playback can move the active page. Only the pure
    // upic::seqNextPage() decision was tested; these cover the audio side of the
    // whole path, and they configure the mode explicitly instead of inheriting
    // whatever an earlier check left behind.
    //
    // The first page is a tone and the second is silent, so the output tells us
    // which page is playing: silence means page 2, audio means page 1 (either
    // repeated by the loop or wrapped back to by the sequence).
    //
    // The asynchronous message-thread notification that updates currentPage is
    // covered by the sub-test at the end of this block, which pumps the message
    // queue; the checks here describe the audio side only.
    {
        std::function<juce::Component*(juce::Component&, const juce::String&)> findByName =
            [&findByName] (juce::Component& c, const juce::String& n) -> juce::Component*
            {
                if (c.getName() == n) return &c;
                for (int i = 0; i < c.getNumChildComponents(); ++i)
                    if (auto* r = findByName (*c.getChildComponent (i), n)) return r;
                return nullptr;
            };

        check (findByName (mc, "seqBtn") != nullptr && findByName (mc, "loopBtn") != nullptr,
               "F1: the transport mode toggles are present");

        // Sequential mode also travels in the piece; the toggles are set after
        // the load so the fixture owns the state rather than the piece or a
        // previous block.
        auto setMode = [&] (bool seq, bool loop)
        {
            if (auto* s = dynamic_cast<juce::ToggleButton*> (findByName (mc, "seqBtn")))
            {
                s->setToggleState (seq, juce::dontSendNotification);
                if (s->onClick) s->onClick();
            }
            if (auto* l = dynamic_cast<juce::ToggleButton*> (findByName (mc, "loopBtn")))
            {
                l->setToggleState (loop, juce::dontSendNotification);
                if (l->onClick) l->onClick();
            }
        };

        auto makePiece = [] (double page2Sec)
        {
            return juce::String ("{\"master\":1,\"pages\":["
                                 "{\"duration\":0.1,\"nextArcId\":2,\"arcs\":["
                                 "{\"id\":1,\"mode\":0,\"waveformId\":2,\"envelopeId\":0,\"intensity\":1,"
                                 "\"points\":[{\"t\":0,\"f\":1},{\"t\":0.1,\"f\":1}]}]},"
                                 "{\"duration\":")
                 + juce::String (page2Sec, 3)
                 + ",\"nextArcId\":1,\"arcs\":[]}]}";
        };

        auto runCase = [&] (bool seq, bool loop, double page2Sec, int blocks,
                            bool expectSilent, const juce::String& name)
        {
            check (mc.loadFromVar (juce::JSON::parse (makePiece (page2Sec))),
                   "F1: " + name + " - the piece loads");

            setMode (seq, loop);
            mc.timerCallback();   // publish seqPages and loopPage to the snapshot
            render();             // absorb the load's model-change block

            check (SelfTestAccess::pageCount (mc) == 2,
                   "F1: " + name + " - both pages are present",
                   juce::String (SelfTestAccess::pageCount (mc)));
            check (std::abs (SelfTestAccess::pageDuration (mc) - 0.1) < 1e-9,
                   "F1: " + name + " - starts on the 0.1 s tone page",
                   juce::String (SelfTestAccess::pageDuration (mc), 3));

            SelfTestAccess::clickPlay (mc);

            float early = 0.0f;
            for (int b = 0; b < 3; ++b)
                early = juce::jmax (early, render());
            check (early > 0.001f,
                   "F1: " + name + " - the tone page is audible",
                   juce::String (early, 4));

            // 0.1 s at 44.1 kHz in 512-frame blocks is ~9 blocks; run well past
            // it and past any start fade on the destination page.
            for (int b = 0; b < blocks; ++b)
                render();

            check (SelfTestAccess::isPlaying (mc),
                   "F1: " + name + " - the transport keeps running");

            float late = 0.0f;
            for (int b = 0; b < 4; ++b)
                late = juce::jmax (late, render());

            if (expectSilent)
                check (late < 0.001f,
                       "F1: " + name + " - the silent second page is playing",
                       juce::String (late, 6));
            else
                check (late > 0.001f,
                       "F1: " + name + " - the tone page is playing again",
                       juce::String (late, 6));

            SelfTestAccess::clickStop (mc);
            for (int b = 0; b < 4; ++b)
                render();
        };

        // Plain next-page branch: no sequencing, no loop.
        // Plain next-page branch: no sequencing, no loop.
        runCase (false, false, 2.0, 30, true,  "seq off, loop off");

        // Sequential branch, no wrap: the same destination, different path.
        runCase (true,  false, 2.0, 30, true,  "seq on, loop off");

        // Looping without sequencing: the first page simply repeats.
        runCase (false, true,  2.0, 30, false, "seq off, loop on");

        // --- sequential+loop must actually VISIT the silent page ------------
        // The case above only proves the tone comes back; a broken seqPages that
        // is always false would loop page 1 and pass it. With two 0.1 s pages
        // the sequence must be tone -> SILENCE -> tone, while loop-alone is
        // tone -> tone -> tone and never visits page 2.
        //
        // 512 frames at 44.1 kHz is ~11.6 ms per block, so page 1 is blocks 0-7,
        // page 2 is blocks 9-16 and the wrapped page 1 is blocks 18-25. Blocks
        // 4, 12 and 21 sit safely inside those windows, away from the seams.
        auto runMidPageProbe = [&] (bool seq, float& atTone1, float& atMiddle, float& atTone2)
        {
            check (mc.loadFromVar (juce::JSON::parse (makePiece (0.1))),
                   "F1: mid-page probe - the 0.1/0.1 piece loads");

            setMode (seq, true);
            mc.timerCallback();
            render();

            SelfTestAccess::clickPlay (mc);

            for (int b = 0; b < 4; ++b)  render();
            atTone1  = render();          // block 4  ~46-58 ms   page 1
            for (int b = 5; b < 12; ++b) render();
            atMiddle = render();          // block 12 ~139-151 ms page 2
            for (int b = 13; b < 21; ++b) render();
            atTone2  = render();          // block 21 ~244-255 ms page 1 again

            SelfTestAccess::clickStop (mc);
            for (int b = 0; b < 4; ++b) render();
        };

        float seqTone1 = 0.0f, seqMiddle = 0.0f, seqTone2 = 0.0f;
        runMidPageProbe (true, seqTone1, seqMiddle, seqTone2);

        check (seqTone1 > 0.001f,
               "F1: seq on, loop on - page 1 is audible first",
               juce::String (seqTone1, 4));
        check (seqMiddle < 0.001f,
               "F1: seq on, loop on - page 2's silence is audible between repeats",
               juce::String (seqMiddle, 6));
        check (seqTone2 > 0.001f,
               "F1: seq on, loop on - the wrap returns to page 1",
               juce::String (seqTone2, 4));

        float loopTone1 = 0.0f, loopMiddle = 0.0f, loopTone2 = 0.0f;
        runMidPageProbe (false, loopTone1, loopMiddle, loopTone2);

        check (loopTone1 > 0.001f,
               "F1: seq off, loop on - page 1 is audible first",
               juce::String (loopTone1, 4));
        check (loopMiddle > 0.001f,
               "F1: seq off, loop on - page 1 repeats and never goes silent",
               juce::String (loopMiddle, 6));
        check (loopTone2 > 0.001f,
               "F1: seq off, loop on - page 1 is still playing later",
               juce::String (loopTone2, 4));

        // --- the visible page follows the audio page -----------------------
        // The audio thread only stores a packed page request; the 30 Hz timer
        // applies it, so nothing updates currentPage until a timer tick runs.
        // The probe above only proves the AUDIO moved; this runs the 30 Hz
        // timer (which applies the request) and proves the visible page caught
        // up - the half the audio probe cannot see. The second page's duration
        // is distinct (0.25 s) so the UI value identifies which page is active.
        {
            check (mc.loadFromVar (juce::JSON::parse (makePiece (0.25))),
                   "F1: async notification - the piece loads");

            setMode (false, false);
            mc.timerCallback();
            render();

            SelfTestAccess::clickPlay (mc);

            for (int b = 0; b < 30; ++b)
                render();

            check (SelfTestAccess::isPlaying (mc),
                   "F1: async notification - the transport crossed the page");

            // The 30 Hz timer is what applies the request. The app is built
            // with JUCE's modal-loop API disabled (JUCE 8 sets
            // JUCE_MODAL_LOOPS_PERMITTED to 0), so the timer's body is invoked
            // directly here - the same call the timer makes.
            mc.timerCallback();

            check (std::abs (SelfTestAccess::pageDuration (mc) - 0.25) < 1e-9,
                   "F1: async notification - the visible page follows the audio",
                   juce::String (SelfTestAccess::pageDuration (mc), 3));

            SelfTestAccess::clickStop (mc);
            for (int b = 0; b < 4; ++b)
                render();
        }

        // --- a deferred stop must not cancel a new run ----------------------
        // The audio thread raises a stop request at the end of the piece. If the
        // user presses Play before the timer drains it, that request belongs to
        // the previous run and must be dropped rather than stopping the new one.
        {
            check (mc.loadFromVar (juce::JSON::parse (makePiece (0.1))),
                   "F1: deferred stop - the piece loads");

            setMode (false, false);
            mc.timerCallback();
            render();

            SelfTestAccess::clickPlay (mc);

            int blocks = 0;
            while (SelfTestAccess::transportState (mc) != TS::stopped && blocks < 40)
            {
                render();
                ++blocks;
            }
            check (SelfTestAccess::transportState (mc) == TS::stopped,
                   "F1: deferred stop - the piece reached its end");

            // Play again BEFORE the timer has drained the pending stop.
            SelfTestAccess::clickPlay (mc);
            check (SelfTestAccess::transportState (mc) == TS::starting,
                   "F1: deferred stop - the new run starts",
                   stateName (SelfTestAccess::transportState (mc)));

            mc.timerCallback();   // the previous run's stop request is drained here

            check (SelfTestAccess::transportState (mc) == TS::starting && SelfTestAccess::isPlaying (mc),
                   "F1: deferred stop - the old request does not stop the new run",
                   stateName (SelfTestAccess::transportState (mc)));

            SelfTestAccess::clickStop (mc);
            for (int b = 0; b < 4; ++b)
                render();
        }
    }

    // --- double-click Stop rewinds, but only a real double click ---------
    {
        check (mc.loadFromVar (juce::JSON::parse (squarePiece)),
               "F1: the rewind piece loads");
        render(); // absorb the load

        HostTestAccess::seekPlayhead (mc, 1.0);
        SelfTestAccess::clickPlay (mc);
        render();

        const int seeksBeforeSingle = SelfTestAccess::seekCount (mc);
        SelfTestAccess::clickStop (mc);
        check (SelfTestAccess::seekCount (mc) == seeksBeforeSingle
               && upic::exactlyEqual (SelfTestAccess::playhead (mc), 1.0),
               "F1: a single Stop does not rewind",
               juce::String (SelfTestAccess::seekCount (mc) - seeksBeforeSingle) + " seek(s)");
        for (int b = 0; b < 4; ++b) render();

        // a second Stop more than 400 ms later is not a double-click
        juce::Thread::sleep (450);
        const int seeksBeforeSlow = SelfTestAccess::seekCount (mc);
        SelfTestAccess::clickStop (mc);
        check (SelfTestAccess::seekCount (mc) == seeksBeforeSlow
               && upic::exactlyEqual (SelfTestAccess::playhead (mc), 1.0),
               "F1: a second Stop after 400 ms does not rewind",
               juce::String (SelfTestAccess::seekCount (mc) - seeksBeforeSlow) + " seek(s)");

        // a Play between the two Stops breaks the pair
        SelfTestAccess::clickPlay (mc);
        SelfTestAccess::clickStop (mc);
        SelfTestAccess::clickPlay (mc);
        SelfTestAccess::clickStop (mc);
        check (SelfTestAccess::seekCount (mc) == seeksBeforeSlow
               && upic::exactlyEqual (SelfTestAccess::playhead (mc), 1.0),
               "F1: Play between two Stops prevents the rewind",
               juce::String (SelfTestAccess::seekCount (mc) - seeksBeforeSlow) + " seek(s)");
        for (int b = 0; b < 4; ++b) render();

        SelfTestAccess::clickPlay (mc);
        render();
        const int seeksBeforeDouble = SelfTestAccess::seekCount (mc);
        SelfTestAccess::clickStop (mc);
        juce::Thread::sleep (50);
        SelfTestAccess::clickStop (mc);
        check (SelfTestAccess::seekCount (mc) == seeksBeforeDouble + 1,
               "F1: a real double-click rewinds",
               juce::String (SelfTestAccess::seekCount (mc) - seeksBeforeDouble) + " seek(s)");
        check (upic::exactlyEqual (SelfTestAccess::playhead (mc), 0.0),
               "F1: the double-click rewind sets the playhead to 0",
               juce::String (SelfTestAccess::playhead (mc), 4));

        for (int b = 0; b < 4; ++b) render();
    }
}
