#pragma once

//==============================================================================
// The audio path's live checks (R8.3).
//
// The live input, its reverse and the live path.
//
// The checks are unchanged; the split only groups them by behaviour.
// The owning .cpp stays the one translation unit the Android source list
// names, so the split is header-only.

#include "../ExactValue.h"
#include <JuceHeader.h>
#include <algorithm>
#include <limits>
#include "../MainComponent.h"
#include "../UpicEngine.h"
#include "SelfTest.h"
#include "../AllocCounter.h"
#include "../PageCodec.h"
#include "../SampleCodec.h"


void upic::runLivePathChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // 6b. live take -> sample slot (v1.4 capture path, headless)
    {
        juce::AudioBuffer<float> take(2, 48000);
        for (int i = 0; i < 48000; ++i)
        {
            const float v = (float) std::sin(
                2.0 * juce::MathConstants<double>::pi * 440.0 * i / 48000.0);
            take.setSample(0, i, v);
            take.setSample(1, i, v);
        }
        auto slot = upic::slotFromCapture(3, "Take 120000", take, 48000.0);
        check(slot.loaded(), "take slot loaded");
        check(slot.id == 3 && slot.name == "Take 120000"
              && slot.data != nullptr && slot.data->getNumChannels() == 2
              && std::abs(slot.sampleRate - 48000.0) < 1e-9,
              "take slot fields (id/name/stereo/rate)");
        const double dur = slot.durationSec();
        check(dur > 0.9 && dur <= 1.0, "take duration ~1s minus loop crossfade",
              juce::String(dur, 4));

        juce::AudioBuffer<float> empty;
        auto s2 = upic::slotFromCapture(1, "Take 0", empty, 44100.0);
        check(! s2.loaded(), "empty take -> unloaded slot");
    }

    // 6c. live pitch-follow shifter (v1.5: mode-2 arcs transpose input)
    {
        const double sr = 48000.0;
        const int ringSize = (int) sr * 2;
        std::vector<float> ring((size_t) ringSize, 0.0f);
        long long write = 0;
        double inPhase = 0.0;
        auto feed = [&](int n){
            for (int i = 0; i < n; ++i)
            {
                ring[(size_t) (write % (long long) ringSize)] = (float) std::sin(inPhase);
                inPhase += 2.0 * juce::MathConstants<double>::pi * 100.0 / sr;
                ++write;
            }
        };
        auto measureHz = [&](double ratio){
            upic::GrainShifter gs;
            gs.prepare(sr);
            gs.reset(write); // anchors kLagSec behind the write head
            const int skip = (int) (sr * 0.10), span = (int) (sr * 0.40);
            int zc = 0; bool armed = false;
            for (int i = 0; i < skip + span; ++i)
            {
                feed(1);
                const float v = gs.next(ring.data(), nullptr, ringSize, write, ratio);
                if (i >= skip)
                {
                    if (! armed && v < -0.05f) armed = true;
                    else if (armed && v > 0.05f) { ++zc; armed = false; }
                }
            }
            return (double) zc * sr / (double) span;
        };
        feed((int) sr); // prime 1 s of 100 Hz material
        const double hz1 = measureHz(1.0);
        const double hz2 = measureHz(2.0);
        const double hzHalf = measureHz(0.5);
        const double hz4 = measureHz(4.0);
        const double hzClamp = measureHz(100.0); // clamps to 16.0 (v1.13)
        check(std::abs(hz1 - 100.0) < 10.0, "grain shifter r=1 -> 100 Hz", juce::String(hz1, 1));
        check(std::abs(hz2 - 200.0) < 20.0, "grain shifter r=2 -> 200 Hz", juce::String(hz2, 1));
        check(std::abs(hzHalf - 50.0) < 10.0, "grain shifter r=0.5 -> 50 Hz", juce::String(hzHalf, 1));
        // v1.13: the live range is now the sample range (1/16x..16x)
        check(std::abs(hz4 - 400.0) < 40.0, "grain shifter r=4 -> 400 Hz", juce::String(hz4, 1));
        check(std::abs(hzClamp - 1600.0) < 240.0, "grain shifter clamps at 16x", juce::String(hzClamp, 1));

        // v1.9 alternatives: tape (varispeed) and phase vocoder, same
        // harness - 100 Hz sine ring, skip the start-up, count crossings.
        {
            double peakAlt = 0.0;
            auto measureAlt = [&](auto& sh, double ratio) {
                sh.prepare(sr);
                sh.reset(write);
                const int skip = (int) (sr * 0.15), span = (int) (sr * 0.60);
                int zc2 = 0; bool armed2 = false;
                for (int i = 0; i < skip + span; ++i)
                {
                    feed(1);
                    const float v = sh.next(ring.data(), nullptr, ringSize, write, ratio);
                    if (i >= skip)
                    {
                        peakAlt = juce::jmax(peakAlt, (double) std::abs(v));
                        if (! armed2 && v < -0.05f) armed2 = true;
                        else if (armed2 && v > 0.05f) { ++zc2; armed2 = false; }
                    }
                }
                return (double) zc2 * sr / (double) span;
            };

            upic::TapeShifter tp;
            const double tp1  = measureAlt(tp, 1.0);
            const double tp2  = measureAlt(tp, 2.0);
            const double tp05 = measureAlt(tp, 0.5);
            check(std::abs(tp1 - 100.0) < 10.0, "tape shifter r=1 -> 100 Hz", juce::String(tp1, 1));
            check(std::abs(tp2 - 200.0) < 20.0, "tape shifter r=2 -> 200 Hz", juce::String(tp2, 1));
            check(std::abs(tp05 - 50.0) < 8.0, "tape shifter r=0.5 -> 50 Hz", juce::String(tp05, 1));
            check(peakAlt > 0.15, "tape shifter outputs signal", juce::String(peakAlt, 3));

            upic::VocoderShifter vc;
            const double vc1  = measureAlt(vc, 1.0);
            const double vc2  = measureAlt(vc, 2.0);
            const double vc05 = measureAlt(vc, 0.5);
            check(std::abs(vc1 - 100.0) < 10.0, "vocoder shifter r=1 -> 100 Hz", juce::String(vc1, 1));
            check(std::abs(vc2 - 200.0) < 20.0, "vocoder shifter r=2 -> 200 Hz", juce::String(vc2, 1));
            check(std::abs(vc05 - 50.0) < 8.0, "vocoder shifter r=0.5 -> 50 Hz", juce::String(vc05, 1));
            check(peakAlt > 0.12, "vocoder shifter outputs signal", juce::String(peakAlt, 3));
        }
    }

    // 6d. engine live voice: mode-2 arc follows the ring; silent when off
    {
        upic::Page pg; pg.durationSec = 1.0;
        upic::Arc a; a.id = 1; a.mode = 2; a.intensity = 1.0f; a.refFreq = 440.0;
        a.points = { {0.0, 440.0, 1.0f}, {0.9, 440.0, 1.0f} };
        pg.arcs.push_back(a);

        const double sr = 48000.0;
        const int ringSize = (int) sr * 2;
        std::vector<float> ring((size_t) ringSize, 0.0f);
        for (int i = 0; i < ringSize; ++i) // 2 s of 100 Hz: wraps seamlessly
            ring[(size_t) i] = (float) std::sin(2.0 * juce::MathConstants<double>::pi * 100.0 * i / sr);

        auto renderLive = [&](bool active, float* L, float* R, int total){
            auto waves = upic::defaultWaveforms();
            auto envs = upic::defaultEnvelopes();
            std::vector<upic::SampleSlot> noSlots;
            UpicEngine e; e.prepare(sr, 256);
            const long long write0 = (long long) sr; // head 1 s in
            for (int pos = 0; pos < total; pos += 256)
            {
                const int n = juce::jmin(256, total - pos);
                e.setLiveInput(ring.data(), nullptr, ringSize, write0 + pos, active);
                e.render(pg, (double) pos / sr, waves, envs, noSlots,
                         L + pos, R + pos, n, 0.8f);
            }
        };

        const int total = (int) (sr * 0.3), skip = (int) (sr * 0.05);
        std::vector<float> L((size_t) total, 0.0f), R((size_t) total, 0.0f);
        renderLive(true, L.data(), R.data(), total);
        double peakOn = 0.0;
        for (int i = skip; i < total; ++i) peakOn = juce::jmax(peakOn, (double) std::abs(L[(size_t) i]));
        int zc = 0; bool armed = false;
        for (int i = skip; i < total; ++i)
        {
            if (! armed && L[(size_t) i] < -0.02f) armed = true;
            else if (armed && L[(size_t) i] > 0.02f) { ++zc; armed = false; }
        }
        const double hz = (double) zc * sr / (double) (total - skip);
        check(peakOn > 0.05, "mode-2 live arc outputs the ring input", juce::String(peakOn, 4));
        check(std::abs(hz - 100.0) < 10.0, "mode-2 live arc follows arc pitch (100 Hz)", juce::String(hz, 1));

        // v1.13: the live path takes the sample path's range (1/16x..16x)
        check(upic::exactlyEqual (upic::kLiveMinRatio, 1.0 / 16.0) && upic::exactlyEqual (upic::kLiveMaxRatio, 16.0),
              "live ratio range matches the sample path (1/16x ... 16x)");
        {
            // a live arc must reach its pitch at any ratio: the ring tone
            // is shifted by arcPitch / refPitch. The ring frequency is
            // picked so the grain crossfade lands on a whole number of
            // cycles (no comb cancellation in the measurement).
            auto measureShift = [&](double ringHz, double arcHz, double refHz){
                std::vector<float> ring2((size_t) ringSize, 0.0f);
                for (int i = 0; i < ringSize; ++i)
                    ring2[(size_t) i] = (float) std::sin(2.0 * juce::MathConstants<double>::pi * ringHz * i / sr);

                upic::Page p2; p2.durationSec = 1.0;
                upic::Arc a2; a2.id = 1; a2.mode = 2; a2.intensity = 1.0f; a2.refFreq = refHz;
                a2.points = { {0.0, arcHz, 1.0f}, {0.9, arcHz, 1.0f} };
                p2.arcs.push_back(a2);

                std::vector<float> l2((size_t) total, 0.0f), r2((size_t) total, 0.0f);
                auto waves = upic::defaultWaveforms();
                auto envs = upic::defaultEnvelopes();
                std::vector<upic::SampleSlot> noSlots;
                UpicEngine e; e.prepare(sr, 256);
                const long long write0 = (long long) sr;
                for (int pos = 0; pos < total; pos += 256)
                {
                    const int n = juce::jmin(256, total - pos);
                    e.setLiveInput(ring2.data(), nullptr, ringSize, write0 + pos, true);
                    e.render(p2, (double) pos / sr, waves, envs, noSlots,
                             l2.data() + pos, r2.data() + pos, n, 0.8f);
                }
                int z = 0; bool arm = false;
                double pk = 0.0;
                for (int i = skip; i < total; ++i)
                {
                    pk = juce::jmax(pk, (double) std::abs(l2[(size_t) i]));
                    if (! arm && l2[(size_t) i] < -0.02f) arm = true;
                    else if (arm && l2[(size_t) i] > 0.02f) { ++z; arm = false; }
                }
                return std::pair<double, double> { (double) z * sr / (double) (total - skip), pk };
            };

            const auto up4 = measureShift(100.0, 400.0, 100.0);
            check(up4.second > 0.05 && std::abs(up4.first - 400.0) < 40.0,
                  "live arc shifts 4x up (400 Hz)", juce::String(up4.first, 1));
            const auto up8 = measureShift(200.0, 1600.0, 200.0);
            check(up8.second > 0.05 && std::abs(up8.first - 1600.0) < 160.0,
                  "live arc shifts 8x up (1600 Hz)", juce::String(up8.first, 1));
            const auto dn4 = measureShift(100.0, 25.0, 100.0);
            check(dn4.second > 0.05 && std::abs(dn4.first - 25.0) < 5.0,
                  "live arc shifts 4x down (25 Hz)", juce::String(dn4.first, 1));
        }

        // v1.9: the Audio overlay's live pitch mode drives the live voices
        {
            auto renderMode = [&](int mode, std::vector<float>& out){
                auto waves = upic::defaultWaveforms();
                auto envs = upic::defaultEnvelopes();
                std::vector<upic::SampleSlot> noSlots;
                UpicEngine e; e.prepare(sr, 256);
                e.setLivePitchMode(mode);
                const long long write0 = (long long) sr;
                for (int pos = 0; pos < total; pos += 256)
                {
                    const int n = juce::jmin(256, total - pos);
                    e.setLiveInput(ring.data(), nullptr, ringSize, write0 + pos, true);
                    e.render(pg, (double) pos / sr, waves, envs, noSlots,
                             out.data() + pos, nullptr, n, 0.8f);
                }
            };
            auto modePeak = [&](int mode){
                std::vector<float> o((size_t) total, 0.0f);
                renderMode(mode, o);
                double pk = 0.0;
                for (int i = skip; i < total; ++i)
                    pk = juce::jmax(pk, (double) std::abs(o[(size_t) i]));
                return pk;
            };
            const double pkTape = modePeak(1);
            check(pkTape > 0.02, "live pitch mode 1 (tape) drives mode-2 arcs", juce::String(pkTape, 4));
            const double pkVox = modePeak(2);
            check(pkVox > 0.02, "live pitch mode 2 (vocoder) drives mode-2 arcs", juce::String(pkVox, 4));
        }

        // v1.14: the live vocoder must not buzz. The live ring is filled
        // per block, so a shifter that reads AT the write head sees the
        // same frame for the whole block (a staircase); the vocoder
        // re-synthesises that as a buzz at the block rate. The block rate
        // here is 48000 / 256 = 187.5 Hz - it must stay well below the
        // fundamental.
        {
            upic::Page p3; p3.durationSec = 1.0;
            upic::Arc a3; a3.id = 1; a3.mode = 2; a3.intensity = 1.0f; a3.refFreq = 100.0;
            a3.points = { {0.0, 100.0, 1.0f}, {0.9, 100.0, 1.0f} };
            p3.arcs.push_back(a3);

            std::vector<float> l3((size_t) total, 0.0f), r3((size_t) total, 0.0f);
            auto waves = upic::defaultWaveforms();
            auto envs = upic::defaultEnvelopes();
            std::vector<upic::SampleSlot> noSlots;
            UpicEngine e; e.prepare(sr, 256);
            e.setLivePitchMode(2); // vocoder
            const long long write0 = (long long) sr;
            for (int pos = 0; pos < total; pos += 256)
            {
                const int n = juce::jmin(256, total - pos);
                e.setLiveInput(ring.data(), nullptr, ringSize, write0 + pos, true);
                e.render(p3, (double) pos / sr, waves, envs, noSlots,
                         l3.data() + pos, r3.data() + pos, n, 0.8f);
            }
            auto goertzel = [&](double f){
                const double w = 2.0 * juce::MathConstants<double>::pi * f / sr;
                const double cw = std::cos(w);
                double s1 = 0.0, s2 = 0.0;
                for (int i = skip; i < total; ++i)
                {
                    const double s0 = (double) l3[(size_t) i] + 2.0 * cw * s1 - s2;
                    s2 = s1; s1 = s0;
                }
                return std::sqrt(std::max(0.0, s1 * s1 + s2 * s2 - 2.0 * cw * s1 * s2))
                       / (double) (total - skip);
            };
            const double fund = goertzel(100.0);
            // the staircase's signature: sidebands at 100 Hz +/- the
            // block rate (187.5 Hz) and its harmonics
            const double sb1 = goertzel(87.5);
            const double sb2 = goertzel(287.5);
            const double sb3 = goertzel(475.0);
            const double buzz = (sb1 + sb2 + sb3) / juce::jmax(1e-6, fund);
            check(buzz < 0.25, "live vocoder has no block-rate buzz",
                  juce::String(buzz, 3) + " (sidebands/fundamental: "
                  + juce::String(sb1, 4) + " " + juce::String(sb2, 4) + " "
                  + juce::String(sb3, 4) + " / " + juce::String(fund, 4) + ")");
        }

        std::vector<float> L2((size_t) total, 0.0f), R2((size_t) total, 0.0f);
        renderLive(false, L2.data(), R2.data(), total);
        double peakOff = 0.0;
        for (int i = 0; i < total; ++i) peakOff = juce::jmax(peakOff, (double) std::abs(L2[(size_t) i]));
        check(peakOff < 1e-9, "mode-2 arc silent when input inactive", juce::String(peakOff, 8));

        // offline render must not read the ring even with a view published
        juce::AudioBuffer<float> ob(2, total); ob.clear();
        std::vector<upic::SampleSlot> noSlots2;
        UpicEngine e2; e2.prepare(sr, 8192);
        e2.setLiveInput(ring.data(), nullptr, ringSize, (long long) sr, true);
        e2.renderPageOffline(pg, upic::defaultWaveforms(), upic::defaultEnvelopes(),
                             noSlots2, ob, sr, 0.8f);
        double opeak = 0.0;
        for (int i = 0; i < total; ++i) opeak = juce::jmax(opeak, (double) std::abs(ob.getSample(0, i)));
        check(opeak < 1e-9, "offline render leaves live arcs silent", juce::String(opeak, 8));
    }

    // 6e. v1.19 (wave 17): the sample reverse read. A reversed slot plays
    //     the material backwards - the engine mirrors the read, so the
    //     pitch and every pitch mode stay as they are.
    {
        const int N = 44100;
        auto waves = upic::defaultWaveforms();
        upic::Envelope flat; flat.presetFlat();
        std::vector<upic::Envelope> envs { flat };

        upic::Page pg; pg.durationSec = 4.0;
        upic::Arc a; a.id = 1; a.mode = 1; a.sampleId = 1; a.refFreq = 220.0;
        a.intensity = 1.0f;
        a.points = { { 0.0, 220.0 }, { 4.0, 220.0 } };
        pg.arcs.push_back(a);

        // a ramp: forward it rises, reversed it falls
        auto rampSlot = [=](bool reversed) {
            upic::SampleSlot s;
            s.id = 1; s.name = "ramp"; s.sampleRate = 44100.0;
            s.refFreq = 220.0;   // M5: the material's Ref is the slot's
            s.reversed = reversed;
            juce::AudioBuffer<float> buf(1, N);
            for (int i = 0; i < N; ++i)
                buf.setSample(0, i, (float) i / (float) (N - 1));
            s.data = std::make_shared<const juce::AudioBuffer<float>>(std::move(buf));
            return s;
        };
        // a 220 Hz sine (integer cycles => a seamless loop)
        auto sineSlot = [=](bool reversed) {
            upic::SampleSlot s;
            s.id = 1; s.name = "sine220"; s.sampleRate = 44100.0;
            s.refFreq = 220.0;   // M5: the material's Ref is the slot's
            s.reversed = reversed;
            juce::AudioBuffer<float> buf(1, N);
            for (int i = 0; i < N; ++i)
                buf.setSample(0, i, 0.8f * (float) std::sin(
                    2.0 * juce::MathConstants<double>::pi * 220.0 * i / 44100.0));
            s.data = std::make_shared<const juce::AudioBuffer<float>>(std::move(buf));
            return s;
        };

        // one material traversal (1 s), varispeed at ratio 1. The realtime
        // engine deliberately accepts at most 8192 frames per call, so the
        // test renders the same voice in supported chunks instead of asking
        // for one oversized block (which the engine correctly turns into
        // silence).
        auto renderRamp = [&](bool reversed, std::vector<float>& out) {
            std::vector<upic::SampleSlot> slots { rampSlot(reversed) };
            out.assign((size_t) N, 0.0f);
            UpicEngine e; e.prepare(44100.0, 8192);
            int done = 0;
            double playhead = 0.0;
            while (done < N)
            {
                const int n = juce::jmin(8192, N - done);
                e.render(pg, playhead, waves, envs, slots,
                         out.data() + done, nullptr, n, 1.0f);
                done += n;
                playhead += (double) n / 44100.0;
            }
        };
        std::vector<float> fwd, rev;
        renderRamp(false, fwd);
        renderRamp(true, rev);

        // the middle only: the arc's edge fade covers the first 12 ms
        double mirrorDiff = 0.0;
        float forwardPeak = 0.0f, reversedPeak = 0.0f;
        for (int i = 2000; i < N - 2000; ++i)
        {
            mirrorDiff = juce::jmax(mirrorDiff, (double) std::abs(
                rev[(size_t) i] - fwd[(size_t) (N - 1 - i)]));
            forwardPeak = juce::jmax(forwardPeak, std::abs(fwd[(size_t) i]));
            reversedPeak = juce::jmax(reversedPeak, std::abs(rev[(size_t) i]));
        }
        check(mirrorDiff < 1e-3 && forwardPeak > 0.1f && reversedPeak > 0.1f,
              "sample reverse: the reversed render is the forward render mirrored",
              "max diff " + juce::String(mirrorDiff, 6)
              + ", peaks " + juce::String(forwardPeak, 3) + "/"
              + juce::String(reversedPeak, 3));

        // the pitch does not change with the direction - the read speed is
        // the same, only the time axis is mirrored. Measured at three
        // ratios, because at ratio 1 a reversed tone is just a phase
        // flip and would not prove anything.
        auto measureHz = [&](bool reversed, int pitchMode, double arcFreq) {
            upic::Page p2; p2.durationSec = 4.0;
            upic::Arc a2; a2.id = 1; a2.mode = 1; a2.sampleId = 1;
            a2.refFreq = 220.0; a2.intensity = 1.0f;
            a2.points = { { 0.0, arcFreq }, { 4.0, arcFreq } };
            p2.arcs.push_back(a2);
            std::vector<upic::SampleSlot> slots { sineSlot(reversed) };
            juce::AudioBuffer<float> buf(2, 44100 * 4);
            buf.clear();
            UpicEngine e; e.prepare(44100.0, 8192);
            e.setSamplePitchMode(pitchMode);
            int done = 0;
            double playhead = 0.0;
            const int total = buf.getNumSamples();
            while (done < total)
            {
                const int n = juce::jmin(8192, total - done);
                e.render(p2, playhead, waves, envs, slots,
                         buf.getWritePointer(0, done), nullptr, n, 1.0f);
                done += n;
                playhead += (double) n / 44100.0;
            }
            // Schmitt-trigger zero crossings over [1s, 2s] => Hz
            float pk = 0.0f;
            for (int i = 44100; i < 88200; ++i)
                pk = juce::jmax(pk, std::abs(buf.getSample(0, i)));
            const float thr = pk * 0.15f;
            int crossings = 0; bool high = false;
            for (int i = 44100; i < 88200; ++i)
            {
                const float v = buf.getSample(0, i);
                if (! high && v >  thr) { high = true; ++crossings; }
                else if (high && v < -thr) high = false;
            }
            return std::make_pair((double) crossings, (double) pk);
        };
        struct RatioCase { double arcFreq; double want; };
        const RatioCase ratioCases[] = { { 220.0, 220.0 }, { 440.0, 440.0 }, { 110.0, 110.0 } };
        for (const auto& rc : ratioCases)
        {
            const auto f = measureHz(false, 0, rc.arcFreq);
            const auto r = measureHz(true, 0, rc.arcFreq);
            const juce::String what = juce::String(rc.arcFreq, 0) + " Hz";
            check(std::abs(f.first - rc.want) < 10.0,
                  "sample reverse: forward at " + what, juce::String(f.first, 1) + " Hz");
            check(std::abs(r.first - rc.want) < 10.0,
                  "sample reverse: reversed at " + what + " keeps the pitch",
                  juce::String(r.first, 1) + " Hz");
        }

        // every pitch mode works on the mirrored material
        for (int mode = 0; mode <= 2; ++mode)
        {
            const auto m = measureHz(true, mode, 220.0);
            check(m.second > 0.05,
                  "sample reverse: the pitch modes still sound (mode "
                  + juce::String(mode) + ")",
                  "peak " + juce::String(m.second, 3));
        }

        // v1.33.4 (H7): the flag changes the sound, so it travels with
        // the piece - it used to be dropped on save, so a reopened piece
        // played the material forwards
        check((bool) upic::sampleSlotToVar (rampSlot(true)).getProperty("reversed", false),
              "sample reverse: the flag travels with the piece",
              upic::sampleSlotToVar (rampSlot(true)).getProperty("reversed", "absent").toString());
        check(!(bool) upic::sampleSlotToVar (rampSlot(false)).getProperty("reversed", false),
              "sample reverse: a forward slot is not marked reversed");
    }

    // 6f. v1.20 (wave 18): the live reverse. The capture is written with
    //     a DECREASING head, so the buffer holds the last N seconds
    //     mirrored in time - reading it forward plays the input
    //     backwards, and the shifter needs no change at all.
    {
        auto mcHolder = std::make_unique<MainComponent>(true);
        auto& mc = *mcHolder;
        mc.prepareToPlay(512, 44100.0);
        mc.setPluginInputChannelCount(2);

        std::function<juce::Component*(juce::Component&, const juce::String&)> findByName =
            [&findByName](juce::Component& c, const juce::String& n) -> juce::Component* {
                if (c.getName() == n) return &c;
                for (int i = 0; i < c.getNumChildComponents(); ++i)
                    if (auto* r = findByName(*c.getChildComponent(i), n)) return r;
                return nullptr;
            };
        auto* rb = dynamic_cast<juce::TextButton*>(findByName(mc, "liveRevBtn"));
        check(rb != nullptr, "the live reverse button is present");
        if (rb != nullptr)
        {
            rb->setToggleState(true, juce::dontSendNotification);
            rb->onClick();
            check(mc.reverseIsOn(), "the live reverse turns on");
        }

        const int D = mc.reverseBufferFrames();
        check(D > 0, "the reverse buffer has the chosen length",
              juce::String(D) + " frames");

        // feed a rising ramp through the input bus until the segment is
        // full (the tap reads the buffer's input channels)
        juce::AudioBuffer<float> buf(2, 512);
        juce::AudioSourceChannelInfo info(&buf, 0, 512);
        int fed = 0;
        while (fed < D + 512)
        {
            buf.clear();
            for (int i = 0; i < 512; ++i)
            {
                const float v = (float) juce::jmin(1.0, (double) (fed + i) / (double) D);
                buf.setSample(0, i, v);
                buf.setSample(1, i, v);
            }
            mc.getNextAudioBlock(info);
            fed += 512;
        }

        // the segment is mirrored: the value falls as the index rises
        // (the forward capture would rise)
        const auto& pb = mc.reversePlaybackBuffer();
        if (pb.getNumSamples() >= D && D > 8)
        {
            const float a = pb.getSample(0, D / 4);
            const float b = pb.getSample(0, (D * 3) / 4);
            check(a > b + 0.2f,
                  "the live reverse buffer holds the input mirrored",
                  "quarter " + juce::String(a, 3) + " vs three quarters "
                  + juce::String(b, 3));
            const float mid = pb.getSample(0, D / 2);
            check(mid > 0.2f && mid < 0.9f,
                  "the live reverse buffer keeps the input level",
                  juce::String(mid, 3));
        }
        else
        {
            check(false, "the live reverse buffer holds the segment",
                  juce::String(pb.getNumSamples()) + " vs " + juce::String(D));
        }
    }

    // 6g. v1.20 (wave 18): the property the live reverse is built on -
    //     a segment captured with a decreasing head holds the input
    //     mirrored, so the shifter (which reads the ring forward, and is
    //     not changed at all) plays the input BACKWARDS.
    {
        const int sr = 44100;
        const int D = sr * 2;      // the 2 s segment
        const int total = (int) (sr * 1.5); // the playback (no wrap)
        upic::Page pg; pg.durationSec = 4.0;
        upic::Arc a; a.id = 1; a.mode = 2; a.intensity = 1.0f; a.refFreq = 220.0;
        a.points = { { 0.0, 220.0 }, { 4.0, 220.0 } };
        pg.arcs.push_back(a);
        upic::Envelope flat; flat.presetFlat();
        std::vector<upic::Envelope> envs { flat };
        auto waves = upic::defaultWaveforms();

        // capture the rising ramp into the segment, then play the frozen
        // segment back (the live reverse's structure)
        auto slope = [&](bool mirrored) {
            std::vector<float> ring((size_t) D, 0.0f);
            int head = D - 1;
            for (int i = 0; i < D; ++i)
            {
                const float v = (float) i / (float) (D - 1);
                if (mirrored) head = (head - 1 + D) % D;
                ring[(size_t) head] = v;
                if (! mirrored) head = (head + 1) % D;
            }
            std::vector<float> L((size_t) total, 0.0f);
            UpicEngine e; e.prepare((double) sr, 8192);
            int playHead = (int) (0.25 * sr); // after the shifter's lag
            for (int pos = 0; pos < total; pos += 512)
            {
                const int n = juce::jmin(512, total - pos);
                e.setLiveInput(ring.data(), nullptr, D, playHead, true);
                e.render(pg, (double) pos / sr, waves, envs, {},
                         L.data() + pos, nullptr, n, 1.0f);
                playHead += n;
            }
            // the mean of the last quarter minus the mean of the first
            double first = 0.0, last = 0.0;
            const int q = total / 4;
            for (int i = 0; i < q; ++i) first += L[(size_t) i];
            for (int i = total - q; i < total; ++i) last += L[(size_t) i];
            return (last - first) / (double) q;
        };
        const double up = slope(false);
        const double down = slope(true);
        check(up > 0.01, "a forward segment plays the input forwards",
              juce::String(up, 4));
        check(down < -0.01, "a mirrored segment plays the input backwards",
              juce::String(down, 4));
    }

    // 6h. v1.30 (UPIC-55): the global transport reverse forces LIVE arcs
    //     onto the mirrored ring even when the per-arc Rev flag is off.
    {
        const int sr = 44100;
        const int D = sr * 2;
        const int total = sr / 2;
        upic::Page pg; pg.durationSec = 4.0;
        upic::Arc a; a.id = 1; a.mode = 2; a.intensity = 1.0f; a.refFreq = 220.0;
        a.points = { { 0.0, 220.0 }, { 4.0, 220.0 } };
        pg.arcs.push_back(a);
        upic::Envelope flat; flat.presetFlat();
        std::vector<upic::Envelope> envs { flat };
        auto waves = upic::defaultWaveforms();

        // two static ramps: the forward ring rises with the write index,
        // the mirrored ring falls (the input captured backwards)
        std::vector<float> fwd((size_t) D), rev((size_t) D);
        for (int i = 0; i < D; ++i)
        {
            fwd[(size_t) i] = (float) i / (float) (D - 1);
            rev[(size_t) i] = 1.0f - fwd[(size_t) i];
        }

        auto slope = [&](double rate) {
            UpicEngine e; e.prepare((double) sr, 8192);
            std::vector<float> L((size_t) total, 0.0f);
            int head = (int) (0.25 * sr);
            double ph = rate > 0.0 ? 0.0 : 0.5;
            for (int pos = 0; pos < total; pos += 512)
            {
                const int n = juce::jmin(512, total - pos);
                e.setLiveInput(fwd.data(), nullptr, D, head, true);
                e.setLiveReverse(rev.data(), nullptr, D, head, true);
                e.render(pg, ph, waves, envs, {}, L.data() + pos, nullptr,
                         n, 1.0f, rate);
                head += n;
                ph += rate * (double) n / (double) sr;
            }
            double first = 0.0, last = 0.0;
            const int q = total / 4;
            for (int i = 0; i < q; ++i) first += L[(size_t) i];
            for (int i = total - q; i < total; ++i) last += L[(size_t) i];
            return (last - first) / (double) q;
        };

        const double forward = slope(1.0);
        const double reverse = slope(-1.0);
        check(forward > 0.01, "live forward playback uses the forward ring",
              juce::String(forward, 4));
        check(reverse < -0.01,
              "global reverse forces LIVE playback onto the mirrored ring",
              juce::String(reverse, 4));
    }

}

