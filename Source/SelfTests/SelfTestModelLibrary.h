#pragma once

//==============================================================================
// The model's library checks (R8.2).
//
// The wavetable and envelope libraries and the drawn frequency and amplitude tables.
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
// F2/F3 (2026-11-17): the wavetable and envelope libraries. The bank
// commands, the use counts (every page, both envelope slots), the reference
// rewrite on delete, the caps, the fork-on-edit, the undo transaction and
// the JSON round trip.
void upic::runLibraryModelChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // A small piece with a known bank: waves 10/11/12, envelopes 20/21/22.
    // Page 0's arc 1 uses env 20 and PM env 21; the other arcs use env 20.
    // Two pages make the "every page" half of the use count testable.
    auto makePiece = [](int waveCount, int envCount, int pageCount, bool withArcs) -> juce::var
    {
        upic::PieceModel m;
        for (int i = 0; i < waveCount; ++i)
        {
            upic::Waveform w (10 + i, "Wave " + juce::String (10 + i),
                              upic::paletteColour (i));
            w.makeSine();
            m.waveforms.push_back (w);
        }
        for (int i = 0; i < envCount; ++i)
        {
            upic::Envelope e (20 + i, "Env " + juce::String (20 + i),
                              upic::paletteColour (i + 1));
            e.presetFlat();
            m.envelopes.push_back (e);
        }
        for (int p = 0; p < pageCount; ++p)
        {
            upic::Page pg;
            pg.durationSec = 4.0;
            pg.nextArcId = 3;
            if (withArcs)
            {
                upic::Arc a;
                a.id = 1; a.mode = 0; a.waveformId = 10; a.envelopeId = 20;
                a.pmIndexEnv = (p == 0 ? 21 : 0); a.intensity = 0.8f;
                a.points = { { 0.0, 220.0 }, { 2.0, 440.0 } };
                pg.arcs.push_back (a);

                upic::Arc b;
                b.id = 2; b.mode = 0; b.waveformId = 10; b.envelopeId = 20;
                b.intensity = 0.8f;
                b.points = { { 0.0, 330.0 }, { 2.0, 660.0 } };
                pg.arcs.push_back (b);
            }
            m.pages.push_back (pg);
        }
        return upic::pieceToVar (m);
    };

    auto mcHolder = std::make_unique<MainComponent> (true);
    auto& mc = *mcHolder;

    auto load = [&mc, &check, &makePiece] (int w, int e, int p, bool arcs)
    {
        const bool ok = mc.loadFromVar (makePiece (w, e, p, arcs));
        check (ok, "library test piece loads",
               juce::String (w) + "/" + juce::String (e) + "/" + juce::String (p));
    };
    auto edit = [&mc] (const juce::String& label, const std::function<bool()>& fn)
    {
        mc.beginEdit (label);
        const bool ok = fn();
        mc.endEdit();
        return ok;
    };
    auto waveIndex = [&mc] (int id)
    {
        for (int i = 0; i < (int) SelfTestAccess::waveforms (mc).size(); ++i)
            if (SelfTestAccess::waveforms (mc)[(size_t) (i)].id == id) return i;
        return -1;
    };
    auto envIndex = [&mc] (int id)
    {
        for (int i = 0; i < (int) SelfTestAccess::envelopes (mc).size(); ++i)
            if (SelfTestAccess::envelopes (mc)[(size_t) (i)].id == id) return i;
        return -1;
    };

    // --- the bank and its use counts -------------------------------------
    {
        load (3, 3, 2, true);
        check ((int) SelfTestAccess::waveforms (mc).size() == 3 && (int) SelfTestAccess::envelopes (mc).size() == 3,
               "library: the loaded bank has the piece's assets",
               juce::String ((int) SelfTestAccess::waveforms (mc).size()) + "/"
               + juce::String ((int) SelfTestAccess::envelopes (mc).size()));
        check (SelfTestAccess::libraryItemCount (mc, upic::UserAssetKind::Wave) == 3
               && SelfTestAccess::libraryItemCount (mc, upic::UserAssetKind::Envelope) == 3,
               "library: the managers list every asset",
               juce::String (SelfTestAccess::libraryItemCount (mc, upic::UserAssetKind::Wave)) + "/"
               + juce::String (SelfTestAccess::libraryItemCount (mc, upic::UserAssetKind::Envelope)));
        check (SelfTestAccess::waveformUseCount (mc, 10) == 4
               && SelfTestAccess::waveformUseCount (mc, 11) == 0
               && SelfTestAccess::waveformUseCount (mc, 12) == 0,
               "library: wave use counts span every page",
               juce::String (SelfTestAccess::waveformUseCount (mc, 10)));
        check (SelfTestAccess::envelopeUseCount (mc, 20) == 4
               && SelfTestAccess::envelopeUseCount (mc, 21) == 1
               && SelfTestAccess::envelopeUseCount (mc, 22) == 0,
               "library: envelope use counts include the PM index slot",
               juce::String (SelfTestAccess::envelopeUseCount (mc, 20)) + "/"
               + juce::String (SelfTestAccess::envelopeUseCount (mc, 21)));
        check (SelfTestAccess::document (mc).selection().wave == 10
               && SelfTestAccess::librarySelectedAssetId (mc, upic::UserAssetKind::Wave) == 10
               && SelfTestAccess::document (mc).selection().envelope == 20
               && SelfTestAccess::librarySelectedAssetId (mc, upic::UserAssetKind::Envelope) == 20,
               "library: the managers follow the model's selection");
        check (SelfTestAccess::libraryUses (mc, upic::UserAssetKind::Wave, 0) == 4
               && SelfTestAccess::libraryUses (mc, upic::UserAssetKind::Envelope, 0) == 4,
               "library: the manager rows show the use counts");
    }

    // --- Make unique: the fork is one undo step --------------------------
    {
        load (3, 3, 2, true);
        SelfTestAccess::selectWaveform (mc, 10);
        SelfTestAccess::selectArcs (mc, { 1 });
        const int before = (int) SelfTestAccess::waveforms (mc).size();
        const int depth0 = mc.undoDepth();
        const bool ok = edit ("Make the wavetable unique",
                              [&mc]{ return mc.libraryMakeWaveUnique(); });
        const int fresh = SelfTestAccess::document (mc).selection().wave;
        check (ok && (int) SelfTestAccess::waveforms (mc).size() == before + 1 && fresh != 10,
               "library: Make unique gives the selection a private wavetable",
               juce::String (fresh));
        check (SelfTestAccess::waveformUseCount (mc, fresh) == 1
               && SelfTestAccess::waveformUseCount (mc, 10) == 3,
               "library: only the selected arcs move to the fork",
               juce::String (SelfTestAccess::waveformUseCount (mc, fresh)) + "/"
               + juce::String (SelfTestAccess::waveformUseCount (mc, 10)));
        check (upic::selftest::arcWaveformId (mc, 1) == fresh
               && upic::selftest::arcWaveformId (mc, 2) == 10
               && upic::selftest::pageArcWaveformId (mc, 1, 1) == 10,
               "library: the fork rewrites only the current page's selection");
        check (mc.undoDepth() == depth0 + 1,
               "library: Make unique is one undo step",
               juce::String (mc.undoDepth()) + " vs " + juce::String (depth0 + 1));
        mc.undo();
        check ((int) SelfTestAccess::waveforms (mc).size() == before
               && upic::selftest::arcWaveformId (mc, 1) == 10
               && SelfTestAccess::waveformUseCount (mc, 10) == 4,
               "library: undo restores the shared wavetable");
        mc.redo();
        check ((int) SelfTestAccess::waveforms (mc).size() == before + 1
               && upic::selftest::arcWaveformId (mc, 1) == fresh,
               "library: redo restores the fork");
    }

    // --- Duplicate --------------------------------------------------------
    {
        load (3, 3, 2, true);
        SelfTestAccess::selectWaveform (mc, 11);
        const float src = SelfTestAccess::waveformSample (mc, 11, 256);
        const int depth0 = mc.undoDepth();
        const bool ok = edit ("Duplicate the wavetable",
                              [&mc]{ return mc.libraryDuplicateWave(); });
        const int dup = SelfTestAccess::document (mc).selection().wave;
        const int idx = waveIndex (dup);
        check (ok && (int) SelfTestAccess::waveforms (mc).size() == 4 && dup != 11,
               "library: Duplicate adds a wavetable and selects it",
               juce::String (dup));
        check (idx >= 0 && SelfTestAccess::waveforms (mc)[(size_t) (idx)].name == "Wave 11 copy",
               "library: the duplicate is named after its source",
               idx >= 0 ? SelfTestAccess::waveforms (mc)[(size_t) (idx)].name : juce::String ("missing"));
        check (std::abs (SelfTestAccess::waveformSample (mc, dup, 256) - src) < 1e-6f,
               "library: the duplicate copies the shape");
        check (SelfTestAccess::waveformUseCount (mc, dup) == 0,
               "library: the duplicate starts unused");
        check (mc.undoDepth() == depth0 + 1,
               "library: Duplicate is one undo step");
    }

    // --- Rename: trimmed, unique, case-insensitive -----------------------
    {
        load (3, 3, 2, true);
        SelfTestAccess::selectWaveform (mc, 10);
        const int depth0 = mc.undoDepth();
        const bool ok = edit ("Rename the wavetable",
                              [&mc]{ return mc.libraryRenameWave ("  Lead  "); });
        check (ok && SelfTestAccess::waveforms (mc)[(size_t) (waveIndex (10))].name == "Lead",
               "library: Rename trims the name",
               SelfTestAccess::waveforms (mc)[(size_t) (waveIndex (10))].name);
        check (mc.undoDepth() == depth0 + 1,
               "library: Rename is one undo step");

        const int depth1 = mc.undoDepth();
        const bool empty = edit ("Rename the wavetable",
                                 [&mc]{ return mc.libraryRenameWave ("   "); });
        check (! empty && mc.undoDepth() == depth1
               && SelfTestAccess::waveforms (mc)[(size_t) (waveIndex (10))].name == "Lead"
               && SelfTestAccess::flashMessage (mc).isNotEmpty(),
               "library: an empty name is refused and explained",
               SelfTestAccess::flashMessage (mc));

        SelfTestAccess::selectWaveform (mc, 11);
        const bool dup = edit ("Rename the wavetable",
                               [&mc]{ return mc.libraryRenameWave ("lead"); });
        check (! dup && mc.undoDepth() == depth1
               && SelfTestAccess::waveforms (mc)[(size_t) (waveIndex (11))].name == "Wave 11",
               "library: a duplicate name is refused (case-insensitive)",
               SelfTestAccess::flashMessage (mc));
        const bool unique = edit ("Rename the wavetable",
                                  [&mc]{ return mc.libraryRenameWave ("Bass"); });
        check (unique && SelfTestAccess::waveforms (mc)[(size_t) (waveIndex (11))].name == "Bass"
               && mc.undoDepth() == depth1 + 1,
               "library: a unique name is accepted");
    }

    // --- Delete a used wavetable: the replacement rewrites every page ----
    {
        load (3, 3, 2, true);
        SelfTestAccess::selectWaveform (mc, 10);
        const int depth0 = mc.undoDepth();
        const bool ok = edit ("Delete the wavetable",
                              [&mc]{ return mc.libraryDeleteWave (11); });
        check (ok && (int) SelfTestAccess::waveforms (mc).size() == 2
               && waveIndex (10) < 0 && SelfTestAccess::document (mc).selection().wave == 11,
               "library: Delete removes the wavetable and selects the replacement",
               juce::String ((int) SelfTestAccess::waveforms (mc).size()) + "/"
               + juce::String (SelfTestAccess::document (mc).selection().wave));
        check (upic::selftest::arcWaveformId (mc, 1) == 11
               && upic::selftest::arcWaveformId (mc, 2) == 11
               && upic::selftest::pageArcWaveformId (mc, 1, 1) == 11
               && upic::selftest::pageArcWaveformId (mc, 1, 2) == 11,
               "library: the replacement is rewritten on every page");
        check (SelfTestAccess::waveformUseCount (mc, 11) == 4
               && SelfTestAccess::waveformUseCount (mc, 12) == 0,
               "library: the replacement inherits the uses",
               juce::String (SelfTestAccess::waveformUseCount (mc, 11)));
        check (mc.undoDepth() == depth0 + 1,
               "library: Delete is one undo step");
        mc.undo();
        check ((int) SelfTestAccess::waveforms (mc).size() == 3
               && upic::selftest::arcWaveformId (mc, 1) == 10
               && upic::selftest::pageArcWaveformId (mc, 1, 1) == 10,
               "library: undo restores the deleted wavetable and its references");
        mc.redo();
        check ((int) SelfTestAccess::waveforms (mc).size() == 2
               && upic::selftest::arcWaveformId (mc, 1) == 11,
               "library: redo restores the replacement");
    }

    // --- Delete refusals -------------------------------------------------
    {
        load (3, 3, 2, true);
        SelfTestAccess::selectWaveform (mc, 10);
        const bool bad = edit ("Delete the wavetable",
                               [&mc]{ return mc.libraryDeleteWave (999); });
        check (! bad && (int) SelfTestAccess::waveforms (mc).size() == 3
               && SelfTestAccess::flashMessage (mc).isNotEmpty(),
               "library: a missing replacement is refused and explained",
               SelfTestAccess::flashMessage (mc));
        const bool self = edit ("Delete the wavetable",
                                [&mc]{ return mc.libraryDeleteWave (10); });
        check (! self && (int) SelfTestAccess::waveforms (mc).size() == 3,
               "library: a wavetable cannot replace itself");

        SelfTestAccess::selectWaveform (mc, 12);
        const bool unused = edit ("Delete the wavetable",
                                  [&mc]{ return mc.libraryDeleteWave (-1); });
        check (unused && (int) SelfTestAccess::waveforms (mc).size() == 2 && waveIndex (12) < 0,
               "library: an unused wavetable deletes without a replacement");
        check (SelfTestAccess::document (mc).selection().wave == 10,
               "library: the selection falls back after an unused delete",
               juce::String (SelfTestAccess::document (mc).selection().wave));
    }

    {
        load (1, 1, 1, true);
        SelfTestAccess::selectWaveform (mc, 10);
        const bool last = edit ("Delete the wavetable",
                                [&mc]{ return mc.libraryDeleteWave (-1); });
        check (! last && (int) SelfTestAccess::waveforms (mc).size() == 1
               && SelfTestAccess::flashMessage (mc).containsIgnoreCase ("last"),
               "library: the last wavetable cannot be deleted",
               SelfTestAccess::flashMessage (mc));
    }

    // --- Envelope delete: the amp slot and the PM slot -------------------
    {
        load (3, 3, 2, true);
        SelfTestAccess::selectEnvelope (mc, 20);
        const int depth0 = mc.undoDepth();
        const bool ok = edit ("Delete the envelope",
                              [&mc]{ return mc.libraryDeleteEnvelope (22); });
        check (ok && (int) SelfTestAccess::envelopes (mc).size() == 2
               && envIndex (20) < 0 && SelfTestAccess::document (mc).selection().envelope == 22,
               "library: Delete removes the envelope and selects the replacement",
               juce::String ((int) SelfTestAccess::envelopes (mc).size()) + "/"
               + juce::String (SelfTestAccess::document (mc).selection().envelope));
        check (upic::selftest::arcEnvelopeId (mc, 1) == 22
               && upic::selftest::arcEnvelopeId (mc, 2) == 22
               && upic::selftest::pageArcEnvelopeId (mc, 1, 1) == 22
               && upic::selftest::pageArcEnvelopeId (mc, 1, 2) == 22,
               "library: the envelope replacement is rewritten on every page");
        check (upic::selftest::arcPmIndexEnv (mc, 1) == 21,
               "library: deleting the amp envelope leaves the PM slot alone",
               juce::String (upic::selftest::arcPmIndexEnv (mc, 1)));
        check (SelfTestAccess::envelopeUseCount (mc, 22) == 4
               && SelfTestAccess::envelopeUseCount (mc, 21) == 1,
               "library: the envelope replacement inherits the amp uses");
        check (mc.undoDepth() == depth0 + 1,
               "library: envelope Delete is one undo step");
        mc.undo();
        check ((int) SelfTestAccess::envelopes (mc).size() == 3
               && upic::selftest::arcEnvelopeId (mc, 1) == 20
               && upic::selftest::pageArcEnvelopeId (mc, 1, 1) == 20,
               "library: undo restores the deleted envelope");
    }

    {
        load (3, 3, 2, true);
        SelfTestAccess::selectEnvelope (mc, 21);
        const bool ok = edit ("Delete the envelope",
                              [&mc]{ return mc.libraryDeleteEnvelope (22); });
        check (ok && (int) SelfTestAccess::envelopes (mc).size() == 2
               && upic::selftest::arcPmIndexEnv (mc, 1) == 22
               && upic::selftest::pageArcPmIndexEnv (mc, 0, 1) == 22
               && upic::selftest::pageArcPmIndexEnv (mc, 1, 1) == 0,
               "library: deleting a PM envelope rewrites the PM slot on every page",
               juce::String (upic::selftest::arcPmIndexEnv (mc, 1)));
        check (upic::selftest::arcEnvelopeId (mc, 1) == 20,
               "library: deleting the PM envelope leaves the amp slot alone");
    }

    {
        load (1, 1, 1, true);
        SelfTestAccess::selectEnvelope (mc, 20);
        const bool last = edit ("Delete the envelope",
                                [&mc]{ return mc.libraryDeleteEnvelope (-1); });
        check (! last && (int) SelfTestAccess::envelopes (mc).size() == 1
               && SelfTestAccess::flashMessage (mc).containsIgnoreCase ("last"),
               "library: the last envelope cannot be deleted",
               SelfTestAccess::flashMessage (mc));
    }

    // --- the caps ---------------------------------------------------------
    {
        load (upic::limits::kMaxWaveforms, upic::limits::kMaxEnvelopes, 1, true);
        check ((int) SelfTestAccess::waveforms (mc).size() == upic::limits::kMaxWaveforms
               && (int) SelfTestAccess::envelopes (mc).size() == upic::limits::kMaxEnvelopes,
               "library: a piece at the caps loads",
               juce::String ((int) SelfTestAccess::waveforms (mc).size()) + "/"
               + juce::String ((int) SelfTestAccess::envelopes (mc).size()));

        const int depth0 = mc.undoDepth();
        const bool newWave = edit ("New wavetable",
                                   [&mc]{ return mc.libraryNewWave(); });
        check (! newWave && (int) SelfTestAccess::waveforms (mc).size() == upic::limits::kMaxWaveforms
               && mc.undoDepth() == depth0
               && SelfTestAccess::flashMessage (mc).contains ("200"),
               "library: New refuses at the wavetable cap and explains",
               SelfTestAccess::flashMessage (mc));
        const bool dupWave = edit ("Duplicate the wavetable",
                                   [&mc]{ return mc.libraryDuplicateWave(); });
        check (! dupWave && (int) SelfTestAccess::waveforms (mc).size() == upic::limits::kMaxWaveforms,
               "library: Duplicate refuses at the wavetable cap");

        const bool newEnv = edit ("New envelope",
                                  [&mc]{ return mc.libraryNewEnvelope(); });
        check (! newEnv && (int) SelfTestAccess::envelopes (mc).size() == upic::limits::kMaxEnvelopes
               && SelfTestAccess::flashMessage (mc).contains (juce::String (upic::limits::kMaxEnvelopes)),
               "library: New refuses at the envelope cap and explains",
               SelfTestAccess::flashMessage (mc));
        const bool dupEnv = edit ("Duplicate the envelope",
                                  [&mc]{ return mc.libraryDuplicateEnvelope(); });
        check (! dupEnv && (int) SelfTestAccess::envelopes (mc).size() == upic::limits::kMaxEnvelopes,
               "library: Duplicate refuses at the envelope cap");

        // The fork is a creation too: Make unique must obey the cap.
        SelfTestAccess::selectArcs (mc, { 1 });
        SelfTestAccess::selectWaveform (mc, 10);
        const bool uniqueWave = edit ("Make the wavetable unique",
                                      [&mc]{ return mc.libraryMakeWaveUnique(); });
        check (! uniqueWave && (int) SelfTestAccess::waveforms (mc).size() == upic::limits::kMaxWaveforms
               && SelfTestAccess::flashMessage (mc).contains ("200"),
               "library: Make unique refuses at the wavetable cap",
               SelfTestAccess::flashMessage (mc));

        SelfTestAccess::selectEnvelope (mc, 20);
        const bool uniqueEnv = edit ("Make the envelope unique",
                                     [&mc]{ return mc.libraryMakeEnvelopeUnique(); });
        check (! uniqueEnv && (int) SelfTestAccess::envelopes (mc).size() == upic::limits::kMaxEnvelopes
               && SelfTestAccess::flashMessage (mc).contains (juce::String (upic::limits::kMaxEnvelopes)),
               "library: Make unique refuses at the envelope cap",
               SelfTestAccess::flashMessage (mc));

        // The editors use the same fork: a shared edit is cancelled, and
        // the cancelled transaction leaves no undo step.
        std::function<juce::Component*(juce::Component&, const juce::String&)> findByName =
            [&findByName](juce::Component& c, const juce::String& n) -> juce::Component* {
                if (c.getName() == n) return &c;
                for (int i = 0; i < c.getNumChildComponents(); ++i)
                    if (auto* r = findByName (*c.getChildComponent (i), n)) return r;
                return nullptr;
            };
        auto* waveEd = dynamic_cast<WaveformEditor*> (findByName (mc, "waveEd"));
        auto* envEd = dynamic_cast<EnvelopeEditor*> (findByName (mc, "envEd"));
        const int depth1 = mc.undoDepth();
        check (waveEd != nullptr && ! waveEd->beginEdit(),
               "library: the wavetable editor cancels a fork at the cap");
        // U7m: beginEdit is hoisted into its own statement so the detail's four reads
        // describe the state after the cancelled fork; the null guard stays with the
        // call, because && is what sequences them.
        const bool envCancelled = envEd != nullptr && ! envEd->beginEdit();
        check (envCancelled,
               "library: the envelope editor cancels a fork at the cap",
               juce::String ((int) SelfTestAccess::envelopes (mc).size()) + "/"
               + juce::String (SelfTestAccess::document (mc).selection().envelope) + "/"
               + juce::String (SelfTestAccess::envelopeUseCount (mc, 20)) + "/"
               + juce::String (SelfTestAccess::selectedArcCount (mc)));
        check (mc.undoDepth() == depth1,
               "library: a cancelled fork leaves no undo step");
    }

    // --- the envelope editor forks a shared envelope before an edit ------
    {
        load (3, 3, 2, true);
        SelfTestAccess::selectEnvelope (mc, 20);
        SelfTestAccess::selectArcs (mc, { 1 });

        std::function<juce::Component*(juce::Component&, const juce::String&)> findByName =
            [&findByName](juce::Component& c, const juce::String& n) -> juce::Component* {
                if (c.getName() == n) return &c;
                for (int i = 0; i < c.getNumChildComponents(); ++i)
                    if (auto* r = findByName (*c.getChildComponent (i), n)) return r;
                return nullptr;
            };
        auto* envEd = dynamic_cast<EnvelopeEditor*> (findByName (mc, "envEd"));
        const int before = (int) SelfTestAccess::envelopes (mc).size();
        const int depth0 = mc.undoDepth();
        const bool started = envEd != nullptr && envEd->beginEdit();
        const int fresh = SelfTestAccess::document (mc).selection().envelope;
        check (started && (int) SelfTestAccess::envelopes (mc).size() == before + 1 && fresh != 20,
               "library: editing a shared envelope forks it",
               juce::String ((int) SelfTestAccess::envelopes (mc).size()) + "/" + juce::String (fresh));
        check (upic::selftest::arcEnvelopeId (mc, 1) == fresh
               && upic::selftest::arcEnvelopeId (mc, 2) == 20
               && upic::selftest::pageArcEnvelopeId (mc, 1, 1) == 20,
               "library: only the selected arc moves to the envelope fork");
        const int points0 = envEd != nullptr ? envEd->pointCount() : -1;
        const bool added = envEd != nullptr && envEd->addPoint();
        if (envEd != nullptr) envEd->endEdit();
        check (added && envEd->pointCount() == points0 + 1,
               "library: the fork is the envelope the edit changes",
               juce::String (points0) + " -> "
               + juce::String (envEd != nullptr ? envEd->pointCount() : -1));
        check (mc.undoDepth() == depth0 + 1,
               "library: the envelope fork and its edit are one undo step",
               juce::String (mc.undoDepth()) + " vs " + juce::String (depth0 + 1));
        mc.undo();
        check ((int) SelfTestAccess::envelopes (mc).size() == before
               && upic::selftest::arcEnvelopeId (mc, 1) == 20
               && SelfTestAccess::document (mc).selection().envelope == 20,
               "library: undo removes the fork and its edit");
    }

    // --- one JSON round trip with a renamed and a new asset ---------------
    {
        load (3, 3, 2, true);
        SelfTestAccess::selectWaveform (mc, 10);
        const bool renamed = edit ("Rename the wavetable",
                                   [&mc]{ return mc.libraryRenameWave ("Lead"); });
        const bool addedWave = edit ("New wavetable",
                                     [&mc]{ return mc.libraryNewWave(); });
        const int freshWave = SelfTestAccess::document (mc).selection().wave;
        SelfTestAccess::selectEnvelope (mc, 20);
        const bool renamedEnv = edit ("Rename the envelope",
                                      [&mc]{ return mc.libraryRenameEnvelope ("Shape"); });
        const bool addedEnv = edit ("New envelope",
                                    [&mc]{ return mc.libraryNewEnvelope(); });
        const int freshEnv = SelfTestAccess::document (mc).selection().envelope;
        check (renamed && addedWave && renamedEnv && addedEnv,
               "library: the round-trip setup commands succeed");

        const auto saved = mc.pieceToVar();
        auto mc2Holder = std::make_unique<MainComponent> (true);
        auto& mc2 = *mc2Holder;
        const bool loaded = mc2.loadFromVar (saved);
        auto waveIndex2 = [&mc2] (int id)
        {
            for (int i = 0; i < (int) SelfTestAccess::waveforms (mc2).size(); ++i)
                if (SelfTestAccess::waveforms (mc2)[(size_t) (i)].id == id) return i;
            return -1;
        };
        auto envIndex2 = [&mc2] (int id)
        {
            for (int i = 0; i < (int) SelfTestAccess::envelopes (mc2).size(); ++i)
                if (SelfTestAccess::envelopes (mc2)[(size_t) (i)].id == id) return i;
            return -1;
        };
        check (loaded && (int) SelfTestAccess::waveforms (mc2).size() == 4
               && (int) SelfTestAccess::envelopes (mc2).size() == 4,
               "library: the bank survives a JSON round trip",
               juce::String ((int) SelfTestAccess::waveforms (mc2).size()) + "/"
               + juce::String ((int) SelfTestAccess::envelopes (mc2).size()));
        check (SelfTestAccess::waveforms (mc2)[(size_t) (waveIndex2 (10))].name == "Lead"
               && SelfTestAccess::waveforms (mc2)[(size_t) (waveIndex2 (freshWave))].name.startsWith ("Wave "),
               "library: the renamed and new wavetables survive the round trip",
               SelfTestAccess::waveforms (mc2)[(size_t) (waveIndex2 (10))].name);
        check (SelfTestAccess::envelopes (mc2)[(size_t) (envIndex2 (20))].name == "Shape"
               && SelfTestAccess::envelopes (mc2)[(size_t) (envIndex2 (freshEnv))].id == freshEnv,
               "library: the renamed and new envelopes survive the round trip",
               SelfTestAccess::envelopes (mc2)[(size_t) (envIndex2 (20))].name);
        check (SelfTestAccess::waveformUseCount (mc2, 10) == 4
               && SelfTestAccess::waveformUseCount (mc2, freshWave) == 0
               && SelfTestAccess::envelopeUseCount (mc2, 20) == 4
               && SelfTestAccess::envelopeUseCount (mc2, freshEnv) == 0,
               "library: the use counts are rebuilt after a load");
    }
}

//==============================================================================
// WP1: the drawn frequency tables (the New UPIC's editable conversion
// tables). A space can be a drawn curve instead of a preset; the audio
// thread reads a compiled LUT, and the piece format stays additive.
void upic::runFreqTableChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };
    auto log2Hz = [] (double hz) { return (float) std::log2 (hz); };

    // WP1-a: a page that draws no table is unchanged and writes no key.
    {
        upic::Page pg;
        bool allDefault = true;
        for (auto& d : pg.spaceDefs) allDefault = allDefault && d.isDefault();
        check (allDefault, "freq tables: a page's four spaces start as presets");
        const auto v = upic::pageToVar (pg);
        check (! v.hasProperty ("spaceTables"),
               "freq tables: a preset-only page writes no frequency tables");
    }

    // WP1-b: a drawn table maps the page's vertical axis.
    {
        upic::Page pg;   // the default ambitus: 20 Hz - 12 kHz
        auto& d = pg.spaceDefs[1];
        d.editable = true;
        d.points = { { 0.0f, log2Hz (110.0) },
                     { 0.5f, log2Hz (440.0) },
                     { 1.0f, log2Hz (1760.0) } };

        check (std::abs (pg.placeInSpace (pg.pitchLo, 1) - 110.0) < 1e-3
            && std::abs (pg.placeInSpace (pg.pitchHi, 1) - 1760.0) < 1e-3,
               "freq tables: the table maps the bottom and the top of the page",
               juce::String (pg.placeInSpace (pg.pitchLo, 1), 2) + " - "
               + juce::String (pg.placeInSpace (pg.pitchHi, 1), 2) + " Hz");

        const double midPos = std::sqrt (pg.pitchLo * pg.pitchHi);
        check (std::abs (pg.placeInSpace (midPos, 1) - 440.0) < 1e-3,
               "freq tables: the middle of the page lands on the table's middle point",
               juce::String (pg.placeInSpace (midPos, 1), 2) + " Hz");
        check (upic::exactlyEqual (pg.placeInSpace (midPos, 0), midPos),
               "freq tables: a space without a table is still the identity");

        // WP1-c: the LUT the audio thread reads agrees with the curve.
        upic::FreqLut lut = upic::buildFreqLut (d, pg.pitchLo, pg.pitchHi);
        check (lut.valid, "freq tables: a drawn table compiles to a LUT");
        upic::PageLutSet set;
        set.lut[1] = &lut;
        double worst = 0.0;
        for (int i = 0; i < 65; ++i)
        {
            const float n = (float) i / 64.0f;
            const double hz = upic::normYToFreqIn (n, pg.pitchLo, pg.pitchHi);
            const double direct = pg.spaceMap (1).apply (hz);
            const double fast = pg.spaceMap (1, &lut).apply (hz);
            worst = juce::jmax (worst, std::abs (fast - direct) / juce::jmax (1.0, direct));
        }
        check (worst < 1e-3, "freq tables: the LUT matches the drawn curve",
               juce::String (worst * 100.0, 4) + " % worst error");

        // WP1-d: the table travels with the piece.
        const auto back = upic::pageFromVar (upic::pageToVar (pg));
        check (back.spaceDefs[1].editable && back.spaceDefs[1].points.size() == 3
               && std::abs (std::exp2 (back.spaceDefs[1].points[1].log2Hz) - 440.0) < 1e-2,
               "freq tables: the drawn table travels with the piece");
        check (back.spaceDefs[2].isDefault(),
               "freq tables: the untouched spaces stay presets");
    }

    // WP1-e: a stepped space lands on its grid; an inverted one mirrors.
    {
        upic::Page pg;
        auto& d = pg.spaceDefs[2];
        d.editable = true;
        d.points = { { 0.0f, log2Hz (100.0) }, { 1.0f, log2Hz (3200.0) } };
        d.stepped = true;
        d.stepDivisions = 12;

        upic::Arc a;
        a.space = 2;
        const double mid = std::sqrt (pg.pitchLo * pg.pitchHi) * 1.37; // off any grid point
        a.points = { { 0.0, mid }, { 1.0, mid } };
        const double stepped = UpicEngine::arcPitch (a, 0.5, pg.spaceMap (2));
        const double steps = std::log2 (stepped / upic::kDefaultRefFreq) * 12.0;
        check (std::abs (steps - std::round (steps)) < 1e-6,
               "freq tables: a stepped space lands on its grid",
               juce::String (steps, 4) + " steps");

        d.stepped = false;
        d.inverted = true;
        check (std::abs (pg.placeInSpace (pg.pitchLo, 2) - 3200.0) < 1e-2
            && std::abs (pg.placeInSpace (pg.pitchHi, 2) - 100.0) < 1e-2,
               "freq tables: an inverted table mirrors the drawing",
               juce::String (pg.placeInSpace (pg.pitchLo, 2), 1) + " - "
               + juce::String (pg.placeInSpace (pg.pitchHi, 2), 1) + " Hz");
    }

    // WP1-f: a hostile table is capped at load, not trusted.
    {
        juce::Array<juce::var> pts;
        for (int i = 0; i < upic::limits::kMaxTablePoints + 500; ++i)
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("x", (double) i / (double) (upic::limits::kMaxTablePoints + 500));
            o->setProperty ("hz", 440.0);
            pts.add (juce::var (o));
        }
        auto* tv = new juce::DynamicObject();
        tv->setProperty ("space", 0);
        tv->setProperty ("editable", true);
        tv->setProperty ("points", pts);
        juce::Array<juce::var> tables;
        tables.add (juce::var (tv));
        auto* pv = new juce::DynamicObject();
        pv->setProperty ("duration", 10.0);
        pv->setProperty ("spaceTables", tables);
        const upic::Page loaded = upic::pageFromVar (juce::var (pv));
        check ((int) loaded.spaceDefs[0].points.size() == upic::limits::kMaxTablePoints,
               "freq tables: an oversized table is truncated to the cap",
               juce::String ((int) loaded.spaceDefs[0].points.size()) + " points");
    }

    // WP1-g: an old piece (no new keys) loads and renders bit for bit.
    {
        const juce::String oldJson = R"({"duration":4.0,"nextArcId":2,"arcs":[{"id":1,"waveformId":0,"envelopeId":0,"intensity":0.8,"points":[{"t":0.0,"f":220.0},{"t":4.0,"f":440.0}]}]})";
        const juce::var v = juce::JSON::parse (oldJson);
        const upic::Page loaded = upic::pageFromVar (v);

        upic::Page built;
        built.durationSec = 4.0;
        upic::Arc a;
        a.id = 1;
        a.intensity = 0.8f;
        a.points = { { 0.0, 220.0 }, { 4.0, 440.0 } };
        built.arcs.push_back (a);

        const auto waves = upic::defaultWaveforms();
        const auto envs = upic::defaultEnvelopes();
        const std::vector<upic::SampleSlot> slots;
        UpicEngine e1, e2;
        e1.prepare (48000.0, 512);
        e2.prepare (48000.0, 512);
        std::vector<float> l1 (512, 0.0f), l2 (512, 0.0f);
        e1.render (loaded, 0.0, waves, envs, slots, l1.data(), nullptr, 512, 0.8f);
        e2.render (built,  0.0, waves, envs, slots, l2.data(), nullptr, 512, 0.8f);
        bool same = true;
        for (size_t i = 0; i < l1.size(); ++i)
            if (! upic::exactlyEqual (l1[i], l2[i])) { same = false; break; }
        check (same, "freq tables: an old piece renders bit for bit");
        check (! loaded.spaceDefs[0].editable && loaded.spaceDefs[0].isDefault(),
               "freq tables: an old piece gets the preset spaces");
    }

    // WP1-h: the Table... button path - open, draw, undo.
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        SelfTestAccess::openFreqTable (mc, 2);
        check (SelfTestAccess::freqTableOpen (mc), "freq tables: the editor opens");

        const std::vector<upic::TablePoint> pts = { { 0.0f, log2Hz (200.0) },
                                                    { 0.5f, log2Hz (400.0) },
                                                    { 1.0f, log2Hz (800.0) } };
        SelfTestAccess::freqTableCommitCurve (mc, pts);
        check (HostTestAccess::page (mc).spaceDefs[(size_t) (2)].editable && (int) HostTestAccess::page (mc).spaceDefs[(size_t) (2)].points.size() == 3,
               "freq tables: the drawn curve reaches the page");
        check (mc.canUndo(), "freq tables: the draw is one undo transaction");
        mc.undo();
        check (! HostTestAccess::page (mc).spaceDefs[(size_t) (2)].editable && (int) HostTestAccess::page (mc).spaceDefs[(size_t) (2)].points.size() == 0,
               "freq tables: undo restores the preset space");

        SelfTestAccess::openFreqTable (mc, 1);
        SelfTestAccess::freqTableCommitFlags (mc);
        check (mc.pieceToVar().hasProperty ("pages"),
               "freq tables: the piece still serializes after a table edit");
    }
}

//==============================================================================
// WP2: the amplitude conversion tables. The envelope keeps its shape; the
// table maps its output to gain. The bank is separate, additive in the piece
// format, and the engine applies the table in every arc mode.
void upic::runAmpTableChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // WP2-a: the default bank is one identity table.
    {
        const auto bank = upic::defaultAmplitudeTables();
        check (bank.size() == 1, "amp tables: a new piece has one identity table");
        const auto& pts = bank.front().points;
        check (pts.size() == 2 && upic::exactlyEqual (pts.front().y, 0.0f) && upic::exactlyEqual (pts.back().y, 1.0f),
               "amp tables: the default table is the identity");
    }

    // WP2-b: the presets are the historical transfer curves.
    {
        auto makePreset = [] (int p)
        {
            upic::Envelope e (1, "Preset", juce::Colours::white);
            upic::ampPresetPoints (p, e.points);
            return e;
        };
        check (upic::exactlyEqual (makePreset (upic::ampSquare).points[2].y, 0.25f),
               "amp tables: square maps 0.5 to 0.25");
        check (makePreset (upic::ampCompress).points[2].y > 0.6f,
               "amp tables: compress lifts the middle");
        check (makePreset (upic::ampExpand).points[2].y < 0.4f,
               "amp tables: expand pushes the middle down");

        // M39: a partial stroke is extended to the full 0..1 domain with
        // flat plateaus at the edges, and backward/unsorted points are sorted.
        const auto full = upic::fullDomainTableCurve (
            { { 0.6f, 0.2f }, { 0.3f, 0.8f }, { 0.45f, 0.5f } });
        check (full.size() == 5 && std::abs (full.front().x) < 1e-6f
               && std::abs (full.front().y - 0.8f) < 1e-6f
               && std::abs (full.back().x - 1.0f) < 1e-6f
               && std::abs (full.back().y - 0.2f) < 1e-6f,
               "amp tables: a partial stroke becomes a full-domain curve",
               juce::String ((int) full.size()) + " points");
        check (std::abs (full[1].x - 0.3f) < 1e-6f
               && std::abs (full[2].x - 0.45f) < 1e-6f
               && std::abs (full[3].x - 0.6f) < 1e-6f,
               "amp tables: the drawn points are sorted by x");
    }

    // WP2-c: the engine applies the table in the oscillator and the PM paths.
    {
        upic::Page base;
        base.durationSec = 1.0;
        upic::Arc a;
        a.id = 1;
        a.waveformId = 0;
        a.envelopeId = 0;
        a.intensity = 1.0f;
        a.points = { { 0.0, 440.0 }, { 1.0, 440.0 } };
        base.arcs.push_back (a);

        auto waves = upic::defaultWaveforms();
        auto envs = upic::defaultEnvelopes();
        envs[0].points = { { 0.0f, 0.5f }, { 1.0f, 0.5f } };
        const std::vector<upic::SampleSlot> slots;

        std::vector<upic::Envelope> tabs;
        tabs.push_back (upic::makeAmplitudeTable (7, "Square", juce::Colours::white,
                                                  upic::ampSquare));

        auto pageFor = [&] (int mode, int tableId)
        {
            upic::Page p = base;
            p.arcs[0].mode = mode;
            p.arcs[0].amplitudeTableId = tableId;
            p.arcs[0].pmIndex = 0.0;
            return p;
        };
        auto rms = [&] (const upic::Page& p, const std::vector<upic::Envelope>* bank)
        {
            UpicEngine e;
            e.prepare (48000.0, 512);
            std::vector<float> l (512, 0.0f);
            e.render (p, 0.0, waves, envs, slots, l.data(), nullptr, 512, 0.8f,
                      1.0, false, nullptr, bank);
            double sum = 0.0;
            for (float v : l) sum += (double) v * v;
            return std::sqrt (sum / 512.0);
        };

        const double noTable = rms (pageFor (0, -1), nullptr);
        check (std::abs (noTable - rms (pageFor (0, -1), &tabs)) < 1e-12,
               "amp tables: a table the arc does not name changes nothing");
        const double withTable = rms (pageFor (0, 7), &tabs);
        check (std::abs (withTable / noTable - 0.5) < 0.02,
               "amp tables: square halves a half-level envelope",
               juce::String (withTable / noTable, 4));
        const double pmNoTable = rms (pageFor (3, -1), nullptr);
        const double pmTable = rms (pageFor (3, 7), &tabs);
        check (std::abs (pmTable / pmNoTable - 0.5) < 0.03,
               "amp tables: the PM path plays through the table too",
               juce::String (pmTable / pmNoTable, 4));
    }

    // WP2-d: assignment, the drawn curve, undo and the round trip.
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        const juce::String json = R"({"currentPage":0,"ampTables":[{"id":1,"name":"Table 1","colour":-1,"points":[{"x":0,"y":0},{"x":1,"y":1}]}],"pages":[{"duration":2.0,"arcs":[{"id":1,"waveformId":0,"envelopeId":0,"points":[{"t":0,"f":440},{"t":2,"f":440}]}]}]})";
        check (mc.loadFromVar (juce::JSON::parse (json)), "amp tables: the test piece loads");

        SelfTestAccess::selectArcs (mc, { 1 });
        SelfTestAccess::ampTableAssign (mc, 1);
        check (upic::selftest::arcAmpTableId (mc, 1) == 1,
               "amp tables: the assignment reaches the arc");

        SelfTestAccess::openAmpTableEditor (mc);
        check (SelfTestAccess::ampTableEditorOpen (mc), "amp tables: the bank editor opens");

        SelfTestAccess::ampTableDraw (mc, { { 0.0f, 0.0f }, { 0.5f, 0.25f }, { 1.0f, 1.0f } });
        check (std::abs (SelfTestAccess::ampTables (mc)[(size_t) (0)].valueAt (0.5f) - 0.25f) < 1e-5f,
               "amp tables: the drawn curve reaches the bank",
               juce::String (SelfTestAccess::ampTables (mc)[(size_t) (0)].valueAt (0.5f), 4));
        check (mc.canUndo(), "amp tables: the draw is one undo step");
        mc.undo();
        check (std::abs (SelfTestAccess::ampTables (mc)[(size_t) (0)].valueAt (0.5f) - 0.5f) < 1e-5f,
               "amp tables: undo restores the identity");

        const int beforeDelete = (int) SelfTestAccess::ampTables (mc).size();
        SelfTestAccess::ampTableDelete (mc);
        check ((int) SelfTestAccess::ampTables (mc).size() == beforeDelete,
               "amp tables: a table in use cannot be deleted");

        SelfTestAccess::ampTableDraw (mc, { { 0.0f, 0.0f }, { 0.5f, 0.25f }, { 1.0f, 1.0f } });
        const auto saved = mc.pieceToVar();
        check (saved.hasProperty ("ampTables"), "amp tables: the bank travels with the piece");
        auto mc2Holder = std::make_unique<MainComponent> (true);
        auto& mc2 = *mc2Holder;
        check (mc2.loadFromVar (saved) && (int) SelfTestAccess::ampTables (mc2).size() == 1,
               "amp tables: the piece loads with its bank");
        check (std::abs (SelfTestAccess::ampTables (mc2)[(size_t) (0)].valueAt (0.5f) - 0.25f) < 1e-5f
               && upic::selftest::arcAmpTableId (mc2, 1) == 1,
               "amp tables: the table and the arc's reference survive a round trip");

        SelfTestAccess::ampTableNew (mc);
        check ((int) SelfTestAccess::ampTables (mc).size() == 2, "amp tables: a new table joins the bank");
        SelfTestAccess::ampTableDuplicate (mc);
        check ((int) SelfTestAccess::ampTables (mc).size() == 3, "amp tables: a duplicate joins the bank");
    }

    // WP2-e: an old piece (no new keys) loads with no table and no reference.
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        const juce::String oldJson = R"({"currentPage":0,"pages":[{"duration":2.0,"arcs":[{"id":1,"waveformId":0,"envelopeId":0,"points":[{"t":0,"f":220},{"t":2,"f":440}]}]}]})";
        check (mc.loadFromVar (juce::JSON::parse (oldJson)), "amp tables: an old piece loads");
        check ((int) SelfTestAccess::ampTables (mc).size() == 0 && upic::selftest::arcAmpTableId (mc, 1) == -1,
               "amp tables: an old piece has no tables and no references");
    }
}
