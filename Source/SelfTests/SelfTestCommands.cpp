#include "../ExactValue.h"
#include <JuceHeader.h>
#include "../MainComponent.h"
#include "SelfTest.h"
#include "SelfTestAccess.h"

//==============================================================================
// R3.4: the command dispatcher - the document's mutation entry point.
//
// A command is one edit: it has a label (what the undo menu calls it), it
// changes the document, and the document's revision advances once - when
// the command ends. The epoch moves with every change, so the audio
// follows a drag while it is drawn. R3.4 introduces the dispatcher (the
// review's R008) and makes the command the unit of change; this suite is
// its contract.
//
// The suite reads the document through the component's own doors (the
// revision, the epoch, the unsaved flag, the undo stack), so the move does
// not change the checks.
//
// The components are made in plugin mode: the document does not depend on
// the window, and the plugin mode does not open an audio device.
//
// Two things about the document are worth knowing before reading the
// checks: a change outside a command is a change of its own (there is no
// transaction to put it in), and a command whose piece ends where it began
// is not an undo step.
//
// The second one is what the close compares for. The dispatcher used to
// book a step on the handler's word alone - `markModelChanged()` was both
// the report and the proof - and a handler that marked without writing the
// piece got a labelled step whose undo would have restored nothing. The
// close now captures the piece the way the command's begin did and
// compares it with the piece the command leaves; only when they differ is
// the step booked, the revision moved and the unsaved flag kept.
//
// The comparison only demotes. A command that was never marked is not a
// command that changed the piece behind the shell's back - that is the
// unreported-write fault, and its rows live in the control suites (U7e) -
// so a write nobody reported still books nothing here.
//
// The suite therefore pins three things at once: a marked command whose
// piece moved books one step, a marked command whose piece did not book
// none (the fault, refuted), and an unmarked command whose piece moved
// books none (the demotion cannot reach the other way).

namespace
{
    // The document's state, as the component sees it.
    struct DocumentState
    {
        std::uint64_t revision = 0;
        std::uint64_t epoch = 0;
        bool dirty = false;
        int undoDepth = 0;
        juce::String undoLabel;
    };

    // The one door: everything the suite knows about the document's state
    // comes through here.
    DocumentState state (const MainComponent& mc)
    {
        DocumentState s;
        s.revision = SelfTestAccess::document (mc).revision();
        s.epoch = SelfTestAccess::document (mc).epoch();
        s.dirty = mc.pieceHasUnsavedChanges();
        s.undoDepth = mc.undoDepth();
        s.undoLabel = mc.undoLabel();
        return s;
    }

    // Two pieces that differ in one wave's name: a command that loads one and
    // then the other has changed the model, and a command that loads one and
    // then the first again has changed it back. Both are the shapes a real
    // gesture leaves behind - the loader is what every piece-changing handler
    // ends at - and neither depends on the dispatcher taking anyone's word.
    const juce::String pieceOne =
        "{\"waveforms\":[{\"id\":1,\"name\":\"One\",\"colour\":255,\"samples\":[0.0,0.5]}],"
        "\"pages\":[{\"duration\":10,\"arcs\":[]}]}";
    const juce::String pieceTwo =
        "{\"waveforms\":[{\"id\":1,\"name\":\"Two\",\"colour\":255,\"samples\":[0.0,0.5]}],"
        "\"pages\":[{\"duration\":10,\"arcs\":[]}]}";

    // A piece with two pages, for the rows that move the current page.
    const juce::String twoPagePiece =
        "{\"waveforms\":[{\"id\":1,\"name\":\"One\",\"colour\":255,\"samples\":[0.0,0.5]}],"
        "\"pages\":[{\"duration\":10,\"arcs\":[]},{\"duration\":12,\"arcs\":[]}]}";

    // The dispatcher on its own: the doors are the ones the session installs,
    // and the document is a plain model with two counters. The rows that ask
    // what the close books, as opposed to what the shell does with it, are
    // cheaper to pin here than through a window.
    struct PureDocument
    {
        upic::PieceModel model;
        std::vector<upic::PieceModel> steps;
        std::uint64_t epoch = 0;
        std::uint64_t revision = 0;
        bool dirty = false;
        bool saved = true;

        upic::CommandDispatcher d;

        PureDocument()
        {
            d.install (
                [this] { return std::make_unique<upic::PieceModel> (model); },
                [this] (upic::PieceModel&& m, const juce::String&)
                {
                    steps.push_back (std::move (m));
                },
                [this] (bool affectsPiece)
                {
                    ++epoch;
                    if (affectsPiece) dirty = true;
                },
                [this] { ++revision; });
        }
    };
}

void upic::runCommandChecks (SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // --- a change outside a command -----------------------------------------
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        const auto before = state (mc);

        mc.markModelChanged();

        const auto after = state (mc);
        check (after.revision == before.revision + 1,
               "a change outside a command advances the revision by one",
               juce::String (before.revision) + " -> " + juce::String (after.revision));
        check (after.epoch == before.epoch + 1,
               "a change outside a command advances the epoch by one",
               juce::String (before.epoch) + " -> " + juce::String (after.epoch));
        check (after.dirty,
               "a change outside a command marks the piece unsaved");
        check (after.undoDepth == before.undoDepth,
               "a change outside a command is not an undo step",
               juce::String (after.undoDepth));
    }

    // --- a change that does not affect the piece ------------------------------
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        const auto before = state (mc);

        mc.markModelChanged (false);

        const auto after = state (mc);
        check (after.revision == before.revision + 1
               && after.epoch == before.epoch + 1,
               "a change that does not affect the piece still moves the counters",
               juce::String (before.revision) + " -> " + juce::String (after.revision)
               + ", " + juce::String (before.epoch) + " -> " + juce::String (after.epoch));
        check (! after.dirty,
               "a change that does not affect the piece does not mark it unsaved");
    }

    // --- one command -----------------------------------------------------------
    //
    // The agent is a real handler: the page acceleration knob's own drag, whose
    // pushWarp defers into the already-open command, writes the page and marks
    // it once. A load is deliberately not the agent of this row - loadFromVar
    // also decides the piece is saved, matching the file it was built from, and
    // this row is about the command that leaves the piece changed and unsaved.
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        const double warp0 = SelfTestAccess::pageWarp (mc);
        const double warp1 = upic::frequency_inspector::kMinWarp + 0.2;
        const auto before = state (mc);

        mc.beginEdit ("The command");
        check (SelfTestAccess::document (mc).isCommandOpen(),
               "a command is open between its begin and its end");
        SelfTestAccess::editPageWarp (mc, warp1);

        // R3.4: the epoch follows the change at once (the audio follows the
        // gesture while it happens), the revision waits for the command to
        // end (the document changed once).
        const auto during = state (mc);
        check (during.epoch == before.epoch + 1,
               "the epoch follows the change inside the command",
               juce::String (before.epoch) + " -> " + juce::String (during.epoch));
        check (during.revision == before.revision,
               "the revision waits for the command to end",
               juce::String (before.revision) + " -> " + juce::String (during.revision));

        mc.endEdit();

        const auto after = state (mc);
        check (! SelfTestAccess::document (mc).isCommandOpen(),
               "the command is closed at its end");
        check (after.undoDepth == before.undoDepth + 1,
               "a command that changed the piece is one undo step",
               juce::String (after.undoDepth));
        check (after.undoLabel == "The command",
               "the undo step knows what the command was called",
               after.undoLabel);
        check (after.epoch == before.epoch + 1,
               "the epoch follows the change in the command",
               juce::String (before.epoch) + " -> " + juce::String (after.epoch));
        check (after.revision == before.revision + 1,
               "a command that changed the piece advances the revision by one",
               juce::String (before.revision) + " -> " + juce::String (after.revision));
        check (after.dirty,
               "a command that changed the piece marks it unsaved");

        // the step it booked holds the state from before the command, so the
        // undo has it to bring back. The written value is compared to the one
        // the command found, not to the number asked for: the slider's own
        // interval decides the exact value the handler stores.
        check (! upic::exactlyEqual (SelfTestAccess::pageWarp (mc), warp0),
               "the command's handler moved the piece",
               juce::String (warp0) + " -> " + juce::String (SelfTestAccess::pageWarp (mc)));
        mc.undo();
        check (upic::exactlyEqual (SelfTestAccess::pageWarp (mc), warp0),
               "the undo brings the earlier piece back",
               juce::String (SelfTestAccess::pageWarp (mc)));
        check (SelfTestAccess::document (mc).revision() > after.revision,
               "an undo is a change of the document",
               juce::String (after.revision) + " -> "
               + juce::String (SelfTestAccess::document (mc).revision()));
    }

    // --- a command that marks a change the piece does not carry ------------------
    //
    // This is the fault, as the handler makes it: it says it changed something
    // and writes nothing. The step it used to book restored the piece to
    // itself, so the undo stack grew a no-op and the document moved a
    // revision it never earned.
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        const auto before = state (mc);

        mc.beginEdit ("The mark that moved nothing");
        mc.markModelChanged();
        const auto during = state (mc);
        mc.endEdit();

        const auto after = state (mc);
        check (after.undoDepth == before.undoDepth,
               "a command that marks a change the piece does not carry is not an undo step",
               juce::String (after.undoDepth));
        check (after.undoLabel != "The mark that moved nothing",
               "and its label never reaches the undo stack", mc.undoLabel());
        check (after.revision == before.revision,
               "a command that changed the piece nothing does not advance the revision",
               juce::String (before.revision) + " -> " + juce::String (after.revision));
        check (during.epoch == before.epoch + 1 && after.epoch == before.epoch + 1,
               "the epoch still follows the mark (the audio was told, harmlessly)",
               juce::String (before.epoch) + " -> " + juce::String (after.epoch));
        check (! after.dirty,
               "a command that changed nothing leaves the piece as saved as it found it");
    }

    // --- a command that moves the shell and not the piece -------------------------
    //
    // The loop toggle's shape: the handler writes a member the piece does not
    // carry and reports it with `affectsPiece = false`. Its old step restored
    // the piece to itself and did not restore the toggle either, so nothing
    // was lost when the close stopped booking it.
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        const auto before = state (mc);

        mc.beginEdit ("The loop toggle");
        mc.markModelChanged (false);
        mc.endEdit();

        const auto after = state (mc);
        check (after.undoDepth == before.undoDepth,
               "a command the piece cannot show is not an undo step",
               juce::String (after.undoDepth));
        check (after.revision == before.revision,
               "a command the piece cannot show does not advance the revision",
               juce::String (before.revision) + " -> " + juce::String (after.revision));
        check (after.epoch == before.epoch + 1,
               "its epoch still moves (something the audio may follow did report)",
               juce::String (before.epoch) + " -> " + juce::String (after.epoch));
        check (! after.dirty,
               "a command the piece cannot show does not mark the piece unsaved");
    }

    // --- a command that changes the piece and changes it back ---------------------
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        mc.loadFromVar (juce::JSON::parse (pieceOne));
        mc.markPieceSaved();
        const auto before = state (mc);

        mc.beginEdit ("Change it and change it back");
        mc.loadFromVar (juce::JSON::parse (pieceTwo));
        mc.loadFromVar (juce::JSON::parse (pieceOne));
        mc.endEdit();

        const auto after = state (mc);
        check (after.undoDepth == before.undoDepth,
               "a command that returns the piece to itself is not an undo step",
               juce::String (after.undoDepth));
        check (after.revision == before.revision,
               "a command that returns the piece to itself does not advance the revision",
               juce::String (before.revision) + " -> " + juce::String (after.revision));
        check (after.epoch == before.epoch + 2,
               "the epoch followed both halves of the round trip",
               juce::String (before.epoch) + " -> " + juce::String (after.epoch));
        check (! after.dirty,
               "a command that returns the piece leaves it as saved as it was");
    }

    // --- a command that changes the piece behind its own silence ------------------
    //
    // The demotion's other edge: the comparison never books a command nobody
    // reported. A handler that writes without marking is a different fault,
    // and the close must not start guessing about it.
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        mc.loadFromVar (juce::JSON::parse (twoPagePiece));
        mc.markPieceSaved();
        const auto before = state (mc);

        mc.beginEdit ("The command that says nothing");
        SelfTestAccess::setCurrentPage (mc, 1);   // the piece moved; nobody reported it
        mc.endEdit();

        const auto after = state (mc);
        check (after.undoDepth == before.undoDepth,
               "a write nobody reported is not an undo step",
               juce::String (after.undoDepth));
        check (after.revision == before.revision,
               "a write nobody reported does not advance the revision",
               juce::String (before.revision) + " -> " + juce::String (after.revision));
        check (after.epoch == before.epoch,
               "a write nobody reported moves no counters at all",
               juce::String (before.epoch) + " -> " + juce::String (after.epoch));
        check (! after.dirty,
               "a write nobody reported does not mark the piece unsaved");
    }

    // --- a command with two changes --------------------------------------------
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        mc.loadFromVar (juce::JSON::parse (pieceOne));
        const auto before = state (mc);

        mc.beginEdit ("The command");
        mc.loadFromVar (juce::JSON::parse (pieceTwo));
        mc.loadFromVar (juce::JSON::parse (twoPagePiece));
        mc.endEdit();

        const auto after = state (mc);
        check (after.undoDepth == before.undoDepth + 1,
               "two changes in one command are one undo step",
               juce::String (after.undoDepth));
        check (after.epoch == before.epoch + 2,
               "the epoch follows every change in the command",
               juce::String (before.epoch) + " -> " + juce::String (after.epoch));
        check (after.revision == before.revision + 1,
               "a command advances the revision once, however many changes it has",
               juce::String (before.revision) + " -> " + juce::String (after.revision));
    }

    // --- a command that changes nothing -----------------------------------------
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        const auto before = state (mc);

        mc.beginEdit ("The command");
        mc.endEdit();

        const auto after = state (mc);
        check (after.undoDepth == before.undoDepth,
               "a command that changes nothing is not an undo step",
               juce::String (after.undoDepth));
        check (after.revision == before.revision,
               "a command that changes nothing does not advance the revision",
               juce::String (before.revision) + " -> " + juce::String (after.revision));
        check (after.epoch == before.epoch,
               "a command that changes nothing does not advance the epoch",
               juce::String (before.epoch) + " -> " + juce::String (after.epoch));
        check (! after.dirty,
               "a command that changes nothing does not mark the piece unsaved");
    }

    // --- two commands ------------------------------------------------------------
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;

        mc.beginEdit ("The first");
        mc.loadFromVar (juce::JSON::parse (pieceOne));
        mc.endEdit();
        mc.beginEdit ("The second");
        mc.loadFromVar (juce::JSON::parse (pieceTwo));
        mc.endEdit();

        check (mc.undoDepth() == 2,
               "two commands are two undo steps", juce::String (mc.undoDepth()));
        check (mc.undoLabel() == "The second",
               "the newest command is the step on top", mc.undoLabel());
    }

    // --- a command that was never closed -------------------------------------------
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;

        mc.beginEdit ("The open one");
        mc.loadFromVar (juce::JSON::parse (pieceOne));
        // the gesture was interrupted: the next command closes it
        mc.beginEdit ("The next one");
        mc.loadFromVar (juce::JSON::parse (pieceTwo));
        mc.endEdit();

        check (mc.undoDepth() == 2,
               "a command that was never closed is closed by the next one",
               juce::String (mc.undoDepth()));
        check (mc.undoLabel() == "The next one",
               "the newest command is the step on top", mc.undoLabel());
    }

    // --- an interrupted gesture that produced nothing is not revived by the next ---
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        mc.loadFromVar (juce::JSON::parse (pieceOne));
        const auto before = state (mc);

        mc.beginEdit ("The empty gesture");
        mc.markModelChanged();          // said it changed, changed nothing
        mc.beginEdit ("The next one");  // closes the first: it books no step
        mc.loadFromVar (juce::JSON::parse (pieceTwo));
        mc.endEdit();

        const auto after = state (mc);
        check (after.undoDepth == before.undoDepth + 1,
               "the demoted gesture leaves no step behind when the next one closes it",
               juce::String (after.undoDepth));
        check (after.undoLabel == "The next one",
               "the step on top is the command that changed the piece", mc.undoLabel());
        check (after.revision == before.revision + 1,
               "one changed command is one revision, whatever the empty one claimed",
               juce::String (before.revision) + " -> " + juce::String (after.revision));
    }

    // --- two documents --------------------------------------------------------------
    {
        auto firstHolder = std::make_unique<MainComponent> (true);
        auto& first = *firstHolder;
        auto secondHolder = std::make_unique<MainComponent> (true);
        auto& second = *secondHolder;

        first.beginEdit ("The first");
        first.loadFromVar (juce::JSON::parse (pieceOne));
        first.endEdit();

        check (first.undoDepth() == 1 && second.undoDepth() == 0,
               "two documents keep their own commands",
               juce::String (first.undoDepth()) + "/" + juce::String (second.undoDepth()));
        check (SelfTestAccess::document (second).revision() == 0,
               "the second document's revision is its own",
               juce::String (SelfTestAccess::document (second).revision()));
    }

    // --- an undo is a change ---------------------------------------------------------
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;

        mc.beginEdit ("The command");
        mc.loadFromVar (juce::JSON::parse (pieceTwo));
        mc.endEdit();

        const auto before = state (mc);
        mc.undo();
        const auto after = state (mc);

        check (after.revision > before.revision,
               "an undo is a change of the document",
               juce::String (before.revision) + " -> " + juce::String (after.revision));
        check (after.dirty,
               "an undo marks the piece unsaved");
        check (after.undoDepth == before.undoDepth - 1,
               "the undo takes the step off the stack",
               juce::String (after.undoDepth));
    }

    //==============================================================================
    // The dispatcher on its own: what the close books, with no shell in the way.
    //==============================================================================

    // --- the close books a change the model carries ---------------------------------
    {
        PureDocument doc;
        doc.d.beginCommand ("The change");
        doc.model.currentPage = 1;
        doc.d.reportChange();
        doc.d.endCommand();

        check (doc.steps.size() == 1,
               "the dispatcher books a command whose model moved",
               juce::String ((int) doc.steps.size()));
        check (doc.revision == 1, "the booked command moves the revision once",
               juce::String (doc.revision));
        check (doc.epoch == 1, "the booked command moves the epoch once",
               juce::String (doc.epoch));
        check (doc.dirty, "the booked command marks the model moved");
        // the step is the state from BEFORE the command, which is what an undo
        // has to hold
        check (doc.steps.size() == 1 && doc.steps[0].currentPage == 0,
               "the booked step holds the state from before the command",
               doc.steps.empty() ? juce::String() : juce::String (doc.steps[0].currentPage));
    }

    // --- the close refuses a change the model does not carry -------------------------
    {
        PureDocument doc;
        doc.d.beginCommand ("The mark that moved nothing");
        doc.d.reportChange();
        doc.d.endCommand();

        check (doc.steps.empty(),
               "the dispatcher refuses a command whose model never moved",
               juce::String ((int) doc.steps.size()));
        check (doc.revision == 0,
               "a refused command moves no revision", juce::String (doc.revision));
        check (doc.epoch == 1,
               "a refused command still moved the epoch when it was reported",
               juce::String (doc.epoch));
        check (doc.dirty,
               "a refused command leaves the report it made where it is (outside the piece)");
    }

    // --- the close refuses a change the model took back ------------------------------
    {
        PureDocument doc;
        doc.d.beginCommand ("There and back");
        doc.model.currentPage = 1;
        doc.d.reportChange();
        doc.model.currentPage = 0;
        doc.d.reportChange();
        doc.d.endCommand();

        check (doc.steps.empty(),
               "the dispatcher refuses a command that returned the model to itself",
               juce::String ((int) doc.steps.size()));
        check (doc.revision == 0,
               "a round trip moves no revision", juce::String (doc.revision));
        check (doc.epoch == 2,
               "a round trip still moved the epoch twice", juce::String (doc.epoch));
    }

    // --- the close never books what nobody reported ----------------------------------
    {
        PureDocument doc;
        doc.d.beginCommand ("Silent");
        doc.model.currentPage = 1;
        doc.d.endCommand();

        check (doc.steps.empty(),
               "the comparison never books a change nobody reported",
               juce::String ((int) doc.steps.size()));
        check (doc.revision == 0 && doc.epoch == 0,
               "an unreported command moves no counters",
               juce::String (doc.revision) + "/" + juce::String (doc.epoch));
    }

    // --- a command on a model that cannot be captured --------------------------------
    //
    // The capture door is the one the dispatcher compares through. Without it
    // there is no snapshot, so there is no command at all: the report is a
    // change outside a command, and the close is a no-op.
    {
        upic::CommandDispatcher d;
        int booked = 0, revisions = 0, epochs = 0;
        d.install (nullptr,
                   [&] (upic::PieceModel&&, const juce::String&) { ++booked; },
                   [&] (bool) { ++epochs; },
                   [&] { ++revisions; });

        d.beginCommand ("No capture door");
        const bool opened = d.isCommandOpen();
        d.reportChange();
        d.endCommand();

        check (! opened,
               "a dispatcher with no capture door opens no command");
        check (booked == 0,
               "and books no step", juce::String (booked));
        check (epochs == 1 && revisions == 1,
               "and its report stands as a change outside a command",
               juce::String (epochs) + "/" + juce::String (revisions));
    }

    {
        upic::CommandDispatcher d;
        int booked = 0, revisions = 0;
        d.install ([] { return std::unique_ptr<upic::PieceModel>(); },
                   [&] (upic::PieceModel&&, const juce::String&) { ++booked; },
                   [&] (bool) {},
                   [&] { ++revisions; });

        d.beginCommand ("The capture failed");
        const bool opened = d.isCommandOpen();
        d.reportChange();
        d.endCommand();

        check (! opened && booked == 0 && revisions == 1,
               "a capture that yields nothing leaves the report as a change of its own",
               juce::String (revisions));
    }

    //==============================================================================
    // The comparison the close stands on, field by field.
    //
    // A command is booked or refused by asking whether the piece the close
    // captures differs from the piece the command began with. A field that
    // PieceModel::operator== forgets would therefore silently un-book every
    // real edit of that field - an edit the user made, whose step never
    // arrives. These rows are the guard: a base model that carries one
    // populated instance of every type the piece holds, and one row per
    // field, each moving exactly that field and asking the comparison to
    // notice.
    //==============================================================================
    {
        auto richModel = []
        {
            upic::PieceModel m;

            upic::Waveform w;
            w.id = 1; w.name = "Sine"; w.colour = juce::Colours::cyan;
            w.makeSine();
            m.waveforms.push_back (w);

            upic::Envelope e;
            e.id = 1; e.name = "AD"; e.colour = juce::Colours::orange;
            e.points = { { 0.0f, 0.0f }, { 0.2f, 1.0f }, { 1.0f, 0.0f } };
            m.envelopes.push_back (e);

            m.amplitudeTables.push_back (
                upic::makeAmplitudeTable (2, "Curve", juce::Colours::yellow, upic::ampS));

            upic::PerformanceSequence s;
            s.id = 1; s.name = "Run"; s.loop = true;
            s.points = { { 0.0, 0, 0.0 }, { 2.5, 1, 3.0 } };
            m.sequences.push_back (s);

            upic::Channel c;
            c.id = 1; c.name = "Main"; c.colour = juce::Colours::red;
            c.gain = 0.8f; c.muted = false; c.solo = true;
            c.envelope = { { 0.0f, 1.0f }, { 1.0f, 0.5f } };
            m.channels.push_back (c);
            m.nextChannelId = 3;

            juce::AudioBuffer<float> buf (2, 2048);
            buf.clear();
            buf.setSample (0, 0, 0.5f);

            upic::SampleSlot slot;
            slot.id = 1; slot.name = "Take";
            slot.data = std::make_shared<const juce::AudioBuffer<float>> (buf);
            slot.sampleRate = 48000.0; slot.reversed = true; slot.refFreq = 220.0;
            slot.level = 1.5f; slot.gain = 0.9f;
            slot.loopStart = 10; slot.loopEnd = 2000;
            slot.fadeInSec = 0.01; slot.fadeOutSec = 0.02;
            m.sampleSlots.push_back (slot);

            upic::Page p;
            p.id = 1; p.durationSec = 12.5; p.tempoBpm = 96.0;

            upic::Arc a;
            a.id = 1; a.waveformId = 1; a.envelopeId = 1; a.intensity = 0.7f;
            a.muted = true; a.mode = 1; a.sampleId = 1; a.refFreq = 330.0;
            a.points = { { 0.0, 220.0, 1.0f }, { 1.0, 440.0, 0.5f } };
            a.pitchMode = 2; a.reversed = true; a.waveUse = 1;
            a.modRate = 5.0; a.modDepth = 0.3;
            a.pmRatio = 2.0; a.pmIndex = 0.5; a.pmIndexEnv = 1; a.pmFeedback = 0.25;
            a.pmOps = 3; a.pmR2 = 1.5; a.pmR3 = 2.5;
            a.pmI2 = 0.2; a.pmI3 = 0.3;
            a.stepDivisions = 8; a.interp = 1; a.amplitudeTableId = 2;
            a.modulatorArcId = 7; a.modTarget = 2; a.modArcDepth = 0.6; a.modAlign = 1;
            a.channelId = 1; a.space = 2;

            a.hasGuerrero = true;
            a.guerrero.version = 2;
            a.guerrero.compositionSeed = 11;
            a.guerrero.sourceSeedId = 22;
            a.guerrero.sourceCurveId = 33;
            a.guerrero.randomSeed = 44;
            a.guerrero.recipe.generatorVersion = 1;
            a.guerrero.recipe.generator = 0;
            a.guerrero.recipe.lower.roughness = 0.4;
            a.guerrero.recipe.lower.depth = 3;
            a.guerrero.recipe.lower.freqLo = 120.0;
            a.guerrero.recipe.lower.freqHi = 1200.0;
            a.guerrero.recipe.lower.timeStart = 0.0;
            a.guerrero.recipe.lower.timeEnd = 8.0;
            a.guerrero.recipe.lower.allowDegenerateRangeExpansion = true;
            a.guerrero.recipe.upper.roughness = 0.6;
            a.guerrero.recipe.upper.depth = 4;
            a.guerrero.recipe.upper.freqLo = 200.0;
            a.guerrero.recipe.upper.freqHi = 2000.0;
            a.guerrero.recipe.upper.timeStart = 1.0;
            a.guerrero.recipe.upper.timeEnd = 9.0;
            a.guerrero.recipe.upper.allowDegenerateRangeExpansion = false;
            a.guerrero.recipe.seed.roughness = 0.2;
            a.guerrero.recipe.seed.depth = 2;
            a.guerrero.recipe.lowerSeed = 5;
            a.guerrero.recipe.upperSeed = 6;
            a.guerrero.recipe.seedSeed = 7;
            a.guerrero.recipe.bpm = 133.0;
            a.guerrero.recipe.frequencyPolicy = upic::GuerreroOutOfRange::Compress;
            a.guerrero.recipe.pointsPolicy = upic::GuerreroPointPolicy::Downsample;
            a.guerrero.recipe.maxPoints = 512;
            a.guerrero.lossy = true;
            a.guerrero.omittedPoints = 9;
            a.guerrero.revision = 3;
            a.guerrero.geometryEdited = true;
            a.guerrero.geometryHash = 12345678901234567ull;
            a.guerrero.pointCount = 42;
            a.guerrero.hasFingerprint = true;
            a.guerrero.fingerprintAlgorithm = 1;
            a.guerrero.recipeValid = true;
            a.guerrero.malformed = true;
            a.documentBinding.bound = true;
            a.documentBinding.documentIdentity = 99;
            a.documentBinding.documentRevision = 4;
            a.documentBinding.projection = 2;
            a.documentBinding.frozen = true;
            p.arcs.push_back (a);
            p.nextArcId = 5;

            upic::SieveZone z;
            z.id = 2; z.t0 = 1.0; z.t1 = 4.0; z.f0 = 200.0; z.f1 = 800.0;
            z.m = 7; z.remainders = { 0, 3 }; z.timeGrid = 2.5; z.stickiness = 0.6;
            p.zones.push_back (z);
            p.nextZoneId = 6;

            p.pitchLo = 100.0; p.pitchHi = 4000.0;
            p.spaces = { 1, 2, 0, 3 };

            upic::FreqSpaceDef fd;
            fd.preset = 2; fd.editable = true;
            fd.points = { { 0.0, 7.0 }, { 1.0, 10.0 } };
            fd.stepped = true; fd.stepDivisions = 5; fd.inverted = true;
            p.spaceDefs[0] = fd;

            upic::ArcGroup g;
            g.id = 3; g.name = "Brass"; g.colour = juce::Colours::lime;
            g.arcIds = { 1 }; g.muted = true; g.solo = false; g.gain = 0.5f;
            g.transposeSemitones = 3.0; g.waveformId = 1; g.envelopeId = 1;
            g.amplitudeTableId = 2; g.channelId = 1;
            p.groups.push_back (g);
            p.nextGroupId = 8;

            p.guides.push_back ({ true, 2.5 });

            upic::Underlay u;
            u.path = "material.png"; u.opacity = 0.5;
            u.t0 = 1.0; u.t1 = 9.0; u.f0 = 120.0; u.f1 = 3000.0; u.locked = false;
            p.underlay = u;

            p.warp = 0.25; p.pitchGrain = 6; p.ampGrain = 4;
            m.pages.push_back (p);

            m.currentPage = 0; m.seqPages = true; m.recordPressure = true;
            m.scrubAudition = false; m.muteWhileDragging = false;
            m.dragSmoothMs = 30; m.scrubGrainMs = 25;
            m.sampleGrainMs = 45; m.liveGrainMs = 55;
            m.sieveOn = true; m.sieveM = 9; m.sieveR = { 1, 2 };
            m.stickiness = 0.5; m.timeGrid = 1.5;
            m.masterGain = 0.65f; m.samplePitchMode = 1; m.livePitchMode = 2;

            m.tuning.name = "Slendro";
            m.tuning.cents = { 0.0, 231.0, 462.0, 693.0, 924.0 };
            m.tuning.baseNote = 62; m.tuning.custom = true;

            m.workspacePages = { 0, 1 };
            m.workspaceSplit = 0.4;

            // The Lab assigns a material per voice; the piece carries it, so an
            // undo step has to be able to tell that one moved. Every field is
            // set to a value the default differs from, so a row that flips one
            // cannot pass by accident.
            upic::GuerreroHostMaterial vm;
            vm.waveformId = 2; vm.envelopeId = 3; vm.mode = 3; vm.sampleId = 4;
            vm.refFreq = 233.0; vm.pmRatio = 2.5; vm.pmIndex = 1.25;
            vm.pmR2 = 1.75; vm.pmR3 = 2.75; vm.pmI2 = 0.25; vm.pmI3 = 0.75;
            vm.pmFeedback = 0.35; vm.pmOps = 4; vm.pmIndexEnvId = 5;
            m.guerreroVoiceMaterials[7] = vm;
            return m;
        };

        // A copy is the same piece: the comparison says so, and every flip
        // below says the opposite about a model that moved. The copy is made
        // from one built model, not built twice - a fresh build carries a
        // fresh material buffer, and a new buffer is a different material
        // (the pointer-identity rule of the slot's equality), so two builds
        // of the same piece are deliberately not the same piece.
        const upic::PieceModel sameAs = richModel();
        const upic::PieceModel sameToo = sameAs;
        check (sameAs == sameToo,
               "a copy of a piece is the same piece");
        check (! (sameAs != sameToo),
               "and the not-equal of the copy is false");

        auto sees = [&check, &richModel] (const juce::String& what,
                                          const std::function<void (upic::PieceModel&)>& mutate)
        {
            const upic::PieceModel a = richModel();
            upic::PieceModel b = richModel();
            mutate (b);
            check (a != b, "the piece comparison sees " + what,
                   "a piece that changed " + what + " reads as unchanged");
        };

        // --- the piece's own fields ---------------------------------------------
        sees ("a bank of waveforms",       [] (upic::PieceModel& m) { m.waveforms.clear(); });
        sees ("a bank of envelopes",       [] (upic::PieceModel& m) { m.envelopes.clear(); });
        sees ("a bank of amplitude tables",[] (upic::PieceModel& m) { m.amplitudeTables.clear(); });
        sees ("a bank of sequences",       [] (upic::PieceModel& m) { m.sequences.clear(); });
        sees ("a bank of channels",        [] (upic::PieceModel& m) { m.channels.clear(); });
        sees ("the next channel id",       [] (upic::PieceModel& m) { m.nextChannelId = 77; });
        sees ("a bank of sample slots",    [] (upic::PieceModel& m) { m.sampleSlots.clear(); });
        sees ("a bank of pages",           [] (upic::PieceModel& m) { m.pages.clear(); });
        sees ("the current page",          [] (upic::PieceModel& m) { m.currentPage = 2; });
        sees ("the sequence-pages flag",   [] (upic::PieceModel& m) { m.seqPages = false; });
        sees ("the pressure recorder",     [] (upic::PieceModel& m) { m.recordPressure = false; });
        sees ("the scrub audition",        [] (upic::PieceModel& m) { m.scrubAudition = true; });
        sees ("the mute-while-dragging",   [] (upic::PieceModel& m) { m.muteWhileDragging = true; });
        sees ("the drag smoothing",        [] (upic::PieceModel& m) { m.dragSmoothMs = 60; });
        sees ("the scrub grain",           [] (upic::PieceModel& m) { m.scrubGrainMs = 80; });
        sees ("the sample grain",          [] (upic::PieceModel& m) { m.sampleGrainMs = 90; });
        sees ("the live grain",            [] (upic::PieceModel& m) { m.liveGrainMs = 95; });
        sees ("the sieve switch",          [] (upic::PieceModel& m) { m.sieveOn = false; });
        sees ("the sieve m",               [] (upic::PieceModel& m) { m.sieveM = 5; });
        sees ("the sieve remainders",      [] (upic::PieceModel& m) { m.sieveR = { 4 }; });
        sees ("the stickiness",            [] (upic::PieceModel& m) { m.stickiness = 0.25; });
        sees ("the time grid",             [] (upic::PieceModel& m) { m.timeGrid = 3.5; });
        sees ("the master gain",           [] (upic::PieceModel& m) { m.masterGain = 0.4f; });
        sees ("the sample pitch mode",     [] (upic::PieceModel& m) { m.samplePitchMode = 2; });
        sees ("the live pitch mode",       [] (upic::PieceModel& m) { m.livePitchMode = 3; });
        sees ("the workspace's pages",     [] (upic::PieceModel& m) { m.workspacePages = { 1 }; });
        sees ("the workspace's split",     [] (upic::PieceModel& m) { m.workspaceSplit = 0.7; });

        // --- a voice's material ----------------------------------------------------
        // The Lab's per-voice material assignment. It arrived with the merge from
        // origin/main and sat OUTSIDE the piece comparison: the dispatcher compares
        // the captures when a command closes, found them equal, and demoted the step,
        // so undoing a cleared assignment restored something else entirely. These
        // rows are what keeps every field of it inside the undo story.
        sees ("a voice material assignment",  [] (upic::PieceModel& m) { m.guerreroVoiceMaterials.clear(); });
        sees ("which voice a material is on", [] (upic::PieceModel& m)
              {
                  auto entry = m.guerreroVoiceMaterials.extract (7);
                  entry.key() = 8;
                  m.guerreroVoiceMaterials.insert (std::move (entry));
              });
        sees ("a voice material's waveform",  [] (upic::PieceModel& m) { m.guerreroVoiceMaterials[7].waveformId = 9; });
        sees ("a voice material's envelope",  [] (upic::PieceModel& m) { m.guerreroVoiceMaterials[7].envelopeId = 9; });
        sees ("a voice material's mode",      [] (upic::PieceModel& m) { m.guerreroVoiceMaterials[7].mode = 1; });
        sees ("a voice material's sample",    [] (upic::PieceModel& m) { m.guerreroVoiceMaterials[7].sampleId = 7; });
        sees ("a voice material's reference frequency", [] (upic::PieceModel& m) { m.guerreroVoiceMaterials[7].refFreq = 640.0; });
        sees ("a voice material's first ratio",  [] (upic::PieceModel& m) { m.guerreroVoiceMaterials[7].pmRatio = 4.0; });
        sees ("a voice material's first index",  [] (upic::PieceModel& m) { m.guerreroVoiceMaterials[7].pmIndex = 3.5; });
        sees ("a voice material's second ratio", [] (upic::PieceModel& m) { m.guerreroVoiceMaterials[7].pmR2 = 4.5; });
        sees ("a voice material's third ratio",  [] (upic::PieceModel& m) { m.guerreroVoiceMaterials[7].pmR3 = 5.5; });
        sees ("a voice material's second index", [] (upic::PieceModel& m) { m.guerreroVoiceMaterials[7].pmI2 = 0.6; });
        sees ("a voice material's third index",  [] (upic::PieceModel& m) { m.guerreroVoiceMaterials[7].pmI3 = 0.8; });
        sees ("a voice material's feedback",     [] (upic::PieceModel& m) { m.guerreroVoiceMaterials[7].pmFeedback = 0.5; });
        sees ("a voice material's operator count", [] (upic::PieceModel& m) { m.guerreroVoiceMaterials[7].pmOps = 2; });
        sees ("a voice material's index envelope", [] (upic::PieceModel& m) { m.guerreroVoiceMaterials[7].pmIndexEnvId = 9; });

        // --- the waveform --------------------------------------------------------
        sees ("a waveform's id",           [] (upic::PieceModel& m) { m.waveforms[0].id = 9; });
        sees ("a waveform's name",         [] (upic::PieceModel& m) { m.waveforms[0].name = "Saw"; });
        sees ("a waveform's colour",       [] (upic::PieceModel& m) { m.waveforms[0].colour = juce::Colours::magenta; });
        sees ("a waveform's samples",      [] (upic::PieceModel& m) { m.waveforms[0].samples[3] = 0.25f; });
        sees ("a waveform's length",       [] (upic::PieceModel& m) { m.waveforms[0].samples.pop_back(); });

        // --- the envelope (and with it the amplitude table) ----------------------
        sees ("an envelope's id",          [] (upic::PieceModel& m) { m.envelopes[0].id = 9; });
        sees ("an envelope's name",        [] (upic::PieceModel& m) { m.envelopes[0].name = "Decay"; });
        sees ("an envelope's colour",      [] (upic::PieceModel& m) { m.envelopes[0].colour = juce::Colours::pink; });
        sees ("an envelope's points",      [] (upic::PieceModel& m) { m.envelopes[0].points.pop_back(); });
        sees ("an envelope point's x",     [] (upic::PieceModel& m) { m.envelopes[0].points[1].x = 0.3f; });
        sees ("an envelope point's y",     [] (upic::PieceModel& m) { m.envelopes[0].points[1].y = 0.8f; });
        sees ("an amplitude table's id",   [] (upic::PieceModel& m) { m.amplitudeTables[0].id = 8; });
        sees ("an amplitude table's name", [] (upic::PieceModel& m) { m.amplitudeTables[0].name = "Soft"; });
        sees ("an amplitude table's curve",[] (upic::PieceModel& m) { m.amplitudeTables[0].points[1].y = 0.3f; });

        // --- the performance sequence ---------------------------------------------
        sees ("a sequence's id",           [] (upic::PieceModel& m) { m.sequences[0].id = 6; });
        sees ("a sequence's name",         [] (upic::PieceModel& m) { m.sequences[0].name = "Pass"; });
        sees ("a sequence's loop",         [] (upic::PieceModel& m) { m.sequences[0].loop = false; });
        sees ("a sequence's points",       [] (upic::PieceModel& m) { m.sequences[0].points.pop_back(); });
        sees ("a sequence point's time",   [] (upic::PieceModel& m) { m.sequences[0].points[0].t = 1.5; });
        sees ("a sequence point's page",   [] (upic::PieceModel& m) { m.sequences[0].points[0].page = 2; });
        sees ("a sequence point's position",[] (upic::PieceModel& m) { m.sequences[0].points[0].pos = 4.25; });

        // --- the mixer channel -----------------------------------------------------
        sees ("a channel's id",            [] (upic::PieceModel& m) { m.channels[0].id = 4; });
        sees ("a channel's name",          [] (upic::PieceModel& m) { m.channels[0].name = "Left"; });
        sees ("a channel's colour",        [] (upic::PieceModel& m) { m.channels[0].colour = juce::Colours::teal; });
        sees ("a channel's gain",          [] (upic::PieceModel& m) { m.channels[0].gain = 0.3f; });
        sees ("a channel's mute",          [] (upic::PieceModel& m) { m.channels[0].muted = true; });
        sees ("a channel's solo",          [] (upic::PieceModel& m) { m.channels[0].solo = false; });
        sees ("a channel's curve",         [] (upic::PieceModel& m) { m.channels[0].envelope.clear(); });
        sees ("a channel curve point",     [] (upic::PieceModel& m) { m.channels[0].envelope[0].y = 0.2f; });

        // --- the sample slot -------------------------------------------------------
        sees ("a slot's id",               [] (upic::PieceModel& m) { m.sampleSlots[0].id = 4; });
        sees ("a slot's name",             [] (upic::PieceModel& m) { m.sampleSlots[0].name = "Room"; });
        sees ("a slot's rate",             [] (upic::PieceModel& m) { m.sampleSlots[0].sampleRate = 44100.0; });
        sees ("a slot's direction",        [] (upic::PieceModel& m) { m.sampleSlots[0].reversed = false; });
        sees ("a slot's ref",              [] (upic::PieceModel& m) { m.sampleSlots[0].refFreq = 440.0; });
        sees ("a slot's level",            [] (upic::PieceModel& m) { m.sampleSlots[0].level = 0.5f; });
        sees ("a slot's gain",             [] (upic::PieceModel& m) { m.sampleSlots[0].gain = 1.4f; });
        sees ("a slot's loop start",       [] (upic::PieceModel& m) { m.sampleSlots[0].loopStart = 128; });
        sees ("a slot's loop end",         [] (upic::PieceModel& m) { m.sampleSlots[0].loopEnd = 1500; });
        sees ("a slot's fade in",          [] (upic::PieceModel& m) { m.sampleSlots[0].fadeInSec = 0.05; });
        sees ("a slot's fade out",         [] (upic::PieceModel& m) { m.sampleSlots[0].fadeOutSec = 0.06; });

        // The material itself: the buffer is immutable through its pointer, so a
        // slot that holds a different buffer is a different material even when the
        // samples inside are identical - the safe direction of the rule.
        sees ("a slot's material replaced", [] (upic::PieceModel& m)
             {
                 juce::AudioBuffer<float> other (2, 1024);
                 other.clear();
                 m.sampleSlots[0].data = std::make_shared<const juce::AudioBuffer<float>> (other);
             });
        sees ("a slot's material rewritten identically", [] (upic::PieceModel& m)
             {
                 // the same samples, freshly built: a new buffer is a new material
                 juce::AudioBuffer<float> same (2, 2048);
                 same.clear();
                 same.setSample (0, 0, 0.5f);
                 m.sampleSlots[0].data = std::make_shared<const juce::AudioBuffer<float>> (same);
             });
        sees ("a slot emptied of material", [] (upic::PieceModel& m)
             { m.sampleSlots[0].data.reset(); });

        // --- the page ---------------------------------------------------------------
        sees ("a page's id",               [] (upic::PieceModel& m) { m.pages[0].id = 7; });
        sees ("a page's duration",         [] (upic::PieceModel& m) { m.pages[0].durationSec = 20.0; });
        sees ("a page's tempo",            [] (upic::PieceModel& m) { m.pages[0].tempoBpm = 140.0; });
        sees ("a page's arcs",             [] (upic::PieceModel& m) { m.pages[0].arcs.clear(); });
        sees ("a page's next arc id",      [] (upic::PieceModel& m) { m.pages[0].nextArcId = 30; });
        sees ("a page's zones",            [] (upic::PieceModel& m) { m.pages[0].zones.clear(); });
        sees ("a page's next zone id",     [] (upic::PieceModel& m) { m.pages[0].nextZoneId = 30; });
        sees ("a page's ambitus low",      [] (upic::PieceModel& m) { m.pages[0].pitchLo = 150.0; });
        sees ("a page's ambitus high",     [] (upic::PieceModel& m) { m.pages[0].pitchHi = 3500.0; });
        sees ("a page's space",            [] (upic::PieceModel& m) { m.pages[0].spaces[2] = 3; });
        sees ("a page's space table",      [] (upic::PieceModel& m) { m.pages[0].spaceDefs[1].preset = 3; });
        sees ("a page's groups",           [] (upic::PieceModel& m) { m.pages[0].groups.clear(); });
        sees ("a page's next group id",    [] (upic::PieceModel& m) { m.pages[0].nextGroupId = 30; });
        sees ("a page's guides",           [] (upic::PieceModel& m) { m.pages[0].guides.clear(); });
        sees ("a page's underlay",         [] (upic::PieceModel& m) { m.pages[0].underlay.reset(); });
        sees ("a page's warp",             [] (upic::PieceModel& m) { m.pages[0].warp = -0.5; });
        sees ("a page's pitch grain",      [] (upic::PieceModel& m) { m.pages[0].pitchGrain = 12; });
        sees ("a page's amplitude grain",  [] (upic::PieceModel& m) { m.pages[0].ampGrain = 8; });
        sees ("a second page",             [] (upic::PieceModel& m) { m.pages.push_back (m.pages[0]); });

        // --- the guide and the underlay ----------------------------------------------
        sees ("a guide's axis",            [] (upic::PieceModel& m) { m.pages[0].guides[0].vertical = false; });
        sees ("a guide's value",           [] (upic::PieceModel& m) { m.pages[0].guides[0].value = 7.5; });
        sees ("an underlay's path",        [] (upic::PieceModel& m) { m.pages[0].underlay->path = "other.png"; });
        sees ("an underlay's opacity",     [] (upic::PieceModel& m) { m.pages[0].underlay->opacity = 0.9; });
        sees ("an underlay's time from",   [] (upic::PieceModel& m) { m.pages[0].underlay->t0 = 2.0; });
        sees ("an underlay's time to",     [] (upic::PieceModel& m) { m.pages[0].underlay->t1 = 8.5; });
        sees ("an underlay's pitch from",  [] (upic::PieceModel& m) { m.pages[0].underlay->f0 = 200.0; });
        sees ("an underlay's pitch to",    [] (upic::PieceModel& m) { m.pages[0].underlay->f1 = 2500.0; });
        sees ("an underlay's lock",        [] (upic::PieceModel& m) { m.pages[0].underlay->locked = true; });

        // --- the frequency space ------------------------------------------------------
        sees ("a space table's editability",[] (upic::PieceModel& m) { m.pages[0].spaceDefs[0].editable = false; });
        sees ("a space table's points",    [] (upic::PieceModel& m) { m.pages[0].spaceDefs[0].points.pop_back(); });
        sees ("a space point's x",         [] (upic::PieceModel& m) { m.pages[0].spaceDefs[0].points[0].x = 0.4f; });
        sees ("a space point's pitch",     [] (upic::PieceModel& m) { m.pages[0].spaceDefs[0].points[0].log2Hz = 9.5; });
        sees ("a space table's stepping",  [] (upic::PieceModel& m) { m.pages[0].spaceDefs[0].stepped = false; });
        sees ("a space table's divisions", [] (upic::PieceModel& m) { m.pages[0].spaceDefs[0].stepDivisions = 9; });
        sees ("a space table's inversion", [] (upic::PieceModel& m) { m.pages[0].spaceDefs[0].inverted = false; });

        // --- the sieve zone -------------------------------------------------------------
        sees ("a zone's id",               [] (upic::PieceModel& m) { m.pages[0].zones[0].id = 8; });
        sees ("a zone's time from",        [] (upic::PieceModel& m) { m.pages[0].zones[0].t0 = 0.5; });
        sees ("a zone's time to",          [] (upic::PieceModel& m) { m.pages[0].zones[0].t1 = 5.0; });
        sees ("a zone's pitch from",       [] (upic::PieceModel& m) { m.pages[0].zones[0].f0 = 250.0; });
        sees ("a zone's pitch to",         [] (upic::PieceModel& m) { m.pages[0].zones[0].f1 = 700.0; });
        sees ("a zone's m",                [] (upic::PieceModel& m) { m.pages[0].zones[0].m = 3; });
        sees ("a zone's remainders",       [] (upic::PieceModel& m) { m.pages[0].zones[0].remainders = { 1 }; });
        sees ("a zone's time grid",        [] (upic::PieceModel& m) { m.pages[0].zones[0].timeGrid = 4.0; });
        sees ("a zone's stickiness",       [] (upic::PieceModel& m) { m.pages[0].zones[0].stickiness = 0.9; });

        // --- the arc group ----------------------------------------------------------------
        sees ("a group's id",              [] (upic::PieceModel& m) { m.pages[0].groups[0].id = 9; });
        sees ("a group's name",            [] (upic::PieceModel& m) { m.pages[0].groups[0].name = "Winds"; });
        sees ("a group's colour",          [] (upic::PieceModel& m) { m.pages[0].groups[0].colour = juce::Colours::grey; });
        sees ("a group's members",         [] (upic::PieceModel& m) { m.pages[0].groups[0].arcIds.push_back (2); });
        sees ("a group's mute",            [] (upic::PieceModel& m) { m.pages[0].groups[0].muted = false; });
        sees ("a group's solo",            [] (upic::PieceModel& m) { m.pages[0].groups[0].solo = true; });
        sees ("a group's gain",            [] (upic::PieceModel& m) { m.pages[0].groups[0].gain = 1.2f; });
        sees ("a group's transposition",   [] (upic::PieceModel& m) { m.pages[0].groups[0].transposeSemitones = -2.0; });
        sees ("a group's waveform",        [] (upic::PieceModel& m) { m.pages[0].groups[0].waveformId = 3; });
        sees ("a group's envelope",        [] (upic::PieceModel& m) { m.pages[0].groups[0].envelopeId = 4; });
        sees ("a group's amplitude table", [] (upic::PieceModel& m) { m.pages[0].groups[0].amplitudeTableId = 5; });
        sees ("a group's channel",         [] (upic::PieceModel& m) { m.pages[0].groups[0].channelId = 2; });

        // --- the tuning ----------------------------------------------------------------------
        sees ("a tuning's name",           [] (upic::PieceModel& m) { m.tuning.name = "Zarya"; });
        sees ("a tuning's degrees",        [] (upic::PieceModel& m) { m.tuning.cents[1] = 200.0; });
        sees ("a tuning's base note",      [] (upic::PieceModel& m) { m.tuning.baseNote = 48; });
        sees ("a tuning's customness",     [] (upic::PieceModel& m) { m.tuning.custom = false; });

        // --- the arc ---------------------------------------------------------------------------
        sees ("an arc's id",               [] (upic::PieceModel& m) { m.pages[0].arcs[0].id = 42; });
        sees ("an arc's waveform",         [] (upic::PieceModel& m) { m.pages[0].arcs[0].waveformId = 5; });
        sees ("an arc's envelope",         [] (upic::PieceModel& m) { m.pages[0].arcs[0].envelopeId = 6; });
        sees ("an arc's intensity",        [] (upic::PieceModel& m) { m.pages[0].arcs[0].intensity = 0.2f; });
        sees ("an arc's mute",             [] (upic::PieceModel& m) { m.pages[0].arcs[0].muted = false; });
        sees ("an arc's mode",             [] (upic::PieceModel& m) { m.pages[0].arcs[0].mode = 0; });
        sees ("an arc's material",         [] (upic::PieceModel& m) { m.pages[0].arcs[0].sampleId = 3; });
        sees ("an arc's ref",              [] (upic::PieceModel& m) { m.pages[0].arcs[0].refFreq = 500.0; });
        sees ("an arc's curve",            [] (upic::PieceModel& m) { m.pages[0].arcs[0].points.pop_back(); });
        sees ("an arc point's time",       [] (upic::PieceModel& m) { m.pages[0].arcs[0].points[0].t = 0.5; });
        sees ("an arc point's frequency",  [] (upic::PieceModel& m) { m.pages[0].arcs[0].points[0].freq = 300.0; });
        sees ("an arc point's intensity",  [] (upic::PieceModel& m) { m.pages[0].arcs[0].points[0].i = 0.7f; });
        sees ("an arc's pitch mode",       [] (upic::PieceModel& m) { m.pages[0].arcs[0].pitchMode = 0; });
        sees ("an arc's reversal",         [] (upic::PieceModel& m) { m.pages[0].arcs[0].reversed = false; });
        sees ("an arc's wave use",         [] (upic::PieceModel& m) { m.pages[0].arcs[0].waveUse = 2; });
        sees ("an arc's modulation rate",  [] (upic::PieceModel& m) { m.pages[0].arcs[0].modRate = 12.0; });
        sees ("an arc's modulation depth", [] (upic::PieceModel& m) { m.pages[0].arcs[0].modDepth = 0.1; });
        sees ("an arc's phase-mod ratio",  [] (upic::PieceModel& m) { m.pages[0].arcs[0].pmRatio = 3.0; });
        sees ("an arc's phase-mod index",  [] (upic::PieceModel& m) { m.pages[0].arcs[0].pmIndex = 0.9; });
        sees ("an arc's index envelope",   [] (upic::PieceModel& m) { m.pages[0].arcs[0].pmIndexEnv = 4; });
        sees ("an arc's feedback",         [] (upic::PieceModel& m) { m.pages[0].arcs[0].pmFeedback = 0.4; });
        sees ("an arc's operator count",   [] (upic::PieceModel& m) { m.pages[0].arcs[0].pmOps = 4; });
        sees ("an arc's second ratio",     [] (upic::PieceModel& m) { m.pages[0].arcs[0].pmR2 = 4.0; });
        sees ("an arc's third ratio",      [] (upic::PieceModel& m) { m.pages[0].arcs[0].pmR3 = 1.0; });
        sees ("an arc's second index",     [] (upic::PieceModel& m) { m.pages[0].arcs[0].pmI2 = 0.9; });
        sees ("an arc's third index",      [] (upic::PieceModel& m) { m.pages[0].arcs[0].pmI3 = 0.1; });
        sees ("an arc's step divisions",   [] (upic::PieceModel& m) { m.pages[0].arcs[0].stepDivisions = 16; });
        sees ("an arc's interpolation",    [] (upic::PieceModel& m) { m.pages[0].arcs[0].interp = 2; });
        sees ("an arc's amplitude table",  [] (upic::PieceModel& m) { m.pages[0].arcs[0].amplitudeTableId = 3; });
        sees ("an arc's modulator",        [] (upic::PieceModel& m) { m.pages[0].arcs[0].modulatorArcId = 11; });
        sees ("an arc's modulation target",[] (upic::PieceModel& m) { m.pages[0].arcs[0].modTarget = 3; });
        sees ("an arc's arc-modulation depth", [] (upic::PieceModel& m) { m.pages[0].arcs[0].modArcDepth = 0.15; });
        sees ("an arc's modulation align", [] (upic::PieceModel& m) { m.pages[0].arcs[0].modAlign = 0; });
        sees ("an arc's channel",          [] (upic::PieceModel& m) { m.pages[0].arcs[0].channelId = 2; });
        sees ("an arc's space",            [] (upic::PieceModel& m) { m.pages[0].arcs[0].space = 0; });
        sees ("an arc's provenance switch",[] (upic::PieceModel& m) { m.pages[0].arcs[0].hasGuerrero = false; });

        // --- the arc's provenance ------------------------------------------------------
        sees ("a provenance's version",    [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.version = 3; });
        sees ("a provenance's composition seed", [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.compositionSeed = 12; });
        sees ("a provenance's seed curve id",    [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.sourceSeedId = 23; });
        sees ("a provenance's curve id",         [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.sourceCurveId = 34; });
        sees ("a provenance's random seed",      [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.randomSeed = 45; });
        sees ("a provenance's lossiness",        [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.lossy = false; });
        sees ("a provenance's omitted points",   [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.omittedPoints = 10; });
        sees ("a provenance's revision",         [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.revision = 4; });
        sees ("a provenance's edited flag",      [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.geometryEdited = false; });
        sees ("a provenance's fingerprint",      [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.geometryHash = 7; });
        sees ("a provenance's point count",      [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.pointCount = 43; });
        sees ("a provenance's fingerprint flag", [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.hasFingerprint = false; });
        sees ("a provenance's algorithm",        [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.fingerprintAlgorithm = 2; });
        sees ("a provenance's recipe validity",  [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.recipeValid = false; });
        sees ("a provenance's malformed flag",   [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.malformed = false; });

        // --- the recipe ----------------------------------------------------------------
        sees ("a recipe's generator version",[] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.recipe.generatorVersion = 2; });
        sees ("a recipe's generator",        [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.recipe.generator = 1; });
        sees ("a recipe's lower roughness",  [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.recipe.lower.roughness = 0.5; });
        sees ("a recipe's lower depth",      [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.recipe.lower.depth = 6; });
        sees ("a recipe's lower low",        [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.recipe.lower.freqLo = 130.0; });
        sees ("a recipe's lower high",       [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.recipe.lower.freqHi = 1300.0; });
        sees ("a recipe's lower start",      [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.recipe.lower.timeStart = 0.5; });
        sees ("a recipe's lower end",        [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.recipe.lower.timeEnd = 7.0; });
        sees ("a recipe's lower degenerate", [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.recipe.lower.allowDegenerateRangeExpansion = false; });
        sees ("a recipe's upper roughness",  [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.recipe.upper.roughness = 0.7; });
        sees ("a recipe's upper depth",      [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.recipe.upper.depth = 5; });
        sees ("a recipe's upper low",        [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.recipe.upper.freqLo = 210.0; });
        sees ("a recipe's upper high",       [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.recipe.upper.freqHi = 2100.0; });
        sees ("a recipe's upper start",      [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.recipe.upper.timeStart = 2.0; });
        sees ("a recipe's upper end",        [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.recipe.upper.timeEnd = 10.0; });
        sees ("a recipe's upper degenerate", [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.recipe.upper.allowDegenerateRangeExpansion = true; });
        sees ("a recipe's seed roughness",   [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.recipe.seed.roughness = 0.3; });
        sees ("a recipe's seed depth",       [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.recipe.seed.depth = 3; });
        sees ("a recipe's lower seed",       [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.recipe.lowerSeed = 6; });
        sees ("a recipe's upper seed",       [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.recipe.upperSeed = 7; });
        sees ("a recipe's seed seed",        [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.recipe.seedSeed = 8; });
        sees ("a recipe's tempo",            [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.recipe.bpm = 144.0; });
        sees ("a recipe's range policy",     [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.recipe.frequencyPolicy = upic::GuerreroOutOfRange::Reject; });
        sees ("a recipe's points policy",    [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.recipe.pointsPolicy = upic::GuerreroPointPolicy::Reject; });
        sees ("a recipe's point ceiling",    [] (upic::PieceModel& m) { m.pages[0].arcs[0].guerrero.recipe.maxPoints = 256; });

        // --- the document binding --------------------------------------------------------
        sees ("a binding's bound flag",      [] (upic::PieceModel& m) { m.pages[0].arcs[0].documentBinding.bound = false; });
        sees ("a binding's document identity",[] (upic::PieceModel& m) { m.pages[0].arcs[0].documentBinding.documentIdentity = 100; });
        sees ("a binding's document revision",[] (upic::PieceModel& m) { m.pages[0].arcs[0].documentBinding.documentRevision = 5; });
        sees ("a binding's projection",      [] (upic::PieceModel& m) { m.pages[0].arcs[0].documentBinding.projection = 3; });
        sees ("a binding's frozen flag",     [] (upic::PieceModel& m) { m.pages[0].arcs[0].documentBinding.frozen = false; });
    }
}
