#include <JuceHeader.h>
#include "MainComponent.h"
#include "SelfTest.h"

//==============================================================================
// R6.1: the transport state machine.
//
// The real-time audio work extracts the transport's state machine out of the
// shell. Before it moves, this suite writes down the facts the machine owns,
// at the level the machine will own them:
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
        return mc.transportStateForTest() == s
            && mc.isPlayingForTest() == active
            && mc.stopPendingForTest() == stopping;
    };

    auto checkState = [&] (TS s, const juce::String& name)
    {
        check (questionsOk (s), name,
               juce::String (stateName (mc.transportStateForTest()))
                   + ", active " + (mc.isPlayingForTest() ? "yes" : "no")
                   + ", stopping " + (mc.stopPendingForTest() ? "yes" : "no"));
    };

    // --- the four states and their three questions -------------------------
    checkState (TS::stopped, "R6.1 Stopped is not active and has no stop pending");

    mc.clickPlayForTest();
    checkState (TS::starting, "R6.1 Play from Stopped enters Starting");

    // --- the start fade is 30 ms: three 512-sample blocks at 44.1 kHz ------
    render();
    checkState (TS::starting, "R6.1 the start fade is still running after one block");
    render();
    checkState (TS::starting, "R6.1 the start fade is still running after two blocks");
    render();
    checkState (TS::playing, "R6.1 the start fade completes on the third block");
    check (mc.isPlayingForTest() && ! mc.stopPendingForTest(),
           "R6.1 Playing is active with no stop pending");

    // --- Play and Stop are no-ops where the table says so ------------------
    mc.clickPlayForTest();
    checkState (TS::playing, "R6.1 Play while Playing is a no-op");

    mc.stopPlaybackForTest();
    checkState (TS::stopping, "R6.1 Stop from Playing enters Stopping");
    check (mc.isPlayingForTest() && mc.stopPendingForTest(),
           "R6.1 Stopping is active with a stop pending");

    // --- the stop fade is the same 30 ms ----------------------------------
    render();
    checkState (TS::stopping, "R6.1 the stop fade is still running after one block");
    render();
    checkState (TS::stopping, "R6.1 the stop fade is still running after two blocks");
    render();
    checkState (TS::stopped, "R6.1 the stop fade completes on the third block");

    mc.stopPlaybackForTest();
    checkState (TS::stopped, "R6.1 Stop while Stopped is a no-op");

    // The idle Stop is a no-op for the state and for the message playhead:
    // only the stop posted by the audio thread knows where the run landed.
    mc.seekPlayheadForTest (1.0);
    mc.stopPlaybackForTest();
    check (mc.playheadForTest() == 1.0,
           "R6.1 Stop while Stopped leaves the message playhead alone",
           juce::String (mc.playheadForTest(), 4));
    mc.seekPlayheadForTest (0.0);

    // --- Play cancels the fade without a block ----------------------------
    mc.clickPlayForTest();
    settle (3);
    checkState (TS::playing, "R6.1 the transport plays again for the cancel check");
    mc.stopPlaybackForTest();
    checkState (TS::stopping, "R6.1 the fade is under way for the cancel check");
    mc.clickPlayForTest();
    checkState (TS::playing, "R6.1 Play while Stopping cancels the fade at once");
    mc.stopPlaybackForTest();
    checkState (TS::stopping, "R6.1 Stop begins the fade again");
    mc.stopPlaybackForTest();
    checkState (TS::stopping, "R6.1 Stop while Stopping is a no-op");
    settle (3);
    checkState (TS::stopped, "R6.1 the cancelled run settles in Stopped");

    // --- the device-restart edge ------------------------------------------
    // A preparation is not a transport edge: it settles a fade that the
    // audio context can no longer finish, and leaves the steady states alone.
    mc.clickPlayForTest();
    checkState (TS::starting, "R6.1 the transport is starting before the preparation");
    mc.prepareToPlay (512, 44100.0);
    checkState (TS::playing, "R6.1 a preparation settles Starting to Playing");

    mc.stopPlaybackForTest();
    checkState (TS::stopping, "R6.1 the transport is stopping before the preparation");
    mc.prepareToPlay (512, 44100.0);
    checkState (TS::stopped, "R6.1 a preparation settles Stopping to Stopped");

    mc.clickPlayForTest();
    settle (3);
    checkState (TS::playing, "R6.1 the transport is playing before the preparation");
    mc.prepareToPlay (512, 44100.0);
    checkState (TS::playing, "R6.1 a preparation leaves Playing alone");

    mc.stopPlaybackForTest();
    settle (3);
    checkState (TS::stopped, "R6.1 the transport is stopped before the preparation");
    mc.prepareToPlay (512, 44100.0);
    checkState (TS::stopped, "R6.1 a preparation leaves Stopped alone");

    // --- the fade follows the sample rate ---------------------------------
    // 30 ms at 8 kHz is 240 samples: one 512-sample block finishes it.
    mc.prepareToPlay (512, 8000.0);
    mc.clickPlayForTest();
    checkState (TS::starting, "R6.1 Play enters Starting at 8 kHz");
    render();
    checkState (TS::playing, "R6.1 the start fade completes in one block at 8 kHz");
    mc.stopPlaybackForTest();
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

        mc.clickPlayForTest();
        checkState (TS::starting, "R6.1 Play starts the short page");
        int blocks = 0;
        bool sawStopping = false;
        while (mc.transportStateForTest() != TS::stopped && blocks < 40)
        {
            render();
            ++blocks;
            sawStopping = sawStopping || mc.transportStateForTest() == TS::stopping;
        }
        // The page ends inside its own ninth block at 44.1 kHz; a fade would
        // spend three more blocks in Stopping, so the block count is the
        // second witness that the end takes the direct edge.
        check (mc.transportStateForTest() == TS::stopped
               && ! mc.stopPendingForTest()
               && ! sawStopping
               && blocks <= 10,
               "R6.1 the page's end stops the transport without a fade",
               juce::String (stateName (mc.transportStateForTest())) + " after "
                   + juce::String (blocks) + " block(s)"
                   + (sawStopping ? ", saw Stopping" : ""));

        // The audio thread's stop message is what carries the end position
        // back to the message playhead (the fromAudio arm of Stop).
        mc.drainAudioMessagesForTest();
        check (mc.playheadForTest() >= 0.099,
               "R6.1 the page's end syncs the message playhead",
               juce::String (mc.playheadForTest(), 4));
    }

    // --- the reset edge: replacing the piece stops at once ----------------
    {
        mc.prepareToPlay (512, 44100.0);
        check (mc.loadFromVar (juce::JSON::parse (piece)),
               "R6.1 the state machine's piece loads again");
        render(); // absorb the load
        mc.clickPlayForTest();
        settle (3);
        checkState (TS::playing, "R6.1 the transport plays before the piece is replaced");

        check (mc.loadFromVar (juce::JSON::parse (piece)),
               "R6.1 the piece is replaced while playing");
        checkState (TS::stopped, "R6.1 replacing the piece stops the transport at once");
    }
}
