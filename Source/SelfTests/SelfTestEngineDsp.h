#pragma once

//==============================================================================
// The engine's DSP checks (R8.3).
//
// The pitch and envelope curves and the offline render.
//
// The checks are unchanged; the split only groups them by behaviour.
// The owning .cpp stays the one translation unit the Android source list
// names, so the split is header-only.

#include "SelfTestEngineShared.h"
#include <JuceHeader.h>
#include "../MainComponent.h"
#include "SelfTest.h"
#include <cstdint>
#include <cstring>
#include "../AllocCounter.h"
#include "../PageCodec.h"


void upic::runDspChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // 1. pitch interpolation must be log-domain (glissando = linear in pitch)
    {
        upic::Arc a; a.points = { {0.0, 110.0}, {6.0, 220.0} };
        double mid = a.freqAt(3.0);
        check(std::abs(mid - std::sqrt(110.0 * 220.0)) < 0.05,
              "arc freqAt log-interp (midpoint)", juce::String(mid, 3) + " Hz (expect 155.563)");
    }

    // 1b. the point lookups use a binary search now (they run per
    //      sample): the result must be identical to the old linear
    //      scan, on a curve with many points.
    {
        upic::Arc a;
        for (int i = 0; i < 500; ++i)
            a.points.push_back({ (double) i * 0.02, 110.0 + (double) i * 0.5 });

        // the reference: the linear scan the binary search replaced
        auto linearFreqAt = [&a] (double timeSec) -> double
        {
            if (timeSec <= a.points.front().t) return a.points.front().freq;
            if (timeSec >= a.points.back().t)  return a.points.back().freq;
            for (size_t i = 1; i < a.points.size(); ++i)
                if (timeSec <= a.points[i].t)
                {
                    const double t0 = a.points[i-1].t, f0 = a.points[i-1].freq;
                    const double t1 = a.points[i].t,   f1 = a.points[i].freq;
                    if (t1 <= t0) return f1;
                    const double f = (timeSec - t0) / (t1 - t0);
                    const double l0 = std::log2(juce::jmax(1.0, f0));
                    const double l1 = std::log2(juce::jmax(1.0, f1));
                    return std::pow(2.0, l0 + (l1 - l0) * f);
                }
            return a.points.back().freq;
        };

        double maxDiff = 0.0;
        for (int i = 0; i <= 2000; ++i)
        {
            const double tSec = (double) i / 2000.0 * 9.98;
            maxDiff = juce::jmax(maxDiff, std::abs(a.freqAt(tSec) - linearFreqAt(tSec)));
        }
        check(maxDiff < 1e-9, "the binary-search freqAt matches the linear scan",
              "max diff " + juce::String(maxDiff, 12));

        upic::Envelope e;
        e.points.clear(); // the constructor pre-fills two points
        for (int i = 0; i < 500; ++i)
            e.points.push_back({ (float) i * 0.002f, (float) (i % 100) / 100.0f });

        auto linearValueAt = [&e] (float timeSec) -> float
        {
            if (timeSec <= e.points.front().x) return e.points.front().y;
            for (size_t i = 1; i < e.points.size(); ++i)
                if (timeSec <= e.points[i].x)
                {
                    const float x0 = e.points[i-1].x, y0 = e.points[i-1].y;
                    const float x1 = e.points[i].x,   y1 = e.points[i].y;
                    if (x1 <= x0) return y1;
                    const float f = (timeSec - x0) / (x1 - x0);
                    return y0 + (y1 - y0) * f;
                }
            return e.points.back().y;
        };

        float maxDiffE = 0.0f;
        for (int i = 0; i <= 2000; ++i)
        {
            const float tSec = (float) i / 2000.0f * 0.998f;
            maxDiffE = juce::jmax(maxDiffE, std::abs(e.valueAt(tSec) - linearValueAt(tSec)));
        }
        check(maxDiffE < 1e-6f, "the binary-search envelope valueAt matches the linear scan",
              "max diff " + juce::String(maxDiffE, 9));
    }

    // 2. envelope shape
    {
        upic::Envelope perc; perc.presetPercussive();
        check(perc.valueAt(0.0f) < 0.01f && std::abs(perc.valueAt(0.02f) - 1.0f) < 1e-4f,
              "percussive envelope attack",
              juce::String(perc.valueAt(0.0f), 3) + " -> " + juce::String(perc.valueAt(0.02f), 3));
    }

    // 3. offline render of the demo page: must be finite, audible, bounded
    double peak = 0.0, rms = 0.0; bool finite = true; int nonzero = 0;
    {
        auto waves = upic::defaultWaveforms();
        auto envs  = upic::defaultEnvelopes();
        auto page  = upic::demoPage();
        page.durationSec = 6.0;
        juce::AudioBuffer<float> buf(2, (int) (44100.0 * 6.0));
        buf.clear();
        UpicEngine eng;
        eng.prepare(44100.0, 8192);
        std::vector<upic::SampleSlot> noSlots;
        eng.renderPageOffline(page, waves, envs, noSlots, buf, 44100.0, 0.8f);

        double sumSq = 0.0;
        for (int i = 0; i < buf.getNumSamples(); ++i)
        {
            float v = buf.getSample(0, i);
            if (! std::isfinite(v)) { finite = false; v = 0.0f; }
            peak = juce::jmax(peak, (double) std::abs(v));
            sumSq += (double) v * v;
            if (std::abs(v) > 1e-6f) ++nonzero;
        }
        rms = std::sqrt(sumSq / juce::jmax(1, buf.getNumSamples()));
        check(finite, "render is finite (no NaN/inf)");
        check(peak > 0.05 && peak <= 1.0, "render peak in (0.05, 1.0]",
              juce::String(peak, 3) + " (U19: renderPageOffline is called with master 0.8 at :123, so the"
                  + " stage's ceiling is 0.9 x 0.8 = 0.72 and the 1.0 half of this bound cannot fire)");
        check(nonzero > 44100, "render not silent", juce::String(nonzero) + " nonzero samples");
        check(rms > 0.005, "render rms > 0.005", juce::String(rms, 4));
    }

    // 4. JSON round-trip
    {
        auto page = upic::demoPage();
        page.arcs[0].mode = 1; page.arcs[0].sampleId = 3; page.arcs[0].refFreq = 110.0;
        auto parsed = juce::JSON::parse(juce::JSON::toString(upic::pageToVar (page), false));
        auto back = upic::pageFromVar(parsed);
        check(back.arcs.size() == page.arcs.size() && ! back.arcs.empty(),
              "json round-trip arc count",
              juce::String((int) back.arcs.size()) + "/" + juce::String((int) page.arcs.size()));
        if (! back.arcs.empty() && ! page.arcs.empty())
            check(std::abs(back.arcs[0].points[0].freq - page.arcs[0].points[0].freq) < 1e-6,
                  "json round-trip point data");
        check(! back.arcs.empty() && back.arcs[0].mode == 1 && back.arcs[0].sampleId == 3
              && std::abs(back.arcs[0].refFreq - 110.0) < 1e-9,
              "json round-trip material fields (mode/sampleId/refFreq)");

        // file from the Python version (no nextArcId field): new arcs must
        // never collide with loaded ids 1 and 2
        auto legacy = upic::pageFromVar(juce::JSON::parse(
            "{\"duration\":30,\"arcs\":["
            "{\"id\":1,\"points\":[{\"t\":0,\"f\":440},{\"t\":1,\"f\":880}]},"
            "{\"id\":2,\"points\":[{\"t\":0,\"f\":220},{\"t\":1,\"f\":440}]}]}"));
        check(legacy.nextArcId >= 3, "legacy file nextArcId collision fix",
              "nextArcId=" + juce::String(legacy.nextArcId) + " (expect >= 3)");
        check(! legacy.arcs.empty() && legacy.arcs[0].mode == 0,
              "legacy file defaults to oscillator mode");
    }

    // 5. realtime sample pitch shift (varispeed): material follows the arc's pitch
    {
        // 1.0s 220 Hz sine = integer cycles => loop seam phase-continuous
        upic::SampleSlot slot;
        slot.id = 1; slot.name = "sine220"; slot.sampleRate = 44100.0;
        const int N = 44100;
        {
            juce::AudioBuffer<float> buf(1, N);
            for (int i = 0; i < N; ++i)
                buf.setSample(0, i, 0.8f * (float) std::sin(
                    2.0 * juce::MathConstants<double>::pi * 220.0 * i / 44100.0));
            slot.data = std::make_shared<const juce::AudioBuffer<float>>(std::move(buf));
        }
        // a 100 Hz sine is exactly 4 cycles per 40 ms grain hop, so the
        // granular crossfade is phase-coherent and the pitch measurement
        // is not skewed by grain-rate combing (the live granular tests
        // pick their ring frequency the same way).
        upic::SampleSlot grainSlot;
        grainSlot.id = 2; grainSlot.name = "sine100"; grainSlot.sampleRate = 44100.0;
        {
            juce::AudioBuffer<float> buf(1, N);
            for (int i = 0; i < N; ++i)
                buf.setSample(0, i, 0.8f * (float) std::sin(
                    2.0 * juce::MathConstants<double>::pi * 100.0 * i / 44100.0));
            grainSlot.data = std::make_shared<const juce::AudioBuffer<float>>(std::move(buf));
        }
        // a step at half the slot makes the time mapping visible: at 3 s
        // into a 4 s arc the stretched granular read is in the +1 half,
        // while varispeed has looped back to the -1 start
        upic::SampleSlot stepSlot;
        stepSlot.id = 3; stepSlot.name = "step"; stepSlot.sampleRate = 44100.0;
        {
            juce::AudioBuffer<float> buf(1, N);
            for (int i = 0; i < N; ++i)
                buf.setSample(0, i, i < N / 2 ? -0.8f : 0.8f);
            stepSlot.data = std::make_shared<const juce::AudioBuffer<float>>(std::move(buf));
        }
        std::vector<upic::SampleSlot> slots;
        slots.push_back(std::move(slot));
        slots.push_back(std::move(grainSlot));
        slots.push_back(std::move(stepSlot));

        double peakMode = 0.0; // tracked by measurePitch for the v1.10 modes
        auto renderArc = [&](double arcFreq, double ref, juce::AudioBuffer<float>& buf,
                             int pitchMode = 0, int sampleId = 1, bool scrub = false) {
            upic::Page pg; pg.durationSec = 4.0;
            upic::Arc a; a.id = 1; a.mode = 1; a.sampleId = sampleId; a.refFreq = ref;
            a.intensity = 1.0f;
            a.points = { {0.0, arcFreq}, {4.0, arcFreq} };
            pg.arcs.push_back(a);
            upic::Envelope flat; flat.presetFlat();
            std::vector<upic::Envelope> envs;
            envs.push_back(flat);
            std::vector<upic::Waveform> waves = upic::defaultWaveforms();
            buf.setSize(2, 44100 * 4);
            buf.clear();
            UpicEngine eng;
            eng.prepare(44100.0, 8192);
            eng.setSamplePitchMode(pitchMode);
            eng.setScrubPreview(scrub);
            // M5: the material's Ref is the slot's - the test's `ref` is
            // the 1x pitch of the material, so it goes on the slot.
            eng.renderPageOffline(pg, waves, envs, withSlotRef (slots, ref), buf, 44100.0, 1.0f);
        };
        auto measurePitch = [&](double arcFreq, double ref, int pitchMode = 0,
                                int sampleId = 1, bool scrub = false) -> double
        {
            juce::AudioBuffer<float> buf;
            renderArc(arcFreq, ref, buf, pitchMode, sampleId, scrub);

            // Schmitt-trigger zero crossings over [1s, 2s] => Hz
            const int s0 = 44100, s1 = 88200;
            float pk = 0.0f;
            for (int i = s0; i < s1; ++i)
                pk = juce::jmax(pk, std::abs(buf.getSample(0, i)));
            if (pitchMode != 0)
                peakMode = juce::jmax(peakMode, (double) pk);
            const float thr = pk * 0.15f;
            int crossings = 0; bool high = false;
            for (int i = s0; i < s1; ++i)
            {
                const float v = buf.getSample(0, i);
                if (! high && v >  thr) { high = true; ++crossings; }
                else if (high && v < -thr) high = false;
            }
            return (double) crossings; // 1-second window => Hz
        };

        const double p1 = measurePitch(220.0, 220.0); // ratio 1
        const double p2 = measurePitch(440.0, 220.0); // ratio 2 (octave up)
        const double p3 = measurePitch(55.0,  220.0); // ratio 0.25
        const double p4 = measurePitch(330.0, 220.0); // ratio 1.5
        const double p5 = measurePitch(880.0, 220.0); // ratio 4
        const double p6 = measurePitch(110.0, 220.0); // ratio 0.5
        auto close = [](double p, double want){ return std::abs(p - want) <= juce::jmax(2.0, want * 0.03); };
        check(close(p1, 220.0), "varispeed shift ratio 1 -> 220 Hz",  juce::String(p1, 1) + " Hz");
        check(close(p2, 440.0), "varispeed shift ratio 2 -> 440 Hz",  juce::String(p2, 1) + " Hz");
        check(close(p3, 55.0),  "varispeed shift ratio 0.25 -> 55 Hz", juce::String(p3, 1) + " Hz");
        check(close(p4, 330.0), "varispeed shift ratio 1.5 -> 330 Hz", juce::String(p4, 1) + " Hz");
        check(close(p5, 880.0), "varispeed shift ratio 4 -> 880 Hz",  juce::String(p5, 1) + " Hz");
        check(close(p6, 110.0), "varispeed shift ratio 0.5 -> 110 Hz", juce::String(p6, 1) + " Hz");

        // ratio 1 must reconstruct the looped material exactly through the
        // soft-clip + master chain (flat env, intensity 1, away from edges)
        juce::AudioBuffer<float> rb;
        renderArc(220.0, 220.0, rb);
        double maxDiff = 0.0;
        for (int i = 44100 / 2; i < 44100 * 7 / 2; ++i)
        {
            const float mat = 0.8f * (float) std::sin(
                2.0 * juce::MathConstants<double>::pi * 220.0 * (i % 44100) / 44100.0);
            const float expect = (float) std::tanh(mat * 0.6) * 0.9f;
            maxDiff = juce::jmax(maxDiff, (double) std::abs(rb.getSample(0, i) - expect));
        }
        check(maxDiff < 1e-3, "varispeed ratio 1 exact reconstruction",
              "max diff " + juce::String(maxDiff, 6));

        // v1.10 pitch modes: granular (1) and phase vocoder (2) transpose
        // the slot without scaling its playback length; the pitch still
        // follows the arc curve exactly (varispeed above stays default)
        const double g1  = measurePitch(100.0, 100.0, 1, 2);
        const double g2  = measurePitch(200.0, 100.0, 1, 2);
        const double g05 = measurePitch(50.0, 100.0, 1, 2);
        check(std::abs(g1 - 100.0) < 10.0, "sample granular r=1 -> 100 Hz", juce::String(g1, 1) + " Hz");
        check(std::abs(g2 - 200.0) < 20.0, "sample granular r=2 -> 200 Hz", juce::String(g2, 1) + " Hz");
        check(std::abs(g05 - 50.0) < 10.0, "sample granular r=0.5 -> 50 Hz", juce::String(g05, 1) + " Hz");
        const double q1  = measurePitch(220.0, 220.0, 2);
        const double q2  = measurePitch(440.0, 220.0, 2);
        const double q05 = measurePitch(110.0, 220.0, 2);
        check(std::abs(q1 - 220.0) < 10.0, "sample vocoder r=1 -> 220 Hz", juce::String(q1, 1) + " Hz");
        check(std::abs(q2 - 440.0) < 20.0, "sample vocoder r=2 -> 440 Hz", juce::String(q2, 1) + " Hz");
        check(std::abs(q05 - 110.0) < 8.0, "sample vocoder r=0.5 -> 110 Hz", juce::String(q05, 1) + " Hz");
        const double qs = measurePitch(220.0, 220.0, 2, 1, true);
        check(std::abs(qs - 220.0) < 15.0, "sample vocoder scrub r=1 -> 220 Hz",
              juce::String(qs, 1) + " Hz");
        check(peakMode > 0.1, "sample pitch modes output signal", juce::String(peakMode, 3));

        // A short scrub block must be audible immediately. A fresh
        // phase-vocoder voice needs two analysis windows before its first
        // output, longer than a scrub preview block; the engine pre-rolls
        // scrub voices so dragging is not silent.
        auto scrubBlockPeak = [&](double timeSec) {
            upic::Page pg; pg.durationSec = 4.0;
            upic::Arc a; a.id = 1; a.mode = 1; a.sampleId = 1; a.refFreq = 220.0;
            a.intensity = 1.0f;
            a.points = { { 0.0, 220.0 }, { 4.0, 220.0 } };
            pg.arcs.push_back(a);
            upic::Envelope flat; flat.presetFlat();
            std::vector<upic::Envelope> envs { flat };
            auto waves = upic::defaultWaveforms();
            UpicEngine eng; eng.prepare(44100.0, 8192);
            eng.setSamplePitchMode(2);
            eng.setScrubPreview(true);
            const int block = 512;
            juce::AudioBuffer<float> b(2, block); b.clear();
            eng.render(pg, timeSec, waves, envs, withSlotRef (slots, 220.0),
                       b.getWritePointer(0), b.getWritePointer(1),
                       block, 1.0f, 1.0);
            float pk = 0.0f;
            for (int i = 0; i < block; ++i)
                pk = juce::jmax(pk, std::abs(b.getSample(0, i)));
            return pk;
        };
        const float scrubPk = scrubBlockPeak(0.5);
        check(scrubPk > 0.02f, "phase vocoder scrub block outputs signal",
              juce::String(scrubPk, 4));

        // mode 3: granular with the slot's own timeline keeps the slot
        // length (unlike tape) while still transposing with the arc.
        const double n2 = measurePitch(200.0, 100.0, 3, 2);
        check(close(n2, 200.0),
              "sample granular no-stretch r=2 -> 200 Hz",
              juce::String(n2, 1) + " Hz");

        // at ratio 1 the grain and tape reads are identical.
        juce::AudioBuffer<float> tape1, grainNoStretch1;
        renderArc(220.0, 220.0, tape1, 0);
        renderArc(220.0, 220.0, grainNoStretch1, 3);
        double noStretchDiff = 0.0;
        for (int i = 44100 / 2; i < 44100 * 7 / 2; ++i)
            noStretchDiff = juce::jmax(noStretchDiff, (double) std::abs(
                tape1.getSample(0, i) - grainNoStretch1.getSample(0, i)));
        check(noStretchDiff < 1e-3,
              "granular no-stretch matches tape at ratio 1",
              "max diff " + juce::String(noStretchDiff, 6));

        // at ratio 2 the no-stretch mode must stay on the slot's own
        // timeline: at 0.25 s it is still in the first (negative) half,
        // while tape has already read 0.5 s and crossed the step.
        juce::AudioBuffer<float> stepNoStretch, stepTape2;
        renderArc(200.0, 100.0, stepNoStretch, 3, 3);
        renderArc(200.0, 100.0, stepTape2, 0, 3);
        const float nsProbe = stepNoStretch.getSample(0, 44100 / 4);
        const float tapeProbe2 = stepTape2.getSample(0, 44100 / 4);
        check(nsProbe < -0.2f && tapeProbe2 > 0.2f,
              "granular no-stretch keeps the slot length at ratio 2",
              "no-stretch " + juce::String(nsProbe, 3)
                  + " tape " + juce::String(tapeProbe2, 3));

        // v1.28: granular (stretch) maps the whole slot onto the arc in
        // normal playback; varispeed keeps the slot's own length.
        juce::AudioBuffer<float> stepGran, stepTape;
        renderArc(100.0, 100.0, stepGran, 1, 3);
        renderArc(100.0, 100.0, stepTape, 0, 3);
        const float granProbe = stepGran.getSample(0, 3 * 44100);
        const float tapeProbe = stepTape.getSample(0, 3 * 44100);
        check(granProbe > 0.2f && tapeProbe < -0.2f,
              "granular stretch maps the slot onto the arc in playback",
              "granular " + juce::String(granProbe, 3)
                  + " tape " + juce::String(tapeProbe, 3));

        // the same mode-1 mapping must be used by the scrub preview: the
        // two renders have to be sample-identical at the normal rate.
        juce::AudioBuffer<float> stepGranPlay, stepGranScrub;
        renderArc(100.0, 100.0, stepGranPlay, 1, 3, false);
        renderArc(100.0, 100.0, stepGranScrub, 1, 3, true);
        double playScrubDiff = 0.0;
        for (int i = 44100 / 2; i < 44100 * 7 / 2; ++i)
            playScrubDiff = juce::jmax(playScrubDiff, (double) std::abs(
                stepGranPlay.getSample(0, i) - stepGranScrub.getSample(0, i)));
        check(playScrubDiff < 1e-6,
              "granular stretch playback matches scrub",
              "max diff " + juce::String(playScrubDiff, 6));

        // L1: the grain taps integrate the pitch ratio per sample, so a
        // moving ratio changes the read speed instead of jumping the read
        // position, and the grain handover stays phase-continuous.
        {
            upic::GrainCore core;
            const double hop = 0.04, uStep = 1.0 / 44100.0;
            core.prepare(hop, uStep);
            core.reset(10.0);
            core.setTimeScale(0.5);
            bool okSteps = true, okHandover = true;
            int wraps = 0;
            for (int i = 0; i < 20000; ++i)
            {
                const double ratio = 1.0 + 3.5
                    * (1.0 + std::sin(2.0 * 3.14159265358979323846 * i / 2000.0));
                const double a0 = core.tapA(), b0 = core.tapB();
                core.advance(ratio);
                const double da = core.tapA() - a0;
                const double db = core.tapB() - b0;
                if (std::abs(da - ratio * uStep) < 1e-12)
                {
                    // ordinary sample: both taps advance at the ratio
                    if (std::abs(db - ratio * uStep) > 1e-12) okSteps = false;
                }
                else
                {
                    // grain boundary: the outgoing A tap becomes the
                    // incoming B tap, so the crossfade cannot click
                    ++wraps;
                    if (std::abs(core.tapB() - (a0 + ratio * uStep)) > 1e-12)
                        okHandover = false;
                }
            }
            check(okSteps && wraps > 10,
                  "grain taps integrate a moving pitch ratio",
                  "wraps " + juce::String(wraps));
            check(okHandover, "grain boundary hands the outgoing tap to the crossfade");
        }
    }

    // 6. seamless loop preprocessing (reads may cross the seam)
    {
        juce::AudioBuffer<float> b(1, 44100);
        for (int i = 0; i < 44100; ++i)
            b.setSample(0, i, (float) std::sin(
                2.0 * juce::MathConstants<double>::pi * 220.5 * i / 44100.0)); // half-cycle mismatch
        upic::makeSeamlessLoop(b, 44100.0);
        const int n = b.getNumSamples();
        const float seam = std::abs(b.getSample(0, n - 1) - b.getSample(0, 0));
        check(n == 44100 - 2205, "loop length = original - crossfade", juce::String(n));
        check(seam < 0.05f, "loop seam continuity (non-integer-cycle material)",
              juce::String(seam, 4));
    }

}

