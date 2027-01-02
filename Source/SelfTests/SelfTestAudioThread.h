#pragma once

//==============================================================================
// The audio path's threading checks (R8.3).
//
// The lock-free snapshot, the audio thread (no allocation) and the thread-shared values.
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


void upic::runAudioThreadChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // 6a. wave 15: the lock-free snapshot handover. The audio thread must
    //     take/publish without allocating or freeing; the message thread
    //     frees only what the reader retired.
    {
        struct TestSnap : SnapshotBase
        {
            int v = 0;
            static std::atomic<int>& alive()
            { static std::atomic<int> a { 0 }; return a; }
            TestSnap() { alive().fetch_add(1); }
            ~TestSnap() { alive().fetch_sub(1); }
        };
        {
            SnapshotHandover<TestSnap> ho;
            TestSnap* live = nullptr;
            auto* s1 = new TestSnap(); s1->v = 1;
            ho.publish(s1);
            check(ho.take(live) == s1 && live->v == 1,
                  "snapshot handover: take() sees the published model");
            auto* s2 = new TestSnap(); s2->v = 2;
            ho.publish(s2); // taking s2 retires s1, it is NOT freed on the reader
            check(ho.take(live) == s2 && live->v == 2,
                  "snapshot handover: take() switches to the newest model");
            check(TestSnap::alive() == 2,
                  "snapshot handover: the reader frees nothing",
                  juce::String(TestSnap::alive()) + " alive (expect 2)");
            ho.drain(); // the writer frees the retired s1
            check(TestSnap::alive() == 1,
                  "snapshot handover: the writer frees retired models",
                  juce::String(TestSnap::alive()) + " alive (expect 1)");
            auto* s3 = new TestSnap();
            ho.publish(s3); // pending; not taken yet
            auto* s4 = new TestSnap();
            ho.publish(s4); // s3 was never taken -> freed by publish()
            ho.retireReader(live); // s2 -> retired
            ho.clear();            // frees the retired s2 and the pending s4
            check(TestSnap::alive() == 0,
                  "snapshot handover: clear() releases everything",
                  juce::String(TestSnap::alive()) + " alive (expect 0)");
        }
    }

    // 6a-2. wave 15: the snapshot must carry the model unchanged - a
    //     render from the snapshot has to be bit-identical to a render
    //     from the live model.
    {
        auto waves = upic::defaultWaveforms();
        auto envs = upic::defaultEnvelopes();
        upic::Page pg;
        pg.durationSec = 2.0;
        for (int i = 0; i < 3; ++i)
        {
            upic::Arc a; a.id = i + 1; a.waveformId = 1; a.envelopeId = 1;
            a.intensity = 0.8f;
            a.points = { { 0.0, 220.0 * (i + 1) }, { 1.5, 440.0 * (i + 1) } };
            pg.arcs.push_back(a);
        }
        std::vector<upic::SampleSlot> slots;
        {
            upic::SampleSlot s; s.id = 1; s.name = "sine"; s.sampleRate = 44100.0;
            s.refFreq = 220.0;   // M5: the material's Ref is the slot's
            juce::AudioBuffer<float> buf(1, 44100);
            for (int i = 0; i < 44100; ++i)
                buf.setSample(0, i, 0.5f * (float) std::sin(
                    2.0 * juce::MathConstants<double>::pi * 220.0 * i / 44100.0));
            s.data = std::make_shared<const juce::AudioBuffer<float>>(std::move(buf));
            slots.push_back(s);
        }

        // the snapshot the message thread would publish
        ModelSnapshot snap;
        snap.waveforms = waves;
        snap.envelopes = envs;
        snap.pages.push_back(pg);
        snap.slots = slots;
        snap.currentPage = 0;
        snap.pageEpoch = 0;

        const int n = 8192;
        std::vector<float> liveL((size_t) n), liveR((size_t) n);
        std::vector<float> snapL((size_t) n), snapR((size_t) n);
        {
            UpicEngine e; e.prepare(44100.0, 8192);
            e.render(pg, 0.0, waves, envs, slots, liveL.data(), liveR.data(), n, 0.8f);
        }
        {
            UpicEngine e; e.prepare(44100.0, 8192);
            e.render(snap.pages[0], 0.0, snap.waveforms, snap.envelopes, snap.slots,
                     snapL.data(), snapR.data(), n, 0.8f);
        }
        bool identical = true;
        float maxDiff = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            const float d1 = std::abs(liveL[(size_t) i] - snapL[(size_t) i]);
            const float d2 = std::abs(liveR[(size_t) i] - snapR[(size_t) i]);
            maxDiff = juce::jmax(maxDiff, juce::jmax(d1, d2));
            if (! upic::exactlyEqual (d1, 0.0f) || ! upic::exactlyEqual (d2, 0.0f)) identical = false;
        }
        check(identical, "snapshot render is bit-identical to the live model render",
              "max diff " + juce::String(maxDiff, 8));
        check(snap.slots.size() == 1 && snap.slots[0].data != nullptr
              && snap.slots[0].data->getNumSamples() == 44100,
              "snapshot carries the shared sample buffer");

        // the slot's own JSON round-trip must survive the shared buffer
        {
            const auto var = upic::sampleSlotToVar (slots[0]);
            const auto back = upic::sampleSlotFromVar (var, 1);
            bool same = back.loaded() && back.data != nullptr
                && back.data->getNumSamples() == 44100
                && back.data->getNumChannels() == 1
                && std::abs(back.sampleRate - 44100.0) < 1e-9;
            float slotDiff = 0.0f;
            if (same)
                for (int i = 0; i < 44100; ++i)
                    slotDiff = juce::jmax(slotDiff, std::abs(
                        back.data->getSample(0, i) - slots[0].data->getSample(0, i)));
            check(same && slotDiff < 1e-4f,
                  "sample slot json round-trip keeps the audio",
                  "max diff " + juce::String(slotDiff, 6));
        }
    }

    // 6a-3. v1.33.4 (M22): the status timer must not copy the model 30
    //     times a second. It used to deep-copy every page, arc,
    //     waveform and envelope on EVERY tick - even while nothing
    //     changed and even with the plugin editor closed. Now it
    //     publishes only when the model changed (plus a 2 s safety
    //     net for a change path that forgets to mark itself).
    {
        std::function<juce::Component*(juce::Component&, const juce::String&)> findByNameM22 =
            [&findByNameM22](juce::Component& c, const juce::String& n) -> juce::Component* {
                if (c.getName() == n) return &c;
                for (int i = 0; i < c.getNumChildComponents(); ++i)
                    if (auto* r = findByNameM22(*c.getChildComponent(i), n)) return r;
                return nullptr;
            };

        auto mcHolder = std::make_unique<MainComponent>();
        auto& mc = *mcHolder;
        mc.setSize (1280, 800);

        // idle: 30 ticks, nothing changes - the model must not be
        // copied on every tick
        const auto before = mc.modelSnapshotPublishCount();
        for (int i = 0; i < 30; ++i)
            mc.timerCallback();
        const auto idle = mc.modelSnapshotPublishCount() - before;
        check (idle <= 1,
               "the timer does not copy the model while nothing changes",
               juce::String (idle) + " publish(es) in 30 ticks (the 2 s safety net may fire once)");

        // a change is published: the loop toggle marks the model, and
        // the timer picks the new model up on its next tick
        auto* loop = dynamic_cast<juce::ToggleButton*> (findByNameM22 (mc, "loopBtn"));
        const auto beforeChange = mc.modelSnapshotPublishCount();
        if (loop != nullptr)
        {
            loop->setToggleState (! loop->getToggleState(), juce::dontSendNotification);
            loop->onClick();
        }
        mc.timerCallback();
        check (loop != nullptr && mc.modelSnapshotPublishCount() > beforeChange,
               "the timer publishes the model after a change",
               juce::String (mc.modelSnapshotPublishCount() - beforeChange) + " publish(es)");

        // the editor change paths mark the model too - the score, the
        // waveform editor and the envelope editor used to publish
        // nothing at all, and only the unconditional timer publish made
        // them audible
        auto* envFlat = dynamic_cast<juce::Button*> (findByNameM22 (mc, "envFlatBtn"));
        const auto beforeEnv = mc.modelSnapshotPublishCount();
        if (envFlat != nullptr)
            envFlat->onClick();
        mc.timerCallback();
        check (envFlat != nullptr && mc.modelSnapshotPublishCount() > beforeEnv,
               "an envelope edit reaches the audio thread",
               juce::String (mc.modelSnapshotPublishCount() - beforeEnv) + " publish(es)");
    }

    // 6a-4. v1.33.4 (M21): the audio thread must not allocate. A malloc
    //     there can block, and a blocked audio thread is a dropout; a
    //     free there can stall the whole thread. The score and freeze
    //     buffers, the engine's scratch and the voice pools are all
    //     sized before the render.
    {
        const double sr = 44100.0;
        const int blk = 512;

        auto waves = upic::defaultWaveforms();
        upic::Envelope flat; flat.presetFlat();
        std::vector<upic::Envelope> envs { flat };

        // a page with an oscillator, a sample, a PM, a live and a bank arc
        upic::Page pg; pg.durationSec = 10.0;
        upic::Arc osc; osc.id = 1; osc.mode = 0; osc.refFreq = 220.0; osc.intensity = 1.0f;
        osc.points = { { 0.0, 220.0 }, { 10.0, 220.0 } };
        upic::Arc smp; smp.id = 2; smp.mode = 1; smp.sampleId = 1; smp.refFreq = 220.0; smp.intensity = 1.0f;
        smp.points = { { 0.0, 220.0 }, { 10.0, 220.0 } };
        upic::Arc pm; pm.id = 3; pm.mode = 3; pm.refFreq = 220.0; pm.intensity = 1.0f;
        pm.points = { { 0.0, 220.0 }, { 10.0, 220.0 } };
        upic::Arc live; live.id = 4; live.mode = 2; live.refFreq = 220.0; live.intensity = 1.0f;
        live.points = { { 0.0, 220.0 }, { 10.0, 220.0 } };
        // U9e: the additive bank is the fourth pool the render can take from, and
        // its settings object is a one-and-a-half kilobyte value returned per block,
        // so it is the newest way to allocate on the audio thread by accident.
        upic::Arc bank; bank.id = 5; bank.mode = 5; bank.refFreq = 220.0; bank.intensity = 1.0f;
        bank.addCount = 16; bank.addRatioBase = 1.0; bank.addRolloff = 0.5;
        bank.points = { { 0.0, 220.0 }, { 10.0, 220.0 } };
        pg.arcs = { osc, smp, pm, live, bank };

        // the material
        upic::SampleSlot slot; slot.id = 1; slot.name = "sine220"; slot.sampleRate = sr;
        slot.refFreq = 220.0;   // M5: the material's Ref is the slot's
        {
            juce::AudioBuffer<float> buf (1, 44100);
            for (int i = 0; i < 44100; ++i)
                buf.setSample (0, i, 0.5f * (float) std::sin (
                    juce::MathConstants<double>::pi * 2.0 * 220.0 * i / 44100.0));
            slot.data = std::make_shared<const juce::AudioBuffer<float>> (std::move (buf));
        }
        std::vector<upic::SampleSlot> slots { slot };

        // the live input ring
        std::vector<float> ring ((size_t) sr * 2, 0.0f);
        for (size_t i = 0; i < ring.size(); ++i)
            ring[i] = 0.2f * (float) std::sin (
                juce::MathConstants<double>::pi * 2.0 * 100.0 * (double) i / sr);

        UpicEngine e; e.prepare (sr, blk);
        e.setLiveInput (ring.data(), nullptr, (int) ring.size(), (long long) ring.size(), true);
        e.setSamplePitchMode (1);  // granular - the usual path
        e.setLivePitchMode (0);    // granular - the usual path

        std::vector<float> out ((size_t) blk, 0.0f);

        // The counter itself, first: a deliberate allocation must be seen.
        // Without this the checks below would pass without counting anything
        // (the counter is a different translation unit from the engine now,
        // so a broken link would be invisible).
        upic::allocCount = 0; upic::allocCounting = true;
        void* probe = ::operator new (64);
        ::operator delete (probe);
        upic::allocCounting = false;
        check (upic::allocCount == 1,
               "the allocation counter sees an allocation",
               juce::String (upic::allocCount) + " allocation(s) for one new");

        // The first block creates the voices (the pools are already
        // there), so it must not allocate either.
        upic::allocCount = 0; upic::allocCounting = true;
        e.render (pg, 0.0, waves, envs, slots, out.data(), nullptr, blk, 1.0f);
        upic::allocCounting = false;
        const int firstBlock = upic::allocCount;
        check (firstBlock == 0,
               "the audio thread does not allocate while it renders",
               juce::String (firstBlock) + " allocation(s) in the first block");

        // and the steady state (the voices exist now) must not either
        upic::allocCount = 0; upic::allocCounting = true;
        for (int b = 0; b < 8; ++b)
            e.render (pg, (double) b * blk / sr, waves, envs, slots, out.data(), nullptr, blk, 1.0f);
        upic::allocCounting = false;
        const int steady = upic::allocCount;
        check (steady == 0,
               "the audio thread does not allocate in the steady state",
               juce::String (steady) + " allocation(s) in 8 blocks");

        // a reset (a seek, a page change) must not free the voices
        upic::allocCount = 0; upic::allocCounting = true;
        e.reset();
        e.render (pg, 0.0, waves, envs, slots, out.data(), nullptr, blk, 1.0f);
        upic::allocCounting = false;
        const int afterReset = upic::allocCount;
        check (afterReset == 0,
               "a reset does not allocate or free in the audio thread",
               juce::String (afterReset) + " allocation(s) after a reset");

        {
            auto curves = pg;
            curves.arcs.resize (1);
            auto& oscillator = curves.arcs.front();
            oscillator.points = { { 0.0, 220.0 }, { 0.02, 660.0 }, { 0.065, 330.0 } };
            std::vector<float> linearReference (out.size());
            bool realtime = true, audible = true, differs = true;
            for (int mode = upic::Arc::linear; mode <= upic::Arc::monotone; ++mode)
            {
                oscillator.interp = mode;
                e.reset();
                upic::allocCount = 0;
                upic::allocCounting = true;
                for (int b = 0; b < 3; ++b)
                {
                    std::fill (out.begin(), out.end(), 0.0f);
                    e.render (curves, (double) b * blk / sr, waves, envs, slots, out.data(), nullptr, blk, 1.0f);
                }
                upic::allocCounting = false;
                realtime = realtime && upic::allocCount == 0;
                audible = audible && std::any_of (out.begin(), out.end(), [] (float sample) { return std::abs (sample) > 0.0001f; });
                if (mode == upic::Arc::linear) linearReference = out;
                else differs = differs && out != linearReference;
            }
            check (audible && differs && realtime, "D13 all modes render audibly and the new contours differ from Linear without allocation");
        }

        // The vocoder's working memory (~50 KB per voice plus the FFT
        // engine) is prepared on the message thread - that is what
        // prepareSampleVocoderMemory is for - so an arc that plays
        // through the vocoder must not allocate in the audio thread
        // either.
        {
            UpicEngine ev; ev.prepare (sr, blk);
            ev.setLiveInput (ring.data(), nullptr, (int) ring.size(), (long long) ring.size(), true);
            ev.setSamplePitchMode (2);  // phase vocoder
            ev.setLivePitchMode (2);    // phase vocoder
            ev.prepareSampleVocoderMemory (4);
            ev.prepareLiveVocoderMemory (4);

            upic::allocCount = 0; upic::allocCounting = true;
            ev.render (pg, 0.0, waves, envs, slots, out.data(), nullptr, blk, 1.0f);
            upic::allocCounting = false;
            const int vocFirst = upic::allocCount;
            check (vocFirst == 0,
                   "the audio thread does not allocate for the vocoder",
                   juce::String (vocFirst) + " allocation(s) in the first vocoder block");

            upic::allocCount = 0; upic::allocCounting = true;
            for (int b = 0; b < 4; ++b)
                ev.render (pg, (double) b * blk / sr, waves, envs, slots, out.data(), nullptr, blk, 1.0f);
            upic::allocCounting = false;
            const int vocSteady = upic::allocCount;
            check (vocSteady == 0,
                   "the vocoder does not allocate in the steady state",
                   juce::String (vocSteady) + " allocation(s) in 4 vocoder blocks");
        }
    }

    // 6a-5. v1.33.4 (M28): the long jobs - the render, the stems, the
    //     decode, the save - run on a worker thread. They used to run in
    //     the file chooser's callback: on the message thread, and mostly
    //     while holding dataLock, so a long export froze the window and
    //     held the audio thread up with it.
    {
        auto mcHolder = std::make_unique<MainComponent>();
        auto& mc = *mcHolder;
        mc.setSize (1280, 800);

        // The job runs on a worker thread: the message thread is free
        // while it works. The worker waits for the test to let it go,
        // so the check cannot pass by accident.
        std::atomic<bool> workerStarted { false };
        std::atomic<bool> releaseWorker { false };
        std::atomic<bool> workerFinished { false };
        mc.startJob ("selftest", [&] (MainComponent::Job& job)
        {
            workerStarted.store (true, std::memory_order_relaxed);
            // the wait has a deadline of its own: if the job ever ran on
            // the message thread, the test would end (slowly) instead of
            // hanging for ever
            const auto stopAt = juce::Time::getMillisecondCounter() + 5000;
            while (! releaseWorker.load (std::memory_order_relaxed)
                   && ! job.cancelled.load (std::memory_order_relaxed)
                   && juce::Time::getMillisecondCounter() < stopAt)
                juce::Thread::sleep (1);
            workerFinished.store (true, std::memory_order_relaxed);
        }, nullptr);

        auto deadline = juce::Time::getMillisecondCounter() + 5000;
        while (! workerStarted.load (std::memory_order_relaxed)
               && juce::Time::getMillisecondCounter() < deadline)
            juce::Thread::sleep (1);
        check (workerStarted.load (std::memory_order_relaxed),
               "the job starts on a worker thread");
        check (! workerFinished.load (std::memory_order_relaxed),
               "the message thread is free while the job runs");
        releaseWorker.store (true, std::memory_order_relaxed);
        deadline = juce::Time::getMillisecondCounter() + 5000;
        while (! workerFinished.load (std::memory_order_relaxed)
               && juce::Time::getMillisecondCounter() < deadline)
            juce::Thread::sleep (1);
        check (workerFinished.load (std::memory_order_relaxed),
               "the job finishes");

        // The worker clears the "busy" flag after the work returns, so the next
        // job may start - startJob runs one job at a time and refuses the second
        // one. Without this wait the cancel check below could race with the end
        // of the first job (and fail for no reason).
        deadline = juce::Time::getMillisecondCounter() + 5000;
        while (mc.jobRunning() && juce::Time::getMillisecondCounter() < deadline)
            juce::Thread::sleep (1);

        // The cancel reaches the job: the worker sees the flag and
        // stops.
        std::atomic<bool> cancelSeen { false };
        mc.startJob ("selftest cancel", [&] (MainComponent::Job& job)
        {
            while (! job.cancelled.load (std::memory_order_relaxed))
                juce::Thread::sleep (1);
            cancelSeen.store (true, std::memory_order_relaxed);
        }, nullptr);
        deadline = juce::Time::getMillisecondCounter() + 5000;
        while (mc.jobRunning() && juce::Time::getMillisecondCounter() < deadline)
            juce::Thread::sleep (1);
        mc.cancelJob();
        deadline = juce::Time::getMillisecondCounter() + 5000;
        while (! cancelSeen.load (std::memory_order_relaxed)
               && juce::Time::getMillisecondCounter() < deadline)
            juce::Thread::sleep (1);
        check (cancelSeen.load (std::memory_order_relaxed),
               "the running job can be cancelled");

        // And the render really writes the file when it runs as a job.
        const auto target = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                .getChildFile ("upic_m28_export.wav");
        target.deleteFile();
        mc.exportPageAsJob (juce::URL (target));
        deadline = juce::Time::getMillisecondCounter() + 120000;
        while (mc.jobRunning() && juce::Time::getMillisecondCounter() < deadline)
            juce::Thread::sleep (5);
        check (! mc.jobRunning(), "the export job finishes");
        check (target.existsAsFile() && target.getSize() > 1000,
               "the export job wrote the file",
               target.existsAsFile() ? juce::String (target.getSize()) + " bytes"
                                     : juce::String ("no file"));
        target.deleteFile();
    }

}

void upic::runThreadValueChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // 6a-7. v1.33.4 (L14): two values cross the thread boundary. The
    //     sample rate (the device's prepareToPlay writes it, the audio
    //     thread reads it) and the scrub tail (the slider writes it, the
    //     audio thread reads it) were plain variables: a data race, and
    //     a torn read of the rate is possible.
    {
        auto mcHolder = std::make_unique<MainComponent>();
        auto& mc = *mcHolder;
        mc.setSize (1280, 800);

        // the device's rate is the rate the app uses
        mc.prepareToPlay (512, 48000.0);
        check (upic::exactlyEqual (mc.getAudioSampleRate(), 48000.0),
               "the prepared sample rate is the device's rate",
               juce::String (mc.getAudioSampleRate(), 1));
        check (upic::exactlyEqual (mc.exportSampleRate(), 48000.0),
               "the export uses the prepared rate",
               juce::String (mc.exportSampleRate(), 1));

        // the audio thread reads the rate ONCE per block, and it is the
        // prepared one
        juce::AudioBuffer<float> out (2, 512);
        juce::AudioSourceChannelInfo info (&out, 0, out.getNumSamples());
        mc.getNextAudioBlock (info);
        check (mc.lastBlockRate() == 48000,
               "the audio block uses the prepared rate",
               juce::String (mc.lastBlockRate()));

        // and it follows the rate when the device changes it
        mc.prepareToPlay (512, 96000.0);
        mc.getNextAudioBlock (info);
        check (mc.lastBlockRate() == 96000,
               "the audio block follows the rate when it changes",
               juce::String (mc.lastBlockRate()));

        // the tail: the slider writes it, the audio thread reads it
        juce::Slider* tail = nullptr;
        for (int i = 0; i < mc.getNumChildComponents() && tail == nullptr; ++i)
            if (auto* s = dynamic_cast<juce::Slider*> (mc.getChildComponent (i)))
                if (s->getName() == "scrubTailSlider") tail = s;
        check (tail != nullptr, "the scrub tail slider is there");
        if (tail != nullptr)
        {
            // sendNotificationSync: the slider's callback runs at once
            // (the selftest has no message loop)
            tail->setValue (250.0, juce::sendNotificationSync);
            check (mc.scrubTailMsValue() == 250,
                   "the slider writes the tail the audio thread reads",
                   juce::String (mc.scrubTailMsValue()));
            // the audio thread reads it while it is being written
            for (int i = 0; i < 8; ++i)
            {
                tail->setValue (100.0 + i * 10.0, juce::sendNotificationSync);
                mc.getNextAudioBlock (info);
            }
            check (mc.scrubTailMsValue() >= 100 && mc.scrubTailMsValue() <= 180,
                   "the tail survives being written while the audio runs",
                   juce::String (mc.scrubTailMsValue()));
        }
    }

    // 6a-8. M6: the audio thread must not allocate. The transport's stop
    //     edge used to queue a std::function through
    //     MessageManager::callAsync: a malloc on the audio thread at every
    //     stop, every page change and every capture hand-off. The hand-off
    //     now goes through a preallocated mailbox.
    {
        auto mcHolder = std::make_unique<MainComponent> (true); // plugin mode: no device
        auto& mc = *mcHolder;
        mc.setSize (1280, 800);
        mc.prepareToPlay (512, 44100.0);

        const juce::String json =
            "{\"pages\":[{\"duration\":4,\"nextArcId\":9,\"arcs\":["
            "{\"id\":1,\"mode\":0,\"intensity\":1,"
            "\"points\":[{\"t\":0,\"f\":220},{\"t\":3,\"f\":220}]}]}]}";
        check (mc.loadFromVar (juce::JSON::parse (json)),
               "M6 the transport piece loads");

        SelfTestAccess::clickPlay (mc);

        juce::AudioBuffer<float> out (2, 512);
        juce::AudioSourceChannelInfo info (&out, 0, out.getNumSamples());

        // warm up: the fade-in and the first prepared blocks
        for (int i = 0; i < 12; ++i)
        {
            out.clear();
            mc.getNextAudioBlock (info);
        }
        check (SelfTestAccess::transportState (mc) == MainComponent::TransportState::playing,
               "M6 the transport is playing before the stop",
               juce::String ((int) SelfTestAccess::transportState (mc)));

        // the message thread asks for the stop - the fade starts
        SelfTestAccess::stopPlayback (mc);
        check (SelfTestAccess::stopPending (mc),
               "M6 the stop asks the audio thread to fade out");

        // the audio thread completes the fade and hands the stop over to the
        // message thread. The old path queued a std::function through
        // callAsync right here: a malloc on the audio thread.
        upic::allocCount = 0;
        upic::allocCounting = true;
        for (int i = 0; i < 16
                       && SelfTestAccess::transportState (mc) != MainComponent::TransportState::stopped;
             ++i)
        {
            out.clear();
            mc.getNextAudioBlock (info);
        }
        upic::allocCounting = false;
        check (upic::allocCount == 0,
               "M6 the transport stop edge does not allocate on the audio thread",
               juce::String (upic::allocCount) + " allocation(s)");
        check (SelfTestAccess::transportState (mc) == MainComponent::TransportState::stopped,
               "M6 the audio thread finished the stop fade");
        check (SelfTestAccess::pendingAudioMessages (mc) == 1,
               "M6 the stop waits in the mailbox for the message thread",
               juce::String (SelfTestAccess::pendingAudioMessages (mc)) + " pending");
    }

    // 6a-9. M6: the mailbox really delivers. The audio thread moves to the
    //     next page; the message thread only learns about it when it drains
    //     the mailbox (the timer tick in the app).
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        mc.setSize (1280, 800);
        mc.prepareToPlay (512, 44100.0);

        const juce::String twoPages =
            "{\"pages\":["
            "{\"duration\":0.05,\"nextArcId\":9,\"arcs\":[{\"id\":1,\"mode\":0,\"intensity\":1,"
            "\"points\":[{\"t\":0,\"f\":220},{\"t\":0.05,\"f\":220}]}]},"
            "{\"duration\":2,\"nextArcId\":9,\"arcs\":[{\"id\":2,\"mode\":0,\"intensity\":1,"
            "\"points\":[{\"t\":0,\"f\":880},{\"t\":2,\"f\":880}]}]}]}";
        check (mc.loadFromVar (juce::JSON::parse (twoPages)),
               "M6 the two-page piece loads");

        // the piece must not loop: the score has to walk into the next page
        // (the loop is on by default, and a loop never reaches the next page)
        std::function<juce::Component*(juce::Component&, const juce::String&)> findByName =
            [&findByName](juce::Component& c, const juce::String& n) -> juce::Component* {
                if (c.getName() == n) return &c;
                for (int i = 0; i < c.getNumChildComponents(); ++i)
                    if (auto* r = findByName(*c.getChildComponent(i), n)) return r;
                return nullptr;
            };
        auto* loopBtn = dynamic_cast<juce::ToggleButton*> (findByName (mc, "loopBtn"));
        check (loopBtn != nullptr, "M6 the loop button is there");
        if (loopBtn != nullptr)
        {
            loopBtn->setToggleState (false, juce::dontSendNotification);
            if (loopBtn->onClick) loopBtn->onClick();
        }
        mc.timerCallback(); // publish the new loopPage to the audio snapshot

        SelfTestAccess::clickPlay (mc);

        juce::AudioBuffer<float> out (2, 512);
        juce::AudioSourceChannelInfo info (&out, 0, out.getNumSamples());

        // the page change happens on the audio thread: it must not allocate
        upic::allocCount = 0;
        upic::allocCounting = true;
        for (int i = 0; i < 24 && SelfTestAccess::pendingAudioMessages (mc) == 0; ++i)
        {
            out.clear();
            mc.getNextAudioBlock (info);
        }
        upic::allocCounting = false;
        check (upic::allocCount == 0,
               "M6 the page change does not allocate on the audio thread",
               juce::String (upic::allocCount) + " allocation(s)");
        check (SelfTestAccess::pendingAudioMessages (mc) == 1,
               "M6 the page change waits in the mailbox",
               juce::String (SelfTestAccess::pendingAudioMessages (mc)) + " pending, playhead "
                 + juce::String (SelfTestAccess::publishedPlayhead (mc), 4)
                 + ", state " + juce::String ((int) SelfTestAccess::transportState (mc)));

        // the message thread has not adopted the page yet
        check (std::abs (HostTestAccess::page (mc).durationSec - 0.05) < 1.0e-6,
               "M6 the message thread has not adopted the page yet",
               juce::String (HostTestAccess::page (mc).durationSec, 3) + " s");

        SelfTestAccess::drainAudioMessages (mc);
        check (SelfTestAccess::drainedAudioMessages (mc) >= 1,
               "M6 the mailbox delivered the message",
               juce::String (SelfTestAccess::drainedAudioMessages (mc)) + " drained");
        check (SelfTestAccess::pendingAudioMessages (mc) == 0,
               "M6 the mailbox is empty after the drain",
               juce::String (SelfTestAccess::pendingAudioMessages (mc)) + " pending");
        check (std::abs (HostTestAccess::page (mc).durationSec - 2.0) < 1.0e-6,
               "M6 the message thread adopted the audio thread's page",
               juce::String (HostTestAccess::page (mc).durationSec, 3) + " s");
    }

    // 6a-10. M6: the input tap's scratch is prepared on the message thread.
    //     It used to be grown inside the audio callback (a malloc on the
    //     audio thread the first time a host sent a block).
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        mc.setSize (1280, 800);
        mc.prepareToPlay (512, 44100.0);

        juce::AudioBuffer<float> buf (2, 512);
        for (int i = 0; i < 512; ++i)
        {
            buf.setSample (0, i, 0.5f);
            buf.setSample (1, i, -0.5f);
        }
        juce::AudioSourceChannelInfo info (&buf, 0, buf.getNumSamples());

        upic::allocCount = 0;
        upic::allocCounting = true;
        mc.getNextAudioBlock (info);
        upic::allocCounting = false;
        check (upic::allocCount == 0,
               "M6 the input tap does not allocate on the audio thread",
               juce::String (upic::allocCount) + " allocation(s)");
    }
}

