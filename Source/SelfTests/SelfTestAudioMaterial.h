#pragma once

//==============================================================================
// The audio path's material checks (R8.3).
//
// The material's Ref (the UPIC's per-slot REF) and the material's own edits (the trim, the fades, the normalise gain and the slot's level).
//
// The checks are unchanged; the split only groups them by behaviour.
// The owning .cpp stays the one translation unit the Android source list
// names, so the split is header-only.

#include <JuceHeader.h>
#include <algorithm>
#include <limits>
#include "../MainComponent.h"
#include "SelfTest.h"
#include "SelfTestAccess.h"
#include "../AllocCounter.h"
#include "../PageCodec.h"
#include "../SampleCodec.h"


//==============================================================================
// M5: the material's Ref (the UPIC's per-slot REF) and the material's own
// edits (the trim, the fades, the normalise gain and the slot's level).
//
// The Ref used to live on the arc, so two arcs on the same material could
// disagree about the pitch it was recorded at. It lives on the SLOT now, so
// the material has one unity point - and the piece's format carries it (and
// the material's edits) from one session to the next.
void upic::runMaterialChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    const int sr = 44100;

    // a 220 Hz sine (integer cycles => a seamless loop)
    auto sineSlot = [sr] (double ref) {
        upic::SampleSlot s;
        s.id = 1; s.name = "sine220"; s.sampleRate = (double) sr;
        s.refFreq = ref;
        juce::AudioBuffer<float> buf (1, sr);
        for (int i = 0; i < sr; ++i)
            buf.setSample (0, i, 0.8f * (float) std::sin (
                juce::MathConstants<double>::pi * 2.0 * 220.0 * i / sr));
        s.data = std::make_shared<const juce::AudioBuffer<float>> (std::move (buf));
        return s;
    };

    // --- 1. the slot's Ref decides the ratio (the arc's Ref does not) ---
    {
        auto measure = [&](double arcRef, double slotRef, double arcFreq) {
            std::vector<upic::SampleSlot> slots { sineSlot (slotRef) };
            upic::Page pg; pg.durationSec = 2.0;
            upic::Arc a; a.id = 1; a.mode = 1; a.sampleId = 1; a.refFreq = arcRef;
            a.intensity = 1.0f;
            a.points = { { 0.0, arcFreq }, { 2.0, arcFreq } };
            pg.arcs.push_back (a);
            upic::Envelope flat; flat.presetFlat();
            std::vector<upic::Envelope> envs { flat };
            auto waves = upic::defaultWaveforms();
            juce::AudioBuffer<float> out (2, sr * 2);
            out.clear();
            UpicEngine e; e.prepare ((double) sr, 8192);
            e.renderPageOffline (pg, waves, envs, slots, out, (double) sr, 1.0f);
            // the zero crossings over [0.5 s, 1.5 s] => Hz
            float pk = 0.0f;
            for (int i = sr / 2; i < sr * 3 / 2; ++i)
                pk = juce::jmax (pk, std::abs (out.getSample (0, i)));
            const float thr = pk * 0.15f;
            int zc = 0; bool high = false;
            for (int i = sr / 2; i < sr * 3 / 2; ++i)
            {
                const float v = out.getSample (0, i);
                if (! high && v > thr) { high = true; ++zc; }
                else if (high && v < -thr) high = false;
            }
            return (double) zc;
        };

        // the material was recorded at 220 Hz, but the slot's Ref says 440
        // (the user retuned the material): the arc at 440 Hz is at ratio 1,
        // so the material sounds at its own pitch (220 Hz)
        const double bySlot = measure (220.0, 440.0, 440.0);
        check (std::abs (bySlot - 220.0) < 10.0,
               "the slot's Ref decides the ratio, not the arc's",
               juce::String (bySlot, 1) + " Hz (expect 220)");
        // the arc's Ref (220) would have made it an octave up
        const double byArc = measure (220.0, 220.0, 440.0);
        check (std::abs (byArc - 440.0) < 20.0,
               "the material at its own Ref is an octave up",
               juce::String (byArc, 1) + " Hz (expect 440)");
    }

    // --- 2. the trim: the material plays only the region ---
    {
        // a ramp: the value tells the position inside the material
        upic::SampleSlot s;
        s.id = 1; s.name = "ramp"; s.sampleRate = (double) sr;
        s.refFreq = 220.0;
        juce::AudioBuffer<float> buf (1, sr);
        for (int i = 0; i < sr; ++i)
            buf.setSample (0, i, (float) i / (float) (sr - 1));
        s.data = std::make_shared<const juce::AudioBuffer<float>> (std::move (buf));

        check (std::abs (s.durationSec() - 1.0) < 1.0e-9,
               "the material is as long as it was loaded",
               juce::String (s.durationSec(), 3) + " s");
        s.loopStart = sr / 4; s.loopEnd = (3 * sr) / 4;
        check (s.regionFrames() == sr / 2
               && std::abs (s.durationSec() - 0.5) < 1.0e-9,
               "the trim shortens the material",
               juce::String (s.durationSec(), 3) + " s ("
                   + juce::String (s.regionFrames()) + " frames)");

        // the frames outside the region are not played: the ramp starts at
        // the region's first frame (0.25) and ends at its last (0.75)
        upic::Page pg; pg.durationSec = 2.0;
        upic::Arc a; a.id = 1; a.mode = 1; a.sampleId = 1; a.refFreq = 220.0;
        a.intensity = 1.0f;
        a.points = { { 0.0, 220.0 }, { 2.0, 220.0 } };
        pg.arcs.push_back (a);
        upic::Envelope flat; flat.presetFlat();
        std::vector<upic::Envelope> envs { flat };
        auto waves = upic::defaultWaveforms();
        std::vector<upic::SampleSlot> slots { s };
        juce::AudioBuffer<float> out (2, sr * 2);
        out.clear();
        UpicEngine e; e.prepare ((double) sr, 8192);
        e.renderPageOffline (pg, waves, envs, slots, out, (double) sr, 1.0f);
        // the ramp is read at ratio 1, so it runs from 0.25 to 0.75 in the
        // first second - the values before the region and after it are not
        // heard at all (the master's soft clip is in the way, so the
        // expected bounds are the clipped ones)
        float lo = 1.0f, hi = -1.0f;
        for (int i = sr / 10; i < sr * 9 / 10; ++i)
        {
            lo = juce::jmin (lo, out.getSample (0, i));
            hi = juce::jmax (hi, out.getSample (0, i));
        }
        const float expectLo = (float) std::tanh (0.25 * 0.6) * 0.9f;
        const float expectHi = (float) std::tanh (0.75 * 0.6) * 0.9f;
        check (lo > expectLo * 0.98f && lo < expectLo * 1.02f
               && hi > expectHi * 0.98f && hi < expectHi * 1.02f,
               "the trimmed material plays only the region",
               "min " + juce::String (lo, 3) + " max " + juce::String (hi, 3)
                   + " (expect " + juce::String (expectLo, 3) + ".."
                   + juce::String (expectHi, 3) + ")");
    }

    // --- 2b. the reversed read is the REGION's reverse ---
    {
        // a ramp: the value tells the position inside the material
        upic::SampleSlot s;
        s.id = 1; s.name = "ramp"; s.sampleRate = (double) sr;
        s.refFreq = 220.0;
        juce::AudioBuffer<float> buf (1, sr);
        for (int i = 0; i < sr; ++i)
            buf.setSample (0, i, (float) i / (float) (sr - 1));
        s.data = std::make_shared<const juce::AudioBuffer<float>> (std::move (buf));
        s.loopStart = sr / 4; s.loopEnd = (3 * sr) / 4;

        upic::Page pg; pg.durationSec = 2.0;
        upic::Arc a; a.id = 1; a.mode = 1; a.sampleId = 1; a.refFreq = 220.0;
        a.intensity = 1.0f;
        a.points = { { 0.0, 220.0 }, { 2.0, 220.0 } };
        pg.arcs.push_back (a);
        upic::Envelope flat; flat.presetFlat();
        std::vector<upic::Envelope> envs { flat };
        auto waves = upic::defaultWaveforms();

        // the value 25 ms into the arc (past the arc's own edge fade)
        auto renderAt = [&](bool reversed) {
            upic::SampleSlot s2 = s;
            s2.reversed = reversed;
            std::vector<upic::SampleSlot> slots { s2 };
            juce::AudioBuffer<float> out (2, sr * 2);
            out.clear();
            UpicEngine e; e.prepare ((double) sr, 8192);
            e.renderPageOffline (pg, waves, envs, slots, out, (double) sr, 1.0f);
            return out.getSample (0, sr / 40);
        };
        const float fwd = renderAt (false);
        const float rev = renderAt (true);
        // the region holds the values 0.25..0.75 (the master's soft clip is
        // in the way, so the expected bounds are the clipped ones)
        const float clipLo = (float) std::tanh (0.25 * 0.6) * 0.9f;
        const float clipHi = (float) std::tanh (0.75 * 0.6) * 0.9f;
        check (rev > fwd + 0.15f && fwd > clipLo * 0.95f && fwd < clipHi
               && rev < clipHi * 1.05f && rev > clipLo,
               "the reversed read is the region's reverse",
               "fwd " + juce::String (fwd, 3) + " rev " + juce::String (rev, 3)
                   + " (the region is " + juce::String (clipLo, 3) + ".."
                   + juce::String (clipHi, 3) + ")");
    }

    // --- 3. the fades quieten the ends of the region ---
    {
        // a constant material: the fade is the only thing that changes it
        upic::SampleSlot s;
        s.id = 1; s.name = "flat"; s.sampleRate = (double) sr;
        s.refFreq = 220.0;
        juce::AudioBuffer<float> buf (1, sr);
        for (int i = 0; i < sr; ++i) buf.setSample (0, i, 0.2f);
        s.data = std::make_shared<const juce::AudioBuffer<float>> (std::move (buf));
        s.fadeInSec = 0.1; s.fadeOutSec = 0.1;

        upic::Page pg; pg.durationSec = 2.0;
        upic::Arc a; a.id = 1; a.mode = 1; a.sampleId = 1; a.refFreq = 220.0;
        a.intensity = 1.0f;
        a.points = { { 0.0, 220.0 }, { 2.0, 220.0 } };
        pg.arcs.push_back (a);
        upic::Envelope flat; flat.presetFlat();
        std::vector<upic::Envelope> envs { flat };
        auto waves = upic::defaultWaveforms();
        std::vector<upic::SampleSlot> slots { s };
        juce::AudioBuffer<float> out (2, sr * 2);
        out.clear();
        UpicEngine e; e.prepare ((double) sr, 8192);
        e.renderPageOffline (pg, waves, envs, slots, out, (double) sr, 1.0f);

        // the material loops every second, so the fade is heard again at
        // the start of the second loop
        float head = 0.0f, middle = 0.0f;
        for (int i = sr * 2 / 100; i < sr * 4 / 100; ++i)   // 20..40 ms: inside the fade
            head = juce::jmax (head, std::abs (out.getSample (0, i)));
        for (int i = sr / 3; i < sr / 2; ++i)                // the middle of the region
            middle = juce::jmax (middle, std::abs (out.getSample (0, i)));
        check (head < middle * 0.5f && head > middle * 0.2f && middle > 0.02f,
               "the fade quiets the start of the region",
               "head " + juce::String (head, 4) + " middle " + juce::String (middle, 4));

        // the fade is a tenth of the region when no length is given
        upic::SampleSlot s2 = s;
        s2.fadeInSec = 0.0; s2.fadeOutSec = 0.0;
        s2.applyFade();
        check (std::abs (s2.fadeInSec - 0.1) < 1.0e-9
               && std::abs (s2.fadeOutSec - 0.1) < 1.0e-9,
               "the fade takes a tenth of the material",
               juce::String (s2.fadeInSec, 3) + " s");
    }

    // --- 4. the slot's level scales the render ---
    {
        upic::SampleSlot s;
        s.id = 1; s.name = "flat"; s.sampleRate = (double) sr;
        s.refFreq = 220.0;
        juce::AudioBuffer<float> buf (1, sr);
        for (int i = 0; i < sr; ++i) buf.setSample (0, i, 0.2f);
        s.data = std::make_shared<const juce::AudioBuffer<float>> (std::move (buf));

        upic::Page pg; pg.durationSec = 2.0;
        upic::Arc a; a.id = 1; a.mode = 1; a.sampleId = 1; a.refFreq = 220.0;
        a.intensity = 1.0f;
        a.points = { { 0.0, 220.0 }, { 2.0, 220.0 } };
        pg.arcs.push_back (a);
        upic::Envelope flat; flat.presetFlat();
        std::vector<upic::Envelope> envs { flat };
        auto waves = upic::defaultWaveforms();

        auto peakAt = [&](float level) {
            s.level = level;
            std::vector<upic::SampleSlot> slots { s };
            juce::AudioBuffer<float> out (2, sr * 2);
            out.clear();
            UpicEngine e; e.prepare ((double) sr, 8192);
            e.renderPageOffline (pg, waves, envs, slots, out, (double) sr, 1.0f);
            float pk = 0.0f;
            for (int i = sr / 3; i < sr / 2; ++i)
                pk = juce::jmax (pk, std::abs (out.getSample (0, i)));
            return (double) pk;
        };
        const double full = peakAt (1.0f);
        const double half = peakAt (0.5f);
        check (full > 0.02 && std::abs (half / full - 0.5) < 0.06,
               "the slot's level scales the render",
               "full " + juce::String (full, 4) + " half " + juce::String (half, 4));

        // the normalise gain: the region's peak sits just under full scale
        s.level = 1.0f;
        const float peak = s.peakInRegion();
        check (peak > 0.19f && peak < 0.21f, "the material's peak is measured",
               juce::String (peak, 4));
        check (s.normalise() && std::abs (s.gain - 0.99f / peak) < 0.01f,
               "the normalise gain brings the peak up to full scale",
               "gain " + juce::String (s.gain, 4));
        s.resetEdits();
        check (std::abs (s.gain - 1.0f) < 1.0e-6f, "the reset takes the gain back",
               juce::String (s.gain, 4));
    }

    // --- 5. the piece carries the material's Ref and its edits ---
    {
        upic::SampleSlot s;
        s.id = 1; s.name = "mat"; s.sampleRate = (double) sr;
        s.refFreq = 330.0;
        s.level = 0.75f;
        s.gain = 2.5f;
        s.loopStart = 100;
        s.loopEnd = 5000;
        s.fadeInSec = 0.03;
        s.fadeOutSec = 0.07;
        juce::AudioBuffer<float> buf (1, 10000);
        for (int i = 0; i < 10000; ++i) buf.setSample (0, i, 0.25f);
        s.data = std::make_shared<const juce::AudioBuffer<float>> (std::move (buf));

        const auto back = upic::sampleSlotFromVar (upic::sampleSlotToVar (s), 1);
        check (std::abs (back.refFreq - 330.0) < 1.0e-9
               && std::abs (back.level - 0.75f) < 1.0e-6f
               && std::abs (back.gain - 2.5f) < 1.0e-6f
               && back.loopStart == 100 && back.loopEnd == 5000
               && std::abs (back.fadeInSec - 0.03) < 1.0e-9
               && std::abs (back.fadeOutSec - 0.07) < 1.0e-9,
               "the piece carries the material's Ref, level, gain, trim and fades",
               "ref " + juce::String (back.refFreq, 1) + " level "
                   + juce::String (back.level, 2) + " gain "
                   + juce::String (back.gain, 2) + " trim "
                   + juce::String (back.loopStart) + ".." + juce::String (back.loopEnd)
                   + " fades " + juce::String (back.fadeInSec, 3) + "/"
                   + juce::String (back.fadeOutSec, 3));

        // a piece without the new fields loads with the old defaults
        const auto old = upic::sampleSlotFromVar (juce::JSON::parse (
            "{\"id\":1,\"name\":\"old\",\"sampleRate\":44100,\"channels\":1,\"frames\":0}"), 1);
        check (old.refFreq == 0.0 && old.level == 1.0f && old.gain == 1.0f
               && old.loopStart == 0 && old.loopEnd == 0
               && old.fadeInSec == 0.0 && old.fadeOutSec == 0.0,
               "a piece from before M5 has no Ref on the slot",
               "ref " + juce::String (old.refFreq, 1));
    }

    // --- 6. a piece from before M5: the slot inherits the arc's Ref ---
    {
        auto mcHolder = std::make_unique<MainComponent> ();
        auto& mc = *mcHolder;
        mc.setSize (1280, 800);

        // a slot in the format of a piece from before M5: no "ref", no
        // "level", no "gain", no trim and no fades
        upic::SampleSlot s;
        s.id = 1; s.name = "sine220"; s.sampleRate = (double) sr;
        juce::AudioBuffer<float> buf (1, sr);
        for (int i = 0; i < sr; ++i)
            buf.setSample (0, i, 0.8f * (float) std::sin (
                juce::MathConstants<double>::pi * 2.0 * 220.0 * i / sr));
        s.data = std::make_shared<const juce::AudioBuffer<float>> (std::move (buf));
        auto slotVar = upic::sampleSlotToVar (s);
        if (auto* o = slotVar.getDynamicObject())
        {
            o->removeProperty ("ref"); o->removeProperty ("level");
            o->removeProperty ("gain"); o->removeProperty ("loopStart");
            o->removeProperty ("loopEnd"); o->removeProperty ("fadeIn");
            o->removeProperty ("fadeOut");
        }

        auto* root = new juce::DynamicObject();
        juce::Array<juce::var> samples;
        samples.add (slotVar);
        root->setProperty ("samples", samples);
        upic::Page pg; pg.durationSec = 2.0;
        upic::Arc a; a.id = 1; a.mode = 1; a.sampleId = 1; a.refFreq = 220.0;
        a.intensity = 1.0f;
        a.points = { { 0.0, 220.0 }, { 2.0, 220.0 } };
        pg.arcs.push_back (a);
        juce::Array<juce::var> pages;
        pages.add (upic::pageToVar (pg));
        root->setProperty ("pages", pages);
        mc.loadFromVar (juce::var (root));

        const auto out = mc.pieceToVar();
        double slotRef = -1.0;
        if (auto* arr = out.getProperty ("samples", juce::var()).getArray())
            if (! arr->isEmpty())
                slotRef = (double) arr->getReference (0).getProperty ("ref", -1.0);
        check (std::abs (slotRef - 220.0) < 1.0e-6,
               "a piece from before M5 gives the slot the Ref of the first arc that uses it",
               juce::String (slotRef, 1) + " Hz");
    }


    // --- 6b. U7l: a slot the file omits, and the Ref it should have inherited ---
    //
    // The block above names its slot, and a named slot is replaced wholesale by what the file
    // describes (PieceCodec.h:153-161), so a missing "ref" reaches the model as 0.0
    // (SampleCodec.h:144) - which is exactly the sentinel the inheritance loop reads as "not
    // set" (Sample.h:42-45, "such a piece sounds exactly as it did"). A slot the file never
    // mentions is the other case: the reader pre-builds all eight at :99-104 from
    // SampleSlot's own default of kDefaultRefFreq (Sample.h:46), and the loop's first line
    // (`if (s.refFreq > 0.0) continue;` at :281) passes over every one of them. Named
    // inherits, absent does not - so a piece written before slots carried refs plays its
    // sample arcs at 261.63 whatever the arcs say.
    {
        auto mcHolder = std::make_unique<MainComponent> ();
        auto& mc = *mcHolder;
        mc.setSize (1280, 800);
        auto* root = new juce::DynamicObject ();
        upic::Page pg; pg.durationSec = 2.0;
        upic::Arc a; a.id = 1; a.mode = 1; a.sampleId = 1; a.refFreq = 220.0;
        a.intensity = 1.0f;
        a.points = { { 0.0, 220.0 }, { 2.0, 220.0 } };
        pg.arcs.push_back (a);
        juce::Array<juce::var> pages;
        pages.add (upic::pageToVar (pg));
        root->setProperty ("pages", pages);
        const bool opened = mc.loadFromVar (juce::var (root));
        // Reads sequenced behind the load - see U7m and the U7j row that found it.
        const double slot = SelfTestAccess::slotRefFreq (mc, 0);
        const double arc = SelfTestAccess::arcRefFreq (mc, 0, 1);
        const int slotId = SelfTestAccess::slotId (mc, 0);
        check (opened && slotId == 1 && std::abs (arc - 220.0) < 1e-6
                   && std::abs (slot - 220.0) < 1e-6,
               "U7l a piece that omits the slot gives it the Ref of the arc that plays it",
               "slot " + juce::String (slot, 2) + " (wanted 220.00), arc " + juce::String (arc, 2));

        // U7l's third assertion, the one the booking left for a message door
        // (the door is SelfTestAccess::flashMessage). An inherited Ref leaves
        // the arc and its material agreeing, so the load says nothing. A slot
        // that landed on the app default instead is counted as an arc that
        // "had a Ref of its own", and that count was the only tell that the
        // file's number was being thrown away.
        check (! SelfTestAccess::flashMessage (mc).contains ("Ref of its own"),
               "U7l the load that inherits says nothing about adjusted Refs",
               "flash [" + SelfTestAccess::flashMessage (mc) + "]");

        // The same load, seen from the writer: the inherited Ref is the model's number now, so
        // it travels back out (H7 - the thing that changes the sound is in the file).
        // The written piece is bound to a local first: the condition's own temporary dies when
        // the condition ends, and the body dereferences the array it points into (gate66 died
        // there on both attempts, at the same offset).
        const auto written = mc.pieceToVar();
        double writtenRef = -1.0;
        if (auto* arr = written.getProperty ("samples", juce::var()).getArray())
            if (! arr->isEmpty())
                writtenRef = (double) arr->getReference (0).getProperty ("ref", -1.0);
        check (std::abs (writtenRef - 220.0) < 1e-6,
               "U7l the inherited Ref is the slot's own once the piece is written",
               juce::String (writtenRef, 2) + " Hz");
    }

    // --- 6c. U7l's control: the sentinel must not leak into a slot nothing plays ---
    //
    // A slot the file omits and no arc references reaches the loop with ref 0 and leaves it
    // through the loop's default arm at PieceCodec.h:293-294 - the app's default. So the fix cannot show
    // up as a bank of 0 Hz materials, which is what the knob and the engine would read.
    {
        auto mcHolder = std::make_unique<MainComponent> ();
        auto& mc = *mcHolder;
        mc.setSize (1280, 800);
        auto* root = new juce::DynamicObject ();
        upic::Page pg; pg.durationSec = 2.0;
        upic::Arc a; a.id = 1; a.mode = 0; a.sampleId = 0; a.refFreq = 220.0;
        a.intensity = 1.0f;
        a.points = { { 0.0, 220.0 }, { 2.0, 220.0 } };
        pg.arcs.push_back (a);
        juce::Array<juce::var> pages;
        pages.add (upic::pageToVar (pg));
        root->setProperty ("pages", pages);
        const bool opened = mc.loadFromVar (juce::var (root));
        double minSlot = 1e9;
        for (int i = 0; i < upic::kMaxSampleSlots; ++i)
            minSlot = juce::jmin (minSlot, SelfTestAccess::slotRefFreq (mc, i));
        check (opened && std::abs (minSlot - upic::kDefaultRefFreq) < 1e-6,
               "U7l a slot nothing plays still opens at the app default",
               juce::String (minSlot, 2) + " Hz (wanted " + juce::String (upic::kDefaultRefFreq, 2) + ")");
    }
    // --- 7. the app: the Sample tab's Ref is the slot's, and the material's
    //        own buttons work ---
    {
        auto mcHolder = std::make_unique<MainComponent> ();
        auto& mc = *mcHolder;
        mc.setSize (1280, 800);

        auto* root = new juce::DynamicObject();
        juce::Array<juce::var> samples;
        {
            upic::SampleSlot s;
            s.id = 1; s.name = "mat"; s.sampleRate = (double) sr;
            s.refFreq = 220.0;
            juce::AudioBuffer<float> buf (1, sr);
            for (int i = 0; i < sr; ++i) buf.setSample (0, i, 0.25f);
            s.data = std::make_shared<const juce::AudioBuffer<float>> (std::move (buf));
            samples.add (upic::sampleSlotToVar (s));
        }
        root->setProperty ("samples", samples);
        upic::Page pg; pg.durationSec = 4.0;
        for (int k = 1; k <= 2; ++k)
        {
            upic::Arc a; a.id = k; a.mode = 1; a.sampleId = 1; a.refFreq = 220.0;
            a.intensity = 1.0f;
            a.points = { { 0.0, 220.0 }, { 4.0, 220.0 } };
            pg.arcs.push_back (a);
        }
        juce::Array<juce::var> pages;
        pages.add (upic::pageToVar (pg));
        root->setProperty ("pages", pages);
        mc.loadFromVar (juce::var (root));

        std::function<juce::Component*(juce::Component&, const juce::String&)> findByName =
            [&findByName](juce::Component& c, const juce::String& n) -> juce::Component* {
                if (c.getName() == n) return &c;
                for (int i = 0; i < c.getNumChildComponents(); ++i)
                    if (auto* r = findByName(*c.getChildComponent(i), n)) return r;
                return nullptr;
            };
        auto* ref = dynamic_cast<juce::Slider*> (findByName (mc, "refSlider"));
        auto* level = dynamic_cast<juce::Slider*> (findByName (mc, "levelSlider"));
        auto* norm = dynamic_cast<juce::TextButton*> (findByName (mc, "normMatBtn"));
        auto* fade = dynamic_cast<juce::TextButton*> (findByName (mc, "fadeMatBtn"));
        auto* reset = dynamic_cast<juce::TextButton*> (findByName (mc, "resetMatBtn"));
        auto* waveEd = dynamic_cast<WaveformEditor*> (findByName (mc, "waveEd"));
        check (ref != nullptr && level != nullptr && norm != nullptr && fade != nullptr
               && reset != nullptr && waveEd != nullptr,
               "M5: the material's controls are there");

        // the Sample tab (the Ref is the slot's there)
        if (auto* tab = dynamic_cast<juce::Button*> (findByName (mc, "Sample")))
        {
            tab->setToggleState (true, juce::dontSendNotification);
            tab->onClick();
        }

        // a helper: the slot's fields, as the piece carries them
        auto slotField = [&mc] (const char* name) -> double {
            const auto out = mc.pieceToVar();
            if (auto* arr = out.getProperty ("samples", juce::var()).getArray())
                if (! arr->isEmpty())
                    return (double) arr->getReference (0).getProperty (name, -1.0);
            return -1.0;
        };
        // and the first arc's Ref
        auto arcRef = [&mc] (int arcId) -> double {
            const auto out = mc.pieceToVar();
            if (auto* pagesArr = out.getProperty ("pages", juce::var()).getArray())
                if (! pagesArr->isEmpty())
                    if (auto* arcsArr = pagesArr->getReference (0)
                            .getProperty ("arcs", juce::var()).getArray())
                        for (const auto& av : *arcsArr)
                            if ((int) av.getProperty ("id", -1) == arcId)
                                return (double) av.getProperty ("refFreq", -1.0);
            return -1.0;
        };

        if (ref != nullptr && level != nullptr && norm != nullptr && fade != nullptr
            && reset != nullptr && waveEd != nullptr)
        {
            // the Ref slider sets the slot's Ref, and every arc on the slot
            // follows it
            ref->setValue (330.0, juce::sendNotificationSync);
            check (std::abs (slotField ("ref") - 330.0) < 1.0e-6,
                   "M5: the Sample tab's Ref sets the slot's Ref",
                   juce::String (slotField ("ref"), 1) + " Hz");
            check (std::abs (arcRef (1) - 330.0) < 1.0e-6
                   && std::abs (arcRef (2) - 330.0) < 1.0e-6,
                   "M5: the arcs on the slot follow its Ref",
                   juce::String (arcRef (1), 1) + "/" + juce::String (arcRef (2), 1));

            // the level slider sets the slot's level
            level->setValue (0.5, juce::sendNotificationSync);
            check (std::abs (slotField ("level") - 0.5) < 1.0e-6,
                   "M5: the level slider sets the slot's level",
                   juce::String (slotField ("level"), 2));

            // the material's own buttons
            const int depthBefore = mc.undoDepth();
            norm->onClick();
            check (std::abs (slotField ("gain") - 0.99 / 0.25) < 0.02,
                   "M5: Norm sets the material's gain",
                   juce::String (slotField ("gain"), 3));
            check (mc.undoDepth() > depthBefore,
                   "M5: the material's edits are undoable",
                   juce::String (mc.undoDepth()) + " steps");

            fade->onClick();
            check (slotField ("fadeIn") > 0.0 && slotField ("fadeOut") > 0.0,
                   "M5: Fade sets the fades at both ends",
                   juce::String (slotField ("fadeIn"), 3) + "/"
                       + juce::String (slotField ("fadeOut"), 3));

            // the trim: the two edges of the region in the material view
            check (SelfTestAccess::setSampleRegion (*waveEd, 1000, 20000),
                   "M5: the material view can trim the material");
            check ((int) slotField ("loopStart") == 1000
                   && (int) slotField ("loopEnd") == 20000,
                   "M5: the trim is kept in the piece",
                   juce::String ((int) slotField ("loopStart")) + ".."
                       + juce::String ((int) slotField ("loopEnd")));

            reset->onClick();
            check (std::abs (slotField ("gain") - 1.0) < 1.0e-6
                   && std::abs (slotField ("fadeIn")) < 1.0e-9
                   && std::abs (slotField ("fadeOut")) < 1.0e-9
                   && (int) slotField ("loopStart") == 0
                   && (int) slotField ("loopEnd") == 0,
                   "M5: Reset undoes the material's edits",
                   "gain " + juce::String (slotField ("gain"), 2)
                       + " fades " + juce::String (slotField ("fadeIn"), 3) + "/"
                       + juce::String (slotField ("fadeOut"), 3));
        }
    }

    // --- U25: a pitch-mode change is a pool reset, and it reaches voices that never read the mode ---------
    // UpicEngine.cpp:278-283, inside render() and before any sample is written: if the global sample pitch
    // mode atomic differs from the mode that was applied, releaseSampleSlots() marks EVERY sample voice free.
    // An arc that pins its own mode never reads that atomic (effectiveMode, :233 returns arc.pitchMode when
    // it is >= 0), so the pinned arc is not switching algorithms - it is having its voice destroyed by a
    // switch it does not use. The slot count cannot witness this: the same call that clears the pool
    // re-acquires the voice at :1204-1207, so the pool reads occupied on both sides of the event. The sound
    // can, because a re-acquired voice is a fresh one - v.prepare() and v.reset(anchor) at :1219/:1233, which
    // is exactly what throws away the vocoder's overlap-add history that :1258-1275 is careful to keep for a
    // per-arc mode change.
    {
        const int blk = 512, blocks = 8, flipAt = 3, total = blk * blocks;
        auto pinPage = [] (int pinned) {
            upic::Page pg; pg.durationSec = 8.0;
            upic::Arc a; a.id = 1; a.mode = 1; a.sampleId = 1; a.refFreq = 220.0;
            a.pitchMode = pinned; a.intensity = 1.0f;
            a.points = { { 0.0, 330.0 }, { 8.0, 330.0 } };
            pg.arcs.push_back (a);
            return pg;
        };
        upic::Envelope flat; flat.presetFlat();
        std::vector<upic::Envelope> envs { flat };
        auto waves = upic::defaultWaveforms();
        std::vector<upic::SampleSlot> slots { sineSlot (220.0) };

        // One run of `blocks` render calls. `writeAt` is the block in which the mode is written (or
        // prepare() is called) BEFORE that block renders, which is what the host does from the message
        // thread; -1 means "never", i.e. the control. `occ` is sampled after the write and before the render,
        // which is the only window a clear by prepare() has at all: the render re-acquires the slot it dropped.
        auto run = [&] (int pinned, int newMode, int writeAt, bool reprepare, std::vector<int>* occ) {
            std::vector<float> out ((size_t) total, 0.0f);
            UpicEngine e; e.prepare ((double) sr, 8192); e.setOverloadGuardEnabled (false);
            for (int b = 0; b < blocks; ++b)
            {
                if (b == writeAt)
                {
                    if (reprepare) e.prepare ((double) sr, 8192);
                    else e.setSamplePitchMode (newMode);
                }
                if (occ != nullptr) occ->push_back (SelfTestAccess::sampleOccupancy (e));
                e.render (pinPage (pinned), (double) (b * blk) / (double) sr, waves, envs, slots,
                          out.data() + (size_t) b * blk, nullptr, blk, 1.0f);
            }
            return out;
        };
        auto firstDiff = [total] (const std::vector<float>& x, const std::vector<float>& y) {
            for (int i = 0; i < total; ++i) if (x[(size_t) i] != y[(size_t) i]) return i;
            return -1;
        };
        auto tailDiff = [total] (const std::vector<float>& x, const std::vector<float>& y, int from) {
            double m = 0.0;
            for (int i = from; i < total; ++i) m = juce::jmax (m, (double) std::abs (x[(size_t) i] - y[(size_t) i]));
            return m;
        };
        auto peakOf = [] (const std::vector<float>& b) {
            float p = 0.0f; for (float v : b) p = juce::jmax (p, std::abs (v)); return p;
        };
        auto joined = [] (const std::vector<int>& o) {
            juce::String s; for (int v : o) s += juce::String (v) + " "; return s.trimEnd();
        };
        auto onset = [total] (const std::vector<float>& b) {
            for (int i = 0; i < total; ++i) if (b[(size_t) i] != 0.0f) return i;
            return -1;
        };

        // How long a FRESH vocoder voice is silent, written out of the two constants rather than measured.
        // VocoderCore starts with frameCount = kFftSize and reloads it with kHop on every frame it runs
        // (LivePitch.h:456-460), so the first analysis frame is fed at output index kFftSize - 1 and each
        // further one kHop later. processFrame leaves tailComplete = j * kHop - 2 after frame j (:584) and
        // next() returns 0.0f while tailComplete < kPrime (:464), which frame 4 fails by two samples. The
        // first sample a voice can make a sound at is therefore:
        const int K = upic::VocoderCore::kFftSize
                    + (upic::VocoderCore::kPrime / upic::VocoderCore::kHop) * upic::VocoderCore::kHop - 1;

        // The arc pins mode 2 (the vocoder). The global atomic starts at its default and is moved to 1, so
        // the pinned arc's ALGORITHM never changes - only its voice does.
        std::vector<int> occCtl, occFlip, occSame, occPrep, occLate;
        const int lateAt = flipAt - 1;                              // the same write one block earlier
        const auto control = run (2, 0, -1, false, &occCtl);
        const auto switched = run (2, 1, flipAt, false, &occFlip);
        const auto late = run (2, 1, lateAt, false, &occLate);       // the same switch, one block sooner
        const auto sameWrite = run (2, 0, flipAt, false, &occSame);  // writes the value already applied
        const auto prepared = run (2, 0, flipAt, true, &occPrep);    // prepare() at the same place
        const auto preparedLate = run (2, 0, lateAt, true, nullptr); // prepare() at the earlier place
        const double pkCtl = peakOf (control), pkSw = peakOf (switched);
        const double dTail = tailDiff (control, switched, blk * flipAt);
        const int fd = firstDiff (control, switched);

        check (pkCtl > 0.01f && fd >= blk * flipAt && dTail > 1.0e-3,
               "U25 a global pitch-mode change clears every sample voice, including one that pins its own mode",
               "the arc pins mode 2 and the global was moved 0 -> 1 at block " + juce::String (flipAt)
                   + ", so its algorithm never changed and its effective mode is mode 2 on both sides of it"
                     " (:233). Nothing differs in the " + juce::String (blk * flipAt) + " samples up to the"
                   + " write; past it the switched run differs by " + juce::String (dTail, 6) + " (peaks "
                   + juce::String (pkCtl, 4) + " against " + juce::String (pkSw, 4) + "), first differing at"
                   + " index " + juce::String (fd) + ". The slot count cannot show the clear: occupancy read "
                   + joined (occFlip) + ", because the render call that releases the slot acquires it again"
                     " before anything can look (:1207, and releaseSampleSlots only sets id = -1 at :982)");

        // The reset itself IS at the top of the call (:279 reads the atomic before the sample loop), so the
        // voice is destroyed at blk * flipAt. What follows it is not a tail of queued sound: v.reset (UpicEngine.cpp:1233)
        // runs clearState() (LivePitch.h:479-496), which puts frameCount back to kFftSize and started back to
        // false, so the re-acquired voice has to prime from nothing and cannot emit a single non-zero sample
        // until K samples AFTER the block it was reset in. That is why the divergence against a never-reset
        // control lands on the control's own onset whichever block the write is in - move the write a whole
        // block earlier and the onsets move by blk while the divergence index does not move at all.
        const int fdLate = firstDiff (control, late);
        const int onCtl = onset (control), onSw = onset (switched), onLate = onset (late);
        check (onCtl == K && onSw == blk * flipAt + K && onLate == blk * lateAt + K
                   && fd == K && fdLate == K,
               "U25 a pitch-mode change restarts the vocoder's priming silence, so the arc goes mute again mid-note",
               juce::String ("a fresh VocoderCore says nothing for its first ") + juce::String (K)
                   + " samples - kFftSize " + juce::String (upic::VocoderCore::kFftSize) + " feeds frame 1"
                     " (:456-460), then kHop " + juce::String (upic::VocoderCore::kHop) + " per frame until"
                     " tailComplete " + juce::String ((upic::VocoderCore::kPrime / upic::VocoderCore::kHop) * upic::VocoderCore::kHop)
                   + " clears kPrime " + juce::String (upic::VocoderCore::kPrime) + " at :464. The control's"
                     " first non-silent sample is " + juce::String (onCtl) + ". Written at block "
                   + juce::String (flipAt) + " the switch resets the voice at sample "
                   + juce::String (blk * flipAt) + " and that run's onset is " + juce::String (onSw)
                   + "; written at block " + juce::String (lateAt) + " the onset is " + juce::String (onLate)
                   + ". The earlier write's onset sits exactly " + juce::String (blk) + " samples before the"
                     " later one's, and the"
                     " first sample differing from the control is " + juce::String (fd) + " in the first pair"
                     " and " + juce::String (fdLate) + " in the second - the reset voice is still silent at"
                     " the moment the control becomes audible, which is a silence restarting, not a queue"
                     " draining. The same run with the write aimed at the value already applied differs"
                     " nowhere (first differing index " + juce::String (firstDiff (control, sameWrite))
                   + " over " + juce::String (total) + ")");

        check (firstDiff (control, sameWrite) == -1 && pkCtl > 0.01f,
               "U25 writing the same mode again costs nothing, because the clear hangs off the change not the value",
               juce::String (total) + " samples bit-identical when the atomic is written with the value the"
                   + " engine already applied - the comparison at :280 is against samplePitchModeApplied, so"
                     " a knob set and left alone pays no re-anchor. Occupancy through that run: "
                   + joined (occSame));

        check (occPrep.size() == (size_t) blocks && occPrep[(size_t) flipAt] == 0
                   && occCtl[(size_t) flipAt] == 1 && occPrep[(size_t) (flipAt + 1)] == 1
                   && firstDiff (control, prepared) > blk * flipAt
                   && onset (prepared) == blk * flipAt + K && onset (preparedLate) == blk * lateAt + K,
               "U25 preparing the engine empties the sample pool, so a device change re-anchors every voice",
               juce::String ("prepare() on the SAME rate and block size, read after the write and before the"
                             " render: the")
                   + " control's occupancy is " + joined (occCtl) + " and this run's is " + joined (occPrep)
                   + ", so the slot is gone at the block where prepare() ran and back at the next (:30 clears"
                     " all five pools, :1207 acquires again). A mode switch is invisible in the same vector -"
                   + " it reads " + joined (occFlip) + " - because that clear happens inside render, so the"
                   + " pool has already re-filled by the time anything can look. The sound is the same priming"
                   + " silence as the mode switch, for the same reason: prepare() at block "
                   + juce::String (flipAt) + " leaves the voice silent until sample " + juce::String (onset (prepared))
                   + " (= " + juce::String (blk * flipAt) + " + K, K being " + juce::String (K) + ") while the"
                     " control was audible from " + juce::String (onCtl) + ", so they first differ at "
                   + juce::String (firstDiff (control, prepared)) + " (max " + juce::String (tailDiff (control, prepared, blk * flipAt), 6)
                   + ", peak " + juce::String (peakOf (prepared), 4) + "); prepare() a block earlier onsets at "
                   + juce::String (onset (preparedLate)) + " against a reset at " + juce::String (blk * lateAt)
                   + " and still differs at " + juce::String (firstDiff (control, preparedLate))
                   + " - the engine-side twin of U23's finding that preparing the device throws the master's"
                     " ramp away");
    }

    // --- U26: an oversized block is a SKIPPED block, not a silent one ---------------------------------------
    // The comment at UpicEngine.cpp:250-252 tells a host that breaking the documented block limit "gets
    // silence for the oversized request instead of an allocation". The guard at :253 returns before the mix
    // is cleared at :254, before the routed check at :263-266, before the pitch-mode application at
    // :272-284 and before the per-sample loop at :1288-1357 - and it writes neither `left` nor `right`. So
    // the caller keeps whatever was in its buffer: silence is a property of the CALLER, not of render().
    // U14 wrote it up as silence (BACKLOG.md:3393-3398) because the buffer in gate78's fixture happened to be
    // zeroed, and nothing has ever been built to show the difference. No in-app call site can, either: all
    // four of them clear their target first (MainComponentAudio.cpp:1111-1112, :1192-1193, :634-635) and the
    // host's own channels are cleared at :600-602, so the promise is discharged by convention among callers
    // rather than by the callee. The ceiling is also not the size prepared for - prepare() sizes scratch to
    // jmax (blockSize, kMaxBlockSize) at :39 with kMaxBlockSize = 8192 (UpicEngine.h:43), and a smaller
    // blockSize never shrinks it, so an engine prepared for 512 accepts 8,192 samples and refuses 8,193.
    {
        const int blk = 512, blocks = 9, flipAt = 3, total = blk * blocks;
        const int lim = UpicEngine::kMaxBlockSize;   // 8192, read off the class rather than from `blk`
        const int over = lim + 1;                    // 8193, the first width the guard refuses
        const float sentinel = 0.25f;                // a value no render of this fixture can produce
        auto page0 = [] (int pinned) {
            upic::Page pg; pg.durationSec = 8.0;
            upic::Arc a; a.id = 1; a.mode = 1; a.sampleId = 1; a.refFreq = 220.0;
            a.pitchMode = pinned; a.intensity = 1.0f;
            a.points = { { 0.0, 330.0 }, { 8.0, 330.0 } };
            pg.arcs.push_back (a);
            return pg;
        };
        upic::Envelope flat; flat.presetFlat();
        std::vector<upic::Envelope> envs { flat };
        auto waves = upic::defaultWaveforms();
        std::vector<upic::SampleSlot> slots { sineSlot (220.0) };

        auto firstDiff = [total] (const std::vector<float>& x, const std::vector<float>& y) {
            for (int i = 0; i < total; ++i) if (x[(size_t) i] != y[(size_t) i]) return i;
            return -1;
        };
        auto tailDiff = [total] (const std::vector<float>& x, const std::vector<float>& y, int from) {
            double m = 0.0;
            for (int i = from; i < total; ++i) m = juce::jmax (m, (double) std::abs (x[(size_t) i] - y[(size_t) i]));
            return m;
        };
        auto peakOf = [] (const std::vector<float>& b) {
            float p = 0.0f; for (float v : b) p = juce::jmax (p, std::abs (v)); return p;
        };
        auto onset = [total] (const std::vector<float>& b) {
            for (int i = 0; i < total; ++i) if (b[(size_t) i] != 0.0f) return i;
            return -1;
        };
        // "It rendered the whole request" measured across the LAST block rather than on the final sample, so
        // the claim does not rest on one float landing away from a zero of the material.
        auto tailPeak = [blk] (const std::vector<float>& b) {
            float p = 0.0f;
            for (int i = (int) b.size() - blk; i < (int) b.size(); ++i) p = juce::jmax (p, std::abs (b[(size_t) i]));
            return p;
        };
        auto sentinels = [over, sentinel] (const std::vector<float>& b) {
            int k = 0; for (int i = 0; i < over; ++i) if (b[(size_t) i] == sentinel) ++k; return k;
        };
        const int K = upic::VocoderCore::kFftSize
                    + (upic::VocoderCore::kPrime / upic::VocoderCore::kHop) * upic::VocoderCore::kHop - 1;

        // Nine 512-sample windows at playheads 0..8. `writeAt` is the block whose top the GLOBAL sample pitch
        // mode is moved in - the same event U25 measures, written before that block renders. `oversAt` is a
        // window replaced by one oversized call, `skipAt` a window nobody renders at all. The oversized call
        // writes into its own sentinel buffer so `total` stays nine 512-blocks and both onsets remain inside
        // it: with eight blocks the refused run's onset would fall past the end and the row would be vacuous.
        auto runSeries = [&] (int pinned, int newMode, int writeAt, int oversAt, int skipAt,
                              std::vector<float>& big) {
            std::vector<float> out ((size_t) total, 0.0f);
            big.assign ((size_t) over, sentinel);
            UpicEngine e; e.prepare ((double) sr, blk); e.setOverloadGuardEnabled (false);
            for (int b = 0; b < blocks; ++b)
            {
                const double ph = (double) (b * blk) / (double) sr;
                if (b == writeAt) e.setSamplePitchMode (newMode);
                if (b == oversAt)
                {
                    e.render (page0 (pinned), ph, waves, envs, slots, big.data(), nullptr, over, 1.0f);
                    continue;
                }
                if (b == skipAt) continue;
                e.render (page0 (pinned), ph, waves, envs, slots, out.data() + (size_t) b * blk,
                          nullptr, blk, 1.0f);
            }
            return out;
        };

        // A page that is demonstrably sounding, then asked for one sample more than it may have.
        std::vector<float> warm ((size_t) blk, 0.0f);
        std::vector<float> big1 ((size_t) over, sentinel);
        {
            UpicEngine e; e.prepare ((double) sr, blk); e.setOverloadGuardEnabled (false);
            e.render (page0 (0), 0.0, waves, envs, slots, warm.data(), nullptr, blk, 1.0f);
            e.render (page0 (0), (double) blk / (double) sr, waves, envs, slots, big1.data(), nullptr,
                      over, 1.0f);
        }
        const double pkWarm = peakOf (warm);
        const int kept1 = sentinels (big1);
        check (kept1 == over && pkWarm > 0.01,
               "U26 an oversized block is refused before anything is written, so the caller keeps its own buffer",
               "the same page peaks " + juce::String (pkWarm, 4) + " across its first " + juce::String (blk)
                   + " samples, so this is a sounding arc being skipped and not a silent one. The next call"
                     " asked for " + juce::String (over) + " samples - one wider than the engine's own limit"
                     " of " + juce::String (lim) + " - and " + juce::String (kept1) + " of those "
                   + juce::String (over) + " slots still hold the " + juce::String (sentinel, 2)
                   + " the fixture wrote. render() returned at :253 without clearing the mix at :254 and"
                     " without touching the caller's pointer at all, so what a host hears in that window is"
                     " whatever its buffer already contained. The comment at :250-252 promises silence; a"
                     " caller that cleared first hears silence, and that is the only reason the app has"
                     " never heard anything else.");

        // The same boundary from the other side: exactly the limit is accepted, by an engine that was told
        // sixteen times fewer samples than that.
        std::vector<float> wide ((size_t) lim, 0.0f);
        {
            UpicEngine e; e.prepare ((double) sr, blk); e.setOverloadGuardEnabled (false);
            e.render (page0 (0), 0.0, waves, envs, slots, wide.data(), nullptr, lim, 1.0f);
        }
        const double pkWide = peakOf (wide), tpWide = tailPeak (wide);
        std::vector<float> big2 ((size_t) over, sentinel);
        {
            UpicEngine e; e.prepare ((double) sr, blk); e.setOverloadGuardEnabled (false);
            e.render (page0 (0), 0.0, waves, envs, slots, big2.data(), nullptr, over, 1.0f);
        }
        const int kept2 = sentinels (big2);
        check (pkWide > 0.01 && tpWide > 0.01 && kept2 == over,
               "U26 the block limit is the constant, not the block size you prepared for",
               "prepared for " + juce::String (blk) + " samples, the engine took a call of "
                   + juce::String (lim) + " and made sound across the whole of it: peak "
                   + juce::String (pkWide, 4) + " overall against " + juce::String (tpWide, 4) + " across the"
                   + " final " + juce::String (blk) + ", so it did not stop short at the prepared size. One"
                     " sample wider - " + juce::String (over) + " - and all " + juce::String (kept2)
                   + " sentinel samples survive. The step is UpicEngine::kMaxBlockSize at UpicEngine.h:43,"
                     " reached through prepare()'s jmax (blockSize, kMaxBlockSize) at :39, which a smaller"
                     " blockSize never lowers - the ceiling is the larger of the two, so a caller that was"
                     " told to expect a bigger block lifts it above the documented limit, which no row"
                     " here asks.");

        // U25 read this write as landing "at the next block". It lands at the next block that FITS.
        std::vector<float> bigC, bigP;
        const auto ctl3 = runSeries (2, 1, flipAt, -1, -1, bigC);
        const auto per3 = runSeries (2, 1, flipAt, flipAt, -1, bigP);
        const int onCtl3 = onset (ctl3), onPer3 = onset (per3), fd3 = firstDiff (ctl3, per3);
        const int kept3 = sentinels (bigP);
        check (onCtl3 == blk * flipAt + K && onPer3 == blk * (flipAt + 1) + K
                   && fd3 == blk * flipAt + K,
               "U26 a refused block does not apply a pending pitch-mode change, so the reset waits for a block that fits",
               "the oversized call at block " + juce::String (flipAt) + " held the mode change up by one"
                 " block, because :253 returns before the atomic is read at :279 and before the pool is"
                   " released at :283. The control's first sounding sample is " + juce::String (onCtl3)
                   + " = " + juce::String (blk) + " x " + juce::String (flipAt) + " + " + juce::String (K)
                   + "; the refused run's is " + juce::String (onPer3) + " = " + juce::String (blk) + " x "
                   + juce::String (flipAt + 1) + " + " + juce::String (K) + ". The two first differ at "
                   + juce::String (fd3) + " - the control's own onset, at which the other run is still inside"
                     " its priming silence. " + juce::String (kept3) + " of " + juce::String (over)
                   + " sentinel samples survived the refused call, so the delay is not a partial render.");

        // Three runs of the same nine playheads: all of them, one refused window, one window never asked for.
        std::vector<float> bigA, bigB, bigE;
        const auto all4 = runSeries (0, 0, -1, -1, -1, bigA);
        const auto ref4 = runSeries (0, 0, -1, flipAt, -1, bigB);
        const auto skip4 = runSeries (0, 0, -1, -1, flipAt, bigE);
        const int fdBE = firstDiff (ref4, skip4);
        const int fdAB = firstDiff (all4, ref4);
        const double dLag = tailDiff (all4, ref4, blk * 4);
        const int kept4 = sentinels (bigB);
        check (fdBE == -1 && fdAB >= blk * 3 && fdAB < blk * 4 && dLag > 1.0e-3,
               "U26 a refusal is a skipped block, not a silent one, because no position advances",
               "mode 0 advances v.pos at :1351 inside the per-sample loop, and a refused call never reaches"
                 " the loop, so the engine cannot tell a refusal from a block nobody asked for: "
                   + juce::String (total) + " samples in the refused run and in the run that skipped"
                     " window " + juce::String (flipAt) + " outright, none differs - firstDiff answers "
                   + juce::String (fdBE) + ", its not-found sentinel. Rendering window "
                   + juce::String (flipAt) + " instead of refusing it parts the two at sample "
                   + juce::String (fdAB) + ", inside the " + juce::String (blk * 3) + " to "
                   + juce::String (blk * 4) + " window that was lost, and the two never meet again: the tail"
                     " past sample " + juce::String (blk * 4) + " differs by " + juce::String (dLag, 6)
                   + ", because the material position only moved in the calls that ran while the host's"
                     " playhead moved on. " + juce::String (kept4) + " of " + juce::String (over)
                   + " sentinel samples survived the refused call.");
    }

    // --- U27: the routed ceiling, and the limit that follows the largest block ever prepared -----------------
    // U26 reasoned that the routed path shares the mono block limit and never measured it, and left open whether
    // the app ever prepares above 8,192 (BACKLOG.md, U26's leftover list). Both are measured here on a channel
    // bank. prepare() takes n = jmax (blockSize, kMaxBlockSize) at UpicEngine.cpp:39 and resizes scratch and
    // chanBuf UP only (:41, :49), so the ceiling a call is judged against is the largest block the engine has
    // ever been prepared for - and the app's only prepare site (MainComponentAudio.cpp:472) feeds it the host's
    // own samplesPerBlockExpected. The routed guard at :266 asks for kChannelBuckets * numSamples against a
    // buffer of kChannelBuckets * n, so no call that passed :253 can fail it: the refusal comes from the mono
    // guard one line earlier and every buffer - the two mono pointers included - keeps its own samples.
    // buildChannelMix numbers buckets from 1 in bank order (Channel.h:113) and an arc is matched by channel ID
    // (UpicEngine.cpp:418-421), so a bank of four fills outputs 0..3 and outputs 4 and 5 are offered with no
    // bucket behind them. The app hands ONE array to render() in two roles - outputs[0] as left, outputs[1] as
    // right and outputs.data() as routedOutputs (MainComponentAudio.cpp:1400-1407) - reproduced here so these
    // rows describe the layout the plugin actually negotiates rather than a tidier one.
    {
        const int lim = UpicEngine::kMaxBlockSize;      // 8192, read off the class
        const int over = lim + 1;                       // 8193, the first width the guard refuses
        const int big = 2 * lim;                        // 16384, a block a host may well negotiate
        const int bigOver = big + 1;                    // 16385
        const int blk = 512, tail = 512, kBuses = 6;    // prepared block, tail window, offered outputs
        const float sentinel = 0.25f;                   // a value no render of this fixture can produce
        upic::Envelope flat; flat.presetFlat();
        std::vector<upic::Envelope> envs { flat };
        auto waves = upic::defaultWaveforms();
        std::vector<upic::SampleSlot> slots { sineSlot (220.0) };
        auto bank4 = [] {
            std::vector<upic::Channel> ch;
            for (int id : { 4, 7, 9, 11 }) {
                upic::Channel c; c.id = id; c.name = "C" + juce::String (id); c.gain = 1.0f;
                ch.push_back (c);
            }
            return ch;
        };
        const auto mix = upic::buildChannelMix (bank4 ());
        auto page4 = [] {
            upic::Page pg; pg.durationSec = 2.0;
            int id = 900;
            for (int ch : { 4, 7, 9, 11 }) {
                upic::Arc a; a.id = id; a.mode = 1; a.sampleId = 1; a.refFreq = 220.0; a.intensity = 1.0f;
                a.channelId = ch; a.points = { { 0.0, 220.0 }, { 2.0, 220.0 } };
                pg.arcs.push_back (a);
                ++id;
            }
            return pg;
        };
        const upic::Page pg = page4 ();
        auto peak = [] (const std::vector<float>& b) {
            float p = 0.0f; for (float v : b) p = juce::jmax (p, std::abs (v)); return p;
        };
        // "the call ran all the way to its end" measured across the last window rather than on one float.
        auto tailPeak = [tail] (const std::vector<float>& b) {
            float p = 0.0f;
            for (int i = (int) b.size () - tail; i < (int) b.size (); ++i) p = juce::jmax (p, std::abs (b[(size_t) i]));
            return p;
        };
        auto kept = [sentinel] (const std::vector<float>& b) {
            int k = 0; for (float v : b) if (v == sentinel) ++k; return k;
        };
        auto keptAll = [&kept] (const std::vector<std::vector<float>>& o) {
            int k = 0; for (const auto& b : o) k += kept (b); return k;
        };
        auto maxOf = [&peak] (const std::vector<std::vector<float>>& o) {
            float p = 0.0f; for (const auto& b : o) p = juce::jmax (p, peak (b)); return p;
        };
        // One call, `width` samples wide, into six buffers filled with the sentinel. A single call starts at
        // zero, so these are channel bases rather than block pointers - the trap recorded at
        // SelfTestEngineContinuity.h:1175-1179 only bites across a loop of blocks.
        auto call = [&] (UpicEngine& e, int width, std::vector<std::vector<float>>& outs) {
            outs.assign ((size_t) kBuses, std::vector<float> ((size_t) width, sentinel));
            std::vector<float*> ptrs ((size_t) kBuses);
            for (int k = 0; k < kBuses; ++k) ptrs[(size_t) k] = outs[(size_t) k].data ();
            e.render (pg, 0.5, waves, envs, slots, ptrs[0], ptrs[1], width, 1.0f, 1.0, false,
                      nullptr, nullptr, nullptr, &mix, ptrs.data (), kBuses);
        };
        auto arm = [&] (UpicEngine& e, int prep) {
            e.prepare ((double) sr, prep);
            e.setOverloadGuardEnabled (false);
            e.setChannelFilter (-1);
        };
        std::vector<std::vector<float>> oAcc, oRef, oBig, oBigRef, oShrink, oShrinkRef;
        UpicEngine e1, e2, e3, e4, e5, e6;
        arm (e1, blk);   call (e1, lim, oAcc);
        arm (e2, blk);   call (e2, over, oRef);
        arm (e3, big);   call (e3, big, oBig);
        arm (e4, big);   call (e4, bigOver, oBigRef);
        arm (e5, big);   arm (e5, blk);   call (e5, big, oShrink);
        arm (e6, big);   arm (e6, blk);   call (e6, bigOver, oShrinkRef);

        check (peak (oAcc[0]) > 0.01f && peak (oAcc[2]) > 0.01f
               && kept (oAcc[4]) == lim && kept (oAcc[5]) == lim,
               "U27 a routed call fills the stems the mix has a bucket for and leaves the ones it does not",
               "U27 a routed call of " + juce::String (lim) + " samples on an engine prepared for "
                 + juce::String (blk) + ": output 0 (passed as left and as routedOutputs[0]) peaks "
                 + juce::String (peak (oAcc[0]), 4) + " and output 2 peaks " + juce::String (peak (oAcc[2]), 4)
                 + ", while the two outputs no bucket was built for keep " + juce::String (kept (oAcc[4]))
                 + " and " + juce::String (kept (oAcc[5])) + " of " + juce::String (lim)
                 + " sentinel samples - the other two bucketed stems peak "
                 + juce::String (peak (oAcc[1]), 4) + " and " + juce::String (peak (oAcc[3]), 4)
                 + ". Output 0 itself still reads " + juce::String (kept (oAcc[0])) + " sentinels of "
                 + juce::String (lim) + ": the write at UpicEngine.cpp:728 is an accumulation, so a sample"
                 " where the mix sums to exactly zero keeps the caller's value - which is why that count is"
                 " printed here and asserted nowhere.");

        check (keptAll (oRef) == kBuses * over,
               "U27 the routed path refuses an oversized block at the same width as the mono path, in every buffer at once",
               "U27 the same bank and page refused at " + juce::String (over) + " samples: "
                 + juce::String (keptAll (oRef)) + " of " + juce::String (kBuses * over)
                 + " sentinel samples survive across all six buffers and the widest peak in them is "
                 + juce::String (maxOf (oRef), 4) + ", the sentinel itself, so neither mono pointer nor any"
                 " stem was touched. The refusal is the block guard at UpicEngine.cpp:253: the routed guard"
                 " at :266 wants kChannelBuckets * numSamples against a buffer of kChannelBuckets * n, and a"
                 " block narrow enough to pass :253 is by construction narrow enough to pass it.");

        check (tailPeak (oBig[0]) > 0.01f && peak (oBig[2]) > 0.01f && keptAll (oBigRef) == kBuses * bigOver,
               "U27 the block limit is the largest block prepare has ever been given, not the constant in the header",
               "U27 prepared for " + juce::String (big) + " the engine takes " + juce::String (big)
                 + " samples - the last " + juce::String (tail) + " of output 0 peak "
                 + juce::String (tailPeak (oBig[0]), 4) + ", output 2 peaks " + juce::String (peak (oBig[2]), 4)
                 + " - and refuse one sample more and all " + juce::String (kBuses * bigOver)
                 + " sentinels stay (" + juce::String (keptAll (oBigRef)) + " counted). jmax (blockSize,"
                 " kMaxBlockSize) at UpicEngine.cpp:39 is the ceiling; the header's " + juce::String (lim)
                 + " is only its floor.");

        check (tailPeak (oShrink[0]) > 0.01f && keptAll (oShrinkRef) == kBuses * bigOver,
               "U27 preparing a smaller block does not lower the ceiling, because both pools only ever resize up",
               "U27 preparing " + juce::String (blk) + " after " + juce::String (big) + " leaves the ceiling"
                 " where it was: a call of " + juce::String (big) + " still runs to its end (tail peak "
                 + juce::String (tailPeak (oShrink[0]), 4) + ", output 2 peak " + juce::String (peak (oShrink[2]), 4)
                 + ") and " + juce::String (bigOver) + " still keeps all " + juce::String (kBuses * bigOver)
                 + " sentinels (" + juce::String (keptAll (oShrinkRef)) + " counted), because :41 and :49"
                 " resize up and never down. The app prepares once, from the host's own block size"
                 " (MainComponentAudio.cpp:472), so the largest block a session ever negotiates is the limit"
                 " for the rest of that engine's life.");
    }

    // --- U28: what the routed right channel carries, and what the bus count moves -----------------
    // U27's leftover list records that in the app's own layout the host's right channel IS a stem - one array is
    // handed to render() in three roles, outputs[0] as left, outputs[1] as right and outputs.data() as
    // routedOutputs (MainComponentAudio.cpp:1404, :1407) - and no row had said what lands there. routeToHost at
    // UpicEngine.cpp:665 is (routedOutputs != nullptr && routedChannelCount > 2), so TWO offered buses take the
    // mirror at :741-749 (the same float into both ears) while a third switches the right pointer to the stem
    // loop at :730-738, which writes one bucket's row scaled by that bucket's own weight and nothing else. The
    // loop runs output < routedChannelCount and :714 refuses to map a bucket past it, so a bus the layout has no
    // room for is summed into `left` at :725 instead of getting a bus; a bus with no bucket behind it is never
    // written at all (:732). The app clears every bus it offers each block (MainComponentAudio.cpp:634-635), so
    // its host hears silence in an unwritten bus; this caller does not clear, so the caller's own samples show.
    // All six bus pointers are wired on every call below and only the COUNT varies - the same thing the app's
    // scoreChannelCount does (:609) - so an unwritten bus here is the engine declining to write it, not a pointer
    // the caller withheld.
    {
        const int blk = 512, kBuses = 6;              // a width the block guard accepts, buses offered
        const float sentinel = 0.25f;                  // a value no render of this fixture can produce
        upic::Envelope flat; flat.presetFlat();
        std::vector<upic::Envelope> envs { flat };
        auto waves = upic::defaultWaveforms();
        std::vector<upic::SampleSlot> slots { sineSlot (220.0) };
        auto mixOf = [] (std::vector<int> ids) {
            std::vector<upic::Channel> ch;
            for (int id : ids) {
                upic::Channel c; c.id = id; c.name = "C" + juce::String (id); c.gain = 1.0f;
                ch.push_back (c);
            }
            return upic::buildChannelMix (ch);
        };
        auto pageOf = [] (const std::vector<int>& chs) {
            upic::Page pg; pg.durationSec = 2.0;
            int id = 940;
            for (int ch : chs) {
                upic::Arc a; a.id = id; a.mode = 1; a.sampleId = 1; a.refFreq = 220.0; a.intensity = 1.0f;
                a.channelId = ch; a.points = { { 0.0, 220.0 }, { 2.0, 220.0 } };
                pg.arcs.push_back (a);
                ++id;
            }
            return pg;
        };
        const auto mix4 = mixOf ({ 4, 7, 9, 11 });     // buckets 1, 2, 3, 4 in bank order (Channel.h:113)
        const auto mix1 = mixOf ({ 4 });               // one bucket, so outputs 1..5 have nothing behind them
        const upic::Page pAll = pageOf ({ 4, 7, 9, 11 });
        const upic::Page pTwo = pageOf ({ 7 });        // the bank's second channel alone, same arc parameters
        auto peak = [] (const std::vector<float>& b) {
            float p = 0.0f; for (float v : b) p = juce::jmax (p, std::abs (v)); return p;
        };
        auto kept = [sentinel] (const std::vector<float>& b) {
            int k = 0; for (float v : b) if (v == sentinel) ++k; return k;
        };
        auto firstDiff = [] (const std::vector<float>& x, const std::vector<float>& y) {
            const int m = (int) juce::jmin (x.size (), y.size ());
            for (int i = 0; i < m; ++i) if (x[(size_t) i] != y[(size_t) i]) return i;
            return -1;
        };
        auto diffCount = [] (const std::vector<float>& x, const std::vector<float>& y) {
            const int m = (int) juce::jmin (x.size (), y.size ());
            int k = 0; for (int i = 0; i < m; ++i) if (x[(size_t) i] != y[(size_t) i]) ++k;
            return k;
        };
        // One call over the full six-bus layout with `buses` negotiated. The engine sees every pointer and chooses
        // which to write, which is the only way :714, :725 and :732 can be told apart from a caller that never
        // offered the bus.
        auto call = [&] (UpicEngine& e, const upic::Page& pg, const std::vector<upic::ChannelMix>& mix,
                         int buses, std::vector<std::vector<float>>& outs) {
            outs.assign ((size_t) kBuses, std::vector<float> ((size_t) blk, sentinel));
            std::vector<float*> ptrs ((size_t) kBuses);
            for (int k = 0; k < kBuses; ++k) ptrs[(size_t) k] = outs[(size_t) k].data ();
            e.render (pg, 0.5, waves, envs, slots, ptrs[0], ptrs[1], blk, 1.0f, 1.0, false,
                      nullptr, nullptr, nullptr, &mix, ptrs.data (), buses);
        };
        auto arm = [&] (UpicEngine& e) {
            e.prepare ((double) sr, blk);
            e.setOverloadGuardEnabled (false);
            e.setChannelFilter (-1);
        };
        std::vector<std::vector<float>> o2, o6, oAll, oTwo, o3, o6b, oOne;
        UpicEngine e1, e2, e3, e4, e5, e6, e7;
        arm (e1); call (e1, pAll, mix4, 2, o2);
        arm (e2); call (e2, pAll, mix4, 6, o6);
        arm (e3); call (e3, pAll, mix4, 6, oAll);
        arm (e4); call (e4, pTwo, mix4, 6, oTwo);
        arm (e5); call (e5, pAll, mix4, 3, o3);
        arm (e6); call (e6, pAll, mix4, 6, o6b);
        arm (e7); call (e7, pAll, mix1, 6, oOne);

        check (firstDiff (o2[0], o2[1]) == -1 && peak (o2[0]) > 0.01f
               && firstDiff (o2[0], o6[0]) != -1 && firstDiff (o2[1], o6[1]) != -1
               && peak (o6[0]) < peak (o2[0]),
               "U28 two offered buses mirror the mix and a third stops mirroring it",
               "U28 the same four-channel bank and page through two buses: no sample of output 0 differs from"
                 " output 1 - " + juce::String (diffCount (o2[0], o2[1])) + " of " + juce::String (blk)
                 + " (firstDiff's not-found sentinel is "
                 + juce::String (firstDiff (o2[0], o2[1])) + ") and both peak "
                 + juce::String (peak (o2[0]), 4) + ", because routeToHost wants routedChannelCount > 2"
                 " (UpicEngine.cpp:665) and the mirror at :741-749 adds one float to both ears - that float"
                 " being the sum of every bucket (:744-746). Negotiate six buses and each pointer changes"
                 " against its own two-bus self: output 0 first differs at sample "
                 + juce::String (firstDiff (o2[0], o6[0])) + " (" + juce::String (diffCount (o2[0], o6[0]))
                 + " of " + juce::String (blk) + " samples), output 1 at "
                 + juce::String (firstDiff (o2[1], o6[1])) + ", and the left ear falls from "
                 + juce::String (peak (o2[0]), 4) + " to " + juce::String (peak (o6[0]), 4)
                 + " because :721-727 leaves it Main plus the first bucket and gives the rest their own buses."
                 " The two routed pointers still agree with each other here ("
                 + juce::String (diffCount (o6[0], o6[1])) + " of " + juce::String (blk)
                 + " differ) because every channel in this bank carries the same arc, so bucket 1 and bucket 2"
                 " are the same audio by construction - different quantities this fixture makes numerically"
                 " equal, which is why the next row proves the right bus is one channel by silencing the others"
                 " rather than by comparing it with the left. MainComponentAudio.cpp:609 pins standalone at two"
                 " buses, so a host that wants the stems is the only way this branch runs at all.");

        check (firstDiff (oAll[1], oTwo[1]) == -1 && peak (oAll[1]) > 0.01f
               && firstDiff (oAll[0], oTwo[0]) != -1,
               "U28 the host's right channel on a routed session is one channel's stem, not the show",
               "U28 six buses, four channels: silence every arc but the one on the bank's second channel and"
                 " output 1 does not change by a single bit - " + juce::String (diffCount (oAll[1], oTwo[1]))
                 + " of " + juce::String (blk) + " samples differ, peaks " + juce::String (peak (oAll[1]), 4)
                 + " against " + juce::String (peak (oTwo[1]), 4) + " - while output 0, the host's left ear,"
                 " parts at sample " + juce::String (firstDiff (oAll[0], oTwo[0])) + " ("
                 + juce::String (diffCount (oAll[0], oTwo[0])) + " samples differ, peaks "
                 + juce::String (peak (oAll[0]), 4) + " against " + juce::String (peak (oTwo[0]), 4) + ")."
                 " The stem loop at :730-738 writes routedOutputs[output] from that bucket's own row scaled by"
                 " that bucket's own weight, so what a host hears on its second output is one channel of the"
                 " bank, not a mix of them.");

        check (kept (o3[3]) == blk && firstDiff (o3[0], o6b[0]) != -1 && peak (o3[0]) > peak (o6b[0]),
               "U28 a bus the layout has no room for is summed into the left ear instead",
               "U28 four channels offered six pointers and three buses: the fourth bucket has no bus, so"
                 " output 3 keeps all " + juce::String (kept (o3[3])) + " of " + juce::String (blk)
                 + " sentinel samples while output 2 - the third bucket, which does fit - peaks "
                 + juce::String (peak (o3[2]), 4) + ". The same channel is audible in the host's left ear:"
                 " :714 declines to map it and :725 folds it into main, so left parts from the six-bus render at"
                 " sample " + juce::String (firstDiff (o3[0], o6b[0])) + " ("
                 + juce::String (diffCount (o3[0], o6b[0])) + " of " + juce::String (blk) + " samples differ)"
                 " and peaks " + juce::String (peak (o3[0]), 4) + " against " + juce::String (peak (o6b[0]), 4)
                 + ". How many buses a host negotiates changes what its stereo pair carries, not only what its"
                 " extra buses carry.");

        check (kept (oOne[1]) == blk && peak (oOne[0]) > 0.01f && kept (oOne[2]) == blk,
               "U28 a single-channel bank leaves the routed right channel entirely unwritten",
               "U28 a bank of one channel with six buses offered: output 0 peaks "
                 + juce::String (peak (oOne[0]), 4) + " and every one of outputs 1 through 5 keeps all "
                 + juce::String (kept (oOne[1])) + " sentinel samples (output 2 counted at "
                 + juce::String (kept (oOne[2])) + "), because an arc with no bucket carrying it is routed to"
                 " bucket 0 by :418-421, bucket 0 is summed into main at :721 and never into a stem, and the"
                 " stem loop skips a null source at :732. This caller never cleared its buffers, so the host's"
                 " right ear would hear its own previous block; the app clears each bus it offers every block"
                 " (MainComponentAudio.cpp:634-635), which is the only reason the same layout is silent there.");
    }

    // --- U29: the bus count is per call, the voices are per session ------------------------------------
    // U28 varied the negotiated bus count across engines. MainComponentAudio.cpp:598 reads outCh from an atomic
    // EVERY callback and :609 clamps it into scoreChannelCount, so a host can move the count between blocks of one
    // session - and nothing in the engine stores it: routedChannelCount is a defaulted parameter
    // (UpicEngine.h:198-208) with exactly four reads, :665, :714, :725 and :730, and the bucket rows are re-laid
    // out from this call's numSamples at :261 and cleared at :265-267. What DOES carry from block to block is the
    // arc's voice: prepare() releases every sample slot (:982), so the next call finds no slot at :1203 and
    // re-anchors through v.reset() (:1233, LivePitch.h:695-701, :127), while a slot that stays live keeps walking
    // on the varispeed branch (:1348-1353) rather than the granular one (:1314-1323). U30 corrected the last two of
    // these rows after gate92b: these arcs leave pitchMode at -1, so the unfrozen road never reached GrainCore at
    // all, and freeze does not pin the arc's x - renderSampleArc declares its own step at :1194 with no freeze
    // term, and the t at :1290 reads that one. What freeze does here is switch the pitch mode at :1192 and hold the
    // grain's start at :1321, a boundary 1,764 output samples away. Four rows, one engine each pair, same page,
    // same playhead, and the same conclusion: a first block cannot show a hold.
    {
        const int blk = 512, kBuses = 6;              // a width the block guard accepts, buses offered
        const float sentinel = 0.25f;                  // a value no render of this fixture can produce
        upic::Envelope flat; flat.presetFlat();
        std::vector<upic::Envelope> envs { flat };
        auto waves = upic::defaultWaveforms();
        std::vector<upic::SampleSlot> slots { sineSlot (220.0) };
        auto mixOf = [] (std::vector<int> ids) {
            std::vector<upic::Channel> ch;
            for (int id : ids) {
                upic::Channel c; c.id = id; c.name = "C" + juce::String (id); c.gain = 1.0f;
                ch.push_back (c);
            }
            return upic::buildChannelMix (ch);
        };
        auto pageOf = [] (const std::vector<int>& chs) {
            upic::Page pg; pg.durationSec = 2.0;
            int id = 980;
            for (int ch : chs) {
                upic::Arc a; a.id = id; a.mode = 1; a.sampleId = 1; a.refFreq = 220.0; a.intensity = 1.0f;
                a.channelId = ch; a.points = { { 0.0, 220.0 }, { 2.0, 220.0 } };
                pg.arcs.push_back (a);
                ++id;
            }
            return pg;
        };
        auto peak = [] (const std::vector<float>& b) {
            float p = 0.0f; for (float v : b) p = juce::jmax (p, std::abs (v)); return p;
        };
        auto kept = [sentinel] (const std::vector<float>& b) {
            int k = 0; for (float v : b) if (v == sentinel) ++k; return k;
        };
        auto firstDiff = [] (const std::vector<float>& x, const std::vector<float>& y) {
            const int m = (int) juce::jmin (x.size (), y.size ());
            for (int i = 0; i < m; ++i) if (x[(size_t) i] != y[(size_t) i]) return i;
            return -1;
        };
        auto diffCount = [] (const std::vector<float>& x, const std::vector<float>& y) {
            const int m = (int) juce::jmin (x.size (), y.size ());
            int k = 0; for (int i = 0; i < m; ++i) if (x[(size_t) i] != y[(size_t) i]) ++k;
            return k;
        };
        // how many of the offered buses disagree at all - the unit a "nothing carried over" claim needs, since
        // comparing one pointer would leave the other five untested.
        auto diffPointers = [&firstDiff] (const std::vector<std::vector<float>>& x,
                                          const std::vector<std::vector<float>>& y, int buses) {
            int d = 0;
            for (int k = 0; k < buses; ++k) if (firstDiff (x[(size_t) k], y[(size_t) k]) != -1) ++d;
            return d;
        };
        // Every bus pointer is wired on every call and only `buses` varies, as in U28. `freeze` is the twelfth
        // argument; the buffers are re-filled with the sentinel before each call so a survivor count means
        // "nothing landed here in THIS block".
        auto call = [&waves, &envs, &slots, blk, kBuses, sentinel] (
                UpicEngine& e, const upic::Page& pg, const std::vector<upic::ChannelMix>& mix,
                int buses, std::vector<std::vector<float>>& outs, bool freeze) {
            outs.assign ((size_t) kBuses, std::vector<float> ((size_t) blk, sentinel));
            std::vector<float*> ptrs ((size_t) kBuses);
            for (int k = 0; k < kBuses; ++k) ptrs[(size_t) k] = outs[(size_t) k].data ();
            e.render (pg, 0.5, waves, envs, slots, ptrs[0], ptrs[1], blk, 1.0f, 1.0, freeze,
                      nullptr, nullptr, nullptr, &mix, ptrs.data (), buses);
        };
        auto arm = [sr, blk] (UpicEngine& e) {
            e.prepare ((double) sr, blk);
            e.setOverloadGuardEnabled (false);
            e.setChannelFilter (-1);
        };
        const auto mix4 = mixOf ({ 4, 7, 9, 11 });     // buckets 1..4 in bank order (Channel.h:113)
        const upic::Page pg = pageOf ({ 4, 7, 9, 11 });
        std::vector<std::vector<float>> a, b, c, d, f, g2, h, k, m, n;
        UpicEngine e1, e2, e3, e4, e5, e6;
        arm (e1); call (e1, pg, mix4, 6, a, false);    // row 1: first block on e1
        arm (e1); call (e1, pg, mix4, 6, b, false);    // row 1: same engine, re-armed
        arm (e2); call (e2, pg, mix4, 6, c, false);    // row 1: a different engine, same request
        arm (e3); call (e3, pg, mix4, 6, d, false);    // row 2: six buses
        arm (e3); call (e3, pg, mix4, 2, f, false);    // row 2: two, after re-arming
        arm (e4); call (e4, pg, mix4, 2, g2, false);   // row 2: a fresh engine at two
        arm (e5); call (e5, pg, mix4, 6, h, false);    // rows 3 and 4: the first block
        call (e5, pg, mix4, 6, k, false);              // row 3: the second, NO re-arm
        arm (e6); call (e6, pg, mix4, 6, m, true);     // row 4: frozen first block
        call (e6, pg, mix4, 6, n, true);               // row 4: frozen second block

        check (diffPointers (a, b, kBuses) == 0 && diffPointers (a, c, kBuses) == 0
               && peak (a[0]) > 0.01f && kept (a[5]) == blk,
               "U29 re-arming one engine reproduces a fresh engine's routed block bit for bit",
               "U29 the same engine armed twice through six buses: "
                 + juce::String (diffPointers (a, b, kBuses)) + " of " + juce::String (kBuses)
                 + " pointers differ at all, and a second engine armed the same way agrees on "
                 + juce::String (diffPointers (a, c, kBuses)) + " of " + juce::String (kBuses)
                 + " - because prepare() runs releaseSampleSlots() (:982), so sampleSlotFor at :1203 finds no slot"
                 " and v.reset() at :1233 re-anchors the voice, which zeroes the crossfade and both taps"
                 " (LivePitch.h:695-701, :127). acquireSampleSlot (:1013-1022) clears nothing when it recycles a"
                 " slot, unlike the phase-modulation pool (:1038) or the additive one (:1051), so the reset comes"
                 " from the id being released and not from the take. Output 0 peaks "
                 + juce::String (peak (a[0]), 4) + " and output 5 keeps " + juce::String (kept (a[5])) + " of "
                 + juce::String (blk) + " sentinel samples - the bus with no bucket behind it, skipped at :732 -"
                 " so what reproduces is a rendered block, not an unwritten one.");

        check (firstDiff (f[0], f[1]) == -1 && firstDiff (f[0], g2[0]) == -1
               && diffCount (d[1], f[1]) > 0 && peak (f[0]) > peak (d[1]),
               "U29 a host that widens to six buses and shrinks back to two gets the mirror again, not a hybrid",
               "U29 six buses then two on one engine: the six-bus block left " + juce::String (peak (d[1]), 4)
                 + " on output 1 (one bucket's own stem, :730-738) and the block after it, re-armed and negotiated"
                 " at two, puts " + juce::String (peak (f[0]), 4) + " there - " + juce::String (diffCount (d[1], f[1]))
                 + " of " + juce::String (blk) + " samples differ - and that pointer now agrees with output 0 to the"
                 " bit (" + juce::String (diffCount (f[0], f[1])) + " of " + juce::String (blk)
                 + " differ), because routeToHost at :665 is computed from THIS call's count and the engine keeps no"
                 " copy of it: routedChannelCount is a defaulted parameter (UpicEngine.h:208) read at :665, :714,"
                 " :725 and :730 and nowhere else. It is also identical to a fresh engine asked for two buses ("
                 + juce::String (diffPointers (f, g2, kBuses)) + " of " + juce::String (kBuses)
                 + " pointers differ, outputs 2 through 5 holding their sentinels in both), which answers what U28"
                 " left open about a host whose layout shrinks mid-session: it gets the mirror back, not a hybrid of"
                 " the two layouts.");

        check (firstDiff (h[0], k[0]) != -1 && firstDiff (h[0], a[0]) == -1 && peak (k[0]) > 0.01f,
               "U29 the routed block that follows another is not a repeat, because the voice's read position walks every sample",
               "U29 one armed engine asked the same question twice, with no re-arm between: the second block differs"
                 " from the first at sample " + juce::String (firstDiff (h[0], k[0])) + " ("
                 + juce::String (diffCount (h[0], k[0])) + " of " + juce::String (blk) + " samples), peaks "
                 + juce::String (peak (h[0]), 4) + " against " + juce::String (peak (k[0]), 4)
                 + ", while the FIRST block of this engine is bit-identical to the first block of the engine in the"
                 " row above (" + juce::String (diffCount (h[0], a[0])) + " of " + juce::String (blk)
                 + " differ). The bus count is not what moved, and neither is a grain: this fixture's arcs leave"
                 " pitchMode at -1 (Arc.h:55), the tab is 0 (UpicEngine.h:406), so effectiveMode at :235 answers 0"
                 " and the loop takes the varispeed branch at :1348-1353, where v.pos advances by invSr * ratio for"
                 " every sample and wraps through std::fmod. A slot that is still live is found again by"
                 " sampleSlotFor (:1203) and nothing re-anchors it, so a repeated request is a LATER block of the"
                 " same note - which is why rows 1 and 2 re-arm before comparing anything. U30 measures the branch"
                 " each road is on, and the granular road at :1314-1323 moves the same way by GrainCore's taps.");


        check (firstDiff (m[0], n[0]) != -1 && firstDiff (m[0], h[0]) != -1 && firstDiff (m[0], h[0]) != 0
               && peak (n[0]) > 0.01f,
               "U29 freeze changes which read a sample arc uses before it holds the grain, and a first block hears the switch",
               "U29 the same two blocks asked for with freeze set: they differ at sample "
                 + juce::String (firstDiff (m[0], n[0])) + " (" + juce::String (diffCount (m[0], n[0])) + " of "
                 + juce::String (blk) + " samples, peaks " + juce::String (peak (m[0]), 4) + " against "
                 + juce::String (peak (n[0]), 4) + "), and the FIRST frozen block is not the first unfrozen one"
                 " either - they part at sample " + juce::String (firstDiff (m[0], h[0])) + " ("
                 + juce::String (diffCount (m[0], h[0])) + " of " + juce::String (blk) + " differ, both peaking "
                 + juce::String (peak (h[0]), 4) + "). What separates them is which read runs, not where the arc is"
                 " read: renderSampleArc declares its own step at :1194 as rate * invSr with no freeze term, and the"
                 " loop's t at :1290 is inside that function, so x walks under freeze exactly as it does without"
                 " it - the frozen step at :287 belongs to render() and drives the arc walk there. Freeze forces the"
                 " PITCH mode to 1 at :1192 while the unfrozen road stays on the tab's 0, so one block is read by"
                 " granular taps scaled by timeScale = abs(rate) * matDur / arcDur = 0.5 (:1200, :180) from an"
                 " anchor of progress * matDur (:1225) and the other by a varispeed position advancing at invSr *"
                 " ratio (:1351) - the same slot at the same level, which is what equal peaks mean here. The hold"
                 " rule cannot have said anything yet: advance (LivePitch.h:158) and advanceHold (:177) differ only"
                 " by q += hop * qScale inside u >= hop, and u ends a block of " + juce::String (blk) + " samples at"
                 " " + juce::String ((double) blk / (0.04 * (double) sr), 3) + " of the hop (kHopSec = 0.04 at"
                 " LivePitch.h:112, uStep = 1/sampleRate at :1268 and LivePitch.h:684), so the boundary this row"
                 " never reaches is output sample " + juce::String ((int) juce::roundToInt (0.04 * (double) sr))
                 + ". U30's rows put both roads on the same branch and measure the hold where it actually lands.");

    }

    // --- U30: what freeze changes on a sample arc, and where it is first heard ---------------------
    // U29's last two rows credited freeze with pinning the arc's x, because UpicEngine.cpp:287 says
    // `step = freeze ? 0.0 : rate * invSr`. That step is local to render() and drives the arc WALK there;
    // renderSampleArc declares its own at :1194 (`rate * invSr`, no freeze term) and the per-sample read at :1290
    // is inside that function, so x keeps walking under freeze. What freeze does change inside renderSampleArc is
    // three things: the pitch mode is forced to 1 at :1192, the grain size comes from scrubGrainMs at :1279, and
    // advanceHold replaces advance at :1321. The mode being overridden is the arc's PITCH mode, not its source
    // mode: Arc::pitchMode defaults to -1 = follow the tab (Arc.h:55), effectiveMode returns the tab for such an
    // arc (:233-236), and the tab defaults to 0 = varispeed (UpicEngine.h:406, applied at :407). Every fixture in
    // this file sets a.mode = 1, which is the SOURCE field (Arc.h:41), and never sets pitchMode - so every
    // unfrozen block this file has rendered for a sample arc took the else branch at :1348-1353 and never touched
    // GrainCore. Four rows: which branch a render lands on (1), whether x moves under freeze (2), whether the
    // override outranks an author's own pin (3), and where the hold is first audible (4).
    {
        const int blk = 512, kBuses = 6;
        const float sentinel = 0.25f;
        upic::Envelope flat; flat.presetFlat();
        std::vector<upic::Envelope> envs { flat };
        auto waves = upic::defaultWaveforms();
        std::vector<upic::SampleSlot> slots { sineSlot (220.0) };   // one second of 220 Hz, refFreq 220
        std::vector<upic::Channel> ch;
        for (int id : { 4, 7, 9, 11 }) {
            upic::Channel c; c.id = id; c.name = "C" + juce::String (id); c.gain = 1.0f;
            ch.push_back (c);
        }
        auto mix4 = upic::buildChannelMix (ch);
        // one arc per channel, all four the same: `slope` decides whether the drawn pitch moves with x, and
        // `pitch` is the arc's own pitch mode (-1 = inherit the tab, which is what every other fixture here uses).
        auto page = [] (double hiFreq, int pitch) {
            upic::Page pg; pg.durationSec = 2.0;
            int id = 960;
            for (int chan : { 4, 7, 9, 11 }) {
                upic::Arc a; a.id = id; a.mode = 1; a.sampleId = 1; a.refFreq = 220.0; a.intensity = 1.0f;
                a.channelId = chan; a.pitchMode = pitch;
                a.points = { { 0.0, 220.0 }, { 2.0, hiFreq } };
                pg.arcs.push_back (a);
                ++id;
            }
            return pg;
        };
        auto peak = [] (const std::vector<float>& b) {
            float p = 0.0f; for (float v : b) p = juce::jmax (p, std::abs (v)); return p;
        };
        auto kept = [sentinel] (const std::vector<float>& b) {
            int k = 0; for (float v : b) if (v == sentinel) ++k; return k;
        };
        auto firstDiff = [] (const std::vector<float>& x, const std::vector<float>& y) {
            const int m = (int) juce::jmin (x.size (), y.size ());
            for (int i = 0; i < m; ++i) if (x[(size_t) i] != y[(size_t) i]) return i;
            return -1;
        };
        auto diffCount = [] (const std::vector<float>& x, const std::vector<float>& y) {
            const int m = (int) juce::jmin (x.size (), y.size ());
            int k = 0; for (int i = 0; i < m; ++i) if (x[(size_t) i] != y[(size_t) i]) ++k;
            return k;
        };
        auto diffPointers = [&firstDiff] (const std::vector<std::vector<float>>& x,
                                          const std::vector<std::vector<float>>& y, int buses) {
            int d = 0;
            for (int k = 0; k < buses; ++k) if (firstDiff (x[(size_t) k], y[(size_t) k]) != -1) ++d;
            return d;
        };
        // `mode` is the tab's pitch mode, written before the first render so the mode change at :279-284 lands on
        // an engine whose slots prepare() has already released.
        auto arm = [sr, blk] (UpicEngine& e, int mode) {
            e.prepare ((double) sr, blk);
            e.setOverloadGuardEnabled (false);
            e.setChannelFilter (-1);
            e.setSamplePitchMode (mode);
        };
        auto call = [&waves, &envs, &slots, &mix4, blk, kBuses, sentinel] (
                UpicEngine& e, const upic::Page& pg, std::vector<std::vector<float>>& outs,
                double playhead, bool freeze) {
            outs.assign ((size_t) kBuses, std::vector<float> ((size_t) blk, sentinel));
            std::vector<float*> ptrs ((size_t) kBuses);
            for (int k = 0; k < kBuses; ++k) ptrs[(size_t) k] = outs[(size_t) k].data ();
            e.render (pg, playhead, waves, envs, slots, ptrs[0], ptrs[1], blk, 1.0f, 1.0, freeze,
                      nullptr, nullptr, nullptr, &mix4, ptrs.data (), kBuses);
        };
        const upic::Page flatArc = page (220.0, -1);      // drawn flat: the pitch does not depend on x
        const upic::Page slope = page (880.0, -1);        // 220 -> 880 across the page: it very much does
        const upic::Page pinned = page (220.0, 0);        // the author pins varispeed with pitchMode = 0
        std::vector<std::vector<float>> vz0, fz0, gr1, sf, su, late, p0f, p0u, inhF;
        std::vector<std::vector<float>> rb1, rb2, rb3, rb4, rf1, rf2, rf3, rf4;
        UpicEngine e1, e2, e3, e4, e5, e6, e7, e8;
        arm (e1, 0); call (e1, flatArc, vz0, 0.5, false);        // row 1: the tab's varispeed branch
        arm (e2, 0); call (e2, flatArc, fz0, 0.5, true);          // row 1: frozen, still tab 0 - :1192 switches
        arm (e3, 1); call (e3, flatArc, gr1, 0.5, false);         // row 1: the granular branch asked for directly
        arm (e4, 1); call (e4, slope, sf, 0.5, true);             // row 2: sloped, granular, frozen
        arm (e5, 1); call (e5, slope, su, 0.5, false);            // row 2: the same, not frozen
        arm (e6, 1); call (e6, slope, late, 0.53, false);         // row 2: moved off the material's own period
        arm (e7, 0); call (e7, pinned, p0f, 0.5, true);           // row 3: pitchMode pinned to 0, frozen
        arm (e7, 0); call (e7, pinned, p0u, 0.5, false);          // row 3: same engine, re-armed, not frozen
        arm (e8, 0); call (e8, flatArc, inhF, 0.5, true);         // row 3: an inherited arc, frozen
        arm (e1, 1);                                              // row 4: two roads, one branch, four blocks
        call (e1, flatArc, rb1, 0.5, false);
        call (e1, flatArc, rb2, 0.5, false);
        call (e1, flatArc, rb3, 0.5, false);
        call (e1, flatArc, rb4, 0.5, false);
        arm (e2, 1);
        call (e2, flatArc, rf1, 0.5, true);
        call (e2, flatArc, rf2, 0.5, true);
        call (e2, flatArc, rf3, 0.5, true);
        call (e2, flatArc, rf4, 0.5, true);
        const int boundary = (int) juce::roundToInt (upic::GrainCore::kHopSec * (double) sr);

        check (firstDiff (fz0[0], gr1[0]) == -1 && firstDiff (vz0[0], gr1[0]) != -1
               && peak (gr1[0]) > 0.01f && kept (gr1[5]) == blk,
               "U30 freeze picks the granular branch for a first block, and a granular first block is the same audio frozen or not",
               "U30 three engines, the same flat arc, the same playhead: frozen on the tab's default 0 and unfrozen"
                 " on the tab set to 1 agree at sample " + juce::String (firstDiff (fz0[0], gr1[0])) + " (of "
                 + juce::String (blk) + " samples, " + juce::String (diffCount (fz0[0], gr1[0])) + " differ) while"
                 " the unfrozen default branch parts from the same pointer at sample "
                 + juce::String (firstDiff (vz0[0], gr1[0])) + " (" + juce::String (diffCount (vz0[0], gr1[0]))
                 + " of " + juce::String (blk) + "). Freeze never touched the x or the taps - it took the arc off"
                 " the branch the tab chose: :1192 assigns mode 1, and the branch the fixture is on without it is"
                 " :1348-1353, because pitchMode is -1 (Arc.h:55), effectiveMode answers the tab (:235) and the tab"
                 " defaults to 0 (UpicEngine.h:406). A first block on the granular branch is the same audio either"
                 " way because advance and advanceHold (LivePitch.h:158, :177) cannot part before the hop, and"
                 " scrubGrainMs and sampleGrainMs are both 40 ms (UpicEngine.h:409-410) so :1281 changes nothing."
                 " Output 0 peaks " + juce::String (peak (gr1[0]), 4) + " and output 5 keeps "
                 + juce::String (kept (gr1[5])) + " of " + juce::String (blk) + " sentinels.");

        check (firstDiff (sf[0], su[0]) == -1 && peak (su[0]) > 0.01f && firstDiff (su[0], late[0]) != -1,
               "U30 the sample arc's x keeps walking under freeze, so a sloped arc sounds the same frozen as not",
               "U30 an arc drawn 220 -> 880 over the page, both roads on the granular branch: the frozen block and"
                 " the unfrozen one differ at sample " + juce::String (firstDiff (sf[0], su[0])) + " ("
                 + juce::String (diffCount (sf[0], su[0])) + " of " + juce::String (blk) + " samples), peaks "
                 + juce::String (peak (sf[0]), 4) + " against " + juce::String (peak (su[0]), 4)
                 + ", while a different playhead moves the block - 0.5 against 0.53 differs at sample "
                 + juce::String (firstDiff (su[0], late[0])) + " (" + juce::String (diffCount (su[0], late[0]))
                 + " of " + juce::String (blk) + "). The x therefore is read at a different place in every sample"
                 " of a frozen block: the step the loop uses is declared inside renderSampleArc at :1194 as"
                 " rate * invSr with no freeze term, and :1290's t = playhead + n * step is in that function, so"
                 " the frozen step at :287 - which belongs to render() and drives the arc walk - never reaches it."
                 " On a pitch that walks with x a pinned x and a walking one could not sound the same; the"
                 " playhead does move the block, so the read is keyed to x, and freeze does not stop it.");

        check (firstDiff (p0f[0], p0u[0]) != -1 && diffPointers (p0f, inhF, kBuses) == 0
               && peak (p0f[0]) > 0.01f,
               "U30 freeze outranks the arc's own pitch mode, which is what a drawn arc inherits rather than chooses",
               "U30 an arc that PINS pitchMode = 0, so the author's choice is varispeed: frozen against unfrozen"
                 " differs at sample " + juce::String (firstDiff (p0f[0], p0u[0])) + " ("
                 + juce::String (diffCount (p0f[0], p0u[0])) + " of " + juce::String (blk) + "), and the same"
                 " frozen render of an arc that merely inherits the tab's 0 agrees with it on "
                 + juce::String (diffPointers (p0f, inhF, kBuses)) + " of " + juce::String (kBuses)
                 + " pointers, peaking " + juce::String (peak (p0f[0]), 4) + " - after the override the two arcs have"
                 " the same mode, the same anchor and the same taps, so they cannot be told apart. That is the"
                 " shape of :1192: `if (freeze) mode = 1` runs after effectiveMode (:233-236) has already read the"
                 " arc's own pitchMode (Arc.h:55) or the tab's (UpicEngine.h:406), so a page that says varispeed"
                 " plays granular while the transport is frozen and varispeed again the moment it is not. Nothing"
                 " in the app tells the user that: the freeze control is a transport flag.");

        check (firstDiff (rb1[0], rf1[0]) == -1 && firstDiff (rb3[0], rf3[0]) == -1
               && firstDiff (rb4[0], rf4[0]) != -1 && peak (rf4[0]) > 0.01f,
               "U30 freeze is heard at the grain boundary, three blocks into a session and nowhere before it",
               "U30 two engines, both on the granular branch, four consecutive blocks with no re-arm between them:"
                 " block 1 differs at sample " + juce::String (firstDiff (rb1[0], rf1[0])) + ", block 2 at "
                 + juce::String (firstDiff (rb2[0], rf2[0])) + ", block 3 at "
                 + juce::String (firstDiff (rb3[0], rf3[0])) + " and block 4 at "
                 + juce::String (firstDiff (rb4[0], rf4[0])) + " inside it ("
                 + juce::String (diffCount (rb4[0], rf4[0])) + " of " + juce::String (blk) + " samples, peaks "
                 + juce::String (peak (rb4[0]), 4) + " against " + juce::String (peak (rf4[0]), 4)
                 + "). That is where the hold lives: advance (LivePitch.h:158-172) and advanceHold (:177-188) are"
                 " the same four statements up to q += hop * qScale inside u >= hop, u grows by uStep = 1/sr per"
                 " sample (:1268, LivePitch.h:684) and hop is kHopSec = 0.04 (LivePitch.h:112), so the first"
                 " boundary is output sample " + juce::String (boundary) + " - the "
                 + juce::String (boundary - 3 * blk) + "th sample of block 4, which is the first block where the"
                 " rolling road's q has moved on by hop * qScale (qScale = timeScale = 0.5 at :1278, :180) and the"
                 " holding road's has not, so three blocks of a held grain sound exactly like three blocks of a"
                 " rolling one; the freeze is a promise about the fourth.");
    }
}

