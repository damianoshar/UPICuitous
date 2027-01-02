#include "HostTestAccess.h"
#include <JuceHeader.h>
#include "../MainComponent.h"
#include "SelfTest.h"
#include "SelfTestAccess.h"
#include "../UpicModel.h"

#include <cmath>

//==============================================================================
// R0 (refactoring wave R0, part 2): the document characterization.
//
// The persistence work (R4) splits the piece codec out of loadFromVar().
// Before that happens, the document's behaviour is written down here:
//
//   - a piece with every optional feature keeps every feature through a
//     load and a save,
//   - the canonical form is stable: save, load, save gives the same
//     document both times (this is the contract the codec split must keep),
//   - a document that is not a piece is rejected, and the rejection
//     changes nothing - the active piece is untouched,
//   - a piece without the optional features does not grow them, so an
//     old file is still written exactly as it was.

namespace
{
    // The rich piece: everything the piece format can carry.
    upic::PieceModel makeRichPiece()
    {
        upic::PieceModel m;

        // the material: a wavetable and two envelopes
        upic::Waveform w (10, "Wave 10", upic::paletteColour (0));
        w.makeSine();
        m.waveforms.push_back (w);

        upic::Envelope e1 (20, "Env 20", upic::paletteColour (1));
        e1.presetFlat();
        m.envelopes.push_back (e1);

        upic::Envelope e2 (21, "Env 21", upic::paletteColour (2));
        e2.presetFlat();
        m.envelopes.push_back (e2);

        // WP2: the amplitude conversion table
        m.amplitudeTables.push_back (
            upic::makeAmplitudeTable (5, "S", juce::Colour (0xff5aa0c8), upic::ampS));

        // WP4: the performance sequence (it can move across pages)
        upic::PerformanceSequence seq;
        seq.id = 3;
        seq.name = "Seq 3";
        seq.points = { { 0.0, 0, 0.0 }, { 4.0, 1, 1.5 } };
        m.sequences.push_back (seq);

        // WP6: the mixer channel
        upic::Channel ch;
        ch.id = 1;
        ch.name = "Bus";
        ch.colour = juce::Colour (0xff5ac8fa);
        ch.gain = 0.9f;
        ch.envelope = { { 0.0f, 1.0f }, { 1.0f, 0.5f } };
        m.channels.push_back (ch);
        m.nextChannelId = 2;

        // M4: the custom tuning the piece is drawn in
        m.tuning.custom = true;
        m.tuning.baseNote = 60;
        m.tuning.cents = { 0.0, 100.0, 200.0, 300.0, 400.0, 500.0,
                           600.0, 700.0, 800.0, 900.0, 1000.0, 1100.0 };

        // two pages (the workspace needs at least two)
        for (int p = 0; p < 2; ++p)
        {
            upic::Page pg;
            pg.durationSec = 12.0;
            pg.nextArcId = 4;

            // the carrier: it names a conversion table and a channel
            upic::Arc carrier;
            carrier.id = 1;
            carrier.mode = 0;
            carrier.waveformId = 10;
            carrier.envelopeId = 20;
            carrier.intensity = 0.8f;
            carrier.amplitudeTableId = 5;   // WP2
            carrier.channelId = 1;          // WP6
            carrier.points = { { 0.0, 220.0 }, { 6.0, 440.0 } };
            pg.arcs.push_back (carrier);

            // a PM arc: its index is shaped by the second envelope
            upic::Arc pm;
            pm.id = 2;
            pm.mode = 3;
            pm.waveformId = 10;
            pm.envelopeId = 20;
            pm.pmIndexEnv = 21;
            pm.intensity = 0.6f;
            pm.points = { { 1.0, 330.0 }, { 7.0, 660.0 } };
            pg.arcs.push_back (pm);

            // WP5: a modulating arc
            upic::Arc modulator;
            modulator.id = 3;
            modulator.mode = 0;
            modulator.waveformId = 10;
            modulator.envelopeId = 20;
            modulator.modulatorArcId = 1;
            modulator.modTarget = 1;        // the amplitude
            modulator.modArcDepth = 0.4;
            modulator.intensity = 0.5f;
            modulator.points = { { 0.0, 110.0 }, { 6.0, 220.0 } };
            pg.arcs.push_back (modulator);

            m.pages.push_back (pg);
        }

        // WP9: the workspace layout (two pages)
        m.workspacePages = { 0, 1 };
        m.workspaceSplit = 0.5;

        return m;
    }

    int countIn (const juce::var& v, const juce::String& property)
    {
        if (auto* arr = v.getProperty (property, juce::var()).getArray())
            return arr->size();
        return -1;
    }

    // U7i: the file's entry for a slot id, or a void var when the bank has none.
    // The entry is found by the id it carries, not by its place, because the
    // places are exactly what this unit changed.
    juce::var slotEntry (const juce::var& piece, int id)
    {
        if (auto* arr = piece.getProperty ("samples", juce::var()).getArray())
            for (const auto& sv : *arr)
                if ((int) sv.getProperty ("id", -1) == id)
                    return sv;
        return {};
    }

    // How much audio the file says a slot holds, and whether it embedded any.
    int entryFrames (const juce::var& entry)
    {
        return entry.isVoid() ? -1 : (int) entry.getProperty ("frames", -1);
    }

    bool entryHasAudio (const juce::var& entry)
    {
        return ! entry.isVoid() && entry.getProperty ("data", juce::var()).toString().isNotEmpty();
    }
}

void upic::runDocumentCharacterizationChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // --- the rich piece ----------------------------------------------------
    const auto rich = upic::pieceToVar (makeRichPiece());

    auto mcHolder = std::make_unique<MainComponent> (true);
    auto& mc = *mcHolder;
    mc.setSize (1280, 800);

    check (mc.loadFromVar (rich), "R0 the rich piece loads");
    check (SelfTestAccess::flashMessage (mc).isEmpty(),
           "R0 the rich piece loads without a repair message",
           SelfTestAccess::flashMessage (mc));

    const auto saved = mc.pieceToVar();

    // --- every feature survives the round trip -----------------------------
    {
        juce::String detail;
        const bool banks = countIn (saved, "waveforms") == 1
                        && countIn (saved, "envelopes") == 2
                        && countIn (saved, "ampTables") == 1
                        && countIn (saved, "sequences") == 1
                        && countIn (saved, "channels") == 1
                        && countIn (saved, "pages") == 2;
        if (! banks)
            detail << "waves " << countIn (saved, "waveforms")
                   << ", envs " << countIn (saved, "envelopes")
                   << ", tables " << countIn (saved, "ampTables")
                   << ", seqs " << countIn (saved, "sequences")
                   << ", channels " << countIn (saved, "channels")
                   << ", pages " << countIn (saved, "pages") << "  ";
        check (banks, "R0 the rich piece keeps every bank", detail.trim());

        // the workspace and the tuning
        const bool extras = saved.hasProperty ("workspace")
                         && saved.hasProperty ("tuning")
                         && (int) saved.getProperty ("nextChannelId", 0) == 2;
        check (extras, "R0 the rich piece keeps the workspace, the tuning and the channel counter");
    }

    // --- the arcs keep what they name --------------------------------------
    {
        auto* pages = saved.getProperty ("pages", juce::var()).getArray();
        auto* arcs = pages != nullptr
                       ? pages->getReference (0).getProperty ("arcs", juce::var()).getArray()
                       : nullptr;
        juce::String detail;
        bool ok = arcs != nullptr && arcs->size() == 3;
        if (! ok)
        {
            detail << "the page has " << (arcs != nullptr ? arcs->size() : -1) << " arc(s)  ";
        }
        else
        {
            const auto carrier = arcs->getReference (0);
            const auto pm      = arcs->getReference (1);
            const auto mod     = arcs->getReference (2);
            // the piece format's names: ampTable, ch, mod, modTarget
            ok = (int) carrier.getProperty ("ampTable", -1) == 5
              && (int) carrier.getProperty ("ch", 0) == 1
              && (int) pm.getProperty ("pmIndexEnv", 0) == 21
              && (int) mod.getProperty ("mod", -1) == 1
              && (int) mod.getProperty ("modTarget", -1) == 1;
            if (! ok)
            {
                for (int i = 0; i < arcs->size(); ++i)
                {
                    const auto a = arcs->getReference (i);
                    detail << "arc " << (int) a.getProperty ("id", 0)
                           << ": table " << (int) a.getProperty ("ampTable", -1)
                           << ", channel " << (int) a.getProperty ("ch", 0)
                           << ", pmEnv " << (int) a.getProperty ("pmIndexEnv", 0)
                           << ", modulator " << (int) a.getProperty ("mod", -1)
                           << ", target " << (int) a.getProperty ("modTarget", -1)
                           << "  ";
                }
            }
        }
        check (ok, "R0 the arcs keep the material they name", detail.trim());
    }

    // --- the canonical form is stable --------------------------------------
    {
        const auto text = juce::JSON::toString (saved, false);

        auto secondHolder = std::make_unique<MainComponent> (true);
        auto& second = *secondHolder;
        const bool loaded = second.loadFromVar (saved);
        const auto again = juce::JSON::toString (second.pieceToVar(), false);

        check (loaded && again == text,
               "R0 the rich piece's canonical form is stable",
               loaded ? (again == text ? juce::String()
                                      : again.substring (0, 200))
                      : juce::String ("the second load failed"));
    }

    // --- a document that is not a piece is rejected -------------------------
    {
        struct Case { const char* label; juce::var value; };
        const std::vector<Case> cases = {
            { "nothing",         juce::var() },
            { "an empty object", juce::JSON::parse ("{}") },
            { "no pages",        juce::JSON::parse ("{\"pages\":[]}") },
            { "rubbish pages",   juce::JSON::parse ("{\"pages\":\"nonsense\"}") }
        };

        const auto before = juce::JSON::toString (mc.pieceToVar(), false);
        const int arcsBefore = (int) HostTestAccess::page (mc).arcs.size();
        const int undoBefore = mc.undoDepth();

        bool allRejected = true;
        juce::String detail;
        for (const auto& c : cases)
        {
            if (mc.loadFromVar (c.value))
            {
                allRejected = false;
                detail << c.label << " was accepted  ";
            }
        }

        check (allRejected, "R0 a document that is not a piece is rejected", detail.trim());

        // and the rejection changed nothing
        const auto after = juce::JSON::toString (mc.pieceToVar(), false);
        check (after == before
               && (int) HostTestAccess::page (mc).arcs.size() == arcsBefore
               && mc.undoDepth() == undoBefore,
               "R0 a rejected document leaves the piece alone",
               juce::String ((int) HostTestAccess::page (mc).arcs.size()) + " arc(s), "
                 + juce::String (mc.undoDepth()) + " undo step(s)");
    }

    // --- a plain piece does not grow the optional features ------------------
    {
        auto plainHolder = std::make_unique<MainComponent> (true);
        auto& plain = *plainHolder;
        plain.setSize (1280, 800);

        const juce::String json =
            "{\"master\":1,\"pages\":[{\"duration\":30,\"nextArcId\":2,\"arcs\":["
            "{\"id\":1,\"mode\":0,\"waveformId\":1,\"envelopeId\":1,\"intensity\":0.8,"
            "\"points\":[{\"t\":0,\"f\":220},{\"t\":15,\"f\":440}]}]}]}";
        check (plain.loadFromVar (juce::JSON::parse (json)),
               "R0 the plain piece loads");

        const auto out = plain.pieceToVar();
        const bool noExtras = ! out.hasProperty ("ampTables")
                           && ! out.hasProperty ("sequences")
                           && ! out.hasProperty ("channels")
                           && ! out.hasProperty ("workspace")
                           && ! out.hasProperty ("tuning");
        check (noExtras, "R0 a plain piece does not grow the optional features");
    }

    // --- P0.1f: the pages' own identity -------------------------------------
    // A page's index is its place and a place moves; the id is the page's
    // own identity. It has to be unique inside the piece, it has to travel
    // with the page through a save and a load, and a copy of a page is a
    // page of its own.
    {
        auto idHolder = std::make_unique<MainComponent> (true);
        auto& idMc = *idHolder;
        idMc.setSize (1280, 800);

        const int firstId = HostTestAccess::pageId (idMc, 0);
        HostTestAccess::addPageCopy (idMc);
        const int copyId = HostTestAccess::pageId (idMc, 1);

        check (firstId > 0 && copyId > 0 && copyId != firstId,
               "P0.1f a copy of a page is a page of its own",
               juce::String (firstId) + ", " + juce::String (copyId));
        check (HostTestAccess::pageCountWithIds (idMc) == SelfTestAccess::pageCount (idMc),
               "P0.1f every page of the piece carries an identity",
               juce::String (HostTestAccess::pageCountWithIds (idMc)) + " of "
                 + juce::String (SelfTestAccess::pageCount (idMc)));

        // the identities survive a save and a load
        const auto savedPages = idMc.pieceToVar();
        auto idSecondHolder = std::make_unique<MainComponent> (true);
        auto& idSecond = *idSecondHolder;
        idSecond.setSize (1280, 800);
        check (idSecond.loadFromVar (savedPages),
               "P0.1f the piece with the page identities loads");
        check (HostTestAccess::pageId (idSecond, 0) == firstId
               && HostTestAccess::pageId (idSecond, 1) == copyId,
               "P0.1f the page identities survive the round trip",
               juce::String (HostTestAccess::pageId (idSecond, 0)) + ", "
                 + juce::String (HostTestAccess::pageId (idSecond, 1)));
    }

    // --- U7i: an empty slot's settings ---------------------------------------
    // The slot's Ref, its level and its direction change the sound, and the codec
    // writes them (SampleCodec.h:98 and :144) - but the bank was written through
    // `if (s.loaded())` (PieceCodec.h:563-564), so a slot with no audio had no entry to
    // write them in.
    // Every round trip - save and reopen, undo, redo, the recovery snapshot - gave
    // such a slot back default-built, with kDefaultRefFreq 261.63 where the user had
    // put another number, and with no message. U7h's own undo row measured it
    // (gate50: `751.63 -> 261.63`); the arcs came back and the material did not.
    //
    // The rig is a slot that is never filled. The Sample tab's Ref writes the slot
    // whether or not it holds audio (MainComponentControls.cpp:2782-2792 is guarded
    // by the mode and the selection, not by loaded()), which is the whole point: a
    // piece can name the unity point of material it has not got yet.
    {
        auto host = std::make_unique<MainComponent> (true);
        auto& testHost = *host;
        testHost.setSize (1280, 800);

        const juce::String json =
            "{\"master\":1,\"pages\":[{\"duration\":4,\"nextArcId\":2,\"arcs\":["
            "{\"id\":1,\"mode\":1,\"sampleId\":1,\"intensity\":1,\"refFreq\":220,"
            "\"points\":[{\"t\":0,\"f\":220},{\"t\":4,\"f\":220}]}]}]}";
        check (testHost.loadFromVar (juce::JSON::parse (json)),
               "U7i the piece whose material was never loaded opens");

        SelfTestAccess::sampleMaterialMode (testHost);
        SelfTestAccess::setScoreLayer (testHost, 1);   // why both: SelfTestSnapshotPublisher.cpp:1388-1398
        SelfTestAccess::selectSampleSlot (testHost, 0);
        const int sid = SelfTestAccess::slotId (testHost, 0);

        const auto untouched = testHost.pieceToVar();
        // U7l: the file carries no "samples" entry, so the slot the rig selects is one the
        // reader pre-built - and since U7l it comes back with the Ref of the arc that plays
        // it (220.0), which the writer then carries as an empty entry, because
        // sampleSlotHasSettings (SampleCodec.h:65-78) counts a Ref that differs from a fresh
        // slot's as a setting of its own. The row's point stands: nothing the user wrote put
        // it there; the piece's own arc did.
        const double slotRef0 = SelfTestAccess::slotRefFreq (testHost, 0);
        const auto entry0 = slotEntry (untouched, sid);
        check (sid == 1 && std::abs (slotRef0 - 220.0) < 1e-6 && ! entry0.isVoid()
                   && entryFrames (entry0) == 0 && ! entryHasAudio (entry0),
               "U7i the rig's slot is empty, carries the arc's Ref, and the file names it",
               "slot " + juce::String (sid) + " at " + juce::String (slotRef0, 2) + ", "
                   + (entry0.isVoid() ? juce::String ("no entry") : juce::String ("an entry")));

        const double want = 751.63;
        SelfTestAccess::editRef (testHost, want);

        // Written at all, and written as an empty slot: the fix carries the
        // settings, not a phantom take.
        const auto tuned = testHost.pieceToVar();
        const auto entry = slotEntry (tuned, sid);
        check (! entry.isVoid()
                   && std::abs ((double) entry.getProperty ("ref", 0.0) - want) < 1e-3
                   && entryFrames (entry) == 0 && ! entryHasAudio (entry),
               "U7i an empty slot's Ref is written to the file, with no audio claimed",
               (entry.isVoid() ? juce::String ("no entry for slot " + juce::String (sid))
                               : "ref " + juce::String ((double) entry.getProperty ("ref", 0.0), 2)
                                   + ", frames " + juce::String (entryFrames (entry))
                                   + (entryHasAudio (entry) ? ", audio" : ", no audio"))
                   + " (wanted " + juce::String (want, 2) + ", none)");

        // The round trip the booking names. The second host is a reopened file: a
        // slot that comes back at 261.63 is the fault, and so is a slot that comes
        // back with audio the user never loaded.
        auto again = std::make_unique<MainComponent> (true);
        again->setSize (1280, 800);
        const bool reopened = again->loadFromVar (tuned);
        const auto back = slotEntry (again->pieceToVar(), sid);
        check (reopened
                   && std::abs (SelfTestAccess::slotRefFreq (*again, 0) - want) < 1e-3
                   && entryFrames (back) == 0 && ! entryHasAudio (back),
               "U7i an empty slot's Ref survives a save and a load",
               reopened ? ("slot back at "
                               + juce::String (SelfTestAccess::slotRefFreq (*again, 0), 2)
                               + " (wanted " + juce::String (want, 2) + "), frames "
                               + juce::String (entryFrames (back))
                               + (entryHasAudio (back) ? ", audio" : ""))
                        : juce::String ("the reopened piece did not load"));

        // The whole bank, not just the one key: a field the file writes and the
        // reader cannot bring back shows here as a second save that is not the
        // first. The arcs follow the slot, so they are in the text too.
        const auto firstText = juce::JSON::toString (tuned, false);
        const auto secondText = juce::JSON::toString (again->pieceToVar(), false);
        check (firstText == secondText,
               "U7i the tuned empty slot saves, loads and saves again the same",
               firstText == secondText ? juce::String()
                                       : "first " + firstText.substring (0, 160)
                                             + " / second " + secondText.substring (0, 160));

        // The undo is the round trip the fault was found on. A step to 500, one
        // drag to 660, and the drag taken back: what has to come back is the Ref
        // the slot held when the drag began, because that is the state the history
        // captured - the default the format hands an unwritten slot is not.
        {
            const double beforeDrag = 500.0;
            SelfTestAccess::editRef (testHost, beforeDrag);
            const double held = SelfTestAccess::slotRefFreq (testHost, 0);
            SelfTestAccess::beginRefDrag (testHost);
            for (int i = 1; i <= 4; ++i)
                SelfTestAccess::editRef (testHost, held + 40.0 * (double) i);
            SelfTestAccess::endRefDrag (testHost);
            const double dragged = SelfTestAccess::slotRefFreq (testHost, 0);
            SelfTestAccess::undoPiece (testHost);
            check (std::abs (SelfTestAccess::slotRefFreq (testHost, 0) - beforeDrag) < 1e-3
                       && std::abs (SelfTestAccess::arcRefFreq (testHost, 0, 1) - beforeDrag) < 1e-3,
                   "U7i undoing a Ref drag on an empty slot takes the Ref back",
                   juce::String (dragged, 2) + " -> "
                       + juce::String (SelfTestAccess::slotRefFreq (testHost, 0), 2) + " (wanted "
                       + juce::String (beforeDrag, 2) + "), arc at "
                       + juce::String (SelfTestAccess::arcRefFreq (testHost, 0, 1), 2));
        }
    }

    // --- U7i: the byte guarantee this unit had to keep ------------------------
    // Writing the empty slots is only allowed for the ones the user tuned: the
    // eight slots are fixed and usually untouched, and entries for all of them
    // would change what every piece ever saved looks like - the same protection
    // that keeps `sequences` out of a piece that never made one (the WP2 comment).
    {
        auto plain = std::make_unique<MainComponent> (true);
        plain->setSize (1280, 800);
        const juce::String json =
            "{\"master\":1,\"pages\":[{\"duration\":4,\"nextArcId\":2,\"arcs\":["
            "{\"id\":1,\"mode\":1,\"sampleId\":1,\"intensity\":1,"
            "\"points\":[{\"t\":0,\"f\":220},{\"t\":4,\"f\":220}]}]}]}";
        check (plain->loadFromVar (juce::JSON::parse (json)),
               "U7i a piece nobody tuned a slot in opens");
        const auto out = plain->pieceToVar();
        check (countIn (out, "samples") == 0,
               "U7i an untouched slot bank is still written with no entries at all",
               juce::String (countIn (out, "samples")) + " entries, "
                   + juce::JSON::toString (out.getProperty ("samples", juce::var()), false));
    }
}
