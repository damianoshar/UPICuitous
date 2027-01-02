#pragma once

//==============================================================================
// The model's format checks (R8.2).
//
// The WP10 format lifts: envelopes, arcs, wavetables and the page duration.
//
// The checks are unchanged; the split only groups them by subsystem.
// SelfTestModel.cpp stays the one translation unit the Android source list
// names, so the split is header-only.

#include "HostTestAccess.h"
#include "../ExactValue.h"
#include <JuceHeader.h>
#include "SelfTest.h"
#include "SelfTestAccess.h"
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
// WP10 (part 1): the envelope bank grows from 50 to 128.
//
// The cap is only the first half of the lift. The bank has to survive the
// piece format (a piece that carries 128 envelopes loads all of them, and
// one that carries more is truncated with a message), the app's commands
// have to refuse the 129th with a clear reason and without leaving an undo
// step behind, and the worst-case bank - 128 envelopes of 1000 points each
// - has to come back from the JSON round trip with every point intact.
//
// The realtime cost of the bigger bank is measured in the benchmark next to
// the worst-case page (Source/SelfTestAudio.cpp): the engine finds an
// envelope by a linear scan, so the deepest scan is measured against the
// shallowest one.
void upic::runWP10EnvelopeChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // --- the cap ------------------------------------------------------------
    check (upic::limits::kMaxEnvelopes == 128,
           "WP10 the envelope bank holds 128 envelopes",
           juce::String (upic::limits::kMaxEnvelopes));

    // A piece with a full bank: 128 envelopes and one page that uses the
    // first one.
    auto makePiece = [] (int envCount)
    {
        upic::PieceModel m;
        for (int i = 0; i < envCount; ++i)
        {
            upic::Envelope e (i, "Env " + juce::String (i), upic::paletteColour (i));
            e.presetFlat();
            m.envelopes.push_back (e);
        }
        upic::Page pg;
        pg.durationSec = 4.0;
        pg.nextArcId = 2;
        upic::Arc a;
        a.id = 1; a.mode = 0; a.waveformId = 0; a.envelopeId = 0;
        a.intensity = 0.8f;
        a.points = { { 0.0, 220.0 }, { 2.0, 440.0 } };
        pg.arcs.push_back (a);
        m.pages.push_back (pg);
        return m;
    };

    // --- a piece at the cap -------------------------------------------------
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        mc.setSize (1280, 800);
        check (mc.loadFromVar (upic::pieceToVar (makePiece (upic::limits::kMaxEnvelopes))),
               "WP10 the piece with 128 envelopes loads");
        check ((int) SelfTestAccess::envelopes (mc).size() == upic::limits::kMaxEnvelopes,
               "WP10 the whole bank is kept",
               juce::String ((int) SelfTestAccess::envelopes (mc).size()));
        check (SelfTestAccess::libraryItemCount (mc, upic::UserAssetKind::Envelope) == upic::limits::kMaxEnvelopes,
               "WP10 the library lists the whole bank",
               juce::String (SelfTestAccess::libraryItemCount (mc, upic::UserAssetKind::Envelope)));
        check (SelfTestAccess::envelopes (mc)[(size_t) (upic::limits::kMaxEnvelopes - 1)].id
                   == upic::limits::kMaxEnvelopes - 1
               && SelfTestAccess::envelopes (mc)[(size_t) (upic::limits::kMaxEnvelopes - 1)].name
                   == "Env " + juce::String (upic::limits::kMaxEnvelopes - 1),
               "WP10 the last envelope of the bank is the last one",
               SelfTestAccess::envelopes (mc)[(size_t) (upic::limits::kMaxEnvelopes - 1)].name);

        // --- the list and the layout ----------------------------------------
        // The bank is shown in the envelope editor's selector, which is the
        // library manager's own list (it carries the names and the use
        // counts). The whole bank has to fit in it, and the row has to
        // survive a window that is too small for it.
        {
            std::function<juce::Component*(juce::Component&, const juce::String&)> findByName =
                [&findByName](juce::Component& c, const juce::String& n) -> juce::Component* {
                    if (c.getName() == n) return &c;
                    for (int i = 0; i < c.getNumChildComponents(); ++i)
                        if (auto* r = findByName (*c.getChildComponent (i), n)) return r;
                    return nullptr;
                };
            auto* selector = dynamic_cast<juce::ComboBox*> (findByName (mc, "envEditBox"));
            auto* row = findByName (mc, "envLib");
            check (selector != nullptr && selector->getNumItems() == upic::limits::kMaxEnvelopes,
                   "WP10 the envelope list holds the whole bank",
                   selector != nullptr ? juce::String (selector->getNumItems())
                                       : juce::String ("no list"));
            mc.setSize (900, 600);
            check (selector != nullptr && row != nullptr
                   && selector->getWidth() > 0
                   && row->getLocalBounds().contains (selector->getBounds()),
                   "WP10 the envelope list still has a place in the layout",
                   selector != nullptr ? selector->getBounds().toString() : juce::String ("no list"));
        }

        // --- the 129th is refused and says so -------------------------------
        const int depth0 = mc.undoDepth();
        mc.beginEdit ("New envelope");
        const bool added = mc.libraryNewEnvelope();
        mc.endEdit();
        check (! added && (int) SelfTestAccess::envelopes (mc).size() == upic::limits::kMaxEnvelopes,
               "WP10 the 129th envelope is refused",
               juce::String ((int) SelfTestAccess::envelopes (mc).size()));
        check (SelfTestAccess::flashMessage (mc).contains (juce::String (upic::limits::kMaxEnvelopes)),
               "WP10 the refusal names the cap",
               SelfTestAccess::flashMessage (mc));
        check (mc.undoDepth() == depth0,
               "WP10 a refused envelope leaves no undo step",
               juce::String (mc.undoDepth()) + " vs " + juce::String (depth0));

        // --- a piece over the cap is truncated and says so ------------------
        auto mc2Holder = std::make_unique<MainComponent> (true);
        auto& mc2 = *mc2Holder;
        mc2.setSize (1280, 800);
        check (mc2.loadFromVar (upic::pieceToVar (makePiece (upic::limits::kMaxEnvelopes + 1))),
               "WP10 the piece with 129 envelopes loads");
        check ((int) SelfTestAccess::envelopes (mc2).size() == upic::limits::kMaxEnvelopes,
               "WP10 the 129th envelope is dropped",
               juce::String ((int) SelfTestAccess::envelopes (mc2).size()));
        check (SelfTestAccess::flashMessage (mc2).contains ("1 envelope"),
               "WP10 the dropped envelope is reported",
               SelfTestAccess::flashMessage (mc2));
    }

    // --- the worst-case bank survives the round trip -----------------------
    {
        upic::PieceModel m;
        for (int i = 0; i < upic::limits::kMaxEnvelopes; ++i)
        {
            upic::Envelope e (i, "Env " + juce::String (i), upic::paletteColour (i));
            e.points.clear();
            for (int k = 0; k < upic::limits::kMaxPointsPerEnvelope; ++k)
                e.points.push_back ({ (float) k / (float) (upic::limits::kMaxPointsPerEnvelope - 1),
                                      (float) (k % 64) / 64.0f });
            m.envelopes.push_back (e);
        }
        upic::Page pg;
        pg.durationSec = 4.0;
        pg.nextArcId = 2;
        upic::Arc a;
        a.id = 1; a.mode = 0; a.waveformId = 0; a.envelopeId = 0;
        a.intensity = 0.8f;
        a.points = { { 0.0, 220.0 }, { 2.0, 440.0 } };
        pg.arcs.push_back (a);
        m.pages.push_back (pg);

        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        mc.setSize (1280, 800);
        check (mc.loadFromVar (upic::pieceToVar (m)),
               "WP10 the worst-case bank loads");
        check ((int) SelfTestAccess::envelopes (mc).size() == upic::limits::kMaxEnvelopes,
               "WP10 the worst-case bank keeps every envelope",
               juce::String ((int) SelfTestAccess::envelopes (mc).size()));
        const auto first = SelfTestAccess::envelopePoints (mc, 0);
        const auto last = SelfTestAccess::envelopePoints (mc, upic::limits::kMaxEnvelopes - 1);
        check ((int) first.size() == upic::limits::kMaxPointsPerEnvelope
               && (int) last.size() == upic::limits::kMaxPointsPerEnvelope,
               "WP10 the worst-case bank keeps every point",
               juce::String (first.size()) + " / " + juce::String (last.size()));
        check (! first.empty() && ! last.empty()
               && std::abs (first.front().x - 0.0f) < 1e-6f
               && std::abs (first.back().x - 1.0f) < 1e-6f
               && std::abs (last.front().x - 0.0f) < 1e-6f
               && std::abs (last.back().x - 1.0f) < 1e-6f
               && std::abs (first.back().y - (float) ((upic::limits::kMaxPointsPerEnvelope - 1) % 64) / 64.0f) < 1e-6f,
               "WP10 the worst-case bank keeps the shape of its points",
               juce::String (first.back().y, 4) + " / " + juce::String (last.back().y, 4));
    }
}

//==============================================================================
// WP10 (part 2): the page holds 4000 arcs.
//
// The cap is the piece format's guard against a hostile file, and the
// engine has to be able to carry a page that is full: the voice pools and
// the overload guard's table are sized for the cap, and a full page must
// not run out of them. The realtime cost of the full page is measured by
// the benchmark next to the worst-case page (Source/SelfTestAudio.cpp): it
// renders the page the cap allows and compares it with a tenth of itself.
void upic::runWP10ArcChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // --- the cap ------------------------------------------------------------
    check (upic::limits::kMaxArcsPerPage == 4000,
           "WP10 a page holds 4000 arcs",
           juce::String (upic::limits::kMaxArcsPerPage));

    // --- a page at the cap -------------------------------------------------
    {
        upic::PieceModel m;
        upic::Page pg;
        pg.durationSec = 10.0;
        pg.nextArcId = upic::limits::kMaxArcsPerPage + 1;
        for (int i = 0; i < upic::limits::kMaxArcsPerPage; ++i)
        {
            upic::Arc a;
            a.id = i + 1;
            a.mode = 0; a.waveformId = 0; a.envelopeId = 0;
            a.intensity = 0.5f;
            a.points = { { 0.0, 220.0 }, { 10.0, 220.0 } };
            pg.arcs.push_back (a);
        }
        m.pages.push_back (pg);

        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        mc.setSize (1280, 800);
        check (mc.loadFromVar (upic::pieceToVar (m)),
               "WP10 the piece with 4000 arcs loads");
        check ((int) HostTestAccess::page (mc).arcs.size() == upic::limits::kMaxArcsPerPage,
               "WP10 the whole page is kept",
               juce::String ((int) HostTestAccess::page (mc).arcs.size()));
    }

    // --- the voice pools hold a full page ---------------------------------
    {
        // A PM arc takes a voice slot of its own, so a page of PM arcs is
        // the page the pools have to carry.
        const int arcs = upic::limits::kMaxArcsPerPage;
        upic::Page pg;
        pg.durationSec = 10.0;
        for (int i = 0; i < arcs; ++i)
        {
            upic::Arc a;
            a.id = i + 1;
            a.mode = 3; // phase modulation: a voice of its own
            a.waveformId = 0; a.envelopeId = 0;
            a.pmRatio = 1.5; a.pmIndex = 0.4; a.pmFeedback = 0.1;
            a.intensity = 0.2f;
            a.points = { { 0.0, 220.0 }, { 10.0, 220.0 } };
            pg.arcs.push_back (a);
        }
        const auto waves = upic::defaultWaveforms();
        const auto envs = upic::defaultEnvelopes();
        const std::vector<upic::SampleSlot> noSlots;
        const int sr = 48000, blk = 512;
        UpicEngine eng; eng.prepare (sr, blk);
        juce::AudioBuffer<float> buf (2, blk);
        eng.render (pg, 0.0, waves, envs, noSlots, buf.getWritePointer (0),
                    buf.getWritePointer (1), blk, 0.8f, 1.0, false);
        check (SelfTestAccess::activeVoiceCount (eng) == arcs,
               "WP10 the voice pools hold a full page",
               juce::String (SelfTestAccess::activeVoiceCount (eng)));
    }

    // --- the guard can fade a whole page ----------------------------------
    {
        const int arcs = upic::limits::kMaxArcsPerPage;
        upic::Page pg;
        pg.durationSec = 10.0;
        for (int i = 0; i < arcs; ++i)
        {
            upic::Arc a;
            a.id = i + 1;
            a.mode = 0; a.waveformId = 0; a.envelopeId = 0;
            // every arc has its own level, so the guard's ranking has no ties
            a.intensity = 1.0f - (float) i / (float) arcs;
            a.points = { { 0.0, 220.0 }, { 10.0, 220.0 } };
            pg.arcs.push_back (a);
        }
        const auto waves = upic::defaultWaveforms();
        const auto envs = upic::defaultEnvelopes();
        const std::vector<upic::SampleSlot> noSlots;
        const int sr = 48000, blk = 512;
        UpicEngine eng; eng.prepare (sr, blk);
        eng.setOverloadGuardEnabled (true);
        SelfTestAccess::setGuardLimit (eng, 100);
        juce::AudioBuffer<float> buf (2, blk);
        eng.render (pg, 0.0, waves, envs, noSlots, buf.getWritePointer (0),
                    buf.getWritePointer (1), blk, 0.8f, 1.0, false);
        check (upic::exactlyEqual (SelfTestAccess::guardGain (eng, 1), 1.0f),
               "WP10 the guard keeps the loudest arc of a full page",
               juce::String (SelfTestAccess::guardGain (eng, 1), 3));
        check (upic::exactlyEqual (SelfTestAccess::guardGain (eng, arcs), 0.0f),
               "WP10 the guard fades the quietest arc of a full page",
               juce::String (SelfTestAccess::guardGain (eng, arcs), 3));

        // the next block skips the faded arcs: every one of them has to be
        // found in the guard's table, so a table that was too small for the
        // page would show up here as arcs that are still sounding
        eng.render (pg, (double) blk / 48000.0, waves, envs, noSlots,
                    buf.getWritePointer (0), buf.getWritePointer (1), blk, 0.8f, 1.0, false);
        check (eng.guardState().silenced == arcs - 100,
               "WP10 the guard tracks every faded arc of a full page",
               juce::String (eng.guardState().silenced) + " of "
               + juce::String (arcs - 100));
    }
}

//==============================================================================
// WP10 (part 3): a wavetable may hold up to 4096 samples.
//
// The default bank and the generators stay at 1024 samples, so the
// product's own sound does not move - the golden render locks that. What
// the lift adds is a ceiling: a wave's own sample count is its length. The
// piece carries it, the editor draws and paints at it, and the engine reads
// it through valueAt(), which is the only place the oscillator touches the
// table.
void upic::runWP10WaveChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // --- the two sizes ------------------------------------------------------
    check (upic::kWaveSize == 1024 && upic::kMaxWaveSize == 4096,
           "WP10 a wavetable holds up to 4096 samples, 1024 by default",
           juce::String (upic::kWaveSize) + " / " + juce::String (upic::kMaxWaveSize));

    // A ramp over the whole cap: a read at the default size lands on a
    // quarter of the table, so the two lengths are told apart by the value.
    auto makeRamp = [] (int id, int n)
    {
        upic::Waveform w (id, "Ramp " + juce::String (n), juce::Colours::white);
        w.samples.assign ((size_t) n, 0.0f);
        for (int i = 0; i < n; ++i)
            w.samples[(size_t) i] = (float) i / (float) (n - 1);
        return w;
    };

    // --- the default bank keeps its size ------------------------------------
    {
        const auto waves = upic::defaultWaveforms();
        bool allDefault = ! waves.empty();
        for (const auto& w : waves)
            allDefault = allDefault && (int) w.samples.size() == upic::kWaveSize;
        check (allDefault, "WP10 the default bank is still 1024 samples long",
               juce::String ((int) waves.size()) + " waves");
    }

    // --- a wave is read over its own samples --------------------------------
    {
        const auto w = makeRamp (0, upic::kMaxWaveSize);
        check (std::abs (w.valueAt (0.5) - (float) 2048 / 4095.0f) < 2.0e-3f,
               "WP10 a 4096-sample wave is read over its own samples",
               juce::String (w.valueAt (0.5), 4));
        check (std::abs (w.valueAt (0.75) - (float) 3072 / 4095.0f) < 2.0e-3f
               && std::abs (w.valueAt (0.0)) < 1.0e-6f
               && std::abs (w.valueAt (1.0)) < 2.0e-3f,
               "WP10 the phase runs over the whole 4096-sample table",
               juce::String (w.valueAt (0.75), 4));
    }

    // --- the piece carries the length ---------------------------------------
    {
        upic::PieceModel m;
        m.waveforms = upic::defaultWaveforms();
        m.waveforms.push_back (makeRamp (6, upic::kMaxWaveSize));
        m.envelopes = upic::defaultEnvelopes();
        upic::Page pg;
        pg.durationSec = 4.0;
        pg.nextArcId = 2;
        upic::Arc a;
        a.id = 1; a.mode = 0; a.waveformId = 6; a.envelopeId = 0; a.intensity = 0.8f;
        a.points = { { 0.0, 220.0 }, { 4.0, 440.0 } };
        pg.arcs.push_back (a);
        m.pages.push_back (pg);

        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        mc.setSize (1280, 800);
        check (mc.loadFromVar (upic::pieceToVar (m)),
               "WP10 the piece with a 4096-sample wave loads");
        check ((int) SelfTestAccess::waveforms (mc).size() == 7
               && upic::exactlyEqual (SelfTestAccess::waveformSample (mc, 6, 0), 0.0f)
               && std::abs (SelfTestAccess::waveformSample (mc, 6, 2048) - 2048.0f / 4095.0f) < 2.0e-3f
               && std::abs (SelfTestAccess::waveformSample (mc, 6, upic::kMaxWaveSize - 1) - 1.0f) < 1.0e-6f,
               "WP10 the piece keeps every sample of the 4096-sample wave",
               juce::String (SelfTestAccess::waveformSample (mc, 6, upic::kMaxWaveSize - 1), 4));

        const auto fresh = upic::defaultWaveforms();
        check ((int) fresh.size() >= 1
               && std::abs (SelfTestAccess::waveformSample (mc, 0, upic::kWaveSize - 1)
                            - fresh[0].samples[(size_t) upic::kWaveSize - 1]) < 1.0e-6f,
               "WP10 the default waves keep their own samples");
    }

    // --- the engine reads past the default table ---------------------------
    {
        // all zeros but one spike at sample 3072: a read over 1024 samples
        // would never reach it, and the page would be silent
        upic::Waveform spike (0, "Spike", juce::Colours::white);
        spike.samples.assign ((size_t) upic::kMaxWaveSize, 0.0f);
        spike.samples[3072] = 1.0f;
        upic::Page pg;
        pg.durationSec = 2.0;
        pg.nextArcId = 2;
        upic::Arc a;
        a.id = 1; a.mode = 0; a.waveformId = 0; a.envelopeId = 0; a.intensity = 1.0f;
        a.points = { { 0.0, 220.0 }, { 2.0, 220.0 } };
        pg.arcs.push_back (a);
        const std::vector<upic::Waveform> waves { spike };
        const auto envs = upic::defaultEnvelopes();
        const std::vector<upic::SampleSlot> noSlots;
        const int sr = 48000, blk = 512;
        UpicEngine eng; eng.prepare (sr, blk);
        juce::AudioBuffer<float> buf (2, blk);
        float peak = 0.0f;
        for (int b = 0; b < 40; ++b)
        {
            buf.clear();
            eng.render (pg, (double) b * blk / sr, waves, envs, noSlots,
                        buf.getWritePointer (0), buf.getWritePointer (1), blk, 0.8f, 1.0, false);
            peak = juce::jmax (peak, buf.getMagnitude (0, blk));
        }
        check (peak > 0.01f,
               "WP10 the engine reads the wave past its 1024th sample",
               juce::String (peak, 4));
    }

    // --- a table over the cap is cut when it is read ------------------------
    {
        auto payload = upic::waveformToVar (makeRamp (0, upic::kMaxWaveSize));
        if (auto* obj = payload.getDynamicObject())
            if (auto* arr = obj->getProperty ("samples").getArray())
                arr->add (0.5);
        const auto clamped = upic::waveformFromVar (payload, 0);
        check ((int) clamped.samples.size() == upic::kMaxWaveSize,
               "WP10 a wavetable over the cap is cut when it is read",
               juce::String (clamped.samples.size()));

        auto* empty = new juce::DynamicObject();
        const auto fallback = upic::waveformFromVar (juce::var (empty), 3);
        check ((int) fallback.samples.size() == upic::kWaveSize && fallback.id == 3,
               "WP10 a wavetable without samples keeps the default size",
               juce::String ((int) fallback.samples.size()));
    }

    // --- the user library takes the whole range ----------------------------
    {
        const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory)
                             .getChildFile ("upic_wp10_wave_selftest");
        root.deleteRecursively();
        root.createDirectory();
        const bool hadRoot = SelfTestAccess::libraryRootIsOverridden ();
        const auto previousRoot = upic::library_repository::rootFolder();
        SelfTestAccess::setLibraryRoot (root);

        auto payloadWith = [] (int n)
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("id", 1);
            o->setProperty ("name", "Table");
            juce::Array<juce::var> arr;
            arr.ensureStorageAllocated (n);
            for (int i = 0; i < n; ++i)
                arr.add (std::sin (2.0 * juce::MathConstants<double>::pi * i / (double) n));
            o->setProperty ("samples", arr);
            return juce::var (o);
        };

        juce::String error;
        check (upic::library_repository::publish (upic::UserAssetKind::Wave, 1, "Long",
                                           juce::Colours::white,
                                           payloadWith (upic::kMaxWaveSize), error),
               "WP10 the library accepts a 4096-sample wavetable", error);
        error.clear();
        check (! upic::library_repository::publish (upic::UserAssetKind::Wave, 1, "Too Long",
                                             juce::Colours::white,
                                             payloadWith (upic::kMaxWaveSize + 1), error)
               && error.contains ("4096"),
               "WP10 the library refuses a 4097-sample wavetable", error);
        error.clear();
        check (upic::library_repository::publish (upic::UserAssetKind::Wave, 2, "Short",
                                           juce::Colours::white, payloadWith (2), error),
               "WP10 the library accepts a two-sample wavetable", error);
        error.clear();
        check (! upic::library_repository::publish (upic::UserAssetKind::Wave, 3, "One",
                                             juce::Colours::white, payloadWith (1), error)
               && error.contains ("samples"),
               "WP10 the library refuses a one-sample wavetable", error);
        const int stored = upic::library_repository::folderFor (upic::UserAssetKind::Wave)
                              .findChildFiles (juce::File::findFiles, false, "*.json").size();
        check (stored == 2,
               "WP10 the library holds the two accepted wavetables",
               juce::String (stored));

        if (hadRoot)
            SelfTestAccess::setLibraryRoot (previousRoot);
        else
            SelfTestAccess::clearLibraryRoot ();
        root.deleteRecursively();
    }
}

//==============================================================================
// WP10 (part 4): a page may last an hour.
//
// The page duration is the piece's clock, and its ceiling was twelve
// minutes. The lift is a parser bound and a control range; the heavy half
// is the export, which streams the page to disk block by block - that
// check lives with the export checks (Source/SelfTestFiles.cpp), next to
// the peak-memory probe. The performance's own clock follows the page's, so
// a sparse gesture can reach the end of a long page.
void upic::runWP10PageChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    check (upic::exactlyEqual (upic::kMaxPageSeconds, 3600.0),
           "WP10 a page may last an hour",
           juce::String (upic::kMaxPageSeconds, 0) + " s");

    // --- the parser keeps the long duration --------------------------------
    {
        const auto pg = upic::pageFromVar (juce::JSON::parse (
            "{\"duration\":3599.0,\"arcs\":[{\"id\":1,\"points\":["
            "{\"t\":0,\"f\":220},{\"t\":3500,\"f\":440}]}]}"));
        check (std::abs (pg.durationSec - 3599.0) < 1e-9,
               "WP10 a 59-minute page loads",
               juce::String (pg.durationSec, 1) + " s");
        check (pg.arcs.size() == 1 && pg.arcs[0].points.size() == 2
               && std::abs (pg.arcs[0].points.back().t - 3500.0) < 1e-9,
               "WP10 an arc keeps a time late in the hour",
               pg.arcs.empty() ? juce::String ("no arc")
                               : juce::String (pg.arcs[0].points.back().t, 1) + " s");
    }

    // --- a page over the cap is pulled back --------------------------------
    {
        const auto pg = upic::pageFromVar (juce::JSON::parse (
            "{\"duration\":7201.0,\"arcs\":[{\"id\":1,\"points\":["
            "{\"t\":0,\"f\":220},{\"t\":7200,\"f\":440}]}]}"));
        check (std::abs (pg.durationSec - upic::kMaxPageSeconds) < 1e-9,
               "WP10 a page over the cap is pulled back to the cap",
               juce::String (pg.durationSec, 1) + " s");
        check (pg.arcs.size() == 1
               && pg.arcs[0].points.back().t <= upic::kMaxPageSeconds,
               "WP10 an arc past the cap is pulled back too",
               pg.arcs.empty() ? juce::String ("no arc")
                               : juce::String (pg.arcs[0].points.back().t, 1) + " s");
    }

    // --- the app carries the long page -------------------------------------
    {
        upic::PieceModel m;
        upic::Page pg;
        pg.durationSec = upic::kMaxPageSeconds;
        pg.nextArcId = 2;
        upic::Arc a;
        a.id = 1; a.mode = 0; a.waveformId = 0; a.envelopeId = 0; a.intensity = 0.8f;
        a.points = { { 0.0, 220.0 }, { 3500.0, 440.0 } };
        pg.arcs.push_back (a);
        m.pages.push_back (pg);

        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        mc.setSize (1280, 800);
        check (mc.loadFromVar (upic::pieceToVar (m)),
               "WP10 the piece with an hour-long page loads");
        check (std::abs (HostTestAccess::page (mc).durationSec - upic::kMaxPageSeconds) < 1e-9,
               "WP10 the app keeps the long duration",
               juce::String (HostTestAccess::page (mc).durationSec, 1) + " s");

        std::function<juce::Component*(juce::Component&, const juce::String&)> findByName =
            [&findByName](juce::Component& c, const juce::String& n) -> juce::Component* {
                if (c.getName() == n) return &c;
                for (int i = 0; i < c.getNumChildComponents(); ++i)
                    if (auto* r = findByName (*c.getChildComponent (i), n)) return r;
                return nullptr;
            };
        auto* slider = dynamic_cast<juce::Slider*> (findByName (mc, "durSlider"));
        check (slider != nullptr
               && std::abs (slider->getMaximum() - upic::kMaxPageSeconds) < 1e-9,
               "WP10 the duration control reaches the cap",
               slider != nullptr ? juce::String (slider->getMaximum(), 0) + " s"
                                 : juce::String ("no control"));
    }

    // --- a sparse performance reaches the end of the page -------------------
    {
        const auto seq = upic::performanceSequenceFromVar (juce::JSON::parse (
            "{\"id\":1,\"name\":\"Long\",\"points\":["
            "{\"t\":0,\"page\":0,\"pos\":0},{\"t\":3500,\"page\":0,\"pos\":3500}]}"), 1);
        check ((int) seq.points.size() == 2
               && std::abs (seq.points.back().t - 3500.0) < 1e-9
               && std::abs (seq.points.back().pos - 3500.0) < 1e-9,
               "WP10 a performance can reach the end of the hour",
               (int) seq.points.size() == 0 ? juce::String ("no points")
                                            : juce::String (seq.points.back().t, 1) + " s");
    }

    // --- the user library takes a point late in the hour --------------------
    {
        const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory)
                             .getChildFile ("upic_wp10_page_selftest");
        root.deleteRecursively();
        root.createDirectory();
        const bool hadRoot = SelfTestAccess::libraryRootIsOverridden ();
        const auto previousRoot = upic::library_repository::rootFolder();
        SelfTestAccess::setLibraryRoot (root);

        auto sequenceWith = [] (double lastPos)
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("id", 1);
            o->setProperty ("name", "Long");
            juce::Array<juce::var> points;
            for (double pos : { 0.0, lastPos })
            {
                auto* p = new juce::DynamicObject();
                p->setProperty ("t", pos);
                p->setProperty ("page", 0);
                p->setProperty ("pos", pos);
                points.add (juce::var (p));
            }
            o->setProperty ("points", points);
            return juce::var (o);
        };

        juce::String error;
        check (upic::library_repository::publish (upic::UserAssetKind::Sequence, 1, "Long",
                                           juce::Colours::white,
                                           sequenceWith (3500.0), error),
               "WP10 the library accepts a sequence that reaches the hour", error);
        error.clear();
        check (! upic::library_repository::publish (upic::UserAssetKind::Sequence, 2, "Too Long",
                                             juce::Colours::white,
                                             sequenceWith (upic::kMaxPageSeconds + 1.0), error)
               && error.contains ("malformed"),
               "WP10 the library refuses a sequence past the hour", error);

        if (hadRoot)
            SelfTestAccess::setLibraryRoot (previousRoot);
        else
            SelfTestAccess::clearLibraryRoot ();
        root.deleteRecursively();
    }
}

