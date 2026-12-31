#pragma once

//==============================================================================
// The audio path's realtime checks (R8.3).
//
// The realtime render and the allocation guard.
//
// The checks are unchanged; the split only groups them by behaviour.
// The owning .cpp stays the one translation unit the Android source list
// names, so the split is header-only.

#include <JuceHeader.h>
#include <algorithm>
#include <limits>
#include "../MainComponent.h"
#include "SelfTest.h"
#include "../AllocCounter.h"
#include "../PageCodec.h"
#include "../SampleCodec.h"
#include "SelfTestAccess.h"


void upic::runRealtimeChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // 20. wave 15: the realtime path renders from the published snapshot
    //     with no audio device and no timer tick (the plugin-style manual
    //     processBlock calls that pluginval/hosts make).
    {
        auto mcHolder = std::make_unique<MainComponent>(true);
        auto& mc = *mcHolder;
        mc.setSize(1280, 800);
        mc.prepareToPlay(512, 44100.0);

        const juce::String json =
            "{\"pages\":[{\"duration\":4,\"nextArcId\":9,\"arcs\":["
            "{\"id\":1,\"mode\":0,\"intensity\":1,"
            "\"points\":[{\"t\":0,\"f\":220},{\"t\":3,\"f\":220}]}]}]}";
        mc.loadFromVar(juce::JSON::parse(json)); // publishes synchronously

        // click Play exactly as the UI does (startPlayback is private)
        bool clicked = false;
        for (auto* c : mc.getChildren())
            if (auto* b = dynamic_cast<juce::Button*>(c))
                if (b->getButtonText() == "Play") { b->onClick(); clicked = true; break; }
        check(clicked, "lock-free render: found the Play button");

        juce::AudioBuffer<float> out(2, 2048);
        juce::AudioSourceChannelInfo info(&out, 0, out.getNumSamples());
        float outPeak = 0.0f;
        juce::String blockPeaks;
        for (int block = 0; block < 6; ++block)
        {
            out.clear();
            mc.getNextAudioBlock(info);
            float bp = 0.0f;
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < out.getNumSamples(); ++i)
                    bp = juce::jmax(bp, std::abs(out.getSample(c, i)));
            outPeak = juce::jmax(outPeak, bp);
            blockPeaks += juce::String(bp, 2) + " ";
        }
        check(outPeak > 0.01f && outPeak <= 1.5f,
              "lock-free render: getNextAudioBlock plays the snapshot",
              juce::String(outPeak, 3) + " peak; blocks " + blockPeaks
                  + " (U19: this JSON carries no master, so 0.8 applies and the stage tops out at"
                  + " 0.9 x 0.8 = 0.72; the 1.5 bound cannot fire)");
        check(mc.timerTicks.load() == 0,
              "lock-free render: no timer tick was needed (plugin-style)",
              juce::String(mc.timerTicks.load()) + " ticks");

        // --- the page switch: the audio thread must adopt the new page
        //     (the page epoch), and the piece must end cleanly ---
        {
            const juce::String twoPages =
                "{\"pages\":["
                "{\"duration\":1,\"nextArcId\":9,\"arcs\":[{\"id\":1,\"mode\":0,\"intensity\":1,"
                "\"points\":[{\"t\":0,\"f\":220},{\"t\":1,\"f\":220}]}]},"
                "{\"duration\":1,\"nextArcId\":9,\"arcs\":[{\"id\":2,\"mode\":0,\"intensity\":1,"
                "\"points\":[{\"t\":0,\"f\":880},{\"t\":1,\"f\":880}]}]}]}";
            mc.loadFromVar(juce::JSON::parse(twoPages));
            // click Play again (the piece was reloaded, the transport stopped)
            for (auto* c : mc.getChildren())
                if (auto* b = dynamic_cast<juce::Button*>(c))
                    if (b->getButtonText() == "Play") { b->onClick(); break; }

            // render the first page: it must sound (220 Hz arc)
            out.clear();
            mc.getNextAudioBlock(info);
            float p1 = 0.0f;
            for (int i = 0; i < out.getNumSamples(); ++i)
                p1 = juce::jmax(p1, std::abs(out.getSample(0, i)));
            check(p1 > 0.01f, "page switch: the first page renders",
                  juce::String(p1, 3) + " peak");

            // switch to page 2 through the page box (the UI path)
            for (int i = 0; i < mc.getNumChildComponents(); ++i)
            {
                auto* cb = dynamic_cast<juce::ComboBox*>(mc.getChildComponent(i));
                if (cb == nullptr || cb->getName() != "pageBox") continue;
                cb->setSelectedId(2, juce::dontSendNotification);
                if (cb->onChange) cb->onChange();
                break;
            }
            // The first block after the change is faded out on purpose (a
            // page change replaces the sound -> fade across it), so render
            // a few blocks and look at the last one.
            float p2 = 0.0f;
            int crossings = 0;
            for (int block = 0; block < 3; ++block)
            {
                out.clear();
                mc.getNextAudioBlock(info);
                p2 = 0.0f;
                float prev = out.getSample(0, 0);
                crossings = 0;
                for (int i = 1; i < out.getNumSamples(); ++i)
                {
                    const float v = out.getSample(0, i);
                    p2 = juce::jmax(p2, std::abs(v));
                    if ((prev < 0.0f) != (v < 0.0f)) ++crossings;
                    prev = v;
                }
            }
            check(p2 > 0.01f, "page switch: the audio thread adopts the new page",
                  juce::String(p2, 3) + " peak");
            // page 2 holds an 880 Hz arc (page 1 had 220 Hz)
            const double hz = (double) crossings * 0.5 * 44100.0 / (double) out.getNumSamples();
            check(hz > 600.0 && hz < 1200.0,
                  "page switch: the new page is what is sounding",
                  juce::String(hz, 0) + " Hz (want ~880)");
        }
    }

    // 20a. v1.28: the phase-vocoder scrub preview. A drag must be
    //      audible on its first block and must stay continuous between
    //      mouse moves; the engine pre-rolls the vocoder and MainComponent
    //      keeps its stream alive while the drag continues.
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        mc.setSize(1280, 800);
        mc.prepareToPlay(512, 44100.0);

        upic::SampleSlot slot;
        slot.id = 1; slot.name = "scrub sine"; slot.sampleRate = 44100.0;
        slot.refFreq = 220.0;   // M5: the material's Ref is the slot's
        juce::AudioBuffer<float> sb(1, 44100);
        for (int i = 0; i < sb.getNumSamples(); ++i)
            sb.setSample(0, i, 0.8f * (float) std::sin(
                2.0 * juce::MathConstants<double>::pi * 220.0 * i / 44100.0));
        slot.data = std::make_shared<const juce::AudioBuffer<float>>(std::move(sb));

        auto* root = new juce::DynamicObject();
        juce::Array<juce::var> samples;
        samples.add(upic::sampleSlotToVar (slot));
        root->setProperty("samples", samples);

        upic::Page pg; pg.durationSec = 4.0;
        upic::Arc a; a.id = 1; a.mode = 1; a.sampleId = 1; a.refFreq = 220.0;
        a.intensity = 1.0f;
        a.points = { { 0.0, 220.0 }, { 4.0, 220.0 } };
        pg.arcs.push_back(a);
        juce::Array<juce::var> pages;
        pages.add(upic::pageToVar (pg));
        root->setProperty("pages", pages);
        mc.loadFromVar(juce::var(root));

        std::function<juce::Component*(juce::Component&, const juce::String&)> findByName =
            [&findByName](juce::Component& c, const juce::String& n) -> juce::Component* {
                if (c.getName() == n) return &c;
                for (int i = 0; i < c.getNumChildComponents(); ++i)
                    if (auto* r = findByName(*c.getChildComponent(i), n)) return r;
                return nullptr;
            };
        auto* sp = dynamic_cast<juce::ComboBox*>(findByName(mc, "samplePitchBox"));
        check(sp != nullptr, "scrub preview: sample pitch selector present");
        if (sp != nullptr)
            sp->setSelectedId(3, juce::sendNotification); // phase vocoder

        std::function<ScoreEditor*(juce::Component&)> findScore =
            [&findScore](juce::Component& c) -> ScoreEditor* {
                if (auto* s = dynamic_cast<ScoreEditor*>(&c)) return s;
                for (int i = 0; i < c.getNumChildComponents(); ++i)
                    if (auto* r = findScore(*c.getChildComponent(i))) return r;
                return nullptr;
            };
        ScoreEditor* sc = findScore(mc);
        check(sc != nullptr, "scrub preview: score editor present");
        if (sc != nullptr)
        {
            juce::AudioBuffer<float> out(2, 512);
            juce::AudioSourceChannelInfo info(&out, 0, out.getNumSamples());
            auto blockPeak = [&]() {
                out.clear();
                mc.getNextAudioBlock(info);
                float p = 0.0f;
                for (int c = 0; c < out.getNumChannels(); ++c)
                    for (int i = 0; i < out.getNumSamples(); ++i)
                        p = juce::jmax(p, std::abs(out.getSample(c, i)));
                return p;
            };

            sc->scrubTo(sc->timeToX(0.5));
            const float first = blockPeak();
            check(first > 0.01f,
                  "scrub preview: phase vocoder is audible on the first block",
                  juce::String(first, 4));

            float minDrag = 1.0f;
            for (int step = 1; step <= 8; ++step)
            {
                sc->scrubTo(sc->timeToX(0.5 + 0.04 * step));
                minDrag = juce::jmin(minDrag, blockPeak());
            }
            check(minDrag > 0.005f,
                  "scrub preview: continuous vocoder drag stays audible",
                  juce::String(minDrag, 4));

            // The freeze sustain: a click without a drag holds the page.
            // The editor calls onScrubFreezeStart, the app renders the
            // held score into the freeze buffer (v1.30: that path moved
            // out of getNextAudioBlock() into renderScrubFreeze()).
            if (sc->onScrubFreezeStart != nullptr)
            {
                sc->onScrubFreezeStart (0.5);
                juce::Thread::sleep (60); // the crossfade from the preview
                upic::allocCount = 0;
                upic::allocCounting = true;
                float held = blockPeak();
                upic::allocCounting = false;
                check (upic::allocCount == 0,
                       "scrub freeze: the first freeze block does not allocate",
                       juce::String (upic::allocCount) + " allocation(s)");
                for (int i = 1; i < 60; ++i) // ...and past the short preview
                    held = juce::jmax (held, blockPeak());
                check (held > 0.001f,
                       "scrub freeze: the held page keeps sounding",
                       juce::String(held, 4));
            }
        }
    }

    // U23: the master fader's own ramp. mixMasterGain (MainComponentAudio.cpp:1075) chases the slider one
    // sample at a time (kGainSmooth = 0.001f, MainComponent.h:1487). Fed a channel of ones and a zeroed
    // destination, :1086 makes sample i of the output equal the gain the audio thread is holding at that
    // sample - so the ramp is read out of the plugin rather than re-implemented here. Each stage leaves the
    // fader on its starting value, lets prepareToPlay put the ramp there (:531), and then moves it, which is
    // the same write the master knob makes (MainComponent.cpp:1625).
    {
        auto mcHolder = std::make_unique<MainComponent>(true);
        auto& mc = *mcHolder;
        mc.setSize (1280, 800);

        std::vector<float> ones (1024, 1.0f);
        float* chans[1] = { ones.data() };
        juce::AudioBuffer<float> out (1, 1024);

        auto startAt = [&] (float from, float to)
        {
            SelfTestAccess::setMasterTarget (mc, from);
            mc.prepareToPlay (512, 44100.0);           // :531 puts the ramp on the fader's value
            SelfTestAccess::setMasterTarget (mc, to);  // the move, made after the snap
            out.clear();
        };
        auto run = [&] (int start, int n)
        {
            juce::AudioSourceChannelInfo info (&out, start, n);
            mc.mixMasterGain (info, chans, 1);
        };

        // 1. One block does not carry one gain.
        startAt (0.8f, 0.2f);
        run (0, 512);
        {
            const float* g = out.getReadPointer (0);
            const double first = g[0], last = g[511];
            bool monotone = true;
            for (int i = 1; i < 512; ++i)
                if (! (g[i] < g[i - 1])) monotone = false;
            // The two state clauses are exact: :1086 writes the member into the buffer with no rounding
            // between, and :1084 chases a float the test stored, so both are bit comparisons rather than
            // tolerances. (The first attempt compared the loaded float against the double 0.2 within 1e-9,
            // which 0.2f cannot satisfy in its own right - 0.2f is 0.20000000298 - and the row went red on
            // its premise, not on the ramp.)
            const bool okFirst = std::abs (first - 0.799400) < 2.0e-6;
            const bool okLast = std::abs (last - 0.559485) < 2.0e-6;
            const bool okSpread = first - last > 0.23;
            const bool okState = SelfTestAccess::masterSmoothed (mc) == g[511];
            const bool okTarget = SelfTestAccess::masterTarget (mc) == 0.2f;
            check (okFirst && okLast && okSpread && monotone && okState && okTarget,
                   "U23 a master move is spread across the block instead of taken at its start",
                   "the fader moved 0.8 -> 0.2 and the block runs " + juce::String (first, 6) + " at sample 0"
                       + " (booked 0.799400) to " + juce::String (last, 6) + " at sample 511 (booked 0.559485),"
                       + " so one block spends " + juce::String (first - last, 6) + " of a move that is 0.6"
                       + " wide - a third of it. A gain read once per block would put all 512 samples on one"
                       + " number, and every sample here is lower than the one before it, which is the"
                       + " smoothing being per sample rather than a model of it. clauses (first, last, spread,"
                       + " monotone, member-equals-buffer, target-still-on-the-fader): "
                       + juce::String (okFirst ? 1 : 0) + juce::String (okLast ? 1 : 0)
                       + juce::String (okSpread ? 1 : 0) + juce::String (monotone ? 1 : 0)
                       + juce::String (okState ? 1 : 0) + juce::String (okTarget ? 1 : 0));
        }

        // 2. How long the ramp actually takes, and what the comment in the header is worth.
        startAt (0.8f, 0.2f);
        run (0, 1024);
        std::vector<float> oneBlockRun (1024, 0.0f);
        int cross = -1;
        {
            const float* g = out.getReadPointer (0);
            std::copy (g, g + 1024, oneBlockRun.begin());
            for (int i = 0; i < 1024; ++i)
                if ((0.8 - (double) g[i]) / 0.6 >= 0.632) { cross = i; break; }
            check (cross == 999 && std::abs ((double) g[998] - 0.420838) < 2.0e-6
                       && std::abs ((double) g[999] - 0.420617) < 2.0e-6
                       && std::abs ((double) g[1023] - 0.415383) < 2.0e-6,
                   "U23 the master ramp's time constant is a thousand samples, which is not the 17 ms its comment says",
                   "63.2% of the travel is reached at sample " + juce::String (cross + 1) + " ("
                       + juce::String (g[998], 6) + " short of the line, " + juce::String (g[999], 6)
                       + " past it). One over kGainSmooth is 1,000 updates, which is "
                       + juce::String (1000.0 / 44100.0 * 1000.0, 2) + " ms at this 44,100 rate and "
                       + juce::String (1000.0 / 48000.0 * 1000.0, 2) + " ms at 48,000, against the ~17 ms"
                       + " written at MainComponent.h:1487 - 17 ms is 750 samples here. 99% of the move needs"
                       + " 4,605 samples, about 104 ms: the fader lands over a tenth of a second, which is"
                       + " what a player hears as lag rather than as a click");
        }

        // 3. The claim in the same comment: the ramp does not care how big the host's buffer is.
        startAt (0.8f, 0.2f);
        run (0, 512);
        run (512, 512);
        {
            const float* g = out.getReadPointer (0);
            int differs = -1;
            for (int i = 0; i < 1024; ++i)
                if (g[i] != oneBlockRun[(size_t) i]) { differs = i; break; }
            check (differs == -1 && std::abs ((double) g[1023] - 0.415383) < 2.0e-6,
                   "U23 the ramp counts samples, not blocks, so the host's buffer size does not move it",
                   "1,024 samples delivered as two 512-blocks are bit-identical to the same 1,024 as one"
                       " block, over all 1,024 of them; the first difference is "
                   + (differs < 0 ? juce::String ("none, as booked") : juce::String (differs))
                       + ", and across the boundary the gain goes " + juce::String (g[511], 6)
                       + " then " + juce::String (g[512], 6)
                       + ", the same step the single-block run takes at that sample - so a host that changes"
                       + " its buffer size does not change how long a fader move takes");
        }

        // 4. What the reset the rows above use for a fixture costs when it happens by itself.
        {
            const float mid = SelfTestAccess::masterSmoothed (mc);
            mc.prepareToPlay (512, 44100.0);
            const float snapped = SelfTestAccess::masterSmoothed (mc);
            check (snapped == 0.2f && std::abs ((double) mid - 0.415383) < 2.0e-6 && mid - snapped > 0.21f,
                   "U23 preparing the device again throws the ramp away and lands the fader at once",
                   "the ramp was holding " + juce::String (mid, 6) + ", still " + juce::String (mid - 0.2f, 6)
                       + " above the fader, when a second prepareToPlay put it on " + juce::String (snapped, 6)
                       + " exactly - :531 assigns masterGain instead of ramping to it. A restart, a device"
                       + " change or a sample-rate move taken mid-fader is therefore a step in the master,"
                       + " which is the one thing kGainSmooth exists to prevent, and the host's own comment"
                       + " at MainComponent.h:1471 says a step in a gain is a click");
        }
    }

}

