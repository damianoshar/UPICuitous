#include "../ExactValue.h"
#include <JuceHeader.h>
#include "../MainComponent.h"
#include "SelfTest.h"
#include "SelfTestAccess.h"
#include "../AllocCounter.h"
#include "../ArcCodec.h"
#include "../PageCodec.h"
#include "../RecoveryRepository.h"
#include "../SampleCodec.h"
#include "../TuningCodec.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <psapi.h>
#endif

namespace
{
    // The release gate runs from the repository root, but the selftest is also
    // run by developers from the build directory. Search the current directory
    // and the executable's parent directories so the same checked-in fixture
    // is always the one under test.
    juce::File findLegacyFixtureFile()
    {
        const juce::String relativePath ("selftest/fixtures/v0.29-piece.upic.json");
        juce::Array<juce::File> roots;
        roots.add (juce::File::getCurrentWorkingDirectory());

        auto directory = juce::File::getSpecialLocation (
            juce::File::currentExecutableFile).getParentDirectory();
        for (int depth = 0; depth < 8; ++depth)
        {
            if (directory == juce::File())
                break;
            roots.add (directory);
            directory = directory.getParentDirectory();
        }

        for (const auto& root : roots)
        {
            const auto candidate = root.getChildFile (relativePath);
            if (candidate.existsAsFile())
                return candidate;
        }
        return {};
    }
}

//==============================================================================
// The files: the ids of a loaded piece, the unsaved-changes flag, the undo,
// the crash recovery, an untrusted piece, the exports, the PM presets and the
// file a chooser returned.

void upic::runLoadedPieceChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // 6a-6. v1.33.4 (L13): the ids of a loaded piece are checked. The
    //     arcs, the sieve zones, the wavetables and the envelopes are
    //     keyed by their id, so a file with two arcs carrying the same
    //     id made the selection and the delete hit the wrong arc, and
    //     the "next id" - taken from the file - could collide with an
    //     arc that was already there (or overflow).
    {
        auto mcHolder = std::make_unique<MainComponent>();
        auto& mc = *mcHolder;
        mc.setSize (1280, 800);

        // two arcs with the same id, one with no id at all, and a
        // "nextArcId" that would overflow the counter
        const juce::String json =
            "{\"pages\":[{\"duration\":10,\"nextArcId\":2147483647,\"arcs\":["
            "{\"id\":7,\"mode\":0,\"intensity\":1,\"points\":[{\"t\":0,\"f\":220},{\"t\":5,\"f\":440}]},"
            "{\"id\":7,\"mode\":0,\"intensity\":1,\"points\":[{\"t\":0,\"f\":330},{\"t\":5,\"f\":550}]},"
            "{\"id\":0,\"mode\":0,\"intensity\":1,\"points\":[{\"t\":0,\"f\":110},{\"t\":5,\"f\":220}]}"
            "]}]}";
        check (mc.loadFromVar (juce::JSON::parse (json)),
               "a piece with duplicate ids loads");

        const auto loaded = mc.pieceToVar();
        auto* pagesArr = loaded.getProperty ("pages", juce::var()).getArray();
        auto* arcsArr = pagesArr != nullptr
                          ? pagesArr->getReference (0).getProperty ("arcs", juce::var()).getArray()
                          : nullptr;
        check (arcsArr != nullptr && arcsArr->size() == 3,
               "the three arcs are loaded");
        std::vector<int> ids;
        juce::String idList;
        if (arcsArr != nullptr)
            for (auto& av : *arcsArr)
            {
                ids.push_back ((int) av.getProperty ("id", 0));
                idList += (idList.isEmpty() ? "" : ",") + juce::String (ids.back());
            }
        bool unique = ids.size() == 3;
        for (size_t i = 0; i < ids.size() && unique; ++i)
            for (size_t j = i + 1; j < ids.size(); ++j)
                if (ids[i] == ids[j]) unique = false;
        check (unique, "the duplicate arc ids are made unique", idList);
        check (std::find (ids.begin(), ids.end(), 7) != ids.end(),
               "the first arc keeps its id", idList);
        check (std::find (ids.begin(), ids.end(), 0) == ids.end(),
               "an impossible arc id is replaced", idList);
        // the next id is derived: it can never collide with an arc that
        // is there, and the huge value from the file is ignored
        const int nextId = pagesArr != nullptr
                             ? (int) pagesArr->getReference (0).getProperty ("nextArcId", 0)
                             : -1;
        check (nextId > 0 && nextId <= upic::limits::kMaxItemId
               && std::find (ids.begin(), ids.end(), nextId) == ids.end(),
               "the next arc id is derived from the arcs that are there",
               "nextArcId=" + juce::String (nextId));

        // the wavetables, the envelopes and the arcs' references to them
        {
            const juce::String json2 =
                "{\"waveforms\":[{\"id\":3,\"name\":\"A\"},{\"id\":3,\"name\":\"B\"}],"
                "\"envelopes\":[{\"id\":1,\"name\":\"E1\"},{\"id\":1,\"name\":\"E2\"}],"
                "\"pages\":[{\"duration\":10,\"arcs\":["
                "{\"id\":1,\"mode\":0,\"waveformId\":99,\"envelopeId\":99,\"pmIndexEnv\":42,"
                "\"points\":[{\"t\":0,\"f\":220},{\"t\":5,\"f\":440}]}]}]}";
            check (mc.loadFromVar (juce::JSON::parse (json2)),
                   "a piece with broken material references loads");

            const auto out2 = mc.pieceToVar();
            auto* wavesArr = out2.getProperty ("waveforms", juce::var()).getArray();
            auto* envsArr  = out2.getProperty ("envelopes", juce::var()).getArray();
            auto* pages2   = out2.getProperty ("pages", juce::var()).getArray();
            auto* arcs2    = pages2 != nullptr
                               ? pages2->getReference (0).getProperty ("arcs", juce::var()).getArray()
                               : nullptr;
            const int waveId0 = wavesArr != nullptr ? (int) wavesArr->getReference (0).getProperty ("id", 0) : -1;
            const int waveId1 = (wavesArr != nullptr && wavesArr->size() > 1)
                                  ? (int) wavesArr->getReference (1).getProperty ("id", 0) : -1;
            const int envId0  = envsArr != nullptr ? (int) envsArr->getReference (0).getProperty ("id", 0) : -1;
            const int envId1  = (envsArr != nullptr && envsArr->size() > 1)
                                  ? (int) envsArr->getReference (1).getProperty ("id", 0) : -1;
            check (wavesArr != nullptr && wavesArr->size() == 2 && waveId0 != waveId1,
                   "the duplicate wavetable ids are made unique",
                   juce::String (waveId0) + "," + juce::String (waveId1));
            check (envsArr != nullptr && envsArr->size() == 2 && envId0 != envId1,
                   "the duplicate envelope ids are made unique",
                   juce::String (envId0) + "," + juce::String (envId1));

            const int arcWave  = arcs2 != nullptr ? (int) arcs2->getReference (0).getProperty ("waveformId", -1) : -2;
            const int arcEnv   = arcs2 != nullptr ? (int) arcs2->getReference (0).getProperty ("envelopeId", -1) : -2;
            const int arcPmEnv = arcs2 != nullptr ? (int) arcs2->getReference (0).getProperty ("pmIndexEnv", -1) : -2;
            check (arcWave == waveId0,
                   "an arc that points at a missing wavetable is put back onto one that exists",
                   "arc " + juce::String (arcWave) + ", wavetable " + juce::String (waveId0));
            check (arcEnv == envId0,
                   "an arc that points at a missing envelope is put back onto one that exists",
                   "arc " + juce::String (arcEnv) + ", envelope " + juce::String (envId0));
            check (arcPmEnv == 0,
                   "an arc that points at a missing PM envelope falls back to its own",
                   "pmIndexEnv=" + juce::String (arcPmEnv));
        }
    }

    // 6a-8b. M4: the tuning travels with the piece. A piece that was drawn
    //     in a scale is edited in that scale, and a piece that carries no
    //     tuning (an old one) is in 12-tone equal temperament - which is
    //     what it was drawn in.
    {
        auto mcHolder = std::make_unique<MainComponent>();
        auto& mc = *mcHolder;
        mc.setSize (1280, 800);

        // a piece without a tuning: the default, and nothing is written out
        const juce::String oldPiece = "{\"pages\":[{\"duration\":10,\"arcs\":[]}]}";
        check (mc.loadFromVar (juce::JSON::parse (oldPiece)),
               "an old piece (no tuning) loads");
        check (! mc.getTuning().custom,
               "an old piece is in 12-tone equal temperament");
        check (mc.pieceToVar().getProperty ("tuning", juce::var()).isVoid(),
               "a piece without a tuning does not carry one");

        // a piece with a tuning: it is loaded, saved and loaded again
        upic::Tuning scale;
        scale.name = "a test scale";
        scale.cents = { 0.0, 100.0, 203.9099, 300.0, 400.0, 500.0, 600.0, 700.0,
                        800.0, 900.0, 1000.0, 1100.0 };
        scale.baseNote = 60;
        scale.custom = true;
        mc.applyTuning (scale);
        check (mc.getTuning().custom && mc.getTuning().degrees() == 12,
               "the tuning is applied to the piece");

        const auto saved = mc.pieceToVar();
        auto* tuningVar = saved.getProperty ("tuning", juce::var()).getDynamicObject();
        check (tuningVar != nullptr, "the piece carries the tuning");
        const auto back = upic::tuningFromVar (saved.getProperty ("tuning", juce::var()));
        check (back.custom && back.degrees() == 12 && back.name == "a test scale"
               && std::abs (back.cents[2] - 203.9099) < 1e-6,
               "the tuning survives the piece round trip");

        // and the piece that comes back is loaded with the same tuning
        mc.loadFromVar (juce::JSON::parse (juce::JSON::toString (saved, false)));
        check (mc.getTuning().custom && mc.getTuning().degrees() == 12
               && std::abs (mc.getTuning().cents[2] - 203.9099) < 1e-6,
               "a loaded piece brings its tuning back");

        // a broken tuning in a piece falls back to the default: a piece must
        // always load
        const juce::String broken =
            "{\"pages\":[{\"duration\":10,\"arcs\":[]}],"
            "\"tuning\":{\"name\":\"broken\",\"base\":60,\"cents\":[0.0,500.0,100.0]}}";
        check (mc.loadFromVar (juce::JSON::parse (broken)),
               "a piece with a broken tuning still loads");
        check (! mc.getTuning().custom,
               "a broken tuning falls back to 12-tone equal temperament");
    }

}

void upic::runPieceStateChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // 6a-8. v1.33.4 (L15, part 1): the unsaved-changes flag. The review:
    //     "application close directly calls quit() - an accidental closing
    //     needs a recovery path". The standalone app now asks before it
    //     closes when the piece differs from what was last written.
    {
        auto mcHolder = std::make_unique<MainComponent>();
        auto& mc = *mcHolder;
        mc.setSize (1280, 800);
        check (! mc.pieceHasUnsavedChanges(),
               "a fresh piece has nothing to save");

        // an edit marks the piece
        mc.markModelChanged();
        check (mc.pieceHasUnsavedChanges(),
               "an edit marks the piece as unsaved");

        // a save clears it
        mc.markPieceSaved();
        check (! mc.pieceHasUnsavedChanges(),
               "the save clears the unsaved flag");

        // and an edit after the save marks it again
        mc.markModelChanged();
        check (mc.pieceHasUnsavedChanges(),
               "an edit after the save marks the piece again");

        // a loaded piece is what the file holds: there is nothing to save
        const juce::String json =
            "{\"pages\":[{\"duration\":10,\"arcs\":[]}]}";
        check (mc.loadFromVar (juce::JSON::parse (json)),
               "the piece loads");
        check (! mc.pieceHasUnsavedChanges(),
               "a loaded piece has nothing to save");

        // and a piece that was really written has nothing to save either
        mc.markModelChanged();
        auto file = juce::File::getSpecialLocation (juce::File::tempDirectory)
                        .getChildFile ("upic_piece_unsaved_test.json");
        file.deleteFile();
        const bool saved = mc.savePieceToFile (file);
        check (saved && file.existsAsFile(),
               "the piece is written to the disk");
        check (! mc.pieceHasUnsavedChanges(),
               "a written piece has nothing to save");
        file.deleteFile();
    }

    // 6a-9. v1.33.4 (L15, part 2): the undo. The review: "drawing,
    //     erasure, deletion and accidental closing need a recovery path.
    //     Introduce edit transactions, coalesce pointer drags into one
    //     undo action".
    {
        std::function<juce::Component*(juce::Component&, const juce::String&)> findByNameL15 =
            [&findByNameL15](juce::Component& c, const juce::String& n) -> juce::Component* {
                if (c.getName() == n) return &c;
                for (int i = 0; i < c.getNumChildComponents(); ++i)
                    if (auto* r = findByNameL15(*c.getChildComponent(i), n)) return r;
                return nullptr;
            };

        auto mcHolder = std::make_unique<MainComponent>();
        auto& mc = *mcHolder;
        mc.setSize (1280, 800);

        auto countArcs = [] (const juce::var& piece) -> int
        {
            auto* pages = piece.getProperty ("pages", juce::var()).getArray();
            if (pages == nullptr || pages->isEmpty()) return 0;
            auto* arcs = pages->getReference (0).getProperty ("arcs", juce::var()).getArray();
            return arcs != nullptr ? arcs->size() : 0;
        };

        const juce::String oneArc =
            "{\"pages\":[{\"duration\":10,\"arcs\":["
            "{\"id\":1,\"mode\":0,\"intensity\":0.8,"
            "\"points\":[{\"t\":0,\"f\":220},{\"t\":4,\"f\":880}]}]}]}";
        const juce::String noArc =
            "{\"pages\":[{\"duration\":10,\"arcs\":[]}]}";

        check (! mc.canUndo(), "a fresh app has nothing to undo");
        check (! mc.canRedo(), "a fresh app has nothing to redo");

        // an edit that changes nothing is not an undo step
        const int depth0 = mc.undoDepth();
        mc.beginEdit ("Nothing");
        mc.endEdit();
        check (mc.undoDepth() == depth0,
               "an edit that changed nothing is not an undo step",
               juce::String (mc.undoDepth()) + " steps (was "
               + juce::String (depth0) + ")");

        // a real edit is one
        mc.loadFromVar (juce::JSON::parse (oneArc));
        mc.beginEdit ("Delete the arc");
        mc.loadFromVar (juce::JSON::parse (noArc));
        mc.endEdit();
        check (mc.canUndo(), "an edit is an undo step");
        check (mc.undoLabel() == "Delete the arc",
               "the undo step knows what it was", mc.undoLabel());
        check (countArcs (mc.pieceToVar()) == 0, "the edit is in the model");

        // the undo brings the arc back
        mc.undo();
        check (countArcs (mc.pieceToVar()) == 1, "the undo brings the arc back",
               juce::String (countArcs (mc.pieceToVar())));
        check (! mc.canUndo(), "the undo stack is empty after the undo");
        check (mc.canRedo(), "the redo stack has the step");

        // and the redo takes it away again
        mc.redo();
        check (countArcs (mc.pieceToVar()) == 0, "the redo removes the arc again",
               juce::String (countArcs (mc.pieceToVar())));
        check (mc.canUndo(), "the undo stack has the step again");
        check (! mc.canRedo(), "the redo stack is empty after the redo");

        // a new edit after an undo starts a new branch
        mc.undo();
        check (mc.canRedo(), "the undone edit can be redone");
        mc.beginEdit ("A new edit");
        mc.loadFromVar (juce::JSON::parse (noArc));
        mc.endEdit();
        check (! mc.canRedo(), "a new edit clears the redo stack");

        // the drawing on the canvas is an undo step too - and a drag is
        // one step, not one per mouse move
        {
            auto* sc = dynamic_cast<ScoreEditor*> (findByNameL15 (mc, "score"));
            check (sc != nullptr, "the canvas is there for the undo test");
            if (sc != nullptr)
            {
                mc.loadFromVar (juce::JSON::parse (noArc));
                const int before = countArcs (mc.pieceToVar());
                const int depthBefore = mc.undoDepth();
                sc->setTool (ScoreEditor::Draw);
                const auto b = sc->getLocalBounds().toFloat();
                // the stroke stays above the pitch-centre line: the band
                // on it is the playhead's scrub target, not a canvas
                const auto p0 = juce::Point<float> (b.getX() + b.getWidth() * 0.25f,
                                                    b.getY() + b.getHeight() * 0.22f);
                const auto p1 = juce::Point<float> (b.getX() + b.getWidth() * 0.60f,
                                                    b.getY() + b.getHeight() * 0.30f);
                const auto now = juce::Time::getCurrentTime();
                const auto src = juce::Desktop::getInstance().getMainMouseSource();
                juce::MouseEvent down (src, p0, juce::ModifierKeys(), 1.0f,
                                       0.0f, 0.0f, 0.0f, 0.0f, sc, sc, now, p0, now, 1, false);
                sc->mouseDown (down);
                juce::MouseEvent drag (src, p1, juce::ModifierKeys(), 1.0f,
                                       0.0f, 0.0f, 0.0f, 0.0f, sc, sc, now, p0, now, 1, true);
                sc->mouseDrag (drag);
                sc->mouseUp (drag);
                check (countArcs (mc.pieceToVar()) == before + 1,
                       "the stroke draws an arc",
                       juce::String (countArcs (mc.pieceToVar())));
                check (mc.canUndo(), "the stroke is an undo step");
                // the review asked for the pointer drags to be coalesced
                // into one undo action: a stroke with many mouse moves is
                // one step, not one per move
                check (mc.undoDepth() == depthBefore + 1,
                       "the whole drag is one undo step",
                       juce::String (mc.undoDepth()) + " steps (was "
                       + juce::String (depthBefore) + ")");
                mc.undo();
                check (countArcs (mc.pieceToVar()) == before,
                       "the undo takes the stroke away",
                       juce::String (countArcs (mc.pieceToVar())));
                check (! mc.pieceHasUnsavedChanges(),
                       "undoing the only stroke returns to the loaded save point");
                mc.redo();
                check (mc.pieceHasUnsavedChanges() && countArcs (mc.pieceToVar()) == before + 1,
                       "redoing the stroke leaves the loaded save point");
            }
        }
    }

    // 6a-10. v1.33.4 (L15, part 3): the crash recovery. The review:
    //     "save recovery snapshots without embedding unchanged audio
    //     repeatedly". The snapshot is a small piece JSON (the pages) plus
    //     the audio in sidecar files: a sidecar is only written when the
    //     audio really changed.
    {
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                            .getChildFile ("upic_recovery_test");
        dir.deleteRecursively();

        // a piece with one arc and a little audio
        upic::PieceModel model;
        {
            upic::Page p;
            p.durationSec = 10.0;
            upic::Arc a;
            a.id = 1;
            a.points = { { 0.0, 220.0 }, { 4.0, 880.0 } };
            p.arcs.push_back (a);
            model.pages.push_back (p);
        }
        {
            juce::AudioBuffer<float> buf (2, 1000);
            for (int i = 0; i < 1000; ++i)
                for (int c = 0; c < 2; ++c)
                    buf.setSample (c, i, 0.25f * std::sin ((float) i * 0.01f));
            upic::SampleSlot slot;
            slot.id = 1;
            slot.name = "take.wav";
            slot.sampleRate = 48000.0;
            slot.data = std::make_shared<const juce::AudioBuffer<float>> (buf);
            model.sampleSlots.push_back (slot);
        }

        juce::String error;
        check (upic::writeRecoverySnapshot (dir, model, error),
               "the recovery snapshot is written", error);

        const auto pieceFile = dir.getChildFile ("piece.json");
        check (pieceFile.existsAsFile(), "the snapshot has its piece file");

        // the piece JSON does NOT carry the audio: the audio is in a
        // sidecar, so the unchanged audio is not embedded again and again
        const auto snapshotJson = pieceFile.loadFileAsString();
        auto snapshotVar = juce::JSON::parse (snapshotJson);
        auto* snapSamples = snapshotVar.getProperty ("samples", juce::var()).getArray();
        check (snapSamples != nullptr && snapSamples->size() == 1,
               "the snapshot knows the one sample");
        const auto snapName = snapSamples != nullptr && snapSamples->size() == 1
                                ? (*snapSamples)[0].getDynamicObject()
                                    ->getProperty ("recoveryFile").toString()
                                : juce::String();
        check (snapName.isNotEmpty(), "the snapshot points at the audio file",
               snapName);
        check (snapSamples != nullptr && snapSamples->size() == 1
               && (*snapSamples)[0].getDynamicObject()
                    ->getProperty ("data").toString().isEmpty(),
               "the snapshot's piece file does not embed the audio");
        const auto sidecar = dir.getChildFile (snapName);
        check (sidecar.existsAsFile(), "the audio is in its own file", snapName);

        // it reads back: the piece and the audio are both there
        juce::var recovered;
        check (upic::readRecoverySnapshot (dir, recovered, error),
               "the recovery snapshot reads back", error);
        {
            auto* pages = recovered.getProperty ("pages", juce::var()).getArray();
            auto* arcs = pages != nullptr && pages->size() > 0
                            ? (*pages)[0].getProperty ("arcs", juce::var()).getArray()
                            : nullptr;
            check (arcs != nullptr && arcs->size() == 1,
                   "the recovered piece has its arc");
            // the audio comes back exactly as it was
            const auto pcm = upic::sampleSlotToPcm16 (model.sampleSlots[0]);
            auto* recSamples = recovered.getProperty ("samples", juce::var()).getArray();
            const auto recData = recSamples != nullptr && recSamples->size() == 1
                                    ? (*recSamples)[0].getDynamicObject()
                                        ->getProperty ("data").toString()
                                    : juce::String();
            check (recData == juce::Base64::toBase64 (pcm.getData(), pcm.getSize()),
                   "the recovered audio is the same audio");
        }

        // the unchanged audio is not written again: the sidecar is
        // marked read-only, and the second snapshot still succeeds
        sidecar.setReadOnly (true);
        upic::PieceModel model2 = model;
        model2.pages[0].arcs[0].points[1].freq = 990.0;   // the pages changed
        check (upic::writeRecoverySnapshot (dir, model2, error),
               "the second snapshot is written", error);
        sidecar.setReadOnly (false);
        {
            juce::var recovered2;
            upic::readRecoverySnapshot (dir, recovered2, error);
            auto* pages = recovered2.getProperty ("pages", juce::var()).getArray();
            auto* arcs = pages != nullptr && pages->size() > 0
                            ? (*pages)[0].getProperty ("arcs", juce::var()).getArray()
                            : nullptr;
            check (arcs != nullptr && arcs->size() == 1,
                   "the second snapshot has the arc");
            auto* pts = arcs != nullptr && arcs->size() > 0
                            ? (*arcs)[0].getProperty ("points", juce::var()).getArray()
                            : nullptr;
            check (pts != nullptr && pts->size() == 2
                   && upic::exactlyEqual (static_cast<double> ((*pts)[1].getProperty ("f", 0.0)), 990.0),
                   "the second snapshot has the new curve");
        }

        // a broken snapshot is refused (and thrown away, so it cannot
        // ask again and again)
        {
            juce::File broken = dir.getChildFile ("piece.json");
            broken.replaceWithText ("this is not a piece");
            juce::var nope;
            check (! upic::readRecoverySnapshot (dir, nope, error),
                   "a broken recovery snapshot is refused", error);
        }

        // a snapshot that lost its audio is refused too
        {
            upic::deleteRecoverySnapshot (dir);
            check (! upic::readRecoverySnapshot (dir, recovered, error),
                   "there is nothing to recover after the cleanup", error);
        }
        dir.deleteRecursively();
    }

}

void upic::runUntrustedPieceChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // 6j. v1.30 (S-03): a piece is untrusted input. The parsers clamp
    //     the counts and reject non-finite numbers, so a crafted piece
    //     cannot be used to freeze the UI or to push NaN into the audio
    //     thread.
    {
        upic::Arc arc = upic::arcFromVar (juce::JSON::parse (
            "{\"id\":1,\"mode\":0,\"intensity\":99,\"refFreq\":1e300,"
            "\"points\":[{\"t\":0,\"f\":440,\"i\":5},{\"t\":1e300,\"f\":NaN}]}"));
        check (arc.intensity >= 0.0f && arc.intensity <= 1.0f,
               "an out-of-range intensity is clamped",
               juce::String (arc.intensity, 3));
        check (arc.refFreq >= 20.0 && arc.refFreq <= 4000.0,
               "an out-of-range refFreq is clamped",
               juce::String (arc.refFreq, 1));
        bool allFinite = true;
        for (auto& pt : arc.points)
            if (! std::isfinite (pt.t) || ! std::isfinite (pt.freq))
                allFinite = false;
        check (allFinite, "a non-finite arc point is clamped to a finite one");

        // a huge point count is truncated, not accepted
        {
            juce::String json = "{\"id\":2,\"points\":[";
            for (int i = 0; i < 5000; ++i)
            {
                if (i > 0) json += ",";
                json += "{\"t\":" + juce::String (i) + ",\"f\":440}";
            }
            json += "]}";
            const auto a2 = upic::arcFromVar (juce::JSON::parse (json));
            check ((int) a2.points.size () <= upic::limits::kMaxPointsPerArc,
                   "an oversized point list is truncated",
                   juce::String ((int) a2.points.size ()) + " of 5000");
        }

        // a huge declared frame count is capped before anything is allocated
        {
            const auto slot = upic::sampleSlotFromVar (juce::JSON::parse (
                "{\"id\":1,\"frames\":2000000000,\"channels\":2,\"sampleRate\":48000,"
                "\"data\":\"AAAA\"}"), 1);
            check (slot.data == nullptr,
                   "an oversized sample slot is refused (no allocation)");
        }

        // a page with too many arcs is truncated
        {
            juce::String json = "{\"duration\":30,\"arcs\":[";
            for (int i = 0; i < 2000; ++i)
            {
                if (i > 0) json += ",";
                json += "{\"id\":" + juce::String (i + 1) + ",\"points\":[]}";
            }
            json += "]}";
            const auto pg = upic::pageFromVar (juce::JSON::parse (json));
            check ((int) pg.arcs.size () <= upic::limits::kMaxArcsPerPage,
                   "an oversized arc list is truncated",
                   juce::String ((int) pg.arcs.size ()) + " of 2000");
        }

        // the clamp helper itself never returns NaN
        check (upic::exactlyEqual (upic::limits::clampFinite (std::numeric_limits<double>::quiet_NaN (), 0.0, 1.0), 0.0),
               "clampFinite turns NaN into the lower bound");
        check (upic::exactlyEqual (upic::limits::clampGain (99.0f), upic::limits::kMaxMasterGain),
               "clampGain caps the master gain at the slider's top");
    }

    // 6j. v1.30 (S-03): a hostile piece goes through the app's own load
    //     path. It must survive: no crash, and the model must end up
    //     in a usable state.
    {
        auto mcHolder = std::make_unique<MainComponent>();
        auto& mc = *mcHolder;
        mc.setSize (1280, 800);

        // a piece with a huge master gain, a NaN-ish duration and a
        // sample slot that claims two billion frames
        const auto hostile = juce::JSON::parse (
            "{\"master\":1e30,\"duration\":1e300,\"tempo\":1e300,"
            "\"samples\":[{\"id\":1,\"frames\":2000000000,\"channels\":2,"
            "\"sampleRate\":1e9,\"data\":\"AAAA\"}],"
            "\"pages\":[{\"duration\":1e300,\"arcs\":[{\"id\":1,\"mode\":0,"
            "\"intensity\":99,\"refFreq\":1e300,\"points\":[{\"t\":0,\"f\":1e300}]}]}]}");
        check (! hostile.isVoid (), "the hostile piece parses as JSON");

        bool survived = true;
        try
        {
            mc.loadFromVar (hostile);
        }
        catch (...)
        {
            survived = false;
        }
        check (survived, "a hostile piece does not take the app down");

        // the master gain came back clamped, not at 1e30
        const auto gain = (float)(double) mc.pieceToVar().getProperty ("master", -1.0);
        check (gain >= 0.0f && gain <= upic::limits::kMaxMasterGain,
               "the master gain of a hostile piece is clamped",
               juce::String (gain, 3));

        // and the app still renders afterwards
        juce::AudioBuffer<float> buf (2, 4096);
        buf.clear();
        mc.getNextAudioBlock (juce::AudioSourceChannelInfo (&buf, 0, 4096));
        bool finite = true;
        for (int i = 0; i < 4096; ++i)
            if (! std::isfinite (buf.getSample (0, i)) || ! std::isfinite (buf.getSample (1, i)))
                finite = false;
        check (finite, "the audio after a hostile piece is finite");
    }

}

#if JUCE_WINDOWS
namespace
{
    // WP10: the peak working set of this process, in bytes (0 when it cannot
    // be read). The export streams the page to disk, so an hour-long page
    // must not move this peak by the page's own size. The function is looked
    // up at run time - kernel32 exports it as K32GetProcessMemoryInfo - so
    // the app needs no extra import library, and psapi.dll is only the
    // fallback for an older system.
    juce::int64 processPeakWorkingSet()
    {
        using GetProcessMemoryInfoFn = BOOL (WINAPI*) (HANDLE, PROCESS_MEMORY_COUNTERS*, DWORD);
        static GetProcessMemoryInfoFn fn = nullptr;
        static bool looked = false;
        if (! looked)
        {
            looked = true;
            if (auto* k32 = GetModuleHandleA ("kernel32.dll"))
                fn = (GetProcessMemoryInfoFn) (void*) GetProcAddress (k32, "K32GetProcessMemoryInfo");
            if (fn == nullptr)
                if (auto* psapi = LoadLibraryA ("psapi.dll"))
                    fn = (GetProcessMemoryInfoFn) (void*) GetProcAddress (psapi, "GetProcessMemoryInfo");
        }
        if (fn == nullptr) return 0;
        PROCESS_MEMORY_COUNTERS pmc {};
        if (! fn (GetCurrentProcess(), &pmc, (DWORD) sizeof (pmc))) return 0;
        return (juce::int64) pmc.PeakWorkingSetSize;
    }
}
#endif

void upic::runExportChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // 10. stems: one WAV per audible voice, muted/material-less skipped
    {
        upic::Page pg; pg.durationSec = 1.0;
        auto mkArc = [&](int id, int wid, bool muted, double f){
            upic::Arc a; a.id = id; a.waveformId = wid; a.muted = muted;
            a.points = { {0.0, f}, {1.0, f} };
            return a;
        };
        pg.arcs.push_back(mkArc(1, 1, false, 440.0)); // voice 1
        pg.arcs.push_back(mkArc(2, 1, false, 660.0)); // voice 1 again (merged)
        pg.arcs.push_back(mkArc(3, 2, false, 880.0)); // voice 2
        pg.arcs.push_back(mkArc(4, 2, true,  220.0)); // muted -> skipped
        upic::Arc sa; sa.id = 5; sa.mode = 1; sa.sampleId = 1; // no material loaded
        sa.points = { {0.0, 440.0}, {1.0, 440.0} };
        pg.arcs.push_back(sa);

        auto waves = upic::defaultWaveforms();
        auto envs = upic::defaultEnvelopes();
        std::vector<upic::SampleSlot> noSlots;
        auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                        .getChildFile("upic_stems_test");
        dir.deleteRecursively();
        auto written = renderStems(pg, waves, envs, noSlots, dir, "stem", 44100.0, 0.8f);
        check(written.written.size() == 2, "stems: one file per audible voice",
              juce::String((int) written.written.size()) + " files (expect 2)");
        check(written.failed == 0 && written.attempted == 2,
              "stems: nothing failed",
              juce::String(written.failed) + "/" + juce::String(written.attempted));
        bool namesOk = false, sizesOk = ! written.written.empty();
        for (auto& f : written.written)
        {
            namesOk = namesOk || f.getFileName().contains("wave1");
            namesOk = namesOk || f.getFileName().contains("wave2");
            sizesOk = sizesOk && f.existsAsFile() && f.getSize() > 4096;
        }
        check(namesOk, "stems: named by voice (stem_wave1/2)");
        check(sizesOk, "stems: files exist and non-empty");
        dir.deleteRecursively();

        // v1.33.4 (M23): a PM-only page exports its stems too (the old
        // grouping knew only the wavetable and the sample modes, so such
        // a page produced no files at all).
        {
            upic::Page pm; pm.durationSec = 1.0;
            auto mkPm = [&] (int id, double ratio, double index) {
                upic::Arc a; a.id = id; a.mode = 3; a.waveformId = 1;
                a.pmRatio = ratio; a.pmIndex = index; a.pmOps = 2;
                a.points = { {0.0, 440.0}, {1.0, 440.0} };
                return a;
            };
            pm.arcs.push_back (mkPm (1, 2.0, 3.0));   // voice 1
            pm.arcs.push_back (mkPm (2, 2.0, 3.0));   // the same voice again
            pm.arcs.push_back (mkPm (3, 3.0, 1.0));   // voice 2
            auto dirPm = juce::File::getSpecialLocation (juce::File::tempDirectory)
                            .getChildFile ("upic_stems_pm_test");
            dirPm.deleteRecursively();
            auto res = renderStems (pm, waves, envs, noSlots, dirPm, "stem", 44100.0, 0.8f);
            check (res.written.size() == 2 && res.failed == 0,
                   "stems: a PM-only page exports one file per PM voice",
                   juce::String ((int) res.written.size()) + " files (expect 2)");
            bool pmOk = res.written.size() == 2;
            for (auto& f : res.written)
                pmOk = pmOk && f.getFileName().contains ("pm") && f.existsAsFile() && f.getSize() > 4096;
            check (pmOk, "stems: the PM files exist and are named stem_pm1/2");
            dirPm.deleteRecursively();
        }

        // U9e: the additive bank joins the stem grouping. Two arcs on one bank are
        // one voice, so they share a file; a third arc with a different bank is a
        // second voice. Without this branch a page of banks exported no stems at all,
        // which is exactly the failure M23 was about for the PM mode.
        {
            upic::Page banks; banks.durationSec = 1.0;
            auto mkBank = [&] (int id, int count, double base) {
                upic::Arc a; a.id = id; a.mode = 5; a.intensity = 1.0f;
                a.addCount = count; a.addRatioBase = base; a.addRolloff = 0.5;
                a.points = { {0.0, 440.0}, {1.0, 440.0} };
                return a;
            };
            banks.arcs.push_back (mkBank (1, 8, 1.0));   // voice 1
            banks.arcs.push_back (mkBank (2, 8, 1.0));   // the same bank again
            banks.arcs.push_back (mkBank (3, 16, 2.0));  // voice 2
            auto dirBank = juce::File::getSpecialLocation (juce::File::tempDirectory)
                              .getChildFile ("upic_stems_bank_test");
            dirBank.deleteRecursively();
            auto res = renderStems (banks, waves, envs, noSlots, dirBank, "stem", 44100.0, 0.8f);
            check (res.written.size () == 2 && res.failed == 0,
                   "stems: an additive page exports one file per bank",
                   juce::String ((int) res.written.size()) + " files (expect 2)");
            bool bankOk = res.written.size() == 2;
            for (auto& f : res.written)
                bankOk = bankOk && f.getFileName().contains ("bank") && f.existsAsFile() && f.getSize() > 4096;
            check (bankOk, "stems: the bank files exist and are named stem_bank1/2");
            dirBank.deleteRecursively();
        }

        // v1.33.4 (M23): a page that holds only live material says so
        // instead of quietly producing nothing.
        {
            upic::Page live; live.durationSec = 1.0;
            upic::Arc la; la.id = 1; la.mode = 2; la.waveformId = 1;
            la.points = { {0.0, 440.0}, {1.0, 440.0} };
            live.arcs.push_back (la);
            auto dirLive = juce::File::getSpecialLocation (juce::File::tempDirectory)
                               .getChildFile ("upic_stems_live_test");
            dirLive.deleteRecursively();
            auto res = renderStems (live, waves, envs, noSlots, dirLive, "stem", 44100.0, 0.8f);
            check (res.written.empty() && res.note.contains ("live"),
                   "stems: a live-only page says what it cannot export",
                   res.note);
            dirLive.deleteRecursively();
        }

        // v1.33.4 (H11): a stem export that cannot write is reported as
        // failed, not as a written file. The output folder is a file, so
        // every stem inside it cannot be created.
        {
            auto blocker = juce::File::getSpecialLocation(juce::File::tempDirectory)
                               .getChildFile("upic_stems_blocker.txt");
            blocker.replaceWithText("not a folder");
            auto bad = renderStems(pg, waves, envs, noSlots, blocker, "stem", 44100.0, 0.8f);
            check(bad.written.empty() && bad.failed == 2 && bad.attempted == 2,
                  "stems: a failed write is not reported as written",
                  juce::String((int) bad.written.size()) + "/" + juce::String(bad.failed));
            blocker.deleteFile();
        }
    }

    // 10b. v1.33.4 (H11): the WAV export writes a playable file, and a
    // failed export leaves the previous one alone (the old code deleted
    // the destination before it knew whether the write could succeed).
    {
        auto target = juce::File::getSpecialLocation(juce::File::tempDirectory)
                          .getChildFile("upic_wav_export_test.wav");
        target.deleteFile();

        juce::AudioBuffer<float> buf(2, 4410);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < buf.getNumSamples(); ++i)
                buf.setSample(ch, i, 0.5f * std::sin ((float) i * 0.05f));

        const bool wrote = writeWavFile (target, buf, 44100.0);
        bool readable = false;
        if (wrote && target.existsAsFile())
        {
            juce::WavAudioFormat fmt;
            std::unique_ptr<juce::FileInputStream> in (target.createInputStream());
            std::unique_ptr<juce::AudioFormatReader> r (fmt.createReaderFor (in.release(), true));
            if (r != nullptr)
            {
                const int frames = (int) r->lengthInSamples;
                juce::AudioBuffer<float> back (2, frames);
                r->read (&back, 0, frames, 0, true, false);
                float peak = 0.0f;
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < back.getNumSamples(); ++i)
                        peak = std::max (peak, std::abs (back.getSample (ch, i)));
                readable = r->numChannels == 2 && upic::exactlyEqual (r->sampleRate, 44100.0)
                        && r->lengthInSamples == 4410 && peak > 0.4f && peak <= 0.51f;
            }
        }
        check(wrote && readable, "the WAV export writes a playable file",
              target.existsAsFile() ? juce::String((int) target.getSize()) : juce::String("no file"));

        // the failure path: the destination cannot be written, so the
        // export must report the failure - and what was there must
        // survive (the old code deleted the destination before it knew
        // whether the write could succeed).
        //
        // The destination is a directory: a file cannot take the place of
        // a directory on any platform, not even for an account that
        // ignores the permission bits. (A read-only *file* is not enough:
        // on Linux and macOS the destination is renamed over, which works
        // even when the file is read-only - only Windows refuses that,
        // which is why the old check only ever worked there.) The WAV
        // that was in the directory has to survive the failed export too.
        {
            auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                           .getChildFile("upic_wav_export_target");
            dir.deleteRecursively();
            dir.createDirectory();
            const auto previous = dir.getChildFile("upic_wav_export_test.wav");
            writeWavFile (previous, buf, 44100.0);
            const auto sizeBefore = previous.getSize();

            juce::AudioBuffer<float> other(2, 2205);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < other.getNumSamples(); ++i)
                    other.setSample (ch, i, 0.9f);
            const bool failedWrite = writeWavFile (dir, other, 44100.0);

            const bool kept = dir.isDirectory()
                           && previous.existsAsFile()
                           && previous.getSize() == sizeBefore;
            check(! failedWrite && kept, "a failed export keeps the previous WAV",
                  juce::String((int) previous.getSize()) + " vs " + juce::String((int) sizeBefore));
            dir.deleteRecursively();
        }
        target.deleteFile();
    }

    // WP10 (part 4): a page may last an hour. The render walks the page
    // block by block and writes each block as it goes, so the hour costs
    // disk and time, not memory. The check exports a whole hour at 8 kHz
    // (28.8 M frames, 57.6 MB mono) and watches the process's peak working
    // set: holding the page as float pairs would need 230 MB, so the peak
    // must not jump by anything like that.
    {
        const auto target = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                .getChildFile ("upic_wp10_hour_export.wav");
        target.deleteFile();

        upic::Page pg;
        pg.durationSec = upic::kMaxPageSeconds;
        upic::Arc a;
        a.id = 1; a.waveformId = 0; a.envelopeId = 0; a.intensity = 0.5f;
        a.points = { { 0.0, 220.0 }, { upic::kMaxPageSeconds, 220.0 } };
        pg.arcs.push_back (a);

        const auto waves = upic::defaultWaveforms();
        const auto envs  = upic::defaultEnvelopes();
        const std::vector<upic::SampleSlot> noSlots;

        const double sr = 8000.0;   // still an hour of frames, a small file
#if JUCE_WINDOWS
        const juce::int64 peakBefore = processPeakWorkingSet();
#endif
        const bool wrote = writePageToWavFile (target, pg, waves, envs, noSlots,
                                               sr, 0.5f, 0, 0, 0, nullptr, nullptr, -1,
                                               [] (int) { return true; }, true);
#if JUCE_WINDOWS
        const juce::int64 peakAfter = processPeakWorkingSet();
#endif

        const juce::int64 expectedBytes = (juce::int64) (upic::kMaxPageSeconds * sr) * 2;
        check (wrote, "WP10 an hour-long page renders to a WAV file");
        check (target.existsAsFile() && target.getSize() >= expectedBytes,
               "WP10 the hour-long render holds the whole page",
               juce::String (target.getSize() / (1024 * 1024)) + " MB");

#if JUCE_WINDOWS
        if (peakBefore > 0 && peakAfter > 0)
        {
            const double grewMb = (double) (peakAfter - peakBefore) / (1024.0 * 1024.0);
            const double peakMb = (double) peakAfter / (1024.0 * 1024.0);
            t.note ("BENCH  export of a 60-minute page at 8 kHz: peak working set grew "
                    + juce::String (grewMb, 1) + " MB, now "
                    + juce::String (peakMb, 0)
                    + " MB (buffering the page would need 230 MB)");
#if defined(UPIC_ASAN)
            // AddressSanitizer keeps its own shadow memory and redzones in
            // the process, so the working-set ceiling below measures the
            // sanitizer, not the export. The streaming invariant is recorded.
            t.note ("BENCH  ASan build: the working-set ceilings are not checked");
#else
            check (grewMb < 40.0,
                   "WP10 the export streams the page instead of buffering it",
                   juce::String (grewMb, 1) + " MB (allowed 40)");
            // The plan's second ceiling - the whole process under 300 MB -
            // was reviewed and retired as an assertion, exactly as the
            // booking asked ("restate it as a delta or as a load condition").
            // PeakWorkingSetSize is a lifetime high-water mark: late in a
            // one-process suite the number measures every check that ran
            // before this export plus the machine's pressure on shared
            // pages, and five gates on one binary family read 298.9 to
            // 304.4 MB with a single competitor deciding the verdict. The
            // export's own budget is the delta above; the absolute number
            // stays in the BENCH line above it, recorded and not judged.
#endif
        }
#endif
        target.deleteFile();
    }

    // WP10: a WAV file cannot describe more than 4 GB, and an hour at
    // 192 kHz with a strongly warped page is longer than that. The export
    // refuses it before it writes a byte, and the destination is left alone.
    {
        upic::Page pg;
        pg.durationSec = upic::kMaxPageSeconds;
        pg.warp = 0.99;    // an audio length about 2.7x the score
        upic::Arc a;
        a.id = 1; a.waveformId = 0; a.envelopeId = 0; a.intensity = 0.5f;
        a.points = { { 0.0, 220.0 }, { upic::kMaxPageSeconds, 220.0 } };
        pg.arcs.push_back (a);

        const auto target = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                .getChildFile ("upic_wp10_too_long.wav");
        target.deleteFile();
        const auto waves = upic::defaultWaveforms();
        const auto envs  = upic::defaultEnvelopes();
        const std::vector<upic::SampleSlot> noSlots;
        const bool wrote = writePageToWavFile (target, pg, waves, envs, noSlots,
                                               192000.0, 0.5f, 0, 0, 0, nullptr, nullptr, -1, {}, false);
        check (! wrote && ! target.existsAsFile(),
               "WP10 a page too long for a WAV file is refused, not half-written");

        // the length check itself: an hour at 48 kHz fits, the same hour at
        // 192 kHz with the warp does not
        const double framesWarped = std::ceil (pg.audioDurationSec() * 192000.0);
        check (! wavLengthFits (framesWarped, 2, 16)
               && wavLengthFits (upic::kMaxPageSeconds * 48000.0, 2, 16),
               "WP10 the WAV length check tells an hour at 48 kHz from one at 192 kHz",
               juce::String (framesWarped / 1.0e6, 0) + " M frames");
    }

    // U34: UpicConstants.h:47-50 and UpicEngine.h:625-629 both say a file that cannot fit in a WAV's 4 GB is
    // "refused before the render starts". WP10's two rows above (SelfTestFiles.cpp:964-993) stand on a warp of
    // 0.99 (:970), which PageCodec.h:232 clamps to 0.9 and FrequencyInspector.h:133-135 cannot reach, so the
    // corpus has never asked whether a page the app can actually hold gets there, which of the function's two
    // ceilings decides, or whether the answer is the same for the two kinds of file one export writes.
    {
        constexpr double kDataBound = 4294967295.0 - 65536.0; // the byte clause, UpicEngine.h:634
        constexpr double kFrameClause = 2147483647.0;         // the frame clause, :633
        const double stereoBound = (double) (juce::int64) (kDataBound / 4.0); // 16-bit stereo -> 4 bytes/frame
        const auto stereoBytes = (juce::int64) stereoBound * 4;
        const double monoBound = (double) (juce::int64) (kDataBound / 2.0);
        check (wavLengthFits (stereoBound, 2, 16) && ! wavLengthFits (stereoBound + 1.0, 2, 16)
                   && wavLengthFits (monoBound, 1, 16) && ! wavLengthFits (monoBound + 1.0, 1, 16)
                   && stereoBound < kFrameClause && monoBound < kFrameClause
                   && ! wavLengthFits (kFrameClause + 1.0, 1, 8) && wavLengthFits (kFrameClause, 1, 8),
              "U34 the WAV ceiling that decides is the byte one, not the frame one the cast needs",
              "16-bit " + juce::String ((juce::int64) stereoBound) + " frames is the last stereo file the guard "
                  + "accepts (" + juce::String (stereoBytes) + " of "
                  + juce::String ((juce::int64) kDataBound) + " bytes) and mono " + juce::String ((juce::int64) monoBound)
                  + ", both under the frame clause's " + juce::String ((juce::int64) kFrameClause) + " by "
                  + juce::String ((juce::int64) (kFrameClause - stereoBound)) + " and "
                  + juce::String ((juce::int64) (kFrameClause - monoBound)) + " frames, so the clause that keeps the "
                  + "(int) at UpicEngine.cpp:1497 in range never binds as the app writes; it binds only at 8-bit "
                  + "mono, a file the app does not make.");

        upic::Page pg;
        pg.durationSec = upic::kMaxPageSeconds;
        pg.warp = 0.9; // the ceiling the app can reach: FrequencyInspector.h:133-135, PageCodec.h:232
        upic::Arc a;
        a.id = 1; a.waveformId = 0; a.envelopeId = 0; a.intensity = 0.5f;
        a.points = { { 0.0, 220.0 }, { upic::kMaxPageSeconds, 220.0 } };
        pg.arcs.push_back (a);
        const double audio = pg.audioDurationSec();
        const double audioNeg = [&] { upic::Page q = pg; q.warp = -0.9; return q.audioDurationSec(); }();
        const double f92 = std::ceil (audio * 192000.0);
        const double maxDur92 = (stereoBound / 192000.0) / (audio / upic::kMaxPageSeconds);
        check (audio > 5888.8 && audio < 5888.9 && std::abs (audio - audioNeg) < 1.0e-9
                   && wavLengthFits (std::ceil (audio * 44100.0), 2, 16)
                   && wavLengthFits (std::ceil (audio * 48000.0), 2, 16)
                   && wavLengthFits (std::ceil (audio * 96000.0), 2, 16)
                   && ! wavLengthFits (f92, 2, 16) && maxDur92 < upic::kMaxPageSeconds,
              "U34 the hour fits a WAV at every rate the app runs but the top one, and the warp's sign is no help",
              juce::String (upic::kMaxPageSeconds, 0) + " s of score at warp 0.9 is " + juce::String (audio, 6)
                  + " s of audio - the same at -0.9 to " + juce::String (std::abs (audio - audioNeg), 18)
                  + " - which is " + juce::String ((juce::int64) std::ceil (audio * 96000.0)) + " frames at 96 kHz "
                  + "(fits), " + juce::String ((juce::int64) std::ceil (audio * 48000.0)) + " at 48 kHz (fits) and "
                  + juce::String ((juce::int64) f92) + " at 192 kHz (" + juce::String ((juce::int64) (f92 * 4.0))
                  + " bytes, refused); at 192 kHz the longest page that still exports as a stereo file is "
                  + juce::String (maxDur92, 3) + " s, " + juce::String (upic::kMaxPageSeconds - maxDur92, 3)
                  + " s short of the cap the duration box allows.");

        const bool stereoFits = wavLengthFits (f92, 2, 16);
        const bool monoFits = wavLengthFits (f92, 1, 16);
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory);
        const auto stTarget = dir.getChildFile ("upic_u34_voice.wav");
        // juce::TemporaryFile decorates the stem, so deleting the target alone cannot clear what an earlier
        // attempt left; the sweep runs before the call and the leftover count is taken after it.
        for (const auto& f : dir.findChildFiles (juce::File::findFiles, false, "upic_u34_voice*")) f.deleteFile();
        const auto waves = upic::defaultWaveforms();
        const auto envs = upic::defaultEnvelopes();
        const std::vector<upic::SampleSlot> noSlots;
        // The writer is asked only in the case the arithmetic says cannot fit. If wavLengthFits ever starts
        // accepting this frame count the row goes red instead of asking the export for a 4.5 GB render, which is the
        // one failure mode a fidelity row must not have.
        const bool wroteStereo = ! stereoFits && writePageToWavFile (stTarget, pg, waves, envs, noSlots, 192000.0,
                                                                    0.5f, 0, 0, 0, nullptr, nullptr, -1, {}, false);
        const int leftovers = dir.findChildFiles (juce::File::findFiles, false, "upic_u34_voice*").size();
        check (! stereoFits && monoFits && ! wroteStereo && ! stTarget.existsAsFile() && leftovers == 0
                   && f92 * 4.0 > 4294901759.0 && f92 * 2.0 <= 4294901759.0,
              "U34 one page at one rate is a file the export may make as a channel stem and may not as a voice stem",
              juce::String ((juce::int64) f92) + " frames is " + juce::String ((juce::int64) (f92 * 4.0))
                  + " bytes as the stereo stems the export writes at UpicEngine.cpp:1717, :1725, :1735 and :1745 and "
                  + juce::String ((juce::int64) (f92 * 2.0)) + " as the mono channel stem it writes at :1756 - refused "
                  + "and accepted by the same guard, from the same page, at the rate the session runs at "
                  + "(MainComponent.h:514 takes it from the device); the refusal returns at :1496 before the "
                  + "TemporaryFile at :1499, so " + juce::String (leftovers) + " files are left behind.");

        juce::TemporaryFile existing (".wav");
        const auto target = existing.getFile();
        const bool seeded = target.replaceWithText ("existing");
        const bool refused = ! stereoFits && ! writePageToWavFile (target, pg, waves, envs, noSlots, 192000.0, 0.5f);
        check (seeded && refused && target.loadFileAsString() == "existing"
                   && wavLengthFits (stereoBound - 1) && wavLengthFits (stereoBound)
                   && ! wavLengthFits (stereoBound + 1),
               "M87 the RIFF limit is inclusive and refusal leaves an existing destination intact");
        const auto hdrTarget = dir.getChildFile ("upic_u34_header.wav");
        hdrTarget.deleteFile();
        juce::AudioBuffer<float> buf (2, 1000);
        const bool wroteHdr = writeWavFile (hdrTarget, buf, 44100.0);
        const juce::int64 data = 1000 * 2 * 2;
        const juce::int64 overhead = wroteHdr ? (hdrTarget.getSize() - data) : -1;
        hdrTarget.deleteFile();
        const auto fileBytes = stereoBytes + overhead;
        const auto remainingBytes = (juce::int64 { 1 } << 32) - fileBytes;
        check (wroteHdr && overhead >= 44 && overhead < 4096
                   && remainingBytes > 0 && remainingBytes < 65536 + 4096,
              "U34 the 64 KiB the guard keeps back is the header the RIFF size field has to share its 32 bits with",
              "a 1,000 frame stereo file the app's own writer made is " + juce::String (data) + " bytes of samples "
                  + "under " + juce::String (hdrTarget.getFileName()) + " at " + juce::String (overhead)
                  + " bytes of chunks; the guard allows " + juce::String (stereoBytes)
                  + " data bytes, which with that header is " + juce::String (fileBytes)
                  + " of file against the 4,294,967,295 the RIFF field can name - " + juce::String (remainingBytes)
                  + " left, so the 65,536 at UpicEngine.h:634 is not a rounding, it is what keeps the size field from "
                  + "wrapping on the file the data field still says fits.");

        stTarget.deleteFile();
    }

}

void upic::runPmPresetChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // 21c2. v1.33.4 (H12): the PM preset import/export used to build a
    // stack-local FileChooser, which JUCE destroys together with the
    // pending callback - the dialogs silently did nothing. The file work
    // now lives in buildPmPresetText()/applyPmPresetFile(); this drives
    // the same functions the dialogs call.
    {
        auto mcHolder = std::make_unique<MainComponent>();
        auto& mc = *mcHolder;
        mc.setSize(1280, 800);
        std::function<juce::Component*(juce::Component&, const juce::String&)> findByName =
            [&findByName](juce::Component& c, const juce::String& n) -> juce::Component* {
                if (c.getName() == n) return &c;
                for (int i = 0; i < c.getNumChildComponents(); ++i)
                    if (auto* r = findByName(*c.getChildComponent(i), n)) return r;
                return nullptr;
            };
        mc.loadFromVar(juce::JSON::parse(
            "{\"pages\":[{\"duration\":4,\"nextArcId\":4,\"arcs\":["
            "{\"id\":1,\"mode\":3,\"pmRatio\":3.5,\"pmIndex\":4.5,\"pmFeedback\":0.25,\"pmOps\":2,"
            "\"points\":[{\"t\":0,\"f\":220},{\"t\":2,\"f\":440}]},"
            "{\"id\":2,\"mode\":3,\"pmRatio\":2.0,\"pmIndex\":1.0,\"pmFeedback\":0.0,\"pmOps\":2,"
            "\"points\":[{\"t\":0,\"f\":330},{\"t\":2,\"f\":660}]},"
            "{\"id\":3,\"mode\":0,\"waveformId\":0,\"envelopeId\":0,\"intensity\":0.8,"
            "\"points\":[{\"t\":0,\"f\":220},{\"t\":2,\"f\":880}]}]}]}"));
        auto* sc = dynamic_cast<ScoreEditor*>(findByName(mc, "score"));
        check(sc != nullptr, "PM preset round-trip test setup");
        if (sc != nullptr)
        {
            sc->setLayer(3);
            sc->setSelectedArc(1);
            {
                const auto initial = mc.buildPmPresetText (true);
                auto native = juce::JSON::parse (initial);
                auto voice = native.getProperty ("voice", {});
                juce::TemporaryFile file (".upicpm");
                if (auto* object = voice.getDynamicObject())
                {
                    object->setProperty ("pmRouting", 2);
                    object->setProperty ("pmLocal", juce::JSON::parse ("[[],[0,0,0.5,1,1,0],[],[],[]]"));
                }
                const bool wrote = file.getFile().replaceWithText (juce::JSON::toString (native));
                sc->setSelectedArc (2);
                mc.applyPmPresetFile (file.getFile());
                const auto back = juce::JSON::parse (mc.buildPmPresetText (true)).getProperty ("voice", {});
                check (wrote && (int) back.getProperty ("pmRouting", 0) == 2
                       && back.getProperty ("pmLocal", {}).size() == 5,
                       "M10 native preset transfers routing and operator-local envelope definitions");
                if (auto* object = voice.getDynamicObject())
                    object->setProperty ("pmLocal", juce::JSON::parse ("[[],[0,1,1,99],[],[],[]]"));
                file.getFile().replaceWithText (juce::JSON::toString (native));
                const auto previous = mc.buildPmPresetText (true);
                mc.applyPmPresetFile (file.getFile());
                check (mc.buildPmPresetText (true) == previous,
                       "M10 invalid local envelopes cannot partially replace a preset");
                sc->setSelectedArc (1);
            }
            const auto text = mc.buildPmPresetText();
            check(text.contains("ratio=3.5") && text.contains("level=0.9")
                  && text.contains("fb=0.25"),
                  "the PM preset export carries the selected arc's values", text);

            auto tmp = juce::File::getSpecialLocation(juce::File::tempDirectory)
                           .getChildFile("upic_pm_preset_test.preset");
            check(tmp.replaceWithText(text), "the PM preset file is written");

            sc->setSelectedArc(2);
            mc.applyPmPresetFile(tmp);
            tmp.deleteFile();

            auto out = mc.pieceToVar();
            auto* pagesArr = out.getProperty("pages", juce::var()).getArray();
            auto* arcsArr = (pagesArr != nullptr && ! pagesArr->isEmpty())
                                ? pagesArr->getReference(0).getProperty("arcs", juce::var()).getArray()
                                : nullptr;
            double ratio = -1.0, index = -1.0, feedback = -1.0;
            if (arcsArr != nullptr)
                for (const auto& av : *arcsArr)
                    if ((int) av.getProperty("id", -1) == 2)
                    {
                        ratio = (double) av.getProperty("pmRatio", -1.0);
                        index = (double) av.getProperty("pmIndex", -1.0);
                        feedback = (double) av.getProperty("pmFeedback", -1.0);
                        break;
                    }
            check(std::abs(ratio - 3.5) < 1e-6 && std::abs(index - 4.5) < 1e-6
                  && std::abs(feedback - 0.25) < 1e-6,
                  "the PM preset import applies the preset's values",
                  juce::String(ratio) + "/" + juce::String(index) + "/" + juce::String(feedback));

            sc->setLayer(0);
            sc->setSelectedArc(3);
            check(mc.buildPmPresetText().isEmpty(),
                  "the PM preset export refuses a non-PM arc");
        }
    }

}

void upic::runChooserChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // 25. v1.33.4 (M17): the file a chooser returned. On Android the
    //     picker hands back a document-provider URL (content://...), which
    //     JUCE's getResults() throws away - so every picked file did
    //     nothing at all. The URL is now what the app works with. These
    //     checks cover the desktop half of that path (a local file URL);
    //     the provider half needs a device.
    {
        const auto work = juce::File::getSpecialLocation (juce::File::tempDirectory)
                              .getChildFile ("upic_pick_test");
        work.deleteRecursively();
        work.createDirectory();
        const auto src = work.getChildFile ("pick.txt");
        src.replaceWithText ("hello picker");

        // a local file URL is used in place - nothing is copied
        upic::PickedFile picked;
        juce::String error;
        const bool readOk = upic::readPickedFile (juce::URL (src), picked,
                                                  (juce::int64) upic::limits::kMaxPieceBytes,
                                                  error);
        check (readOk && picked.file == src && ! picked.isCopy,
               "a picked local file is read in place",
               error.isNotEmpty() ? error : (picked.file.getFileName() + " copy=" + (picked.isCopy ? "yes" : "no")));
        check (readOk && picked.file.loadFileAsString() == "hello picker"
                    && picked.name == "pick.txt",
               "a picked local file keeps its content and its name",
               picked.name);
        picked.release();

        // a file over the cap is refused with a message, not read
        upic::PickedFile tooBig;
        juce::String bigError;
        const bool bigOk = upic::readPickedFile (juce::URL (src), tooBig, 4, bigError);
        check (! bigOk && bigError.contains ("too large"),
               "a picked file over the cap is refused with a message",
               bigError);
        tooBig.release();

        // nothing chosen
        upic::PickedFile none;
        juce::String noneError;
        const bool noneOk = upic::readPickedFile (juce::URL(), none, 1024, noneError);
        check (! noneOk && noneError.contains ("No file"),
               "an empty pick is refused with a message",
               noneError);
        none.release();

        // writing to a picked local destination keeps the old file when
        // the write fails, and replaces it atomically when it succeeds
        const auto dst = work.getChildFile ("out.bin");
        dst.replaceWithText ("old content");
        juce::String writeError;
        const bool wrote = upic::writePickedBytes (juce::URL (dst), "new", 3, writeError);
        check (wrote && dst.loadFileAsString() == "new",
               "a picked local destination is written",
               writeError.isNotEmpty() ? writeError : dst.loadFileAsString());

        // the extension of a local destination is forced (the old
        // behaviour); a provider document keeps the name the user chose
        const auto renamed = upic::pickedURLWithExtension (juce::URL (dst), "wav");
        check (renamed.isLocalFile()
                    && renamed.getLocalFile().getFileName() == "out.wav",
               "a picked local destination keeps the forced extension",
               renamed.getFileName());

        work.deleteRecursively();
    }
}

//==============================================================================
// The v0.29 file guard. The checked-in fixture is a complete piece in the
// pre-WP1 format: it has no frequency tables, groups, sequences or mixer
// channels. It must load without repair, keep the page's own frequency space
// as an exact identity, render bit for bit, and survive a current save/load
// round trip unchanged.
void upic::runLegacyFixtureChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    const auto fixture = findLegacyFixtureFile();
    check (fixture.existsAsFile(),
           "legacy fixture: the checked-in v0.29 piece is present",
           fixture.getFullPathName());
    if (! fixture.existsAsFile())
        return;

    const auto sourceText = fixture.loadFileAsString();
    const auto source = juce::JSON::parse (sourceText);
    check (! source.isVoid(),
           "legacy fixture: the v0.29 piece is valid JSON");

    auto* sourcePages = source.getProperty ("pages", juce::var()).getArray();
    const bool oldShape = sourcePages != nullptr && sourcePages->size() == 1
                       && ! source.hasProperty ("ampTables")
                       && ! source.hasProperty ("sequences")
                       && ! source.hasProperty ("channels");
    bool oldPageShape = false;
    if (sourcePages != nullptr && sourcePages->size() == 1)
    {
        const auto& page = sourcePages->getReference (0);
        oldPageShape = ! page.hasProperty ("spaceTables")
                    && ! page.hasProperty ("groups")
                    && ! page.hasProperty ("guides");
    }
    check (oldShape && oldPageShape,
           "legacy fixture: the v0.29 piece has no post-v0.29 feature keys");

    if (sourcePages == nullptr || sourcePages->isEmpty())
        return;

    const auto legacyPage = upic::pageFromVar (sourcePages->getReference (0));
    check (legacyPage.arcs.size() == 1
           && legacyPage.arcs.front().id == 1
           && legacyPage.arcs.front().points.size() == 2
           && legacyPage.guides.empty(),
           "legacy fixture: the old page and arc load without repair",
           juce::String (legacyPage.arcs.size()) + " arc(s)");

    const double identityProbe = 2000.0;
    check (upic::exactlyEqual (legacyPage.placeInSpace (identityProbe, 0), identityProbe),
           "legacy fixture: the old page keeps the exact identity frequency map",
           juce::String (legacyPage.placeInSpace (identityProbe, 0), 9) + " Hz");

    // The parser's result and the equivalent page built by hand must render
    // the same samples, bit for bit. This is the old-file compatibility
    // promise; the separate golden render locks the engine itself.
    upic::Page expectedPage;
    expectedPage.durationSec = 4.0;
    upic::Arc expectedArc;
    expectedArc.id = 1;
    expectedArc.intensity = 0.8f;
    expectedArc.points = { { 0.0, 220.0 }, { 4.0, 440.0 } };
    expectedPage.arcs.push_back (expectedArc);

    const auto waves = upic::defaultWaveforms();
    const auto envelopes = upic::defaultEnvelopes();
    const std::vector<upic::SampleSlot> noSlots;
    UpicEngine legacyEngine, expectedEngine;
    legacyEngine.prepare (48000.0, 512);
    expectedEngine.prepare (48000.0, 512);
    std::vector<float> legacyLeft (512, 0.0f), expectedLeft (512, 0.0f);
    legacyEngine.render (legacyPage, 0.0, waves, envelopes, noSlots,
                         legacyLeft.data(), nullptr, 512, 0.8f);
    expectedEngine.render (expectedPage, 0.0, waves, envelopes, noSlots,
                           expectedLeft.data(), nullptr, 512, 0.8f);
    check (legacyLeft == expectedLeft,
           "legacy fixture: the v0.29 piece renders bit for bit");

    // The full application load path must accept the file without a repair
    // message, and the piece it writes must survive another load unchanged.
    auto mcHolder = std::make_unique<MainComponent> (true);
    auto& mc = *mcHolder;
    check (mc.loadFromVar (source),
           "legacy fixture: the application loads the v0.29 piece");
    check (SelfTestAccess::flashMessage (mc).isEmpty(),
           "legacy fixture: loading the v0.29 piece needs no repair",
           SelfTestAccess::flashMessage (mc));

    const auto saved = mc.pieceToVar();
    const auto savedText = juce::JSON::toString (saved, false);
    auto secondHolder = std::make_unique<MainComponent> (true);
    auto& second = *secondHolder;
    check (second.loadFromVar (saved),
           "legacy fixture: the current piece form loads again");
    check (juce::JSON::toString (second.pieceToVar(), false) == savedText,
           "legacy fixture: the current piece round trip is exact");
}

//==============================================================================
// The MIDI export. The page is a contour score, so the export is a projection;
// these checks pin the projection's contract: one track per exported arc, the
// page tempo, semitone rounding, velocity from intensity, the flat-line merge,
// clamping, Live/empty skipping, and the file's own round trip.
void upic::runScoreExportChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    upic::Page page;
    page.durationSec = 4.0;
    page.tempoBpm = 120.0;

    // A rising contour: 220 Hz at 0 s -> 440 Hz at 1 s (one octave).
    upic::Arc rising;
    rising.id = 1;
    rising.mode = 0;
    rising.intensity = 1.0f;
    rising.points = { { 0.0, 220.0, 1.0f }, { 1.0, 440.0, 1.0f } };

    // A flat line: one held note, not a run of identical attacks.
    upic::Arc flat;
    flat.id = 2;
    flat.mode = 0;
    flat.intensity = 0.5f;
    flat.points = { { 0.0, 660.0, 1.0f }, { 1.0, 660.0, 1.0f } };

    // A Live arc: a performance source, not score material.
    upic::Arc live;
    live.id = 3;
    live.mode = 2;
    live.points = { { 0.0, 440.0, 1.0f }, { 1.0, 440.0, 1.0f } };

    // A one-point arc: no contour to export.
    upic::Arc dot;
    dot.id = 4;
    dot.mode = 0;
    dot.points = { { 0.0, 440.0, 1.0f } };

    page.arcs = { rising, flat, live, dot };

    juce::MidiFile file;
    MainComponent::ExportReport report;
    // A sixth of a second per step: the octave's midpoints fall on whole
    // semitones (two per step), so the expected notes do not depend on a
    // half-semitone tie.
    const bool built = MainComponent::buildMidiFile (page, 1.0 / 6.0, file, report);

    check (built, "MIDI export: the page builds a file", report.summary());
    check (report.arcs == 4, "MIDI export: every arc is considered",
           juce::String (report.arcs));
    check (report.lines == 2, "MIDI export: one track per exported arc",
           juce::String (report.lines));
    check (report.skippedLive == 1, "MIDI export: a Live arc is not exported",
           juce::String (report.skippedLive));
    check (report.skippedEmpty == 1, "MIDI export: a one-point arc is not exported",
           juce::String (report.skippedEmpty));
    check (! report.warpIgnored, "MIDI export: an unwarped page is not flagged");

    // The file round-trips: the conductor carries the tempo, and the tracks
    // hold the notes.
    {
        juce::MemoryOutputStream bytes;
        const bool written = file.writeTo (bytes);
        check (written, "MIDI export: the file serialises");

        juce::MemoryInputStream in (bytes.getData(), bytes.getDataSize(), false);
        juce::MidiFile reloaded;
        const bool read = reloaded.readFrom (in);

        check (read && reloaded.getNumTracks() == 3,
               "MIDI export: the file reloads with the conductor and two tracks",
               juce::String (reloaded.getNumTracks()));
        check (reloaded.getTimeFormat() == 480,
               "MIDI export: the file is 480 ticks per quarter",
               juce::String ((int) reloaded.getTimeFormat()));

        bool tempoOk = false;
        if (reloaded.getNumTracks() > 0)
        {
            const auto& conductor = *reloaded.getTrack (0);
            for (int i = 0; i < conductor.getNumEvents(); ++i)
            {
                const auto& m = conductor.getEventPointer (i)->message;
                if (m.isTempoMetaEvent())
                    tempoOk = (std::abs (m.getTempoSecondsPerQuarterNote() - 0.5) < 1.0e-9);
            }
        }
        check (tempoOk, "MIDI export: the page tempo (120 BPM) is in the file");

        // The rising arc: six steps of two semitones, one octave apart at
        // the ends.
        int ons = 0, firstNote = -1, lastNote = -1, velocity = 0;
        bool increasing = true;
        juce::int64 firstTick = -1, lastTick = -1;
        if (reloaded.getNumTracks() > 1)
        {
            const auto& track = *reloaded.getTrack (1);
            for (int i = 0; i < track.getNumEvents(); ++i)
            {
                const auto& m = track.getEventPointer (i)->message;
                if (m.isNoteOn())
                {
                    const int n = m.getNoteNumber();
                    if (firstNote < 0) { firstNote = n; firstTick = (juce::int64) track.getEventTime (i); }
                    else if (n < lastNote) increasing = false;
                    lastNote = n;
                    velocity = (int) m.getVelocity();
                    lastTick = (juce::int64) track.getEventTime (i);
                    ++ons;
                }
            }
        }

        check (ons == 6, "MIDI export: the rising contour is six steps",
               juce::String (ons));
        check (increasing && firstNote == 58 && lastNote == 68,
               "MIDI export: the contour is rounded to semitones",
               juce::String (firstNote) + ".." + juce::String (lastNote));
        check (firstTick == 0 && lastTick == 800,
               "MIDI export: the notes sit on the 120 BPM tick grid",
               juce::String ((int) firstTick) + ".." + juce::String ((int) lastTick));
        check (velocity == 127, "MIDI export: intensity becomes velocity",
               juce::String (velocity));
    }

    // The flat arc: six grid steps merge into one held note.
    {
        int ons = 0, note = -1, velocity = 0;
        juce::int64 on = -1, off = -1;
        if (file.getNumTracks() > 2)
        {
            const auto& track = *file.getTrack (2);
            for (int i = 0; i < track.getNumEvents(); ++i)
            {
                const auto& m = track.getEventPointer (i)->message;
                if (m.isNoteOn())
                {
                    ++ons;
                    note = m.getNoteNumber();
                    velocity = (int) m.getVelocity();
                    on = (juce::int64) track.getEventTime (i);
                }
                else if (m.isNoteOff())
                {
                    off = (juce::int64) track.getEventTime (i);
                }
            }
        }
        check (ons == 1, "MIDI export: a flat line is one held note",
               juce::String (ons));
        check (note == 76 && velocity == 64,
               "MIDI export: the held note keeps its pitch and velocity",
               juce::String (note) + " / " + juce::String (velocity));
        check (on == 0 && off == 960,
               "MIDI export: the held note spans the line",
               juce::String ((int) on) + ".." + juce::String ((int) off));
    }

    // A contour outside the MIDI range is clamped and counted.
    {
        upic::Page extreme;
        extreme.tempoBpm = 100.0;
        upic::Arc low;
        low.id = 1;
        low.points = { { 0.0, 5.0, 1.0f }, { 0.5, 5.0, 1.0f } };
        upic::Arc high;
        high.id = 2;
        high.points = { { 0.0, 30000.0, 1.0f }, { 0.5, 30000.0, 1.0f } };
        extreme.arcs = { low, high };

        juce::MidiFile f2;
        MainComponent::ExportReport r2;
        check (MainComponent::buildMidiFile (extreme, 0.25, f2, r2),
               "MIDI export: an extreme page still builds");
        // Two 0.25 s steps on each of the two arcs, all out of range.
        check (r2.clampedPitches == 4, "MIDI export: out-of-range pitches are clamped",
               juce::String (r2.clampedPitches));
    }

    // A Live-only page is a refusal with a reason, not an empty file.
    {
        upic::Page onlyLive;
        onlyLive.arcs = { live };
        juce::MidiFile f3;
        MainComponent::ExportReport r3;
        check (! MainComponent::buildMidiFile (onlyLive, 0.25, f3, r3),
               "MIDI export: a page with no playable arc is refused");
        check (r3.summary().contains ("no playable arc"),
               "MIDI export: the refusal says why", r3.summary());
    }

    // MusicXML: one part per exported line, 4/4 measures, spelled pitches.
    {
        juce::XmlElement score ("score-partwise");
        MainComponent::ExportReport xr;
        check (MainComponent::buildMusicXmlFile (page, 1.0 / 6.0, score, xr),
               "MusicXML export: the page builds a score");
        check (xr.lines == 2 && xr.notes == 7,
               "MusicXML export: the projection matches the MIDI one",
               juce::String (xr.lines) + " / " + juce::String (xr.notes));

        check (score.hasTagName ("score-partwise")
                   && score.getStringAttribute ("version") == "4.0",
               "MusicXML export: a MusicXML 4.0 score-partwise");

        auto* partList = score.getChildByName ("part-list");
        check (partList != nullptr && partList->getNumChildElements() == 2,
               "MusicXML export: one score-part per exported line",
               juce::String (partList != nullptr ? partList->getNumChildElements() : -1));

        auto* part = score.getChildElement (1);   // part-list, then the parts
        check (part != nullptr && part->hasTagName ("part")
                   && part->getNumChildElements() == 1,
               "MusicXML export: the first part has one 4/4 measure",
               juce::String (part != nullptr ? part->getNumChildElements() : -1));

        auto* measure = part != nullptr ? part->getChildElement (0) : nullptr;
        auto* attributes = measure != nullptr ? measure->getChildByName ("attributes") : nullptr;
        auto* divisions = attributes != nullptr ? attributes->getChildByName ("divisions") : nullptr;
        auto* sound = measure != nullptr ? measure->getChildByName ("sound") : nullptr;
        check (divisions != nullptr && divisions->getAllSubText().trim() == "480"
                   && sound != nullptr
                   && std::abs (sound->getDoubleAttribute ("tempo") - 120.0) < 1.0e-9,
               "MusicXML export: 480 divisions per quarter at the page tempo");

        auto* note = measure != nullptr ? measure->getChildByName ("note") : nullptr;
        auto* pitch = note != nullptr ? note->getChildByName ("pitch") : nullptr;
        auto* step = pitch != nullptr ? pitch->getChildByName ("step") : nullptr;
        auto* alter = pitch != nullptr ? pitch->getChildByName ("alter") : nullptr;
        auto* octave = pitch != nullptr ? pitch->getChildByName ("octave") : nullptr;
        auto* duration = note != nullptr ? note->getChildByName ("duration") : nullptr;
        check (step != nullptr && step->getAllSubText().trim() == "A"
                   && alter != nullptr && alter->getAllSubText().trim() == "1"
                   && octave != nullptr && octave->getAllSubText().trim() == "3"
                   && duration != nullptr && duration->getAllSubText().trim() == "160",
               "MusicXML export: the first note is A#3 for 160 divisions");

        const auto text = MainComponent::musicXmlText (score);
        check (text.startsWith ("<?xml")
                   && text.contains ("<!DOCTYPE score-partwise")
                   && text.contains ("<score-partwise"),
               "MusicXML export: the file carries the declaration and the doctype");
        check (juce::XmlDocument::parse (text) != nullptr,
               "MusicXML export: the written file is well-formed XML");
    }

    // A note that crosses a bar line is split and tied.
    {
        upic::Page crossing;
        crossing.tempoBpm = 120.0;
        upic::Arc arc;
        arc.id = 7;
        arc.intensity = 1.0f;
        arc.points = { { 1.9, 220.0, 1.0f }, { 2.1, 220.0, 1.0f } };
        crossing.arcs = { arc };

        juce::XmlElement score ("score-partwise");
        MainComponent::ExportReport xr;
        check (MainComponent::buildMusicXmlFile (crossing, 0.125, score, xr),
               "MusicXML export: the crossing line builds");

        auto* part = score.getChildElement (1);
        auto* m1 = part != nullptr ? part->getChildElement (0) : nullptr;
        auto* m2 = part != nullptr ? part->getChildElement (1) : nullptr;

        auto tieType = [] (juce::XmlElement* measure) -> juce::String
        {
            if (measure == nullptr) return {};
            for (int i = 0; i < measure->getNumChildElements(); ++i)
            {
                auto* n = measure->getChildElement (i);
                if (n == nullptr || ! n->hasTagName ("note")) continue;
                if (auto* tie = n->getChildByName ("tie"))
                    return tie->getStringAttribute ("type");
            }
            return {};
        };

        check (tieType (m1) == "start" && tieType (m2) == "stop",
               "MusicXML export: a note across a bar line is split and tied",
               tieType (m1) + " / " + tieType (m2));
    }

    // The export inspector shows the same projection before anything is
    // written, and says what neither format can carry.
    {
        std::vector<MainComponent::ExportLine> lines;
        MainComponent::ExportReport r;
        MainComponent::projectPageToLines (page, 1.0 / 6.0, lines, r);
        const auto text = MainComponent::exportInspectorText (page, 1.0 / 6.0, lines, r);

        check (text.contains ("4 arc(s)") && text.contains ("2 line(s)")
                   && text.contains ("7 note(s)"),
               "Export inspector: the projection is in the text",
               text.substring (0, 70));
        check (text.contains ("Arc 1 (Osc)") && text.contains ("Arc 2 (Osc)"),
               "Export inspector: one row per exported line");
        check (text.contains ("1 Live arc(s)") && text.contains ("1 empty arc(s)"),
               "Export inspector: the skipped arcs are named");
        check (text.contains ("nearest semitone")
                   && text.contains ("envelope, wavetable, PM and modulators")
                   && text.contains ("Live arcs are not written"),
               "Export inspector: the issue list is in the text");

        upic::Page onlyLive;
        onlyLive.arcs = { live };
        std::vector<MainComponent::ExportLine> noLines;
        MainComponent::ExportReport nr;
        MainComponent::projectPageToLines (onlyLive, 0.125, noLines, nr);
        check (MainComponent::exportInspectorText (onlyLive, 0.125, noLines, nr)
                   .contains ("No playable arc"),
               "Export inspector: a page with nothing to export says so");
    }

    // U9h-b: a line is named for the material it is. Both labels were a ternary
    // that stopped at Sample, so everything past it was written out as "PM" -
    // the phase arcs by accident and the additive banks outright. The names now
    // come from the edge that names the tab, so an export cannot use a word the
    // interface has given up, and a material the interface has gained cannot
    // arrive nameless.
    {
        upic::Page banked;
        banked.durationSec = 4.0;
        banked.tempoBpm = 120.0;
        upic::Arc bank;
        bank.id = 1;
        bank.mode = 5;
        bank.intensity = 1.0f;
        bank.addCount = 4;
        bank.points = { { 0.0, 220.0, 1.0f }, { 1.0, 440.0, 1.0f } };
        banked.arcs = { bank };

        juce::MidiFile mf;
        MainComponent::ExportReport mr;
        // The report is written by the call, so the sequence comes first: the
        // two arguments of `check` are unsequenced against each other, and a
        // detail read beside the call prints a report that has not been filled.
        const bool bankBuilt = MainComponent::buildMidiFile (banked, 0.25, mf, mr);
        check (bankBuilt, "U9h-b a bank arc exports a MIDI track", mr.summary());

        juce::String trackName;
        if (mf.getNumTracks() > 1)
        {
            const auto& track = *mf.getTrack (1);
            for (int i = 0; i < track.getNumEvents(); ++i)
            {
                const auto& m = track.getEventPointer (i)->message;
                if (m.isTrackNameEvent ()) trackName = m.getTextFromTextMetaEvent();
            }
        }
        check (trackName.contains ("Bank"),
               "U9h-b a bank arc's MIDI track names the material it is", trackName);

        // The same rule for every material the exporter can be handed. The set is not
        // restated here: it is the canvas's own set (material_inspector::canvasModes())
        // with the single material the exporter refuses taken out - a Live arc is a
        // microphone, not a contour, and "MIDI export: a Live arc is not exported"
        // books that skip above. So a mode that joins the edge without a projection
        // arrives here as ":no line" instead of being absent from a hand-written list,
        // and the row's name says what it walks rather than more than it does.
        juce::Array<int> exported;
        for (const int m : upic::material_inspector::canvasModes())
            if (m != 2) exported.add (m);   // 2 = Live

        juce::String disagree;
        for (const int mode : exported)
        {
            upic::Page one;
            one.durationSec = 4.0;
            one.tempoBpm = 120.0;
            upic::Arc arc;
            arc.id = 7;
            arc.mode = mode;
            arc.intensity = 1.0f;
            arc.addCount = 3;
            arc.points = { { 0.0, 330.0, 1.0f }, { 1.0, 330.0, 1.0f } };
            one.arcs = { arc };

            std::vector<MainComponent::ExportLine> lines;
            MainComponent::ExportReport r;
            MainComponent::projectPageToLines (one, 0.25, lines, r);
            const auto text = MainComponent::exportInspectorText (one, 0.25, lines, r);
            const juce::String wants
                = "Arc 7 ("
                  + juce::String (upic::material_inspector::describe (mode).name) + ")";
            if (lines.empty())
                disagree << " " << mode << ":no line";
            else if (! text.contains (wants))
                disagree << " " << mode << ":" << wants;
        }
        check (disagree.isEmpty(),
               "U9h-e the export names each material it accepts a contour from",
               disagree.isEmpty() ? juce::String (exported.size()) + " materials named"
                                  : disagree.trimStart());
    }
}
