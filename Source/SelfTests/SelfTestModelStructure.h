#pragma once

//==============================================================================
// The model's structure checks (R8.2).
//
// The arc groups and the performance sequences.
//
// The checks are unchanged; the split only groups them by subsystem.
// SelfTestModel.cpp stays the one translation unit the Android source list
// names, so the split is header-only.

#include "HostTestAccess.h"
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
// WP3: the arc groups. A group is a named set of arcs with shared,
// non-destructive attributes. The model keeps the arcs untouched; the
// snapshot resolves one override per arc, and the engine reads that.
void upic::runGroupChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    auto arcWith = [] (int id, double freq)
    {
        upic::Arc a;
        a.id = id;
        a.waveformId = 0;
        a.envelopeId = 0;
        // quiet, so the output's soft clip stays in its linear region and a
        // level ratio is measurable
        a.intensity = 0.05f;
        a.points = { { 0.0, freq }, { 1.0, freq } };
        return a;
    };

    // WP3-a: the resolution truth table (solo, mute, gain, overrides).
    // WP3-a: the resolution truth table (solo, mute, gain, overrides).
    {
        upic::Page pg;
        pg.arcs = { arcWith (1, 220.0), arcWith (2, 330.0), arcWith (3, 440.0) };
        upic::ArcGroup g1;
        g1.id = 1; g1.name = "A"; g1.arcIds = { 1, 2 };
        g1.gain = 0.5f; g1.transposeSemitones = 7.0;
        g1.waveformId = 3; g1.envelopeId = 2;
        pg.groups = { g1 };
        auto ov = pg.resolveArcOverrides();
        check (ov.size() == 3, "groups: one override per arc");
        check (std::abs (ov[0].gain - 0.5f) < 1e-6f && std::abs (ov[1].gain - 0.5f) < 1e-6f
               && std::abs (ov[2].gain - 1.0f) < 1e-6f,
               "groups: the gain reaches the members only");
        check (upic::exactlyEqual (ov[0].transposeSemitones, 7.0) && upic::exactlyEqual (ov[2].transposeSemitones, 0.0),
               "groups: the transpose reaches the members only");
        check (ov[0].waveformId == 3 && ov[0].envelopeId == 2 && ov[2].waveformId == -1,
               "groups: the timbre overrides reach the members only");
        check (! ov[0].muted && ! ov[2].muted, "groups: nothing is muted by default");

        // solo silences the groups that are not solo
        upic::ArcGroup g2;
        g2.id = 2; g2.name = "B"; g2.arcIds = { 3 }; g2.solo = true;
        pg.groups.push_back (g2);
        ov = pg.resolveArcOverrides();
        check (ov[0].muted && ov[1].muted && ! ov[2].muted,
               "groups: a solo silences the other groups");

        // a solo also silences arcs that have no group at all
        {
            upic::Page soloPg;
            soloPg.arcs = { arcWith (1, 220.0), arcWith (2, 330.0), arcWith (3, 440.0) };
            upic::ArcGroup soloG; soloG.id = 1; soloG.arcIds = { 2 }; soloG.solo = true;
            upic::ArcGroup otherG; otherG.id = 2; otherG.arcIds = { 3 };
            soloPg.groups = { soloG, otherG };
            const auto sov = soloPg.resolveArcOverrides();
            check (sov[0].muted && ! sov[1].muted && sov[2].muted,
                   "groups: a solo silences ungrouped arcs too");
        }
        g2.solo = false;
        g1.muted = true;
        pg.groups[0] = g1;
        pg.groups[1] = g2;
        ov = pg.resolveArcOverrides();
        check (ov[0].muted && ov[1].muted && ! ov[2].muted,
               "groups: a group mute silences its members");

        // one group per arc: an arc listed twice belongs to the first group
        g2.arcIds.push_back (1);
        pg.groups[1] = g2;
        ov = pg.resolveArcOverrides();
        check (std::abs (ov[0].gain - 0.5f) < 1e-6f,
               "groups: an arc listed twice keeps its first group");

        // the arcs' own data is untouched
        check (upic::exactlyEqual (pg.arcs[0].points.front().freq, 220.0) && upic::exactlyEqual (pg.arcs[0].intensity, 0.05f),
               "groups: the arcs' own data is never changed");
    }

    // WP3-b: the space map applies the group transpose after the mapping.
    // WP3-b: the space map applies the group transpose after the mapping.
    {
        upic::Page pg;
        pg.arcs = { arcWith (1, 440.0) };
        upic::Page::SpaceMap m = pg.spaceMap (0);
        m.transposeSemis = 7.0;
        const double up = UpicEngine::arcPitch (pg.arcs[0], 0.5, m);
        check (std::abs (up - 440.0 * std::pow (2.0, 7.0 / 12.0)) < 1e-6,
               "groups: +7 st transposes the mapped pitch",
               juce::String (up, 3) + " Hz");
        upic::Page::SpaceMap m0 = pg.spaceMap (0);
        check (m0.identity && upic::exactlyEqual (m0.apply (440.0), 440.0),
               "groups: no transpose leaves the space map identity");
        check (std::abs (UpicEngine::arcPitch (pg.arcs[0], 0.5, m0) - 440.0) < 1e-6,
               "groups: no transpose leaves the pitch alone");
        // WP3 fix: the transpose is the LAST pitch operation, after the
        // space's temperament, so a tempered space is transposed whole.
        {
            upic::Page tp;
            tp.arcs = { arcWith (1, 440.0) };
            upic::Page::SpaceMap tm = tp.spaceMap (0);
            tm.stepDivisions = 7;
            tm.transposeSemis = 0.25;
            const double got = UpicEngine::arcPitch (tp.arcs[0], 0.5, tm);
            const double want = upic::applyTemperament (440.0, 7, upic::kDefaultRefFreq)
                                * std::pow (2.0, 0.25 / 12.0);
            check (std::abs (got - want) < 1e-9,
                   "groups: the transpose follows the temperament",
                   juce::String (got, 6) + " vs " + juce::String (want, 6));
        }
    }

    // WP3-c: the engine plays the group's gain, mute and overrides.
    // WP3-c: the engine plays the group's gain, mute and overrides.
    {
        upic::Page pg;
        pg.arcs = { arcWith (1, 440.0) };

        auto envs = upic::defaultEnvelopes();
        // a flat half envelope for the override test (id 9)
        upic::Envelope half (9, "Half", juce::Colours::white);
        half.points = { { 0.0f, 0.5f }, { 1.0f, 0.5f } };
        envs.push_back (half);

        auto waves = upic::defaultWaveforms();
        const std::vector<upic::SampleSlot> slots;
        auto rms = [&] (bool withGroup)
        {
            upic::Page p = pg;
            std::vector<upic::ArcRenderOverride> ov;
            if (withGroup)
            {
                ov = p.resolveArcOverrides();
                if (ov.empty()) ov.resize (p.arcs.size());
            }
            UpicEngine e;
            e.prepare (48000.0, 512);
            std::vector<float> l (512, 0.0f);
            e.render (p, 0.0, waves, envs, slots, l.data(), nullptr, 512, 0.8f,
                      1.0, false, nullptr, nullptr,
                      withGroup && ! ov.empty() ? &ov : nullptr);
            double sum = 0.0;
            for (float v : l) sum += (double) v * v;
            return std::sqrt (sum / 512.0);
        };

        const double base = rms (false);
        check (base > 0.0, "groups: the plain arc sounds");

        upic::ArcGroup g;
        g.id = 1; g.name = "G"; g.arcIds = { 1 };
        pg.groups = { g };
        check (std::abs (rms (true) / base - 1.0) < 1e-9,
               "groups: an empty group changes nothing");

        pg.groups[0].gain = 0.5f;
        check (std::abs (rms (true) / base - 0.5) < 1e-3,
               "groups: the gain scales the level");
        pg.groups[0].gain = 1.0f;

        pg.groups[0].envelopeId = 9;
        check (std::abs (rms (true) / base - 0.5) < 1e-3,
               "groups: the envelope override reaches the sound");

        pg.groups[0].envelopeId = -1;
        pg.groups[0].muted = true;
        check (upic::exactlyEqual (rms (true), 0.0), "groups: a muted group is silent");
        pg.groups[0].muted = false;

        // a wave override changes the timbre (the buffers differ)
        auto renderTo = [&] ()
        {
            UpicEngine e;
            e.prepare (48000.0, 512);
            std::vector<float> l (512, 0.0f);
            auto p = pg;
            auto ov = p.resolveArcOverrides();
            e.render (p, 0.0, waves, envs, slots, l.data(), nullptr, 512, 0.8f,
                      1.0, false, nullptr, nullptr, &ov);
            return l;
        };
        const auto l0 = renderTo();
        pg.groups[0].waveformId = 2;   // square
        const auto l1 = renderTo();
        bool differs = false;
        for (size_t i = 0; i < l0.size(); ++i)
            if (! upic::exactlyEqual (l0[i], l1[i])) { differs = true; break; }
        check (differs, "groups: the wave override changes the timbre");
    }

    // WP3-d: the groups travel with the piece; hostile members are dropped.
    // WP3-d: the groups travel with the piece; hostile members are dropped.
    {
        upic::Page pg;
        pg.arcs = { arcWith (1, 220.0), arcWith (2, 330.0) };
        const auto plain = upic::pageToVar (pg);
        check (! plain.hasProperty ("groups"),
               "groups: a page without groups writes no key");

        upic::ArcGroup g;
        g.id = 1; g.name = "A"; g.arcIds = { 1, 999, 1 };
        g.gain = 0.5f; g.transposeSemitones = 7.0; g.waveformId = 2;
        pg.groups = { g };
        const auto saved = upic::pageToVar (pg);
        check (saved.hasProperty ("groups"), "groups: the groups travel with the page");
        const upic::Page back = upic::pageFromVar (saved);
        check (back.groups.size() == 1 && back.groups[0].arcIds.size() == 1
               && back.groups[0].arcIds[0] == 1,
               "groups: an absent arc is dropped and a duplicate is folded",
               juce::String ((int) back.groups[0].arcIds.size()) + " member(s)");
        check (std::abs (back.groups[0].gain - 0.5f) < 1e-6f
               && upic::exactlyEqual (back.groups[0].transposeSemitones, 7.0)
               && back.groups[0].waveformId == 2,
               "groups: the attributes survive the round trip");
    }

    // WP3-e: the panel's commands through MainComponent.
    // WP3-e: the panel's commands through MainComponent.
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        const juce::String json = R"({"currentPage":0,"pages":[{"duration":2.0,"arcs":[{"id":1,"waveformId":0,"envelopeId":0,"points":[{"t":0,"f":440},{"t":2,"f":440}]},{"id":2,"waveformId":0,"envelopeId":0,"points":[{"t":0,"f":330},{"t":2,"f":330}]}]}]})";
        check (mc.loadFromVar (juce::JSON::parse (json)), "groups: the test piece loads");

        SelfTestAccess::openGroupPanel (mc);
        check (SelfTestAccess::groupPanelOpen (mc), "groups: the panel opens");

        SelfTestAccess::groupNew (mc);
        check ((int) HostTestAccess::page (mc).groups.size() == 1, "groups: New adds a group");
        check (SelfTestAccess::document (mc).selection().group == HostTestAccess::page (mc).groups[(size_t) (0)].id,
               "groups: the new group is selected");

        SelfTestAccess::selectArcs (mc, { 1, 2 });
        SelfTestAccess::groupAddSel (mc);
        check ((int) HostTestAccess::page (mc).groups[(size_t) (0)].arcIds.size() == 2,
               "groups: the selection joins the group");
        check (upic::selftest::arcGroupId (mc, 1) == HostTestAccess::page (mc).groups[(size_t) (0)].id,
               "groups: membership is visible from the arc");

        SelfTestAccess::groupRename (mc, "Wood");
        SelfTestAccess::groupGain (mc, 0.5f);
        check (std::abs (HostTestAccess::page (mc).groups[(size_t) (0)].gain - 0.5f) < 1e-6f,
               "groups: the gain control reaches the model");
        mc.undo();
        check (std::abs (HostTestAccess::page (mc).groups[(size_t) (0)].gain - 1.0f) < 1e-6f,
               "groups: a level edit is one undo step");

        SelfTestAccess::groupTranspose (mc, 7.0);
        SelfTestAccess::groupMute (mc, true);
        SelfTestAccess::groupOverride (mc, 0, 2);
        check (std::abs (HostTestAccess::page (mc).groups[(size_t) (0)].transposeSemitones - 7.0) < 1e-9
               && HostTestAccess::page (mc).groups[(size_t) (0)].muted
               && HostTestAccess::page (mc).groups[(size_t) (0)].waveformId == 2,
               "groups: the panel's controls reach the model");

        SelfTestAccess::selectArcs (mc, { 1 });
        SelfTestAccess::groupRemoveSel (mc);
        check ((int) HostTestAccess::page (mc).groups[(size_t) (0)].arcIds.size() == 1,
               "groups: Remove takes the selection out");
        SelfTestAccess::groupSelectMembers (mc);
        check (SelfTestAccess::selectedArcCount (mc) == 1,
               "groups: Select selects the members");

        // one group per arc: a second group takes the arc, the first keeps
        // the arc that stayed with it
        SelfTestAccess::groupNew (mc);
        SelfTestAccess::selectArcs (mc, { 1 });
        SelfTestAccess::groupAddSel (mc);
        check ((int) HostTestAccess::page (mc).groups[(size_t) (0)].arcIds.size() == 1 && (int) HostTestAccess::page (mc).groups[(size_t) (1)].arcIds.size() == 1
               && upic::selftest::arcGroupId (mc, 1) == HostTestAccess::page (mc).groups[(size_t) (1)].id
               && upic::selftest::arcGroupId (mc, 2) == HostTestAccess::page (mc).groups[(size_t) (0)].id,
               "groups: an arc belongs to one group at a time",
               "g0=" + juce::String ((int) HostTestAccess::page (mc).groups[(size_t) (0)].arcIds.size())
                 + " g1=" + juce::String ((int) HostTestAccess::page (mc).groups[(size_t) (1)].arcIds.size()));

        // the piece round trip keeps the groups
        const auto saved = mc.pieceToVar();
        check (saved.hasProperty ("pages") && (int) HostTestAccess::page (mc).groups.size() == 2,
               "groups: the piece still saves");
        auto mc2Holder = std::make_unique<MainComponent> (true);
        auto& mc2 = *mc2Holder;
        check (mc2.loadFromVar (saved) && (int) HostTestAccess::page (mc2).groups.size() == 2,
               "groups: the groups survive a piece round trip");

        // deleting a group leaves the arcs alone
        const int arcsBefore = (int) HostTestAccess::page (mc).arcs.size();
        SelfTestAccess::groupDelete (mc);
        check ((int) HostTestAccess::page (mc).groups.size() == 1, "groups: Delete removes the group");
        check ((int) HostTestAccess::page (mc).arcs.size() == arcsBefore,
               "groups: deleting a group leaves the arcs alone");
    }

    // WP3-f: an old piece has no groups.
    // WP3-f: an old piece has no groups.
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        const juce::String oldJson = R"({"currentPage":0,"pages":[{"duration":2.0,"arcs":[{"id":1,"waveformId":0,"envelopeId":0,"points":[{"t":0,"f":220},{"t":2,"f":440}]}]}]})";
        check (mc.loadFromVar (juce::JSON::parse (oldJson)) && (int) HostTestAccess::page (mc).groups.size() == 0,
               "groups: an old piece has no groups");
    }

    // WP6.4 (audit M7): a group can be routed to a mixer channel. The
    // override was in the model and in the engine, but no control could
    // write it: the group panel had no channel combo at all.
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        const juce::String json =
            R"({"channels":[{"id":1,"name":"A"},{"id":7,"name":"B"}],)"
            R"("pages":[{"duration":2.0,"arcs":[{"id":1,"waveformId":0,"envelopeId":0,)"
            R"("points":[{"t":0,"f":440},{"t":2,"f":440}]}]}]})";
        check (mc.loadFromVar (juce::JSON::parse (json)),
               "M7 the piece with two mixer channels loads");

        SelfTestAccess::openGroupPanel (mc);
        SelfTestAccess::groupNew (mc);
        SelfTestAccess::selectArcs (mc, { 1 });
        SelfTestAccess::groupAddSel (mc);
        check ((int) HostTestAccess::page (mc).groups[(size_t) (0)].arcIds.size() == 1,
               "M7 the arc joins the group");

        // the panel's Ch combo writes the group's channel
        SelfTestAccess::groupOverride (mc, 3, 7);
        check (HostTestAccess::page (mc).groups[(size_t) (0)].channelId == 7,
               "M7 the group's channel override reaches the model",
               juce::String (HostTestAccess::page (mc).groups[(size_t) (0)].channelId));

        // the override travels with the piece
        const auto saved = mc.pieceToVar();
        auto mc2Holder = std::make_unique<MainComponent> (true);
        auto& mc2 = *mc2Holder;
        const bool loaded = mc2.loadFromVar (saved);
        check (loaded && HostTestAccess::page (mc2).groups[(size_t) (0)].channelId == 7,
               "M7 the group's channel override survives a piece round trip",
               juce::String (HostTestAccess::page (mc2).groups[(size_t) (0)].channelId));

        // deleting the channel takes the group's override with it: the
        // group must not keep a reference to a channel that is not there
        SelfTestAccess::openChannelPanel (mc);
        SelfTestAccess::channelSelect (mc, 1);          // the channel with the id 7
        SelfTestAccess::channelDelete (mc);
        check (HostTestAccess::page (mc).groups[(size_t) (0)].channelId == -1,
               "M7 deleting the channel clears the group's override",
               juce::String (HostTestAccess::page (mc).groups[(size_t) (0)].channelId));
    }
}

//==============================================================================
// WP4: the performance sequences. The position function is pure (the audio
// thread calls it with its own clock), the bank is piece-level and additive,
// and the recorder/transport commands work through the panel's callbacks.
void upic::runSequenceChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // WP4-a: the position function (forward, hold, reverse, page jump).
    // WP4-a: the position function (forward, hold, reverse, page jump).
    // WP4-a: the position function (forward, hold, reverse, page jump).
    {
        std::vector<upic::PerformancePoint> pts = {
            { 0.0, 0, 0.0 }, { 1.0, 0, 5.0 }, { 2.0, 0, 5.0 },
            { 2.5, 0, 3.0 }, { 3.0, 0, 0.0 }, { 3.5, 1, 0.0 },
            { 4.0, 1, 4.0 }
        };
        upic::SequencePosition p;
        check (upic::sequencePositionAt (pts, 0.5, p) && p.page == 0
               && std::abs (p.pos - 2.5) < 1e-9 && std::abs (p.rate - 5.0) < 1e-9,
               "sequences: a forward segment interpolates position and rate",
               juce::String (p.pos, 3) + " @ " + juce::String (p.rate, 3));
        check (upic::sequencePositionAt (pts, 1.5, p) && std::abs (p.pos - 5.0) < 1e-9
               && std::abs (p.rate) < 1e-9,
               "sequences: a hold keeps the position");
        check (upic::sequencePositionAt (pts, 2.75, p) && std::abs (p.pos - 1.5) < 1e-9
               && p.rate < 0.0,
               "sequences: a reverse segment reports a negative rate");
        check (upic::sequencePositionAt (pts, 3.4, p) && p.page == 0
               && upic::sequencePositionAt (pts, 3.6, p) && p.page == 1,
               "sequences: the page switches at the point's time");
        check (upic::sequencePositionAt (pts, -5.0, p) && std::abs (p.pos) < 1e-9,
               "sequences: before the start the position holds");
        check (upic::sequencePositionAt (pts, 99.0, p) && std::abs (p.pos - 4.0) < 1e-9,
               "sequences: after the end the position holds");
        check (std::abs (upic::sequenceLoopTime (4.25, 4.0) - 0.25) < 1e-9
               && std::abs (upic::sequenceLoopTime (-0.25, 4.0) - 3.75) < 1e-9,
               "sequences: the loop wraps in both directions");
    }

    // WP4-b: the recorder bank through MainComponent.
    // WP4-b: the recorder bank through MainComponent.
    // WP4-b: the recorder bank through MainComponent.
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        const juce::String json = R"({"currentPage":0,"pages":[{"duration":2.0,"arcs":[]},{"duration":3.0,"arcs":[]}]})";
        check (mc.loadFromVar (juce::JSON::parse (json)), "sequences: the two-page piece loads");
        check ((int) SelfTestAccess::sequences (mc).size() == 0, "sequences: a new piece has no sequence");
        check (! mc.pieceToVar().hasProperty ("sequences"),
               "sequences: a piece without sequences writes no key");

        SelfTestAccess::openSeqPanel (mc);
        check (SelfTestAccess::seqPanelOpen (mc), "sequences: the panel opens");

        SelfTestAccess::seqRecordToggle (mc);
        check (SelfTestAccess::seqRecording (mc) && (int) SelfTestAccess::sequences (mc).size() == 1,
               "sequences: Record starts a sequence");
        check ((int) SelfTestAccess::sequences (mc)[(size_t) (0)].points.size() == 1,
               "sequences: recording starts with the current position");

        SelfTestAccess::seqAppend (mc, 0.5, 0, 0.5);
        SelfTestAccess::seqAppend (mc, 1.0, 0, 1.0);
        SelfTestAccess::seqAppend (mc, 1.0, 0, 1.0);   // a duplicate in time is harmless
        SelfTestAccess::seqAppend (mc, 1.5, 1, 0.2);
        SelfTestAccess::seqRecordToggle (mc);
        check (! SelfTestAccess::seqRecording (mc), "sequences: Stop ends the recording");
        check ((int) SelfTestAccess::sequences (mc)[(size_t) (0)].points.size() == 4,
               "sequences: the recorded points are kept",
               juce::String ((int) SelfTestAccess::sequences (mc)[(size_t) (0)].points.size()) + " points");
        check (SelfTestAccess::sequences (mc)[(size_t) (0)].points[(size_t) (1)].t <= SelfTestAccess::sequences (mc)[(size_t) (0)].points[(size_t) (2)].t
               && SelfTestAccess::sequences (mc)[(size_t) (0)].points[(size_t) (3)].page == 1,
               "sequences: the points stay ordered and keep their pages");

        check (SelfTestAccess::sequences (mc)[(size_t) (0)].loop, "sequences: a new sequence loops");
        SelfTestAccess::seqLoopToggle (mc);
        check (! SelfTestAccess::sequences (mc)[(size_t) (0)].loop, "sequences: the loop toggle reaches the model");

        SelfTestAccess::seqPlayToggle (mc);
        check (SelfTestAccess::seqPlayActive (mc), "sequences: Play arms the sequence transport");
        check (SelfTestAccess::transportState (mc) != MainComponent::TransportState::stopped,
               "sequences: the transport starts with the sequence");
        SelfTestAccess::seqPlayToggle (mc);
        check (! SelfTestAccess::seqPlayActive (mc), "sequences: Stop ends the sequence transport");

        // the piece round trip keeps the sequence
        const auto saved = mc.pieceToVar();
        check (saved.hasProperty ("sequences"), "sequences: the bank travels with the piece");
        auto mc2Holder = std::make_unique<MainComponent> (true);
        auto& mc2 = *mc2Holder;
        check (mc2.loadFromVar (saved) && (int) SelfTestAccess::sequences (mc2).size() == 1
               && (int) SelfTestAccess::sequences (mc2)[(size_t) (0)].points.size() == 4,
               "sequences: the points survive a piece round trip");

        SelfTestAccess::seqClear (mc);
        check ((int) SelfTestAccess::sequences (mc)[(size_t) (0)].points.size() == 0, "sequences: Clear erases the points");
    }

    // WP4-c2: the panel edits a recording (drag, Trim, Replace-tail) and the
    // WP4-c2: the panel edits a recording (drag, Trim, Replace-tail) and the
    // WP4-c2: the panel edits a recording (drag, Trim, Replace-tail) and the
    // ordinary Stop releases the sequence source.
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        const juce::String json = R"({"currentPage":0,"pages":[{"duration":2.0,"arcs":[]}]})";
        check (mc.loadFromVar (juce::JSON::parse (json)), "sequences: the edit piece loads");
        SelfTestAccess::openSeqPanel (mc);
        SelfTestAccess::seqRecordToggle (mc);
        SelfTestAccess::seqAppend (mc, 0.5, 0, 0.5);
        SelfTestAccess::seqAppend (mc, 1.0, 0, 1.0);
        SelfTestAccess::seqAppend (mc, 1.5, 0, 1.5);
        SelfTestAccess::seqRecordToggle (mc);
        check ((int) SelfTestAccess::sequences (mc)[(size_t) (0)].points.size() == 4, "sequences: the take is recorded");

        // the whole take is one undo step
        mc.undo();
        check ((int) SelfTestAccess::sequences (mc)[(size_t) (0)].points.size() == 0,
               "sequences: the take is one undo transaction",
               juce::String ((int) SelfTestAccess::sequences (mc)[(size_t) (0)].points.size()) + " points");
        mc.redo();

        // drag point 1 (t = 0.5) to 0.25
        SelfTestAccess::seqDragPoint (mc, 1, 0.25, 0, 0.25);
        check (std::abs (SelfTestAccess::sequences (mc)[(size_t) (0)].points[(size_t) (1)].t - 0.25) < 1e-9,
               "sequences: a dragged point reaches the model",
               juce::String (SelfTestAccess::sequences (mc)[(size_t) (0)].points[(size_t) (1)].t, 3));
        mc.undo();
        check (std::abs (SelfTestAccess::sequences (mc)[(size_t) (0)].points[(size_t) (1)].t - 0.5) < 1e-9,
               "sequences: the drag is one undo step");

        // Trim keeps the points up to the selected one
        SelfTestAccess::seqSelectPoint (mc, 2);
        SelfTestAccess::seqTrim (mc);
        check ((int) SelfTestAccess::sequences (mc)[(size_t) (0)].points.size() == 3,
               "sequences: Trim drops the points after the selection",
               juce::String ((int) SelfTestAccess::sequences (mc)[(size_t) (0)].points.size()) + " points");
        mc.undo();
        check ((int) SelfTestAccess::sequences (mc)[(size_t) (0)].points.size() == 4, "sequences: Trim is one undo step");

        // Replace re-records from the selected point, keeping what came before
        SelfTestAccess::seqSelectPoint (mc, 2);   // t = 1.0
        SelfTestAccess::seqReplace (mc);
        check (SelfTestAccess::seqRecording (mc), "sequences: Replace arms the recorder");
        SelfTestAccess::seqAppend (mc, 1.2, 0, 1.2);
        SelfTestAccess::seqRecordToggle (mc);
        check ((int) SelfTestAccess::sequences (mc)[(size_t) (0)].points.size() == 4
               && std::abs (SelfTestAccess::sequences (mc)[(size_t) (0)].points[(size_t) (3)].t - 1.2) < 1e-9,
               "sequences: Replace keeps the head and re-records the tail",
               juce::String ((int) SelfTestAccess::sequences (mc)[(size_t) (0)].points.size()) + " points: "
               + juce::String (SelfTestAccess::sequences (mc)[(size_t) (0)].points[(size_t) (0)].t) + ","
               + juce::String (SelfTestAccess::sequences (mc)[(size_t) (0)].points[(size_t) (1)].t) + ","
               + juce::String (SelfTestAccess::sequences (mc)[(size_t) (0)].points[(size_t) (2)].t) + ","
               + juce::String (SelfTestAccess::sequences (mc)[(size_t) (0)].points[(size_t) (3)].t));

        // overwriting an existing take asks twice
        const int before = (int) SelfTestAccess::sequences (mc)[(size_t) (0)].points.size();
        SelfTestAccess::seqRecordToggle (mc);
        check (! SelfTestAccess::seqRecording (mc) && (int) SelfTestAccess::sequences (mc)[(size_t) (0)].points.size() == before,
               "sequences: the first Record press only asks");
        SelfTestAccess::seqRecordToggle (mc);
        check (SelfTestAccess::seqRecording (mc), "sequences: the second press overwrites");
        SelfTestAccess::seqAppend (mc, 0.3, 0, 0.3);
        SelfTestAccess::seqRecordToggle (mc);

        // the ordinary transport Stop releases the sequence source
        SelfTestAccess::seqPlayToggle (mc);
        check (SelfTestAccess::seqPlayActive (mc), "sequences: sequence playback is armed");
        SelfTestAccess::stopPlayback (mc);
        check (! SelfTestAccess::seqPlayActive (mc),
               "sequences: the ordinary Stop returns to the internal transport");
    }

    // U7f's residue: the Play pairing. startSequencePlayback stores three
    // transport atomics and never marks (MainComponentControls.cpp
    // :2011-2017) - the publish is the half that is real, because the audio
    // thread looks the performance up in the snapshot it holds and silently
    // stops when the newest publication does not carry it
    // (MainComponentAudio.cpp:1393-1400). The Play path carries two
    // model-snapshot publications, both by contract: the handover publish
    // that carries the take (MainComponentControls.cpp:2014), and the WP7
    // preview cancellation inside the transport outcome callback
    // (MainComponentAudio.cpp:284 -> MainComponentSampleExtract.cpp:438),
    // whose rule is that a cancellation is published immediately so a stale
    // route cannot revive the old preview on the audio thread. The publish
    // count is the half a later hand could drop; the pumped block is the
    // half that proves the handover end to end; the depth and the revision
    // are the halves a later hand could "fix" by marking. All mutations sit
    // in their own statements: every check reads the model only after the
    // mutation has settled.
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        check (mc.loadFromVar (juce::JSON::parse (
                   R"({"currentPage":0,"pages":[{"duration":2.0,"arcs":[]}]})")),
               "sequences: the Play-pairing piece loads");
        SelfTestAccess::openSeqPanel (mc);
        SelfTestAccess::seqRecordToggle (mc);
        SelfTestAccess::seqAppend (mc, 0.5, 0, 0.25);
        SelfTestAccess::seqAppend (mc, 1.0, 0, 0.75);
        SelfTestAccess::seqRecordToggle (mc);
        check (! SelfTestAccess::seqRecording (mc)
                   && (int) SelfTestAccess::sequences (mc)[(size_t) (0)].points.size() >= 2,
               "sequences: the Play-pairing rig records a take",
               juce::String ((int) SelfTestAccess::sequences (mc)[(size_t) (0)].points.size())
                   + " points");

        mc.prepareToPlay (512, 48000.0);
        const int depth0 = SelfTestAccess::undoDepth (mc);
        const std::uint64_t rev0 = SelfTestAccess::documentRevision (mc);
        const int pubs0 = SelfTestAccess::snapshotPublisher (mc).publishCount();

        SelfTestAccess::seqPlayToggle (mc);
        const int pubsAfterPlay = SelfTestAccess::snapshotPublisher (mc).publishCount();
        const int revDelta = (int) (SelfTestAccess::documentRevision (mc) - rev0);
        check (SelfTestAccess::seqPlayActive (mc)
                   && SelfTestAccess::undoDepth (mc) == depth0
                   && revDelta == 0
                   && pubsAfterPlay == pubs0 + 2,
               "sequences: Play on a recorded performance publishes and takes no step",
               juce::String (pubsAfterPlay - pubs0)
                   + " publish(es), depth " + juce::String (SelfTestAccess::undoDepth (mc))
                   + ", revision delta " + juce::String (revDelta));

        juce::AudioBuffer<float> out (2, 512);
        juce::AudioSourceChannelInfo info (&out, 0, out.getNumSamples());
        out.clear();
        mc.getNextAudioBlock (info);
        check (SelfTestAccess::seqPlayActive (mc)
                   && SelfTestAccess::undoDepth (mc) == depth0
                   && SelfTestAccess::documentRevision (mc) == rev0,
               "sequences: the first block keeps the take the publication carried",
               SelfTestAccess::seqPlayActive (mc) ? "still armed" : "the audio cleared it");

        SelfTestAccess::seqPlayToggle (mc);
        check (! SelfTestAccess::seqPlayActive (mc)
                   && SelfTestAccess::undoDepth (mc) == depth0
                   && SelfTestAccess::documentRevision (mc) == rev0,
               "sequences: Stop ends the transport and still takes no step");
        mc.releaseResources();
    }
    // WP4-c: a hostile file is clamped to the pages and the limits.
    // WP4-c: a hostile file is clamped to the pages and the limits.
    // WP4-c: a hostile file is clamped to the pages and the limits.
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        const juce::String json = R"({"currentPage":0,"pages":[{"duration":2.0,"arcs":[]}],"sequences":[{"id":1,"name":"Hostile","points":[{"t":1.0,"page":9,"pos":99.0},{"t":0.5,"page":0,"pos":0.5},{"t":0.5,"page":0,"pos":0.6}]},{"id":2,"name":"Second","points":[{"t":0,"page":0,"pos":0},{"t":1,"page":0,"pos":1}]},{"id":3,"name":"Third","points":[{"t":0,"page":0,"pos":0}]}]})";
        check (mc.loadFromVar (juce::JSON::parse (json)), "sequences: the hostile piece loads");
        check ((int) SelfTestAccess::sequences (mc).size() == 2, "sequences: the sequence bank is capped",
               juce::String ((int) SelfTestAccess::sequences (mc).size()) + " sequences");
        check (SelfTestAccess::sequences (mc)[(size_t) (0)].points[(size_t) (1)].page == 0
               && SelfTestAccess::sequences (mc)[(size_t) (0)].points[(size_t) (1)].pos <= 2.0,
               "sequences: the pages and positions are clamped to the piece");
        check (SelfTestAccess::sequences (mc)[(size_t) (0)].points[(size_t) (0)].t <= SelfTestAccess::sequences (mc)[(size_t) (0)].points[(size_t) (1)].t,
               "sequences: the points are sorted and deduplicated in time");
    }

    // WP4-d: an old piece has no sequences.
    // WP4-d: an old piece has no sequences.
    // WP4-d: an old piece has no sequences.
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        const juce::String oldJson = R"({"currentPage":0,"pages":[{"duration":2.0,"arcs":[]}]})";
        check (mc.loadFromVar (juce::JSON::parse (oldJson)) && (int) SelfTestAccess::sequences (mc).size() == 0,
               "sequences: an old piece has no sequences");
    }
}

