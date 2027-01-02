#include "HostTestAccess.h"
#include "../ExactValue.h"
#include <JuceHeader.h>
#include "../MainComponent.h"
#include "SelfTest.h"
#include "SelfTestAccess.h"
#include "../TransportStateMachine.h"

#include <optional>

//==============================================================================
// R6.1: the transport state machine.
//
// The real-time audio work extracts the transport's state machine out of the
// shell. The suite has two halves:
//
// The characterization (step 1) writes down the facts the machine owns, at
// the level the machine will own them:
//
//   - the four states, and the three questions the rest of the code asks of
//     them: is the state this one, is the transport active (the audio thread
//     is still rendering), is a stop pending (the fade is under way);
//   - the two fades' lengths: the 30 ms ramp completes on the third 512-sample
//     block at 44.1 kHz, and on the first at 8 kHz;
//   - the device-restart edge: a preparation settles a starting transport to
//     Playing and a stopping one to Stopped, and leaves the other two alone;
//   - the run-ended edge: the page's end stops the transport without a fade;
//   - the reset edge: replacing the piece stops the transport at once.
//
// The move (step 2) adds the machine's own table and pins the shell against
// it: the machine walked on its own and the app walked through the same
// table have to agree, cell by cell.
//
// The R0 suite pins the transition table through the shell's side effects
// (the engine reset, the seek, the preview routes). This suite pins the state
// itself, so the extraction can be checked against it one edge at a time.

namespace
{
    using TS = MainComponent::TransportState;

    const char* stateName (TS s)
    {
        switch (s)
        {
            case TS::stopped:  return "Stopped";
            case TS::starting: return "Starting";
            case TS::playing:  return "Playing";
            case TS::stopping: return "Stopping";
        }
        return "?";
    }

    const char* outcomeName (upic::TransportOutcome o)
    {
        switch (o)
        {
            case upic::TransportOutcome::ignored: return "ignored";
            case upic::TransportOutcome::started: return "started";
            case upic::TransportOutcome::resumed: return "resumed";
            case upic::TransportOutcome::fading:  return "fading";
            case upic::TransportOutcome::idle:    return "idle";
        }
        return "?";
    }
}

void upic::runTransportMachineChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    const juce::String piece =
        "{\"master\":1,\"pages\":[{\"duration\":4,\"nextArcId\":2,\"arcs\":["
        "{\"id\":1,\"mode\":0,\"waveformId\":1,\"envelopeId\":1,\"intensity\":0.8,"
        "\"points\":[{\"t\":0,\"f\":220},{\"t\":4,\"f\":440}]}]}]}";

    auto mcHolder = std::make_unique<MainComponent> (true);
    auto& mc = *mcHolder;
    mc.setSize (1280, 800);
    check (mc.loadFromVar (juce::JSON::parse (piece)),
           "R6.1 the state machine's piece loads");
    mc.prepareToPlay (512, 44100.0);

    juce::AudioBuffer<float> out (2, 512);
    juce::AudioSourceChannelInfo info (&out, 0, out.getNumSamples());
    auto render = [&] { mc.getNextAudioBlock (info); };
    auto settle = [&] (int blocks) { for (int i = 0; i < blocks; ++i) render(); };
    render();   // absorb the load

    // The three questions, answered by the shell today and by the machine
    // after the move.
    auto questionsOk = [&mc] (TS s)
    {
        const bool active = s != TS::stopped;
        const bool stopping = s == TS::stopping;
        return SelfTestAccess::transportState (mc) == s
            && SelfTestAccess::isPlaying (mc) == active
            && SelfTestAccess::stopPending (mc) == stopping;
    };

    auto checkState = [&] (TS s, const juce::String& name)
    {
        check (questionsOk (s), name,
               juce::String (stateName (SelfTestAccess::transportState (mc)))
                   + ", active " + (SelfTestAccess::isPlaying (mc) ? "yes" : "no")
                   + ", stopping " + (SelfTestAccess::stopPending (mc) ? "yes" : "no"));
    };

    // --- the four states and their three questions -------------------------
    checkState (TS::stopped, "R6.1 Stopped is not active and has no stop pending");

    SelfTestAccess::clickPlay (mc);
    checkState (TS::starting, "R6.1 Play from Stopped enters Starting");

    // --- the start fade is 30 ms: three 512-sample blocks at 44.1 kHz ------
    render();
    checkState (TS::starting, "R6.1 the start fade is still running after one block");
    render();
    checkState (TS::starting, "R6.1 the start fade is still running after two blocks");
    render();
    checkState (TS::playing, "R6.1 the start fade completes on the third block");
    check (SelfTestAccess::isPlaying (mc) && ! SelfTestAccess::stopPending (mc),
           "R6.1 Playing is active with no stop pending");

    // --- Play and Stop are no-ops where the table says so ------------------
    SelfTestAccess::clickPlay (mc);
    checkState (TS::playing, "R6.1 Play while Playing is a no-op");

    SelfTestAccess::stopPlayback (mc);
    checkState (TS::stopping, "R6.1 Stop from Playing enters Stopping");
    check (SelfTestAccess::isPlaying (mc) && SelfTestAccess::stopPending (mc),
           "R6.1 Stopping is active with a stop pending");

    // --- the stop fade is the same 30 ms ----------------------------------
    render();
    checkState (TS::stopping, "R6.1 the stop fade is still running after one block");
    render();
    checkState (TS::stopping, "R6.1 the stop fade is still running after two blocks");
    render();
    checkState (TS::stopped, "R6.1 the stop fade completes on the third block");

    SelfTestAccess::stopPlayback (mc);
    checkState (TS::stopped, "R6.1 Stop while Stopped is a no-op");

    // The idle Stop is a no-op for the state and for the message playhead:
    // only the stop posted by the audio thread knows where the run landed.
    HostTestAccess::seekPlayhead (mc, 1.0);
    SelfTestAccess::stopPlayback (mc);
    check (upic::exactlyEqual (SelfTestAccess::playhead (mc), 1.0),
           "R6.1 Stop while Stopped leaves the message playhead alone",
           juce::String (SelfTestAccess::playhead (mc), 4));
    HostTestAccess::seekPlayhead (mc, 0.0);

    // --- Play cancels the fade without a block ----------------------------
    SelfTestAccess::clickPlay (mc);
    settle (3);
    checkState (TS::playing, "R6.1 the transport plays again for the cancel check");
    SelfTestAccess::stopPlayback (mc);
    checkState (TS::stopping, "R6.1 the fade is under way for the cancel check");
    SelfTestAccess::clickPlay (mc);
    checkState (TS::playing, "R6.1 Play while Stopping cancels the fade at once");
    SelfTestAccess::stopPlayback (mc);
    checkState (TS::stopping, "R6.1 Stop begins the fade again");
    SelfTestAccess::stopPlayback (mc);
    checkState (TS::stopping, "R6.1 Stop while Stopping is a no-op");
    settle (3);
    checkState (TS::stopped, "R6.1 the cancelled run settles in Stopped");

    // --- the device-restart edge ------------------------------------------
    // A preparation is not a transport edge: it settles a fade that the
    // audio context can no longer finish, and leaves the steady states alone.
    SelfTestAccess::clickPlay (mc);
    checkState (TS::starting, "R6.1 the transport is starting before the preparation");
    mc.prepareToPlay (512, 44100.0);
    checkState (TS::playing, "R6.1 a preparation settles Starting to Playing");

    SelfTestAccess::stopPlayback (mc);
    checkState (TS::stopping, "R6.1 the transport is stopping before the preparation");
    mc.prepareToPlay (512, 44100.0);
    checkState (TS::stopped, "R6.1 a preparation settles Stopping to Stopped");

    SelfTestAccess::clickPlay (mc);
    settle (3);
    checkState (TS::playing, "R6.1 the transport is playing before the preparation");
    mc.prepareToPlay (512, 44100.0);
    checkState (TS::playing, "R6.1 a preparation leaves Playing alone");

    SelfTestAccess::stopPlayback (mc);
    settle (3);
    checkState (TS::stopped, "R6.1 the transport is stopped before the preparation");
    mc.prepareToPlay (512, 44100.0);
    checkState (TS::stopped, "R6.1 a preparation leaves Stopped alone");

    // --- the fade follows the sample rate ---------------------------------
    // 30 ms at 8 kHz is 240 samples: one 512-sample block finishes it.
    mc.prepareToPlay (512, 8000.0);
    SelfTestAccess::clickPlay (mc);
    checkState (TS::starting, "R6.1 Play enters Starting at 8 kHz");
    render();
    checkState (TS::playing, "R6.1 the start fade completes in one block at 8 kHz");
    SelfTestAccess::stopPlayback (mc);
    checkState (TS::stopping, "R6.1 Stop enters Stopping at 8 kHz");
    render();
    checkState (TS::stopped, "R6.1 the stop fade completes in one block at 8 kHz");

    // --- the run-ended edge: the page's end stops without a fade ----------
    {
        const juce::String shortPiece =
            "{\"master\":1,\"pages\":[{\"duration\":0.1,\"nextArcId\":2,\"arcs\":["
            "{\"id\":1,\"mode\":0,\"waveformId\":2,\"envelopeId\":0,\"intensity\":1,"
            "\"points\":[{\"t\":0,\"f\":1},{\"t\":0.1,\"f\":1}]}]}]}";
        check (mc.loadFromVar (juce::JSON::parse (shortPiece)),
               "R6.1 the short page loads");

        // the loop is a component setting, not a piece field: turn it off
        // and publish, or the page would loop instead of ending
        std::function<juce::Component*(juce::Component&, const juce::String&)> findByName =
            [&findByName] (juce::Component& c, const juce::String& n) -> juce::Component*
            {
                if (c.getName() == n) return &c;
                for (int i = 0; i < c.getNumChildComponents(); ++i)
                    if (auto* r = findByName (*c.getChildComponent (i), n)) return r;
                return nullptr;
            };
        auto* loopBtn = dynamic_cast<juce::ToggleButton*> (findByName (mc, "loopBtn"));
        if (loopBtn != nullptr)
        {
            loopBtn->setToggleState (false, juce::dontSendNotification);
            if (loopBtn->onClick) loopBtn->onClick();
        }
        mc.timerCallback(); // publish the new loopPage to the audio snapshot
        render();           // absorb the change

        SelfTestAccess::clickPlay (mc);
        checkState (TS::starting, "R6.1 Play starts the short page");
        int blocks = 0;
        bool sawStopping = false;
        while (SelfTestAccess::transportState (mc) != TS::stopped && blocks < 40)
        {
            render();
            ++blocks;
            sawStopping = sawStopping || SelfTestAccess::transportState (mc) == TS::stopping;
        }
        // The page ends inside its own ninth block at 44.1 kHz; a fade would
        // spend three more blocks in Stopping, so the block count is the
        // second witness that the end takes the direct edge.
        check (SelfTestAccess::transportState (mc) == TS::stopped
               && ! SelfTestAccess::stopPending (mc)
               && ! sawStopping
               && blocks <= 10,
               "R6.1 the page's end stops the transport without a fade",
               juce::String (stateName (SelfTestAccess::transportState (mc))) + " after "
                   + juce::String (blocks) + " block(s)"
                   + (sawStopping ? ", saw Stopping" : ""));

        // The audio thread's stop message is what carries the end position
        // back to the message playhead (the fromAudio arm of Stop).
        SelfTestAccess::drainAudioMessages (mc);
        check (SelfTestAccess::playhead (mc) >= 0.099,
               "R6.1 the page's end syncs the message playhead",
               juce::String (SelfTestAccess::playhead (mc), 4));
    }

    // --- the reset edge: replacing the piece stops at once ----------------
    {
        mc.prepareToPlay (512, 44100.0);
        check (mc.loadFromVar (juce::JSON::parse (piece)),
               "R6.1 the state machine's piece loads again");
        render(); // absorb the load
        SelfTestAccess::clickPlay (mc);
        settle (3);
        checkState (TS::playing, "R6.1 the transport plays before the piece is replaced");

        check (mc.loadFromVar (juce::JSON::parse (piece)),
               "R6.1 the piece is replaced while playing");
        checkState (TS::stopped, "R6.1 replacing the piece stops the transport at once");
    }

    // =========================================================================
    // The move: the machine's table, on its own, and the shell against it.
    // =========================================================================

    // The table the shell used to spell out in six places: every state, every
    // request, the state the request must leave behind and the outcome it
    // must report. The machine walks it on its own; the app walks the same
    // table through the shell. The two have to agree with each other and
    // with the table.
    struct MatrixCase
    {
        TS from;
        bool play;
        TS to;
        upic::TransportOutcome outcome;
        const char* name;
    };

    const MatrixCase matrix[] =
    {
        { TS::stopped,  true,  TS::starting, upic::TransportOutcome::started,
          "Play from Stopped starts a run" },
        { TS::stopped,  false, TS::stopped,  upic::TransportOutcome::idle,
          "Stop from Stopped does nothing" },
        { TS::starting, true,  TS::starting, upic::TransportOutcome::ignored,
          "Play from Starting is a no-op" },
        { TS::starting, false, TS::stopping, upic::TransportOutcome::fading,
          "Stop from Starting begins the fade" },
        { TS::playing,  true,  TS::playing,  upic::TransportOutcome::ignored,
          "Play from Playing is a no-op" },
        { TS::playing,  false, TS::stopping, upic::TransportOutcome::fading,
          "Stop from Playing begins the fade" },
        { TS::stopping, true,  TS::playing,  upic::TransportOutcome::resumed,
          "Play from Stopping cancels the fade" },
        { TS::stopping, false, TS::stopping, upic::TransportOutcome::ignored,
          "Stop from Stopping is a no-op" }
    };

    // --- the machine, on its own -------------------------------------------
    {
        const auto noPreparation = [] (upic::TransportOutcome) {};

        for (const auto& c : matrix)
        {
            // a fresh machine, driven to the state the case starts from
            // through the machine's own table
            std::optional<upic::TransportStateMachine> m;
            m.emplace();
            switch (c.from)
            {
                case TS::stopped:  break;
                case TS::starting: m->play (noPreparation); break;
                case TS::playing:  m->play (noPreparation); m->startCompleted(); break;
                case TS::stopping: m->play (noPreparation); m->stop(); break;
            }

            const auto outcome = c.play ? m->play (noPreparation) : m->stop();
            check (m->state() == c.to && outcome == c.outcome,
                   juce::String ("R6.1 the machine: ") + juce::String (c.name),
                   juce::String (stateName (m->state())) + ", "
                       + outcomeName (outcome));
        }
    }

    // --- the shell, through the same table ---------------------------------
    {
        for (const auto& c : matrix)
        {
            // drive the app to the state the case starts from
            switch (c.from)
            {
                case TS::stopped:
                    SelfTestAccess::stopPlayback (mc);
                    settle (3);
                    break;
                case TS::starting:
                    SelfTestAccess::stopPlayback (mc);
                    settle (3);
                    SelfTestAccess::clickPlay (mc);
                    break;
                case TS::playing:
                    SelfTestAccess::stopPlayback (mc);
                    settle (3);
                    SelfTestAccess::clickPlay (mc);
                    mc.prepareToPlay (512, 44100.0); // settles Starting -> Playing
                    break;
                case TS::stopping:
                    SelfTestAccess::stopPlayback (mc);
                    settle (3);
                    SelfTestAccess::clickPlay (mc);
                    SelfTestAccess::stopPlayback (mc);
                    break;
            }

            if (c.play) SelfTestAccess::clickPlay (mc);
            else       SelfTestAccess::stopPlayback (mc);

            // the shell's state is the machine's state, and the shell walked
            // the machine's table
            check (SelfTestAccess::transportState (mc) == c.to
                   && SelfTestAccess::transportState (mc) == SelfTestAccess::transportMachineState (mc),
                   juce::String ("R6.1 the app walks the machine's table: ")
                       + juce::String (c.name),
                   stateName (SelfTestAccess::transportState (mc)));
        }
    }

    // --- the machine's two fade edges and its three other edges ------------
    {
        const auto noPreparation = [] (upic::TransportOutcome) {};

        // the fade-in's edge: Starting -> Playing, and only from Starting
        {
            upic::TransportStateMachine m;
            m.play (noPreparation);
            const bool made = m.startCompleted();
            check (made && m.state() == TS::playing,
                   "R6.1 the machine: the fade-in completes Starting to Playing",
                   stateName (m.state()));
            const bool again = m.startCompleted();
            check (! again && m.state() == TS::playing,
                   "R6.1 the machine: the fade-in's edge cannot fire twice",
                   stateName (m.state()));
        }

        // the fade-out's edge: Stopping -> Stopped, and only from Stopping
        {
            upic::TransportStateMachine m;
            m.play (noPreparation);
            m.stop();
            const bool made = m.stopCompleted();
            check (made && m.state() == TS::stopped,
                   "R6.1 the machine: the fade-out completes Stopping to Stopped",
                   stateName (m.state()));
            const bool again = m.stopCompleted();
            check (! again && m.state() == TS::stopped,
                   "R6.1 the machine: the fade-out's edge cannot fire twice",
                   stateName (m.state()));
        }

        // the race fix: a Play that cancelled the fade is not overwritten by
        // the fade's completion, and the completion does not report the edge
        {
            upic::TransportStateMachine m;
            m.play (noPreparation);
            m.stop();
            m.play (noPreparation);          // the cancel
            const bool made = m.stopCompleted();  // the fade's late completion
            check (! made && m.state() == TS::playing,
                   "R6.1 the machine: the cancelled fade cannot stop the transport",
                   stateName (m.state()));
        }

        // the device-restart edge: the two transient states settle, the two
        // steady ones stay
        {
            upic::TransportStateMachine starting;
            starting.play (noPreparation);
            check (starting.prepare() == TS::playing && starting.state() == TS::playing,
                   "R6.1 the machine: a preparation settles Starting to Playing",
                   stateName (starting.state()));

            upic::TransportStateMachine stopping;
            stopping.play (noPreparation);
            stopping.stop();
            check (stopping.prepare() == TS::stopped && stopping.state() == TS::stopped,
                   "R6.1 the machine: a preparation settles Stopping to Stopped",
                   stateName (stopping.state()));

            upic::TransportStateMachine playing;
            playing.play (noPreparation);
            playing.startCompleted();
            check (playing.prepare() == TS::playing && playing.state() == TS::playing,
                   "R6.1 the machine: a preparation leaves Playing alone",
                   stateName (playing.state()));

            upic::TransportStateMachine idle;
            check (idle.prepare() == TS::stopped && idle.state() == TS::stopped,
                   "R6.1 the machine: a preparation leaves Stopped alone",
                   stateName (idle.state()));
        }

        // the run-ended edge and the piece-replaced edge: both stop at once
        {
            upic::TransportStateMachine ended;
            ended.play (noPreparation);
            ended.startCompleted();
            ended.runEnded();
            check (ended.state() == TS::stopped,
                   "R6.1 the machine: the run ends in Stopped",
                   stateName (ended.state()));

            upic::TransportStateMachine replaced;
            replaced.play (noPreparation);
            replaced.startCompleted();
            replaced.reset();
            check (replaced.state() == TS::stopped,
                   "R6.1 the machine: the replaced piece stops the transport",
                   stateName (replaced.state()));
        }
    }
}
