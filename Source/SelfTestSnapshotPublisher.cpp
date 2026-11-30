#include <JuceHeader.h>
#include "MainComponent.h"
#include "SelfTest.h"
#include "ModelSnapshot.h"
#include "AllocCounter.h"

//==============================================================================
// R6.2: the snapshot publication.
//
// The real-time audio work gives the publication an owner: the review's
// "Snapshot publication -> SnapshotPublisher". Before it moves, this suite
// writes down what the publication does, at the level the owner will own it:
//
//   - the handover: the reader takes the newest snapshot, keeps the last one
//     when nothing new was published, and the writer - never the reader -
//     frees what the reader has retired;
//   - the policy: the status timer publishes when the model's epoch moved,
//     and every 2 s as a safety net for a change path that forgets to mark
//     itself;
//   - the count: every publication is counted, and a load publishes at once
//     rather than waiting for the timer.
//
// The real-time invariant is pinned too: the reader's path never allocates
// and never frees.
//
// The R0 suite pins the model's own contract; this suite pins the way the
// model reaches the audio thread.

namespace
{
    // A snapshot that counts its own destruction: the handover's contract is
    // about *who* frees what, and that needs a witness.
    struct CountedSnapshot : SnapshotBase
    {
        int* destructions = nullptr;
        int index = 0;

        ~CountedSnapshot()
        {
            if (destructions != nullptr) ++(*destructions);
        }
    };
}

void upic::runSnapshotPublisherChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // --- the handover: the newest wins, the writer frees -------------------
    {
        int freed = 0;
        SnapshotHandover<CountedSnapshot> handover;
        CountedSnapshot* live = nullptr;

        // the snapshot has a base class, so it is built field by field
        auto makeSnapshot = [&freed] (int index)
        {
            auto* s = new CountedSnapshot();
            s->destructions = &freed;
            s->index = index;
            return s;
        };

        auto* first = makeSnapshot (1);
        handover.publish (first);
        check (handover.take (live) == first && live == first,
               "R6.2 the reader takes the published snapshot");
        check (freed == 0,
               "R6.2 the reader's snapshot is not freed while it is live",
               juce::String (freed) + " freed");

        check (handover.take (live) == first,
               "R6.2 a take with nothing new keeps the live snapshot");

        // the reader's path: no allocation, no free
        upic::allocCount = 0; upic::allocCounting = true;
        handover.take (live);
        upic::allocCounting = false;
        check (upic::allocCount == 0 && freed == 0,
               "R6.2 the reader's take neither allocates nor frees",
               juce::String (upic::allocCount) + " allocation(s), "
                   + juce::String (freed) + " freed");

        // the newest wins
        auto* second = makeSnapshot (2);
        handover.publish (second);
        check (handover.take (live) == second,
               "R6.2 the newest snapshot wins");
        check (freed == 0,
               "R6.2 the retired snapshot waits for the writer",
               juce::String (freed) + " freed");

        handover.drain();   // the writer frees what the reader retired
        check (freed == 1,
               "R6.2 the writer frees the snapshot the reader retired",
               juce::String (freed) + " freed");

        // a snapshot the reader never took is freed at once
        auto* third = makeSnapshot (3);
        auto* fourth = makeSnapshot (4);
        handover.publish (third);
        handover.publish (fourth);
        check (freed == 2,
               "R6.2 a snapshot the reader never took is freed at once",
               juce::String (freed) + " freed");

        // the reader hands its live snapshot back at the shutdown
        handover.take (live);
        handover.retireReader (live);
        check (live == nullptr,
               "R6.2 the reader hands its snapshot back at the shutdown");
        handover.drain();
        check (freed == 4,
               "R6.2 the writer frees what the reader retired and handed back",
               juce::String (freed) + " freed");

        handover.clear();
        check (freed == 4,
               "R6.2 the writer has nothing left to free at the shutdown",
               juce::String (freed) + " freed");
    }

    // --- the policy: the epoch moves, or 2 s pass -------------------------
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        mc.setSize (1280, 800);

        // the model's epoch has not moved and the safety net has not fired:
        // the timer publishes nothing.
        const auto beforeIdle = mc.modelSnapshotPublishCount();
        mc.timerCallback();
        mc.timerCallback();
        check (mc.modelSnapshotPublishCount() == beforeIdle,
               "R6.2 the timer does not publish while nothing changes",
               juce::String (mc.modelSnapshotPublishCount() - beforeIdle) + " publish(es)");

        // a change moves the epoch: the timer publishes the model, once.
        std::function<juce::Component*(juce::Component&, const juce::String&)> findByName =
            [&findByName] (juce::Component& c, const juce::String& n) -> juce::Component*
            {
                if (c.getName() == n) return &c;
                for (int i = 0; i < c.getNumChildComponents(); ++i)
                    if (auto* r = findByName (*c.getChildComponent (i), n)) return r;
                return nullptr;
            };
        auto* loopBtn = dynamic_cast<juce::ToggleButton*> (findByName (mc, "loopBtn"));
        check (loopBtn != nullptr, "R6.2 the loop button is there");
        const auto beforeChange = mc.modelSnapshotPublishCount();
        if (loopBtn != nullptr)
        {
            loopBtn->setToggleState (! loopBtn->getToggleState(), juce::dontSendNotification);
            if (loopBtn->onClick) loopBtn->onClick();
        }
        mc.timerCallback();
        check (mc.modelSnapshotPublishCount() == beforeChange + 1,
               "R6.2 the timer publishes the model once after a change",
               juce::String (mc.modelSnapshotPublishCount() - beforeChange) + " publish(es)");

        // the safety net: 2 s without a change, the timer publishes anyway,
        // so a change path that forgets to mark itself is heard at last
        const auto beforeNet = mc.modelSnapshotPublishCount();
        juce::Thread::sleep (2100);
        mc.timerCallback();
        check (mc.modelSnapshotPublishCount() == beforeNet + 1,
               "R6.2 the 2 s safety net publishes the model without a change",
               juce::String (mc.modelSnapshotPublishCount() - beforeNet) + " publish(es)");
    }

    // --- a load publishes at once, and the audio thread takes it -----------
    {
        const juce::String loud =
            "{\"master\":1,\"pages\":[{\"duration\":4,\"nextArcId\":2,\"arcs\":["
            "{\"id\":1,\"mode\":0,\"waveformId\":1,\"envelopeId\":1,\"intensity\":1,"
            "\"points\":[{\"t\":0,\"f\":220},{\"t\":4,\"f\":220}]}]}]}";
        const juce::String silent =
            "{\"master\":1,\"pages\":[{\"duration\":4,\"nextArcId\":2,\"arcs\":["
            "{\"id\":1,\"mode\":0,\"waveformId\":1,\"envelopeId\":1,\"intensity\":0,"
            "\"points\":[{\"t\":0,\"f\":220},{\"t\":4,\"f\":220}]}]}]}";

        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        mc.setSize (1280, 800);
        mc.prepareToPlay (512, 44100.0);

        juce::AudioBuffer<float> out (2, 512);
        juce::AudioSourceChannelInfo info (&out, 0, out.getNumSamples());
        auto render = [&] { mc.getNextAudioBlock (info); };
        auto peakOver = [&] (int blocks)
        {
            float peak = 0.0f;
            for (int b = 0; b < blocks; ++b)
            {
                render();
                for (int c = 0; c < out.getNumChannels(); ++c)
                    for (int i = 0; i < out.getNumSamples(); ++i)
                        peak = juce::jmax (peak, std::abs (out.getSample (c, i)));
            }
            return peak;
        };

        // a load publishes at once: the audio thread must not wait for the
        // timer's next tick
        const auto beforeLoad = mc.modelSnapshotPublishCount();
        check (mc.loadFromVar (juce::JSON::parse (loud)),
               "R6.2 the sounding piece loads");
        check (mc.modelSnapshotPublishCount() == beforeLoad + 1,
               "R6.2 a load publishes the model at once",
               juce::String (mc.modelSnapshotPublishCount() - beforeLoad) + " publish(es)");

        render();           // absorb the load
        mc.clickPlayForTest();
        const float loudPeak = peakOver (6);
        check (loudPeak > 0.001f,
               "R6.2 the audio thread renders the published piece",
               juce::String (loudPeak, 4) + " peak");

        // the silent piece replaces it: the next blocks are rendered from
        // the new snapshot, not from the one the reader still held
        check (mc.loadFromVar (juce::JSON::parse (silent)),
               "R6.2 the silent piece loads");
        render();           // absorb the load
        mc.clickPlayForTest();
        const float silentPeak = peakOver (6);
        check (silentPeak < 0.001f,
               "R6.2 the audio thread renders the newest snapshot",
               juce::String (silentPeak, 4) + " peak");
    }
}
