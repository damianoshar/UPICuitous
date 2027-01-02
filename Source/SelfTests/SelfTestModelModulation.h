#pragma once

//==============================================================================
// The model's modulation checks (R8.2).
//
// The modulating arcs, the mixer channel model and the channel panel's commands.
//
// The checks are unchanged; the split only groups them by subsystem.
// SelfTestModel.cpp stays the one translation unit the Android source list
// names, so the split is header-only.

#include "../ExactValue.h"
#include <JuceHeader.h>
#include "SelfTest.h"
#include "SelfTestAccess.h"
#include "SelfTestPageAccess.h"
#include "../MainComponent.h"
#include "../AllocCounter.h"
#include "../LibraryRepository.h"
#include "../ArcCodec.h"
#include "../ArcGeometry.h"
#include "../GraphicalCurve.h"
#include "../PageCodec.h"
#include "../PerformanceCodec.h"
#include "../SieveCodec.h"
#include "../WaveformCodec.h"

#include <set>


//==============================================================================
// WP5: the independent modulating arcs. A drawn arc on the same page bends a
// carrier's pitch or its level; the relationship is resolved once per
// snapshot, cycles are refused, and the arcs themselves are untouched.
void upic::runModulationChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };
    auto l2 = [] (double hz) { return std::log2 (hz); };

    // the factor: +/- depth octaves between the contour's bounds
    {
        double n01 = -1.0;
        const double top = upic::modulationFactor (880.0, l2 (220.0), l2 (880.0), 0.5, &n01);
        check (std::abs (top - std::pow (2.0, 0.5)) < 1e-9 && std::abs (n01 - 1.0) < 1e-9,
               "modulation: the contour's top is +depth octaves",
               juce::String (top, 6));
        const double mid = upic::modulationFactor (std::sqrt (220.0 * 880.0),
                                                   l2 (220.0), l2 (880.0), 0.5);
        check (std::abs (mid - 1.0) < 1e-9, "modulation: the middle is no bend");
        const double low = upic::modulationFactor (220.0, l2 (220.0), l2 (880.0), 0.5, &n01);
        check (std::abs (low - std::pow (2.0, -0.5)) < 1e-9 && std::abs (n01) < 1e-9,
               "modulation: the contour's bottom is -depth octaves",
               juce::String (low, 6));
    }

    // the resolver points at the modulator and refuses cycles
    {
        upic::Page pg;
        upic::Arc car;
        car.id = 1; car.waveformId = 0; car.envelopeId = 0; car.intensity = 0.05f;
        car.points = { { 0.0, 440.0 }, { 2.0, 440.0 } };
        upic::Arc m;
        m.id = 2; m.waveformId = 0; m.envelopeId = 0; m.intensity = 0.05f;
        m.muted = true;   // heard only through the carrier in this test
        m.points = { { 0.0, 220.0 }, { 2.0, 880.0 } };
        pg.arcs = { car, m };
        pg.arcs[0].modulatorArcId = 2;
        pg.arcs[0].modArcDepth = 0.5;
        auto ov = pg.resolveArcOverrides();
        check (ov[0].modIndex == 1 && ov[0].modTarget == 0
               && std::abs (ov[0].modDepth - 0.5) < 1e-9
               && std::abs (ov[0].modLoLog2 - l2 (220.0)) < 1e-9
               && std::abs (ov[0].modHiLog2 - l2 (880.0)) < 1e-9,
               "modulation: the resolver points at the modulator");
        check (ov[1].modIndex == -1, "modulation: an arc with no modulator has none");

        pg.arcs[0].modulatorArcId = 1;
        check (pg.resolveArcOverrides()[0].modIndex == -1,
               "modulation: self-modulation is refused");

        pg.arcs[0].modulatorArcId = 2;
        pg.arcs[1].modulatorArcId = 1;
        const auto cyc = pg.resolveArcOverrides();
        check (cyc[0].modIndex == -1 && cyc[1].modIndex == -1,
               "modulation: a cycle is refused");
    }

    // the engine: the pitch target bends, the amplitude target trembles
    {
        upic::Page pg;
        pg.durationSec = 2.0;
        upic::Arc car;
        car.id = 1; car.waveformId = 0; car.envelopeId = 0; car.intensity = 0.05f;
        car.points = { { 0.0, 440.0 }, { 2.0, 440.0 } };
        upic::Arc m;
        m.id = 2; m.waveformId = 0; m.envelopeId = 0; m.intensity = 0.05f;
        m.muted = true;   // heard only through the carrier in this test
        m.points = { { 0.0, 220.0 }, { 2.0, 880.0 } };
        pg.arcs = { car, m };

        const auto waves = upic::defaultWaveforms();
        const auto envs = upic::defaultEnvelopes();
        const std::vector<upic::SampleSlot> slots;
        auto rmsAt = [&] (const upic::Page& p, double timeSec)
        {
            const auto ov = p.resolveArcOverrides();
            UpicEngine e;
            e.prepare (48000.0, 512);
            std::vector<float> l (1024, 0.0f), r (1024, 0.0f);
            e.render (p, timeSec, waves, envs, slots, l.data(), r.data(), 1024, 0.8f,
                      1.0, false, nullptr, nullptr, &ov);
            double s = 0.0;
            for (float v : l) s += (double) v * v;
            return std::sqrt (s / 1024.0);
        };

        const double base = rmsAt (pg, 0.0);
        pg.arcs[0].modulatorArcId = 2;
        pg.arcs[0].modArcDepth = 0.5;
        const double bent = rmsAt (pg, 0.0);
        check (std::abs (bent - base) > 1e-6,
               "modulation: the pitch target changes the render",
               juce::String (base, 5) + " -> " + juce::String (bent, 5));

        pg.arcs[0].modTarget = 1;
        pg.arcs[0].modArcDepth = 1.0;
        const double sil = rmsAt (pg, 0.0);      // the contour's bottom
        const double loud = rmsAt (pg, 1.9);     // the contour's top
        check (sil < base * 0.05 && loud > base * 0.5,
               "modulation: the amplitude target trembles with the contour",
               juce::String (sil, 5) + " vs " + juce::String (loud, 5));
    }

    // the keys travel; an old arc has no relationship
    {
        upic::Page pg;
        upic::Arc a;
        a.id = 1; a.points = { { 0.0, 220.0 }, { 1.0, 220.0 } };
        pg.arcs = { a };
        const auto plain = upic::pageToVar (pg);
        check (! plain.hasProperty ("mod"), "modulation: an arc without one writes no key");

        pg.arcs[0].modulatorArcId = 7;
        pg.arcs[0].modTarget = 1;
        pg.arcs[0].modArcDepth = 0.25;
        pg.arcs[0].modAlign = 1;
        const auto back = upic::pageFromVar (upic::pageToVar (pg));
        check (back.arcs[0].modulatorArcId == 7 && back.arcs[0].modTarget == 1
               && std::abs (back.arcs[0].modArcDepth - 0.25) < 1e-9
               && back.arcs[0].modAlign == 1,
               "modulation: the relationship travels with the arc");
    }

    // load sanitisation and the UI command
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        const juce::String json = R"({"currentPage":0,"pages":[{"duration":2.0,"arcs":[{"id":1,"waveformId":0,"envelopeId":0,"mod":2,"modArcDepth":0.25,"points":[{"t":0,"f":440},{"t":2,"f":440}]},{"id":2,"waveformId":0,"envelopeId":0,"points":[{"t":0,"f":220},{"t":2,"f":880}]}]}]})";
        check (mc.loadFromVar (juce::JSON::parse (json)), "modulation: the test piece loads");
        check (upic::selftest::arcModulator (mc, 1) == 2 && std::abs (upic::selftest::arcModDepth (mc, 1) - 0.25) < 1e-9,
               "modulation: the relationship survives the load");

        // the UI path: assign, undo, refuse a cycle
        SelfTestAccess::selectArcs (mc, { 1 });
        SelfTestAccess::modApply (mc, 2, 0, 0.5);
        check (upic::selftest::arcModulator (mc, 1) == 2 && upic::selftest::arcModTarget (mc, 1) == 0
               && std::abs (upic::selftest::arcModDepth (mc, 1) - 0.5) < 1e-9,
               "modulation: the panel assigns the modulator");
        mc.undo();
        check (upic::selftest::arcModulator (mc, 1) == 2,
               "modulation: the assignment is one undo step (back to the loaded value)");

        SelfTestAccess::selectArcs (mc, { 2 });
        SelfTestAccess::modApply (mc, 1, 0, 0.5);   // 1 -> 2 -> 1 would be a cycle
        check (upic::selftest::arcModulator (mc, 2) == -1,
               "modulation: the panel refuses a cycle");

        SelfTestAccess::selectArcs (mc, { 1 });
        SelfTestAccess::modApply (mc, 1, 0, 0.5);   // self
        check (upic::selftest::arcModulator (mc, 1) == 2,
               "modulation: the panel refuses self-modulation");

        const juce::String cycJson = R"({"currentPage":0,"pages":[{"duration":2.0,"arcs":[{"id":1,"waveformId":0,"envelopeId":0,"mod":2,"points":[{"t":0,"f":440},{"t":2,"f":440}]},{"id":2,"waveformId":0,"envelopeId":0,"mod":1,"points":[{"t":0,"f":220},{"t":2,"f":880}]}]}]})";
        auto mc2Holder = std::make_unique<MainComponent> (true);
        auto& mc2 = *mc2Holder;
        check (mc2.loadFromVar (juce::JSON::parse (cycJson))
               && upic::selftest::arcModulator (mc2, 1) == -1 && upic::selftest::arcModulator (mc2, 2) == -1,
               "modulation: a cyclic file is repaired on load");

        const juce::String missJson = R"({"currentPage":0,"pages":[{"duration":2.0,"arcs":[{"id":1,"waveformId":0,"envelopeId":0,"mod":99,"points":[{"t":0,"f":440},{"t":2,"f":440}]}]}]})";
        auto mc3Holder = std::make_unique<MainComponent> (true);
        auto& mc3 = *mc3Holder;
        check (mc3.loadFromVar (juce::JSON::parse (missJson))
               && upic::selftest::arcModulator (mc3, 1) == -1,
               "modulation: a missing modulator is dropped on load");
    }
}

//==============================================================================
// WP5 verification targets (review 2026-11-19): the modulation's meaning in
// nonlinear/stepped spaces, the stability of the arc references, and the
// absence of non-finite output at sharp contours and reverse playback.
void upic::runModulationSemanticsChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // 1. the factor scales the DRAWN frequency, before the space map
    {
        upic::Page pg;
        pg.spaceDefs[0].editable = true;
        pg.spaceDefs[0].points = { { 0.0f, (float) std::log2 (110.0) },
                                   { 1.0f, (float) std::log2 (1760.0) } };
        upic::Page::SpaceMap m = pg.spaceMap (0);
        upic::Arc a;
        a.points = { { 0.0, 440.0 }, { 1.0, 440.0 } };

        const double plain = UpicEngine::arcPitch (a, 0.5, m);
        const double bent = UpicEngine::arcPitch (a, 0.5, m, 2.0);
        // the factor is applied in the drawn domain: the table maps 880, it
        // is not an octave added after the table
        const double expected = std::exp2 (m.def->log2At (
            (float) ((std::log2 (880.0) - std::log2 (pg.pitchLo))
                     / (std::log2 (pg.pitchHi) - std::log2 (pg.pitchLo))),
            std::log2 (pg.pitchLo), std::log2 (pg.pitchHi)));
        check (std::abs (bent - expected) < 1e-6 && std::abs (bent - plain * 2.0) > 1e-6,
               "modulation: the factor bends the drawn pitch inside the table",
               juce::String (bent, 3) + " vs " + juce::String (expected, 3));

        // and a stepped space quantises the result, not the bend
        upic::Page sp;
        upic::Arc q;
        q.stepDivisions = 12;
        q.points = { { 0.0, 440.0 }, { 1.0, 440.0 } };
        const double stepped = UpicEngine::arcPitch (q, 0.5, sp.spaceMap (0), 1.5);
        const double steps = std::log2 (stepped / upic::kDefaultRefFreq) * 12.0;
        check (std::abs (steps - std::round (steps)) < 1e-6,
               "modulation: a stepped carrier quantises the modulated pitch",
               juce::String (steps, 4) + " steps");
    }

    // 2. the reference is the arc id; a deleted modulator is simply absent
    {
        upic::Page pg;
        upic::Arc car; car.id = 1; car.points = { { 0.0, 440.0 }, { 1.0, 440.0 } };
        upic::Arc mod; mod.id = 2; mod.points = { { 0.0, 220.0 }, { 1.0, 880.0 } };
        pg.arcs = { car, mod };
        pg.arcs[0].modulatorArcId = 2;
        check (pg.resolveArcOverrides()[0].modIndex == 1,
               "modulation: the relationship follows the arc id");

        // reordering the arcs keeps the id-based reference
        std::swap (pg.arcs[0], pg.arcs[1]);
        pg.arcs[1].modulatorArcId = 2;   // the carrier is now at index 1
        auto reordered = pg.resolveArcOverrides();
        check (reordered[1].modIndex == 0 && reordered[0].modIndex == -1,
               "modulation: reordering the page keeps the reference");

        // deleting the modulator drops the relationship, never indexes out
        pg.arcs.erase (pg.arcs.begin());
        const auto gone = pg.resolveArcOverrides();
        check (gone.size() == 1 && gone[0].modIndex == -1,
               "modulation: a deleted modulator leaves the carrier alone");

        // a duplicated carrier keeps its own relationship, a duplicate id is
        // repaired on load (the loader''s uniquify runs before this)
        upic::Page dup = pg;
        dup.arcs.push_back (dup.arcs[0]);
        const auto dupOv = dup.resolveArcOverrides();
        check (dupOv.size() == 2 && dupOv[0].modIndex == -1 && dupOv[1].modIndex == -1,
               "modulation: a duplicated carrier has no stale modulator");
    }

    // 3. sharp contours, reverse playback and extreme depths stay finite
    {
        upic::Page pg;
        pg.durationSec = 2.0;
        upic::Arc car; car.id = 1; car.waveformId = 0; car.envelopeId = 0;
        car.intensity = 0.2f; car.points = { { 0.0, 440.0 }, { 2.0, 440.0 } };
        upic::Arc mod; mod.id = 2; mod.waveformId = 0; mod.envelopeId = 0;
        mod.muted = true;
        // a sharp jump: 110 -> 1760 half way, twice
        mod.points = { { 0.0, 110.0 }, { 0.99, 110.0 }, { 1.0, 1760.0 },
                       { 1.01, 110.0 }, { 2.0, 1760.0 } };
        pg.arcs = { car, mod };
        pg.arcs[0].modulatorArcId = 2;
        pg.arcs[0].modArcDepth = 1.0;

        const auto waves = upic::defaultWaveforms();
        const auto envs = upic::defaultEnvelopes();
        const std::vector<upic::SampleSlot> slots;
        auto finite = [&] (double rate)
        {
            const auto ov = pg.resolveArcOverrides();
            UpicEngine e;
            e.prepare (48000.0, 512);
            std::vector<float> l (2048, 0.0f), r (2048, 0.0f);
            e.render (pg, 0.98, waves, envs, slots, l.data(), r.data(), 2048, 0.8f,
                      rate, false, nullptr, nullptr, &ov);
            for (float v : l) if (! std::isfinite (v)) return false;
            for (float v : r) if (! std::isfinite (v)) return false;
            return true;
        };
        check (finite (1.0), "modulation: a sharp contour stays finite forward");
        check (finite (-1.0), "modulation: a sharp contour stays finite in reverse");

        pg.arcs[0].modTarget = 1;
        check (finite (1.0), "modulation: the amplitude target stays finite");
    }
}
//==============================================================================
// WP6.1: the mixer channel MODEL (no engine routing yet). The channel bank,
// the arc routing and the gain curve travel with the piece; a piece without
// channels is unchanged.
void upic::runChannelModelChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // the curve is a pure, allocation-free segment walk
    {
        upic::Channel c;
        c.envelope = { { 0.0f, 0.5f }, { 0.5f, 1.0f }, { 1.0f, 0.0f } };
        upic::SegmentCursor cur;
        check (std::abs (c.envelopeAt (0.0f, cur) - 0.5f) < 1e-6f,
               "channels: the curve starts at its first point");
        upic::SegmentCursor cur2;
        check (std::abs (c.envelopeAt (0.25f, cur2) - 0.75f) < 1e-6f,
               "channels: the curve interpolates inside a segment",
               juce::String (c.envelopeAt (0.25f, cur2), 3));
        upic::SegmentCursor cur3;
        check (std::abs (c.envelopeAt (1.0f, cur3) - 0.0f) < 1e-6f,
               "channels: the curve ends at its last point");
        upic::Channel flat;
        upic::SegmentCursor cur4;
        check (upic::exactlyEqual (flat.envelopeAt (0.3f, cur4), 1.0f),
               "channels: an empty curve is unity");
    }

    // the bank travels with the piece
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        const juce::String json = R"({"currentPage":0,"channels":[{"id":1,"name":"A","gain":0.5,"env":[{"x":0,"y":0},{"x":1,"y":1}]},{"id":2,"name":"B","mute":true}],"pages":[{"duration":2.0,"arcs":[{"id":1,"waveformId":0,"envelopeId":0,"ch":2,"points":[{"t":0,"f":440},{"t":2,"f":440}]}]}]})";
        check (mc.loadFromVar (juce::JSON::parse (json)), "channels: the test piece loads");
        check ((int) SelfTestAccess::channels (mc).size() == 2 && SelfTestAccess::channels (mc)[(size_t) (0)].id == 1
               && std::abs (SelfTestAccess::channels (mc)[(size_t) (0)].gain - 0.5f) < 1e-6f
               && (int) SelfTestAccess::channels (mc)[(size_t) (0)].envelope.size() == 2,
               "channels: the bank and its curve survive the load");
        check (upic::selftest::arcChannel (mc, 1) == 2, "channels: the arc keeps its channel");

        const auto saved = mc.pieceToVar();
        check (saved.hasProperty ("channels"), "channels: the bank travels with the piece");
        auto mc2Holder = std::make_unique<MainComponent> (true);
        auto& mc2 = *mc2Holder;
        check (mc2.loadFromVar (saved) && (int) SelfTestAccess::channels (mc2).size() == 2
               && upic::selftest::arcChannel (mc2, 1) == 2,
               "channels: the bank survives a round trip");

        check (! mc.pieceToVar().hasProperty ("channels") == false,
               "channels: a piece with channels writes the key");
    }

    // WP6.4: the mixer panel's commands
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        const juce::String json = R"({"currentPage":0,"pages":[{"duration":2.0,"arcs":[{"id":1,"waveformId":0,"envelopeId":0,"points":[{"t":0,"f":440},{"t":2,"f":440}]},{"id":2,"waveformId":0,"envelopeId":0,"points":[{"t":0,"f":330},{"t":2,"f":330}]}]}]})";
        check (mc.loadFromVar (juce::JSON::parse (json)), "channels: the mixer piece loads");
        SelfTestAccess::openChannelPanel (mc);
        check (SelfTestAccess::channelPanelOpen (mc), "channels: the mixer opens");
        SelfTestAccess::channelNew (mc);
        check ((int) SelfTestAccess::channels (mc).size() == 1, "channels: New adds a channel");
        const int id = SelfTestAccess::channels (mc)[(size_t) (0)].id;
        SelfTestAccess::channelRename (mc, "Wood");
        SelfTestAccess::channelGain (mc, 0.6f);
        SelfTestAccess::channelMute (mc, true);
        check (std::abs (SelfTestAccess::channels (mc)[(size_t) (0)].gain - 0.6f) < 1e-6f
               && SelfTestAccess::channels (mc)[(size_t) (0)].muted,
               "channels: the panel's gain and mute reach the model");
        SelfTestAccess::channelMute (mc, false);
        SelfTestAccess::selectArcs (mc, { 1, 2 });
        SelfTestAccess::channelAssign (mc, id);
        check (upic::selftest::arcChannel (mc, 1) == id && upic::selftest::arcChannel (mc, 2) == id,
               "channels: the panel routes the selection");
        SelfTestAccess::channelDelete (mc);
        check ((int) SelfTestAccess::channels (mc).size() == 0 && upic::selftest::arcChannel (mc, 1) == 0,
               "channels: deleting the channel returns its arcs to Main");
        mc.undo();
        check ((int) SelfTestAccess::channels (mc).size() == 1 && upic::selftest::arcChannel (mc, 1) == id,
               "channels: the delete is one undo step");
        SelfTestAccess::closeChannelPanel (mc);
        check (! SelfTestAccess::channelPanelOpen (mc), "channels: the mixer closes");
    }
    // an old piece has no bank and no routing
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        const juce::String oldJson = R"({"currentPage":0,"pages":[{"duration":2.0,"arcs":[{"id":1,"waveformId":0,"envelopeId":0,"points":[{"t":0,"f":220},{"t":2,"f":440}]}]}]})";
        check (mc.loadFromVar (juce::JSON::parse (oldJson))
               && (int) SelfTestAccess::channels (mc).size() == 0 && upic::selftest::arcChannel (mc, 1) == 0,
               "channels: an old piece has no channels");
        check (! mc.pieceToVar().hasProperty ("channels"),
               "channels: a piece without channels writes no key");
    }

    // hostile references are repaired deterministically
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        const juce::String json = R"({"currentPage":0,"channels":[{"id":1,"name":"A"}],"pages":[{"duration":2.0,"arcs":[{"id":1,"waveformId":0,"envelopeId":0,"ch":99,"points":[{"t":0,"f":440},{"t":2,"f":440}]}]}]})";
        check (mc.loadFromVar (juce::JSON::parse (json))
               && upic::selftest::arcChannel (mc, 1) == 0,
               "channels: a missing channel returns the arc to Main");

        juce::String big = "{\"currentPage\":0,\"channels\":[";
        for (int i = 1; i <= 40; ++i)
            big += juce::String (i > 1 ? "," : "") + "{\"id\":" + juce::String (i) + ",\"name\":\"C" + juce::String (i) + "\"}";
        big += "],\"pages\":[{\"duration\":1.0,\"arcs\":[]}]}";
        auto mc2Holder = std::make_unique<MainComponent> (true);
        auto& mc2 = *mc2Holder;
        check (mc2.loadFromVar (juce::JSON::parse (big))
               && (int) SelfTestAccess::channels (mc2).size() == upic::limits::kMaxChannels,
               "channels: the bank is capped",
               juce::String ((int) SelfTestAccess::channels (mc2).size()) + " channels");
    }
}

//==============================================================================
// WP6.4: the mixer panel's commands (open, channels, routing, curve, undo).
void upic::runChannelUiChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    MainComponent mc (true);
    const juce::String json = R"({"currentPage":0,"pages":[{"duration":2.0,"arcs":[{"id":1,"waveformId":0,"envelopeId":0,"points":[{"t":0,"f":440},{"t":2,"f":440}]},{"id":2,"waveformId":0,"envelopeId":0,"points":[{"t":0,"f":330},{"t":2,"f":330}]}]}]})";
    check (mc.loadFromVar (juce::JSON::parse (json)), "mixer ui: the piece loads");
    check (! SelfTestAccess::channelPanelOpen (mc), "mixer ui: the panel starts closed");
    SelfTestAccess::openChannelPanel (mc);
    check (SelfTestAccess::channelPanelOpen (mc), "mixer ui: the panel opens");

    SelfTestAccess::channelNew (mc);
    check ((int) SelfTestAccess::channels (mc).size() == 1, "mixer ui: New adds a channel");
    const int id = SelfTestAccess::channels (mc)[(size_t) (0)].id;

    SelfTestAccess::channelRename (mc, "Wood");
    SelfTestAccess::channelGain (mc, 0.6f);
    SelfTestAccess::channelMute (mc, true);
    check (std::abs (SelfTestAccess::channels (mc)[(size_t) (0)].gain - 0.6f) < 1e-6f
           && SelfTestAccess::channels (mc)[(size_t) (0)].muted,
           "mixer ui: gain and mute reach the model");
    SelfTestAccess::channelMute (mc, false);

    SelfTestAccess::channelCurve (mc, { { 0.0f, 0.25f }, { 1.0f, 0.75f } });
    check ((int) SelfTestAccess::channels (mc)[(size_t) (0)].envelope.size() == 2,
           "mixer ui: a drawn curve reaches the bank");

    // WP6.4 (audit H3): a gain DRAG is one command - one undo step, not one
    // per mouse-move tick.
    {
        const int depthBefore = mc.undoDepth();
        SelfTestAccess::channelGainDragStart (mc);
        for (int i = 1; i <= 10; ++i)
            SelfTestAccess::channelGain (mc, 0.05f * (float) i);
        SelfTestAccess::channelGainDragEnd (mc);
        const int depthAfter = mc.undoDepth();
        check (depthAfter == depthBefore + 1,
               "mixer ui: a gain drag is ONE undo step",
               juce::String (depthBefore) + " -> " + juce::String (depthAfter));
        check (std::abs (SelfTestAccess::channels (mc)[(size_t) (0)].gain - 0.5f) < 1e-6f,
               "mixer ui: the drag's last value is the model's",
               juce::String (SelfTestAccess::channels (mc)[(size_t) (0)].gain, 4));
        mc.undo();
        check (std::abs (SelfTestAccess::channels (mc)[(size_t) (0)].gain - 0.6f) < 1e-6f,
               "mixer ui: one undo restores the gain from before the drag",
               juce::String (SelfTestAccess::channels (mc)[(size_t) (0)].gain, 4));
    }

    // WP6.4 (audit H4): the curve obeys the piece format's point cap, so a
    // drawn curve cannot change when the piece is reloaded.
    {
        std::vector<upic::EnvPoint> many;
        for (int i = 0; i < upic::limits::kMaxPointsPerEnvelope + 500; ++i)
            many.push_back ({ (float) i / (float) (upic::limits::kMaxPointsPerEnvelope + 500),
                              0.5f });
        SelfTestAccess::channelCurve (mc, many);
        check ((int) SelfTestAccess::channels (mc)[(size_t) (0)].envelope.size() == upic::limits::kMaxPointsPerEnvelope,
               "mixer ui: the curve is capped at the piece format's limit",
               juce::String ((int) SelfTestAccess::channels (mc)[(size_t) (0)].envelope.size()) + " points");
        const auto saved = mc.pieceToVar();
        auto mc2Holder = std::make_unique<MainComponent> (true);
        auto& mc2 = *mc2Holder;
        const bool loaded = mc2.loadFromVar (saved);
        const int points = (int) SelfTestAccess::channels (mc2)[(size_t) (0)].envelope.size();
        check (loaded && points == upic::limits::kMaxPointsPerEnvelope,
               "mixer ui: the capped curve survives a round trip unchanged",
               juce::String (points) + " points");
    }

    SelfTestAccess::selectArcs (mc, { 1, 2 });
    SelfTestAccess::channelAssign (mc, id);
    check (upic::selftest::arcChannel (mc, 1) == id && upic::selftest::arcChannel (mc, 2) == id,
           "mixer ui: the panel routes the selection");

    SelfTestAccess::channelDelete (mc);
    check ((int) SelfTestAccess::channels (mc).size() == 0 && upic::selftest::arcChannel (mc, 1) == 0,
           "mixer ui: deleting the channel returns its arcs to Main");
    mc.undo();
    check ((int) SelfTestAccess::channels (mc).size() == 1 && upic::selftest::arcChannel (mc, 1) == id,
           "mixer ui: the delete is one undo step");

    SelfTestAccess::closeChannelPanel (mc);
    check (! SelfTestAccess::channelPanelOpen (mc), "mixer ui: the panel closes");

    // --- audit L3: the mixer list scrolls ---------------------------------
    // The list was painted row by row with no scroll bar, so the channels
    // below the fold could not be reached at all - they could not even be
    // selected. A small window makes the list shorter than the bank.
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& testHost = *mcHolder;
        // a short window: the list cannot show the whole bank
        testHost.setSize (900, 420);
        juce::String testJson = R"({"currentPage":0,"channels":[)";
        for (int i = 1; i <= upic::limits::kMaxChannels; ++i)
            testJson += juce::String (i > 1 ? "," : "") + R"({"id":)" + juce::String (i)
                 + R"(,"name":"C)" + juce::String (i) + R"("})";
        testJson += R"(],"pages":[{"duration":2.0,"arcs":[]}]})";
        check (testHost.loadFromVar (juce::JSON::parse (testJson)),
               "L3 the piece with a full mixer bank loads");
        SelfTestAccess::openChannelPanel (testHost);
        check (SelfTestAccess::channelPanelOpen (testHost), "L3 the mixer opens");

        const int rows = SelfTestAccess::channelListVisibleRows (testHost);
        check (rows > 0 && rows < upic::limits::kMaxChannels,
               "L3 the list is shorter than the bank in a small window",
               juce::String (rows) + " of " + juce::String (upic::limits::kMaxChannels)
                 + " rows");

        // the last channel is reachable: scrolling brings it into sight
        SelfTestAccess::channelListScroll (testHost, upic::limits::kMaxChannels - 1);
        check (SelfTestAccess::channelListScroll (testHost) == upic::limits::kMaxChannels - rows,
               "L3 the list scrolls to the last channel",
               "scroll " + juce::String (SelfTestAccess::channelListScroll (testHost)));
        check (SelfTestAccess::channelListScroll (testHost) + rows >= upic::limits::kMaxChannels,
               "L3 the last channel is visible after the scroll",
               "scroll " + juce::String (SelfTestAccess::channelListScroll (testHost))
                 + " + " + juce::String (rows) + " rows");

        // the scroll is bounded: it cannot go past the end of the bank
        SelfTestAccess::channelListScroll (testHost, 999);
        check (SelfTestAccess::channelListScroll (testHost) == upic::limits::kMaxChannels - rows,
               "L3 the scroll stops at the end of the bank",
               "scroll " + juce::String (SelfTestAccess::channelListScroll (testHost)));
    }

    // --- audit M4: the toolbar's combos follow the selected arc ----------
    // The Ch / Mod / Amp combos were never refreshed when the selection
    // changed, so they kept showing the PREVIOUS arc's values - the
    // toolbar lied about the arc that was selected.
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& testHost = *mcHolder;
        testHost.setSize (1280, 800);
        const juce::String testJson =
            R"({"channels":[{"id":1,"name":"A"}],)"
            R"("ampTables":[{"id":1,"name":"T1","points":[{"x":0,"y":0},{"x":1,"y":1}]},)"
            R"({"id":2,"name":"T2","points":[{"x":0,"y":0},{"x":1,"y":1}]}],)"
            R"("pages":[{"duration":2.0,"arcs":[)"
            R"({"id":1,"waveformId":0,"envelopeId":0,"ch":1,"ampTable":1,"mod":2,)"
            R"("modTarget":1,"modArcDepth":0.75,"points":[{"t":0,"f":440},{"t":2,"f":440}]},)"
            R"({"id":2,"waveformId":0,"envelopeId":0,"ampTable":2,)"
            R"("points":[{"t":0,"f":220},{"t":2,"f":220}]}]}]})";
        check (testHost.loadFromVar (juce::JSON::parse (testJson)),
               "M4 the piece with a channel, a table and a modulator loads");

        SelfTestAccess::selectArcsAndSync (testHost, { 1 });
        check (SelfTestAccess::channelBoxSelection (testHost) == 2,
               "M4 the channel combo follows the selected arc",
               juce::String (SelfTestAccess::channelBoxSelection (testHost)));
        check (SelfTestAccess::ampTableBoxSelection (testHost) == 2,
               "M4 the amplitude table combo follows the selected arc",
               juce::String (SelfTestAccess::ampTableBoxSelection (testHost)));
        check (SelfTestAccess::arcModBoxSelection (testHost) == 3,
               "M4 the modulator combo follows the selected arc",
               juce::String (SelfTestAccess::arcModBoxSelection (testHost)));
        check (SelfTestAccess::arcModTargetSelection (testHost) == 2,
               "M4 the modulator's target follows the selected arc",
               juce::String (SelfTestAccess::arcModTargetSelection (testHost)));

        // the second arc has no channel, no modulator and the other table
        SelfTestAccess::selectArcsAndSync (testHost, { 2 });
        check (SelfTestAccess::channelBoxSelection (testHost) == 1,
               "M4 the channel combo follows the new selection",
               juce::String (SelfTestAccess::channelBoxSelection (testHost)));
        check (SelfTestAccess::ampTableBoxSelection (testHost) == 3,
               "M4 the amplitude table combo follows the new selection",
               juce::String (SelfTestAccess::ampTableBoxSelection (testHost)));
        check (SelfTestAccess::arcModBoxSelection (testHost) == 1,
               "M4 the modulator combo shows None for an arc without one",
               juce::String (SelfTestAccess::arcModBoxSelection (testHost)));
    }
}

