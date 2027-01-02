#include "HostTestAccess.h"
#include <JuceHeader.h>
#include "../MainComponent.h"
#include "SelfTest.h"
#include "SelfTestAccess.h"

//==============================================================================
// R0 (refactoring wave R0, part 3): the transport and preview characterization.
//
// The real-time audio work (R6) extracts the transport state machine and the
// preview router. Before they move, their contracts are written down here as
// one table:
//
//   - the four transport states and what Play and Stop do from each of them
//     (the F1 checks walk the same paths, but spread across the fade and
//     voice checks - this suite pins the whole matrix in one place),
//   - a preview route is refused while the transport is not stopped,
//   - one preview route at a time: a scrub replaces a freeze and vice versa,
//   - a stale owner's cancel does not release a newer route,
//   - Play from Stopped cancels the preview routes, Stop while Stopped
//     leaves them alone.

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

void upic::runTransportPreviewCharacterizationChecks (upic::SelfTest& t)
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
           "R0 the transport's piece loads");
    mc.prepareToPlay (512, 44100.0);

    juce::AudioBuffer<float> out (2, 512);
    juce::AudioSourceChannelInfo info (&out, 0, out.getNumSamples());
    auto render = [&] { mc.getNextAudioBlock (info); };
    auto settle = [&] (int blocks) { for (int i = 0; i < blocks; ++i) render(); };
    render();   // absorb the load

    // Drive the transport to a state from any state: stop, settle, then play
    // (and settle) as far as the target needs.
    auto driveTo = [&] (TS target)
    {
        SelfTestAccess::stopPlayback (mc);
        settle (6);
        if (target == TS::stopped) return;
        SelfTestAccess::clickPlay (mc);
        if (target == TS::starting) return;
        settle (4);
        if (target == TS::playing) return;
        SelfTestAccess::stopPlayback (mc);   // stopping
    };

    // --- every state is reachable ------------------------------------------
    {
        bool all = true;
        juce::String detail;
        for (auto target : { TS::stopped, TS::starting, TS::playing, TS::stopping })
        {
            driveTo (target);
            if (SelfTestAccess::transportState (mc) != target)
            {
                all = false;
                detail << stateName (target) << " -> "
                       << stateName (SelfTestAccess::transportState (mc)) << "  ";
            }
        }
        check (all, "R0 the transport reaches every state", detail.trim());
    }

    // --- the transition table, one row per state ---------------------------
    // stopped: Play starts a fresh run (a reset), Stop is a no-op
    {
        driveTo (TS::stopped);
        const int reset0 = SelfTestAccess::engineResetCount (mc);
        SelfTestAccess::clickPlay (mc);
        check (SelfTestAccess::transportState (mc) == TS::starting
               && SelfTestAccess::isPlaying (mc) && ! SelfTestAccess::stopPending (mc)
               && SelfTestAccess::engineResetCount (mc) == reset0 + 1,
               "R0 the table: Play from Stopped starts a fresh run",
               stateName (SelfTestAccess::transportState (mc)));

        driveTo (TS::stopped);
        const int seeks = SelfTestAccess::seekCount (mc);
        SelfTestAccess::stopPlayback (mc);
        check (SelfTestAccess::transportState (mc) == TS::stopped
               && ! SelfTestAccess::isPlaying (mc) && ! SelfTestAccess::stopPending (mc)
               && SelfTestAccess::seekCount (mc) == seeks,
               "R0 the table: Stop from Stopped is a no-op",
               stateName (SelfTestAccess::transportState (mc)));
    }

    // starting: Play is a no-op, Stop begins the fade
    {
        driveTo (TS::starting);
        const int reset0 = SelfTestAccess::engineResetCount (mc);
        SelfTestAccess::clickPlay (mc);
        check (SelfTestAccess::transportState (mc) == TS::starting
               && SelfTestAccess::engineResetCount (mc) == reset0,
               "R0 the table: Play from Starting is a no-op",
               stateName (SelfTestAccess::transportState (mc)));

        SelfTestAccess::stopPlayback (mc);
        check (SelfTestAccess::transportState (mc) == TS::stopping
               && SelfTestAccess::isPlaying (mc) && SelfTestAccess::stopPending (mc),
               "R0 the table: Stop from Starting begins the fade",
               stateName (SelfTestAccess::transportState (mc)));

        settle (6);
        check (SelfTestAccess::transportState (mc) == TS::stopped,
               "R0 the fade ends in Stopped",
               stateName (SelfTestAccess::transportState (mc)));
    }

    // playing: Play is a no-op, Stop begins the fade
    {
        driveTo (TS::playing);
        const int reset0 = SelfTestAccess::engineResetCount (mc);
        SelfTestAccess::clickPlay (mc);
        check (SelfTestAccess::transportState (mc) == TS::playing
               && ! SelfTestAccess::stopPending (mc)
               && SelfTestAccess::engineResetCount (mc) == reset0,
               "R0 the table: Play from Playing is a no-op",
               stateName (SelfTestAccess::transportState (mc)));

        SelfTestAccess::stopPlayback (mc);
        check (SelfTestAccess::transportState (mc) == TS::stopping
               && SelfTestAccess::isPlaying (mc) && SelfTestAccess::stopPending (mc),
               "R0 the table: Stop from Playing begins the fade",
               stateName (SelfTestAccess::transportState (mc)));
    }

    // stopping: Play cancels the fade without re-anchoring, Stop is a no-op
    {
        driveTo (TS::stopping);
        const int reset0 = SelfTestAccess::engineResetCount (mc);
        const int seeks = SelfTestAccess::seekCount (mc);
        SelfTestAccess::clickPlay (mc);
        check (SelfTestAccess::transportState (mc) == TS::playing
               && ! SelfTestAccess::stopPending (mc)
               && SelfTestAccess::engineResetCount (mc) == reset0
               && SelfTestAccess::seekCount (mc) == seeks,
               "R0 the table: Play from Stopping cancels the fade",
               stateName (SelfTestAccess::transportState (mc)));

        SelfTestAccess::stopPlayback (mc);
        SelfTestAccess::stopPlayback (mc);
        check (SelfTestAccess::transportState (mc) == TS::stopping,
               "R0 the table: Stop from Stopping is a no-op",
               stateName (SelfTestAccess::transportState (mc)));

        settle (6);
        check (SelfTestAccess::transportState (mc) == TS::stopped,
               "R0 the cancelled run settles in Stopped",
               stateName (SelfTestAccess::transportState (mc)));
    }

    // --- a preview route is refused while the transport is not stopped ------
    {
        driveTo (TS::playing);
        HostTestAccess::sampleExtractScrub (mc, 0.1);
        check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::none,
               "R0 a scrub is refused while Playing",
               juce::String ((int) SelfTestAccess::audioPreviewRoute (mc)));

        SelfTestAccess::sampleExtractFreeze (mc, 0.1);
        check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::none,
               "R0 a freeze is refused while Playing",
               juce::String ((int) SelfTestAccess::audioPreviewRoute (mc)));

        SelfTestAccess::stopPlayback (mc);
        check (SelfTestAccess::transportState (mc) == TS::stopping,
               "R0 the fade is under way for the Stopping check",
               stateName (SelfTestAccess::transportState (mc)));
        HostTestAccess::sampleExtractScrub (mc, 0.1);
        check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::none,
               "R0 a scrub is refused while Stopping",
               juce::String ((int) SelfTestAccess::audioPreviewRoute (mc)));

        settle (6);
    }

    // --- one route at a time, and a stale owner cannot release a newer one --
    {
        driveTo (TS::stopped);

        HostTestAccess::sampleExtractScrub (mc, 0.1);
        check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::scrub
               && SelfTestAccess::audioPreviewRouteGeneration (mc)
                    == SelfTestAccess::ordinaryPreviewGeneration (mc),
               "R0 a scrub claims the route while Stopped");

        SelfTestAccess::sampleExtractFreeze (mc, 0.1);
        check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::freeze
               && SelfTestAccess::audioPreviewRouteGeneration (mc)
                    == SelfTestAccess::ordinaryPreviewGeneration (mc),
               "R0 a freeze replaces the scrub route");

        // The freeze is no longer the owner: its cancel must not release the
        // scrub that replaced it.
        HostTestAccess::sampleExtractScrub (mc, 0.2);
        SelfTestAccess::sampleExtractFreezeCancel (mc);
        check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::scrub,
               "R0 a stale freeze cancel does not release the scrub",
               juce::String ((int) SelfTestAccess::audioPreviewRoute (mc)));

        // Stop while Stopped is a no-op: the preview keeps the route.
        SelfTestAccess::stopPlayback (mc);
        check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::scrub,
               "R0 Stop while Stopped leaves the preview route alone",
               juce::String ((int) SelfTestAccess::audioPreviewRoute (mc)));

        // Play from Stopped, on the other hand, ends the preview routes.
        SelfTestAccess::clickPlay (mc);
        check (SelfTestAccess::transportState (mc) == TS::starting
               && SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::none,
               "R0 Play from Stopped cancels the preview route",
               juce::String ((int) SelfTestAccess::audioPreviewRoute (mc)));

        settle (6);
    }
}
