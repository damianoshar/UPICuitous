#include "HostTestAccess.h"
#include "../ExactValue.h"
#include <JuceHeader.h>
#include "../MainComponent.h"
#include "SelfTest.h"
#include "SelfTestAccess.h"
#include "../ModelSnapshot.h"
#include "../SnapshotPublisher.h"
#include "../ScoreEditor.h"
#include "../FreqSpace.h"
#include "../AllocCounter.h"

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

    // U7b: a rendered block measured by shape rather than by level. A model change
    // replaces the score with a single-sign ramp to zero, so counting the sign
    // changes separates "the tone went on sounding" from "the engine was reset"
    // without an amplitude threshold that would belong to the machine.
    struct BlockShape
    {
        int crossings = 0;
        float peak = 0.0f;

        juce::String text() const
        {
            return juce::String (crossings) + " crossings, peak " + juce::String (peak, 5);
        }
    };

    inline BlockShape renderShape (MainComponent& mc, int blockSize = 512)
    {
        juce::AudioBuffer<float> out (2, blockSize);
        out.clear();
        juce::AudioSourceChannelInfo info (&out, 0, blockSize);
        mc.getNextAudioBlock (info);
        const float* ch = out.getReadPointer (0);
        BlockShape s;
        for (int i = 0; i < blockSize; ++i)
        {
            s.peak = juce::jmax (s.peak, std::abs (ch[i]));
            if (i > 0 && ((ch[i - 1] < 0.0f) != (ch[i] < 0.0f))) ++s.crossings;
        }
        return s;
    }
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
        SelfTestAccess::clickPlay (mc);
        const float loudPeak = peakOver (6);
        check (loudPeak > 0.001f,
               "R6.2 the audio thread renders the published piece",
               juce::String (loudPeak, 4) + " peak");

        // the silent piece replaces it: the next blocks are rendered from
        // the new snapshot, not from the one the reader still held
        check (mc.loadFromVar (juce::JSON::parse (silent)),
               "R6.2 the silent piece loads");
        render();           // absorb the load
        SelfTestAccess::clickPlay (mc);
        const float silentPeak = peakOver (6);
        check (silentPeak < 0.001f,
               "R6.2 the audio thread renders the newest snapshot",
               juce::String (silentPeak, 4) + " peak");
    }

    // --- the edge: the publisher's own table -----------------------------
    // The publication is an owner now, so the owner gets a table of its own:
    // the policy (the epoch signal and the 2 s safety net), the count, and
    // the handover the reader and the writer share.
    {
        upic::SnapshotPublisher publisher;

        // the policy: the epoch signal and the safety net's 2 s
        check (! publisher.shouldPublish (0, 0),
               "R6.2 the publisher is quiet while nothing changed");
        check (publisher.shouldPublish (1, 0),
               "R6.2 the publisher speaks when the epoch moved");
        check (! publisher.shouldPublish (0, 1999),
               "R6.2 the safety net is quiet before its 2 s");
        check (publisher.shouldPublish (0, 2000),
               "R6.2 the safety net speaks at its 2 s");
        check (publisher.shouldPublish (0, 5000),
               "R6.2 the safety net speaks after its 2 s");

        // the publication updates the policy and the count
        auto* snap = new ModelSnapshot();
        publisher.publish (snap, 7, 1000);
        check (publisher.publishCount() == 1,
               "R6.2 the publisher counts the publication",
               juce::String (publisher.publishCount()) + " publication(s)");
        check (snap->epoch == 7,
               "R6.2 the publisher stamps the snapshot with its epoch",
               juce::String ((juce::int64) snap->epoch));
        check (publisher.lastEpoch() == 7,
               "R6.2 the publisher remembers the epoch it published",
               juce::String ((juce::int64) publisher.lastEpoch()));
        check (publisher.lastPublishedMs() == 1000,
               "R6.2 the publisher remembers the clock it published",
               juce::String ((juce::int64) publisher.lastPublishedMs()));
        check (! publisher.shouldPublish (7, 1000),
               "R6.2 the publisher is quiet right after a publication");
        check (! publisher.shouldPublish (7, 2999),
               "R6.2 the safety net is quiet 1 ms before its 2 s");
        check (publisher.shouldPublish (7, 3000),
               "R6.2 the safety net speaks 2 s after the publication");
        check (publisher.shouldPublish (8, 1000),
               "R6.2 the publisher speaks when the epoch moved again");

        // the reader: the newest snapshot wins, the old one is kept
        check (publisher.take() == snap,
               "R6.2 the publisher hands the published snapshot to the reader");
        check (publisher.take() == snap,
               "R6.2 the reader keeps the snapshot when nothing new came");

        // the reader's path: no allocation, no free
        upic::allocCount = 0; upic::allocCounting = true;
        publisher.take();
        upic::allocCounting = false;
        check (upic::allocCount == 0,
               "R6.2 the publisher's take does not allocate",
               juce::String (upic::allocCount) + " allocation(s)");

        auto* second = new ModelSnapshot();
        publisher.publish (second, 8, 1100);
        check (publisher.take() == second,
               "R6.2 the publisher hands the newest snapshot to the reader");
        check (publisher.publishCount() == 2,
               "R6.2 the publisher counts every publication",
               juce::String (publisher.publishCount()) + " publication(s)");

        // the shutdown: the reader hands its snapshot back, and the writer
        // drops what the handover still owns
        publisher.retireReader();
        publisher.clear();
        check (publisher.take() == nullptr,
               "R6.2 the publisher has nothing left for the reader");
    }

    // --- the app: the shell asks the publisher, and it answers ------------
    // The shell keeps the snapshot's content; the publisher owns the
    // handover, the policy and the count. These checks pin that the shell
    // really asks - the app's action must be the publisher's answer.
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        mc.setSize (1280, 800);

        const auto& publisher = SelfTestAccess::snapshotPublisher (mc);

        // the shell's count is the publisher's count - one owner, one counter
        check (mc.modelSnapshotPublishCount() == publisher.publishCount(),
               "R6.2 the shell's count is the publisher's count",
               juce::String (mc.modelSnapshotPublishCount()) + " / "
                   + juce::String (publisher.publishCount()));

        // the app's tick follows the publisher's answer: the app publishes
        // exactly when the publisher says the model is due. (The answer is
        // compared as an implication and not as "nothing was published", so
        // the check does not depend on how long the machine took to get
        // here - the safety net may have fired in the meantime, and then the
        // publisher says yes and the app publishes.)
        {
            const auto epoch = SelfTestAccess::document (mc).epoch();
            const auto nowMs = (uint64_t) juce::Time::getMillisecondCounter();
            const auto shouldPublish = publisher.shouldPublish (epoch, nowMs);
            const auto before = mc.modelSnapshotPublishCount();
            mc.timerCallback();
            const auto published = mc.modelSnapshotPublishCount() > before;
            check (published == shouldPublish,
                   "R6.2 the app's tick follows the publisher's answer",
                   juce::String (published ? "published" : "did not publish")
                       + " / the publisher says "
                       + (shouldPublish ? "yes" : "no"));
        }

        // a change moves the epoch: the publisher says yes, and the app
        // publishes the model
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
        {
            const auto epoch = SelfTestAccess::document (mc).epoch();
            const auto nowMs = (uint64_t) juce::Time::getMillisecondCounter();
            const auto shouldPublish = publisher.shouldPublish (epoch, nowMs);
            mc.timerCallback();
            const auto published = mc.modelSnapshotPublishCount() > beforeChange;
            check (shouldPublish && published,
                   "R6.2 the app publishes what the publisher says is due",
                   published ? "published" : "did not publish");
        }

        // the publisher was told the document's epoch and a running clock:
        // the shell's own state cannot drift from the publisher's
        check (publisher.lastEpoch() == SelfTestAccess::document (mc).epoch(),
               "R6.2 the publisher was told the document's epoch",
               juce::String ((juce::int64) publisher.lastEpoch()) + " / "
                   + juce::String ((juce::int64) SelfTestAccess::document (mc).epoch()));
        {
            const auto nowMs = (uint64_t) juce::Time::getMillisecondCounter();
            const auto age = nowMs - publisher.lastPublishedMs();
            check (age < 5000,
                   "R6.2 the publisher's safety-net clock starts at the publication",
                   juce::String ((juce::int64) age) + " ms ago");
        }

        // and the next tick is quiet again: the publisher's answer is the
        // app's answer
        {
            const auto epoch = SelfTestAccess::document (mc).epoch();
            const auto nowMs = (uint64_t) juce::Time::getMillisecondCounter();
            const auto shouldPublish = publisher.shouldPublish (epoch, nowMs);
            const auto before = mc.modelSnapshotPublishCount();
            mc.timerCallback();
            const auto published = mc.modelSnapshotPublishCount() > before;
            check (published == shouldPublish,
                   "R6.2 the app publishes again only when the publisher says so",
                   juce::String (published ? "published" : "did not publish")
                       + " / the publisher says "
                       + (shouldPublish ? "yes" : "no"));
        }
    }

    // --- L2: a drag reaches the snapshot and the audio without a timer tick --
    //
    // The row was "the score can be up to 33 ms stale while dragging an arc".
    // Two paths:
    //   - the voice sounds while dragging (muteWhileDragging off): every live
    //     edit publishes at once, marked continuous, so the audio swaps the
    //     model without the model-change fade/reset;
    //   - the voice is muted while dragging (the default): the snapshot is
    //     held until the release, the audio is explicitly gated silent while
    //     the gesture is open, and the release publishes the moved arc
    //     continuously so the fade back in is not a reset.
    {
        const juce::String loud =
            "{\"master\":1,\"pages\":[{\"duration\":4,\"nextArcId\":2,\"arcs\":["
            "{\"id\":1,\"mode\":0,\"waveformId\":1,\"envelopeId\":1,\"intensity\":1,"
            "\"points\":[{\"t\":0,\"f\":220},{\"t\":4,\"f\":220}]}]}]}";

        auto makeRig = [&loud] (bool mute) -> std::unique_ptr<MainComponent>
        {
            auto mc = std::make_unique<MainComponent> (true);
            mc->setSize (1280, 800);
            mc->prepareToPlay (512, 44100.0);
            mc->loadFromVar (juce::JSON::parse (loud));
            // loading a piece restores its own mute-while-dragging preference
            SelfTestAccess::setMuteWhileDragging (*mc, mute);
            return mc;
        };

        auto renderPeak = [] (MainComponent& mc, int blockSize, bool tailOnly)
        {
            juce::AudioBuffer<float> out (2, blockSize);
            out.clear();
            juce::AudioSourceChannelInfo info (&out, 0, blockSize);
            mc.getNextAudioBlock (info);
            float peak = 0.0f;
            const int from = tailOnly ? blockSize / 2 : 0;
            for (int c = 0; c < out.getNumChannels(); ++c)
                for (int i = from; i < blockSize; ++i)
                    peak = juce::jmax (peak, std::abs (out.getSample (c, i)));
            return peak;
        };

        auto settlePlaying = [&renderPeak] (MainComponent& mc)
        {
            renderPeak (mc, 512, false);          // absorb the load
            SelfTestAccess::clickPlay (mc);
            float peak = 0.0f;
            for (int i = 0; i < 10; ++i)
                peak = renderPeak (mc, 512, false);
            return peak;
        };

        auto mouseEvent = [] (ScoreEditor& ed, juce::Point<float> pos,
                             juce::ModifierKeys mods, bool dragged,
                             juce::Point<float> downPos)
        {
            const auto now = juce::Time::getCurrentTime();
            const auto src = juce::Desktop::getInstance().getMainMouseSource();
            return juce::MouseEvent (src, pos, mods, 1.0f, 0.0f, 0.0f, 0.0f,
                                     0.0f, &ed, &ed, now, downPos, now, 1, dragged);
        };

        {
            auto mc = makeRig (false);
            const float steady = settlePlaying (*mc);
            check (steady > 0.001f,
                   "L2 the audible-drag test piece sounds before the drag",
                   juce::String (steady, 4) + " peak");

            auto& ed = SelfTestAccess::scoreEditor (*mc);
            ed.setTool (ScoreEditor::Select);
            ed.setSelectedArc (1);
            const auto from = juce::Point<float> (ed.timeToX (2.0), ed.freqToY (220.0));
            const auto to = from.translated (0.0f, -60.0f);
            const double freqBefore = HostTestAccess::page (*mc).arcs.front().points.front().freq;
            const auto epochBefore = SelfTestAccess::document (*mc).epoch();
            const auto pubsBefore = mc->modelSnapshotPublishCount();
            auto& pub = SelfTestAccess::snapshotPublisher (*mc);

            ed.mouseDown (mouseEvent (ed, from, {}, false, from));
            check (mc->modelSnapshotPublishCount() == pubsBefore,
                   "L2 selecting the arc to drag publishes nothing");

            ed.mouseDrag (mouseEvent (ed, to, {}, true, from));
            check (SelfTestAccess::document (*mc).epoch() > epochBefore,
                   "L2 the drag moves the model epoch");
            check (mc->modelSnapshotPublishCount() == pubsBefore + 1,
                   "L2 the audible drag publishes immediately without a timer tick",
                   juce::String (mc->modelSnapshotPublishCount() - pubsBefore) + " publish(es)");

            const ModelSnapshot* snap = pub.take();
            const auto pageIndex = (size_t) SelfTestAccess::currentPage (*mc);
            check (snap != nullptr && snap->continuous
                       && snap->epoch == SelfTestAccess::document (*mc).epoch()
                       && pageIndex < snap->pages.size()
                       && ! snap->pages[pageIndex].arcs.empty()
                       && ! upic::exactlyEqual (snap->pages[pageIndex].arcs.front().points.front().freq, freqBefore),
                   "L2 the drag snapshot carries the moved arc and is continuous");

            const float dragTail = renderPeak (*mc, 2048, true);
            check (dragTail > 0.0005f,
                   "L2 the audio swaps the continuous snapshot without fading out",
                   juce::String (dragTail, 5) + " tail peak");

            const auto pubsAtRelease = mc->modelSnapshotPublishCount();
            ed.mouseUp (mouseEvent (ed, to, {}, false, from));
            check (mc->modelSnapshotPublishCount() == pubsAtRelease + 1,
                   "L2 releasing the drag publishes the final snapshot",
                   juce::String (mc->modelSnapshotPublishCount() - pubsAtRelease) + " publish(es)");
            const ModelSnapshot* released = pub.take();
            check (released != nullptr && released->continuous
                       && released->epoch == SelfTestAccess::document (*mc).epoch(),
                   "L2 the drag release keeps the continuous handover");
        }

        {
            auto mc = makeRig (true);
            const float steady = settlePlaying (*mc);
            check (steady > 0.001f,
                   "L2 the muted-drag test piece sounds before the drag",
                   juce::String (steady, 4) + " peak");

            auto& ed = SelfTestAccess::scoreEditor (*mc);
            ed.setTool (ScoreEditor::Select);
            ed.setSelectedArc (1);
            const auto from = juce::Point<float> (ed.timeToX (2.0), ed.freqToY (220.0));
            const auto to = from.translated (0.0f, -60.0f);
            const double freqBefore = HostTestAccess::page (*mc).arcs.front().points.front().freq;
            const auto epochBefore = SelfTestAccess::document (*mc).epoch();
            const auto pubsBefore = mc->modelSnapshotPublishCount();
            auto& pub = SelfTestAccess::snapshotPublisher (*mc);
            const auto lastEpochBefore = pub.lastEpoch();

            ed.mouseDown (mouseEvent (ed, from, {}, false, from));
            ed.mouseDrag (mouseEvent (ed, to, {}, true, from));
            check (SelfTestAccess::document (*mc).epoch() > epochBefore
                       && mc->modelSnapshotPublishCount() == pubsBefore
                       && pub.lastEpoch() == lastEpochBefore,
                   "L2 mute-while-dragging holds the snapshot until the release",
                   juce::String (mc->modelSnapshotPublishCount() - pubsBefore) + " publish(es)");

            const float mutedTail = renderPeak (*mc, 2048, true);
            check (mutedTail < 1.0e-6f,
                   "L2 mute-while-dragging silences the score while the arc is dragged",
                   juce::String (mutedTail, 7) + " tail peak");

            const auto pubsAtRelease = mc->modelSnapshotPublishCount();
            ed.mouseUp (mouseEvent (ed, to, {}, false, from));
            check (mc->modelSnapshotPublishCount() == pubsAtRelease + 1
                       && SelfTestAccess::document (*mc).epoch() > epochBefore,
                   "L2 the muted drag publishes the moved arc on release",
                   juce::String (mc->modelSnapshotPublishCount() - pubsAtRelease) + " publish(es)");

            const ModelSnapshot* snap = pub.take();
            const auto pageIndex = (size_t) SelfTestAccess::currentPage (*mc);
            check (snap != nullptr && snap->continuous
                       && snap->epoch == SelfTestAccess::document (*mc).epoch()
                       && pageIndex < snap->pages.size()
                       && ! snap->pages[pageIndex].arcs.empty()
                       && ! upic::exactlyEqual (snap->pages[pageIndex].arcs.front().points.front().freq, freqBefore),
                   "L2 the release snapshot carries the moved arc and is continuous");

            const float releasedTail = renderPeak (*mc, 2048, true);
            check (releasedTail > 0.0005f,
                   "L2 the voice returns after the muted drag",
                   juce::String (releasedTail, 5) + " tail peak");
        }
    }

    // --- U7b: the page's axes change while it sounds, without a reload -------
    //
    // McCormack p.131, as the backlog's U7 row records it: the hovering pen left
    // "duration and ambitus changeable without a reload". The host had both halves
    // wrong, in opposite directions. The ambitus published an ordinary snapshot, so
    // the audio thread faded the block out and reset the engine for an axis change
    // that cannot be heard at all on a page whose space is "the page's range" - the
    // arcs store hertz and Page::spaceMap is identity whatever the bounds say. And
    // because that publication went out before the mark, it carried the *previous*
    // epoch, so the publisher's own policy asked again on the next tick and the
    // dropout arrived a second time, as a reload. The duration knob was the other
    // failure: it wrote the model and published nothing, so the new length reached
    // the audio only when the 2 s safety net next ran - the boundary the ear was
    // walking towards stayed the old one for up to two seconds after the drag.
    //
    // The discriminator is threshold-free because a model change is not a level, it
    // is a shape: applyScoreFade's model-change branch replaces the whole block with
    // one sign ramping to zero, so a block that carried a waveform before the edit
    // and carries no sign change after it was reloaded, whatever its amplitude.
    {
        const juce::String sounding =
            "{\"master\":1,\"pages\":[{\"duration\":4,\"nextArcId\":2,\"arcs\":["
            "{\"id\":1,\"mode\":0,\"waveformId\":1,\"envelopeId\":1,\"intensity\":1,"
            "\"points\":[{\"t\":0,\"f\":220},{\"t\":4,\"f\":220}]}]}]}";

        auto makeRig = [&sounding]
        {
            auto mc = std::make_unique<MainComponent> (true);
            mc->setSize (1280, 800);
            mc->prepareToPlay (512, 44100.0);
            mc->loadFromVar (juce::JSON::parse (sounding));
            renderShape (*mc);                       // absorb the load
            SelfTestAccess::clickPlay (*mc);
            for (int i = 0; i < 10; ++i) renderShape (*mc);
            return mc;
        };

        {
            const auto& presets = upic::ambitusPresets();
            auto mc = makeRig();
            auto& pub = SelfTestAccess::snapshotPublisher (*mc);
            const auto pageIdx = (size_t) SelfTestAccess::currentPage (*mc);
            const auto& stored = HostTestAccess::page (*mc);

            // The card's own default may already be some preset; take one that
            // moves the bounds, so the edit is an edit.
            int idx = 0;
            for (int i = 0; i < (int) presets.size(); ++i)
                if (! upic::exactlyEqual (presets[(size_t) i].lo, stored.pitchLo)
                     || ! upic::exactlyEqual (presets[(size_t) i].hi, stored.pitchHi))  { idx = i; break; }

            const auto before = renderShape (*mc);
            check (before.crossings > 0 && before.peak > 0.001f,
                   "U7b the test piece sounds as a waveform before its ambitus moves",
                   before.text());

            const auto pubsBefore = mc->modelSnapshotPublishCount();
            const auto epochBefore = SelfTestAccess::document (*mc).epoch();
            const auto loBefore = stored.pitchLo;
            SelfTestAccess::editAmbitus (*mc, idx);
            check (upic::exactlyEqual (HostTestAccess::page (*mc).pitchLo, presets[(size_t) idx].lo)
                       && upic::exactlyEqual (HostTestAccess::page (*mc).pitchHi, presets[(size_t) idx].hi)
                       && ! upic::exactlyEqual (HostTestAccess::page (*mc).pitchLo, loBefore),
                   "U7b the ambitus card moves the page's own bounds",
                   juce::String (presets[(size_t) idx].name) + " -> "
                       + juce::String (HostTestAccess::page (*mc).pitchLo, 2) + ".."
                       + juce::String (HostTestAccess::page (*mc).pitchHi, 2));

            const auto after = renderShape (*mc);
            check (after.crossings > 0,
                   "U7b an ambitus edit is heard without a reload",
                   after.text() + " against " + before.text());

            const ModelSnapshot* snap = pub.take();
            check (snap != nullptr && snap->continuous
                       && snap->epoch == SelfTestAccess::document (*mc).epoch()
                       && snap->epoch != epochBefore
                       && mc->modelSnapshotPublishCount() == pubsBefore + 1
                       && pageIdx < snap->pages.size()
                       && upic::exactlyEqual (snap->pages[pageIdx].pitchLo, presets[(size_t) idx].lo),
                   "U7b an ambitus edit goes out as a continuous handover",
                   juce::String (mc->modelSnapshotPublishCount() - pubsBefore)
                       + " publish(es), "
                       + (snap == nullptr ? juce::String ("no snapshot")
                             : (snap->continuous ? juce::String ("continuous")
                                                 : juce::String ("a reload"))));
        }

        {
            auto mc = makeRig();
            auto& pub = SelfTestAccess::snapshotPublisher (*mc);
            const auto pageIdx = (size_t) SelfTestAccess::currentPage (*mc);
            const double oldLength = HostTestAccess::page (*mc).durationSec;
            const auto pubsBefore = mc->modelSnapshotPublishCount();
            const auto epochBefore = SelfTestAccess::document (*mc).epoch();
            const auto before = renderShape (*mc);

            SelfTestAccess::editPageDuration (*mc, 3.0);
            check (upic::exactlyEqual (HostTestAccess::page (*mc).durationSec, 3.0) && ! upic::exactlyEqual (oldLength, 3.0),
                   "U7b the duration card moves the page's own length",
                   juce::String (oldLength, 3) + " -> "
                       + juce::String (HostTestAccess::page (*mc).durationSec, 3));

            const ModelSnapshot* snap = pub.take();
            check (snap != nullptr && snap->continuous
                       && snap->epoch == SelfTestAccess::document (*mc).epoch()
                       && mc->modelSnapshotPublishCount() == pubsBefore + 1
                       && pageIdx < snap->pages.size()
                       && upic::exactlyEqual (snap->pages[pageIdx].durationSec, 3.0),
                   "U7b a duration edit reaches the snapshot that sounds",
                   juce::String (mc->modelSnapshotPublishCount() - pubsBefore)
                       + " publish(es), the sounding page at "
                       + (snap != nullptr && pageIdx < snap->pages.size()
                            ? juce::String (snap->pages[pageIdx].durationSec, 3)
                            : juce::String ("none")));
            // This row is the decision itself, read from the other side. U7b
            // refused to answer whether a page's length is an undo step and
            // pinned the silence; U7n answered yes on 2026-12-30, so the epoch
            // now moves with the edit and the snapshot that sounds carries the
            // step's own stamp - the row checks both halves of that sentence.
            check (snap != nullptr && snap->epoch != epochBefore
                       && snap->epoch == SelfTestAccess::document (*mc).epoch(),
                   "U7n a duration edit moves the document epoch and hands it over",
                   juce::String ((long long) epochBefore) + " -> "
                       + juce::String (SelfTestAccess::document (*mc).epoch()));

            const auto after = renderShape (*mc);
            check (after.crossings > 0,
                   "U7b a duration edit is heard without a reload",
                   after.text() + " against " + before.text());
        }

        // U7n: the question U7b declined, answered. A page's length is now one
        // signed edit: it asks for a save, books one step, drags as one step,
        // and undoes as one - the four claims U7g proved for the tempo, read at
        // the duration's own door. Every value is held-or-relative, never a
        // literal, because the rig's page length belongs to the rig.
        {
            auto mc = makeRig ();
            SelfTestAccess::document (*mc).markSaved ();
            const int depth = SelfTestAccess::undoDepth (*mc);
            const double held = HostTestAccess::page (*mc).durationSec;
            const double want = held + 3.0;

            SelfTestAccess::editPageDuration (*mc, want);
            check (SelfTestAccess::undoDepth (*mc) == depth + 1
                       && upic::exactlyEqual (HostTestAccess::page (*mc).durationSec, want),
                   "U7n a duration turn is one step on the history",
                   juce::String (depth) + " -> "
                       + juce::String (SelfTestAccess::undoDepth (*mc)) + ", page at "
                       + juce::String (HostTestAccess::page (*mc).durationSec, 3) + " (wanted "
                       + juce::String (want, 3) + ")");
            check (SelfTestAccess::pieceDirty (*mc),
                   "U7n a duration turn asks for a save",
                   SelfTestAccess::pieceDirty (*mc) ? juce::String ("dirty")
                                                    : juce::String ("clean"));
        }
        {
            auto mc = makeRig ();
            SelfTestAccess::document (*mc).markSaved ();
            const int depth = SelfTestAccess::undoDepth (*mc);
            const double held = HostTestAccess::page (*mc).durationSec;
            SelfTestAccess::setDurKnobSilently (*mc, held + 2.0);
            SelfTestAccess::editPageDuration (*mc, held);
            check (SelfTestAccess::undoDepth (*mc) == depth
                       && upic::exactlyEqual (HostTestAccess::page (*mc).durationSec, held),
                   "U7n a duration tick on the length the page holds is not an edit",
                   juce::String (depth) + " -> "
                       + juce::String (SelfTestAccess::undoDepth (*mc)));
            check (! SelfTestAccess::pieceDirty (*mc),
                   "U7n the same no-op tick leaves the piece as saved",
                   SelfTestAccess::pieceDirty (*mc) ? juce::String ("dirty")
                                                    : juce::String ("clean"));
        }
        {
            auto mc = makeRig ();
            const int depth = SelfTestAccess::undoDepth (*mc);
            const double held = HostTestAccess::page (*mc).durationSec;
            SelfTestAccess::beginDurDrag (*mc);
            for (int i = 1; i <= 4; ++i)
                SelfTestAccess::editPageDuration (*mc, held + 0.5 * (double) i);
            SelfTestAccess::endDurDrag (*mc);
            const double dragged = held + 2.0;
            check (SelfTestAccess::undoDepth (*mc) == depth + 1
                       && upic::exactlyEqual (HostTestAccess::page (*mc).durationSec, dragged),
                   "U7n a duration drag is one step, not one per tick",
                   juce::String (SelfTestAccess::undoDepth (*mc) - depth)
                       + " step(s) for four ticks, page at "
                       + juce::String (HostTestAccess::page (*mc).durationSec, 3) + " (wanted "
                       + juce::String (dragged, 3) + ")");

            // The step the drag made is the step that takes the page back -
            // the pair claim, read in one scope like U7g's.
            SelfTestAccess::undoPiece (*mc);
            check (SelfTestAccess::undoDepth (*mc) == depth
                       && std::abs (HostTestAccess::page (*mc).durationSec - held) < 1e-6,
                   "U7n undoing the duration drag moves the page back",
                   juce::String (HostTestAccess::page (*mc).durationSec, 3) + " (wanted "
                       + juce::String (held, 3) + ")");
        }

        // U7c: the acceleration knob, the third control in the same card and the
        // one that is dragged. The host's own rule is that a drag in place is a
        // continuous handover (MainComponentAudio.cpp:865-867), and the warp needs
        // no reset to be heard: the block loop re-derives the page's whole time map
        // from the snapshot's page every block (MainComponentAudio.cpp:1582-1593),
        // and the playhead it advances is in score time, which a warp does not
        // move. This control published an ordinary snapshot before it marked, so
        // the epoch test discarded its own handover and the reload came from the
        // publisher's policy instead - a dropout on a knob the ear is holding.
        {
            auto mc = makeRig();
            auto& pub = SelfTestAccess::snapshotPublisher (*mc);
            const auto pageIdx = (size_t) SelfTestAccess::currentPage (*mc);
            const auto pubsBefore = mc->modelSnapshotPublishCount();
            const auto epochBefore = SelfTestAccess::document (*mc).epoch();

            SelfTestAccess::editPageWarp (*mc, 0.5);

            const ModelSnapshot* snap = pub.take();
            check (snap != nullptr && snap->continuous
                       && mc->modelSnapshotPublishCount() == pubsBefore + 1,
                   "U7c a warp edit goes out as a continuous handover",
                   juce::String (mc->modelSnapshotPublishCount() - pubsBefore)
                       + " publish(es), "
                       + (snap == nullptr ? juce::String ("no snapshot")
                             : (snap->continuous ? juce::String ("continuous")
                                                 : juce::String ("a reload"))));
            check (snap != nullptr && snap->epoch != epochBefore
                       && snap->epoch == SelfTestAccess::document (*mc).epoch()
                       && pageIdx < snap->pages.size()
                       && std::abs (snap->pages[pageIdx].warp - 0.5) < 1e-9,
                   "U7c a warp edit reaches the snapshot that sounds",
                   juce::String ((long long) epochBefore) + " -> "
                       + (snap == nullptr ? juce::String ("no snapshot")
                             : juce::String ((long long) snap->epoch) + ", the sounding page at "
                                 + juce::String (pageIdx < snap->pages.size()
                                                     ? snap->pages[pageIdx].warp : -99.0, 3)));
        }
        {
            // A drag is the case the continuous bit exists for, so it is measured
            // as a drag: several ticks, every one of them a handover that sounds
            // without a reload. One reload in three is still two dropouts short of
            // the promise, which is why this row counts every tick rather than the
            // last one.
            auto mc = makeRig();
            auto& pub = SelfTestAccess::snapshotPublisher (*mc);
            const auto pubsBefore = mc->modelSnapshotPublishCount();
            bool allContinuous = true;
            int continuousTicks = 0;
            const double ticks[3] = { 0.25, 0.5, 0.75 };
            for (const double w : ticks)
            {
                SelfTestAccess::editPageWarp (*mc, w);
                const ModelSnapshot* snap = pub.take();
                if (snap == nullptr || ! snap->continuous) allContinuous = false;
                else ++continuousTicks;
            }
            const ModelSnapshot* last = pub.take();
            const auto pageIdx = (size_t) SelfTestAccess::currentPage (*mc);
            check (allContinuous && last != nullptr
                       && mc->modelSnapshotPublishCount() == pubsBefore + 3
                       && pageIdx < last->pages.size()
                       && std::abs (last->pages[pageIdx].warp - 0.75) < 1e-9,
                   "U7c a drag of the acceleration knob never reloads the engine",
                   juce::String (mc->modelSnapshotPublishCount() - pubsBefore)
                       + " publish(es) across 3 ticks, "
                       + juce::String (continuousTicks) + " of them continuous");
        }

        // U7d: the four controls that published before they marked, in the other
        // order and with the stamp the block loop makes free. The mapping each of
        // them changes is resolved while the sound is being made - the arc's
        // temperament at UpicEngine.cpp:145-146, the page's space at :380, the
        // grain at :137-139 and :611-612 - and every publication rebuilds the
        // drawn tables (MainComponentAudio.cpp:208-221), so a continuous handover
        // strands nothing. One rig for all four: the suite's own peak working set
        // sits inside a per cent of its ceiling, and a rig is what costs memory.
        {
            auto mc = makeRig();
            auto& pub = SelfTestAccess::snapshotPublisher (*mc);
            const auto pageIdx = (size_t) SelfTestAccess::currentPage (*mc);
            SelfTestAccess::selectArcsAndSync (*mc, { 1 });   // these editors edit a selection

            auto firstArc = [pageIdx] (const ModelSnapshot* s) -> const upic::Arc*
            {
                if (s == nullptr || pageIdx >= s->pages.size()) return nullptr;
                const auto& arcs = s->pages[pageIdx].arcs;
                return arcs.empty() ? nullptr : &arcs.front();
            };
            auto handover = [] (const ModelSnapshot* s, long long delta)
            {
                return juce::String (delta) + " publish(es), "
                     + (s == nullptr ? juce::String ("no snapshot")
                           : (s->continuous ? juce::String ("continuous")
                                            : juce::String ("a reload")));
            };
            auto epochText = [] (std::uint64_t before, const ModelSnapshot* s)
            {
                return juce::String (before) + " -> "
                     + (s == nullptr ? juce::String ("none")
                                     : juce::String ((long long) s->epoch));
            };

            {
                const auto pubs = mc->modelSnapshotPublishCount();
                const auto epoch = SelfTestAccess::document (*mc).epoch();
                SelfTestAccess::editStepDivisions (*mc, 19.0);
                const ModelSnapshot* s = pub.take();
                const auto* a = firstArc (s);
                check (s != nullptr && s->continuous
                           && mc->modelSnapshotPublishCount() == pubs + 1,
                       "U7d a step edit goes out as a continuous handover",
                       handover (s, (long long) (mc->modelSnapshotPublishCount() - pubs)));
                check (s != nullptr && s->epoch != epoch
                           && a != nullptr && a->stepDivisions == 19,
                       "U7d a step edit reaches the arc that sounds",
                       epochText (epoch, s) + ", the arc stepped at "
                           + juce::String (a == nullptr ? -1 : a->stepDivisions));
            }
            {
                const auto pubs = mc->modelSnapshotPublishCount();
                const auto epoch = SelfTestAccess::document (*mc).epoch();
                SelfTestAccess::chooseSpaceDef (*mc, 0, 2);
                const ModelSnapshot* s = pub.take();
                const int got = (s != nullptr && pageIdx < s->pages.size())
                                    ? s->pages[pageIdx].spaces[0] : -1;
                check (s != nullptr && s->continuous
                           && mc->modelSnapshotPublishCount() == pubs + 1,
                       "U7d a space definition edit goes out as a continuous handover",
                       handover (s, (long long) (mc->modelSnapshotPublishCount() - pubs)));
                check (s != nullptr && s->epoch != epoch && got == 2,
                       "U7d a space definition edit reaches the page that sounds",
                       epochText (epoch, s) + ", the page's first space at " + juce::String (got));
            }
            {
                const auto pubs = mc->modelSnapshotPublishCount();
                const auto epoch = SelfTestAccess::document (*mc).epoch();
                SelfTestAccess::chooseArcSpace (*mc, 1);
                const ModelSnapshot* s = pub.take();
                const auto* a = firstArc (s);
                check (s != nullptr && s->continuous
                           && mc->modelSnapshotPublishCount() == pubs + 1,
                       "U7d assigning an arc to a space goes out as a continuous handover",
                       handover (s, (long long) (mc->modelSnapshotPublishCount() - pubs)));
                check (s != nullptr && s->epoch != epoch
                           && a != nullptr && a->space == 1,
                       "U7d assigning an arc to a space reaches the arc that sounds",
                       epochText (epoch, s) + ", the arc in space "
                           + juce::String (a == nullptr ? -1 : a->space));
            }
            {
                const auto pubs = mc->modelSnapshotPublishCount();
                const auto epoch = SelfTestAccess::document (*mc).epoch();
                SelfTestAccess::editPitchGrain (*mc, 16);
                const ModelSnapshot* s = pub.take();
                const bool has = s != nullptr && pageIdx < s->pages.size();
                check (s != nullptr && s->continuous
                           && mc->modelSnapshotPublishCount() == pubs + 1,
                       "U7d a pitch grain edit goes out as a continuous handover",
                       handover (s, (long long) (mc->modelSnapshotPublishCount() - pubs)));
                check (s != nullptr && s->epoch != epoch && has
                           && s->pages[pageIdx].pitchGrain == 16,
                       "U7d a pitch grain edit reaches the page that sounds",
                       epochText (epoch, s) + ", the page grained at "
                           + juce::String (has ? s->pages[pageIdx].pitchGrain : -1));

                // A tick of the other knob is a second handover and no reload: the
                // amplitude side is read per sample (UpicEngine.cpp:611-612), so the
                // second value is already sounding before a reset could be asked for.
                const auto pubs2 = mc->modelSnapshotPublishCount();
                const auto epoch2 = SelfTestAccess::document (*mc).epoch();
                SelfTestAccess::editAmpGrain (*mc, 24);
                const ModelSnapshot* s2 = pub.take();
                const bool has2 = s2 != nullptr && pageIdx < s2->pages.size();
                check (s2 != nullptr && s2->continuous
                           && mc->modelSnapshotPublishCount() == pubs2 + 1
                           && s2->epoch != epoch2 && has2
                           && s2->pages[pageIdx].ampGrain == 24,
                       "U7d a further tick of the grain knob never reloads the engine",
                       juce::String (mc->modelSnapshotPublishCount() - pubs2)
                           + " publish(es) on the amplitude knob, "
                           + (s2 == nullptr ? juce::String ("no snapshot")
                                 : (s2->continuous ? juce::String ("continuous")
                                                   : juce::String ("a reload")))
                           + ", epoch " + juce::String (epoch2) + " -> "
                           + (s2 == nullptr ? juce::String ("none")
                                            : juce::String ((long long) s2->epoch))
                           + ", the page at "
                           + juce::String (has2 ? (int) s2->pages[pageIdx].ampGrain : -1));
            }
        }
    }

    // U7e: the phase modulation panel, which is the other fault - a control that
    // publishes and never marks. Its edits are heard (the block takes the newest
    // snapshot whatever the epoch says, MainComponentAudio.cpp:639-642, :876) and
    // unsigned, and because no mark ever moves the epoch the document does not
    // know the piece changed: no save prompt, and - there is no command open
    // around the write - no undo step either. The PM numbers are re-derived from
    // the snapshot's arc every render (UpicEngine.cpp:466-468 reads the operator
    // count and the index envelope, :476 the feedback, :478-485 the ratios and
    // indices), so `continuous` is the right stamp here too; the operator count
    // included, since the per-sample chain uses the local `ops` (:518, :537) and
    // the voice's own `ops` field (UpicEngine.h:356) is written once and read by
    // nobody. One rig again, for the reason named at U7d.
    {
        const juce::String pmPiece =
            "{\"master\":1,\"pages\":[{\"duration\":4,\"nextArcId\":2,\"arcs\":["
            "{\"id\":1,\"mode\":3,\"waveformId\":1,\"envelopeId\":1,\"intensity\":1,"
            "\"pmRatio\":2,\"pmIndex\":1.5,\"pmFeedback\":0,\"pmOps\":2,"
            "\"points\":[{\"t\":0,\"f\":220},{\"t\":4,\"f\":220}]}]}]}";

        auto makePmRig = [&pmPiece]
        {
            auto mc = std::make_unique<MainComponent> (true);
            mc->setSize (1280, 800);
            mc->prepareToPlay (512, 44100.0);
            mc->loadFromVar (juce::JSON::parse (pmPiece));
            renderShape (*mc);
            SelfTestAccess::clickPlay (*mc);
            for (int i = 0; i < 10; ++i) renderShape (*mc);
            return mc;
        };

        auto mc = makePmRig();
        auto& pub = SelfTestAccess::snapshotPublisher (*mc);
        const auto pageIdx = (size_t) SelfTestAccess::currentPage (*mc);
        // The score filters its selection by layer and a PM arc lives on the PM
        // layer (ScoreEditor::setSelectedArcs drops an id the layer does not show;
        // the PM suite says so at SelfTests/SelfTestPhaseModulation.cpp:190-194
        // and calls setLayer (3) for it). Without this every handler on the panel
        // runs into its "is anything selected" guard, and the rows below print
        // "0 publish(es)" for a rig that never selected rather than for the fault
        // they are about - which is what gate35 measured, and why its readings
        // are kept as the witness for the guard instead of for the panel.
        SelfTestAccess::setScoreLayer (*mc, 3);
        SelfTestAccess::selectArcsAndSync (*mc, { 1 });
        check (SelfTestAccess::selectedArcCount (*mc) == 1,
               "U7e the PM arc can be selected on the layer it is drawn on",
               juce::String (SelfTestAccess::selectedArcCount (*mc))
                   + " arc(s) selected on the PM layer");

        auto pmArc = [pageIdx] (const ModelSnapshot* s) -> const upic::Arc*
        {
            if (s == nullptr || pageIdx >= s->pages.size()) return nullptr;
            const auto& arcs = s->pages[pageIdx].arcs;
            return arcs.empty() ? nullptr : &arcs.front();
        };

        {
            const auto pubs = mc->modelSnapshotPublishCount();
            const auto epoch = SelfTestAccess::document (*mc).epoch();
            SelfTestAccess::editPmRatio (*mc, 3.0);
            const ModelSnapshot* s = pub.take();
            const auto* a = pmArc (s);
            check (s != nullptr && s->continuous
                       && mc->modelSnapshotPublishCount() == pubs + 1,
                   "U7e a PM ratio edit goes out as a continuous handover",
                   juce::String (mc->modelSnapshotPublishCount() - pubs)
                       + " publish(es), "
                       + (s == nullptr ? juce::String ("no snapshot")
                             : (s->continuous ? juce::String ("continuous")
                                              : juce::String ("a reload"))));
            check (s != nullptr && s->epoch != epoch && a != nullptr
                       && std::abs (a->pmRatio - 3.0) < 1e-9,
                   "U7e a PM ratio edit reaches the arc that sounds",
                   juce::String (epoch) + " -> "
                       + (s == nullptr ? juce::String ("none")
                                       : juce::String ((long long) s->epoch))
                       + ", the arc modulated at "
                       + juce::String (a == nullptr ? -1.0 : a->pmRatio, 2));
        }
        {
            const auto pubs = mc->modelSnapshotPublishCount();
            const auto epoch = SelfTestAccess::document (*mc).epoch();
            SelfTestAccess::choosePmOps (*mc, 4);
            const ModelSnapshot* s = pub.take();
            const auto* a = pmArc (s);
            check (s != nullptr && s->continuous
                       && mc->modelSnapshotPublishCount() == pubs + 1,
                   "U7e an operator-count edit goes out as a continuous handover",
                   juce::String (mc->modelSnapshotPublishCount() - pubs)
                       + " publish(es), "
                       + (s == nullptr ? juce::String ("no snapshot")
                             : (s->continuous ? juce::String ("continuous")
                                              : juce::String ("a reload"))));
            check (s != nullptr && s->epoch != epoch && a != nullptr && a->pmOps == 4,
                   "U7e an operator-count edit reaches the chain that sounds",
                   juce::String (epoch) + " -> "
                       + (s == nullptr ? juce::String ("none")
                                       : juce::String ((long long) s->epoch))
                       + ", the arc running "
                       + juce::String (a == nullptr ? -1 : a->pmOps) + " operators");
        }
        {
            // The envelope the box's THIRD item names. The arcs are born with
            // pmIndexEnv 0 and the sync above has just put the box on item 2 for
            // it, so asking for item 2 - which is what this row first did - is not
            // a pick at all: ComboBox::setSelectedId does not fire onChange for the
            // id it already holds. gate36 caught it because this row printed
            // "0 publish(es)" while every row whose value really moved printed
            // "1 publish(es), a reload".
            const int want = SelfTestAccess::pmIndexEnvItemId (*mc, 1);
            const int idBefore = SelfTestAccess::pmIndexEnvSelected (*mc);
            const auto pubs = mc->modelSnapshotPublishCount();
            const auto epoch = SelfTestAccess::document (*mc).epoch();
            SelfTestAccess::choosePmIndexEnv (*mc, 1);
            check (SelfTestAccess::pmIndexEnvSelected (*mc) != idBefore,
                   "U7e the envelope pick moves the box off the item it held",
                   juce::String (idBefore) + " -> "
                       + juce::String (SelfTestAccess::pmIndexEnvSelected (*mc)));
            const ModelSnapshot* s = pub.take();
            const auto* a = pmArc (s);
            check (s != nullptr && s->continuous
                       && mc->modelSnapshotPublishCount() == pubs + 1,
                   "U7e an index-envelope edit goes out as a continuous handover",
                   juce::String (mc->modelSnapshotPublishCount() - pubs)
                       + " publish(es), "
                       + (s == nullptr ? juce::String ("no snapshot")
                             : (s->continuous ? juce::String ("continuous")
                                              : juce::String ("a reload"))));
            check (s != nullptr && s->epoch != epoch && a != nullptr
                       && a->pmIndexEnv == want,
                   "U7e an index-envelope edit reaches the curve that sounds",
                   juce::String (epoch) + " -> "
                       + (s == nullptr ? juce::String ("none")
                                       : juce::String ((long long) s->epoch))
                       + ", the arc shaped by envelope "
                       + juce::String (a == nullptr ? -1 : a->pmIndexEnv)
                       + " (wanted " + juce::String (want) + ")");
        }
        {
            // Brass: ratio 1.0, index 1.0, flat index envelope, feedback 0.1.
            const auto pubs = mc->modelSnapshotPublishCount();
            const auto epoch = SelfTestAccess::document (*mc).epoch();
            SelfTestAccess::choosePmPreset (*mc, 1);
            // No message pump here, and that is a measurement rather than an omission.
            // juce::Slider's default notification is async: JUCE/modules/
            // juce_gui_basics/widgets/juce_Slider.cpp:351-361 routes sendNotificationAsync
            // to triggerAsyncUpdate and onValueChange is invoked from handleAsyncUpdate at
            // :374, so the preset's three slider writes do arrive on a later tick. gate38
            // waited for them with a 20 ms dispatch loop and read 11 publishes for the pick
            // and seven steps on the history by the next row - and syncControlsToArc is not
            // the source, because it writes every control with dontSendNotification
            // (MainComponentModel.cpp:1860-1885). So the loop was running deferred work of a
            // rig that is playing, and a count taken across it measures the message queue
            // rather than the control. This row therefore measures the pick's own
            // synchronous handover, which is what gate36 read; the fan-out a pump would see
            // is booked in the wave notes instead, with the number that found it.
            const ModelSnapshot* s = pub.take();
            const auto* a = pmArc (s);
            check (mc->modelSnapshotPublishCount() - pubs == 1 && s != nullptr
                       && s->continuous,
                   "U7e one preset pick publishes once",
                   juce::String (mc->modelSnapshotPublishCount() - pubs)
                       + " publish(es) for one preset, "
                       + (s == nullptr ? juce::String ("no snapshot")
                             : (s->continuous ? juce::String ("continuous")
                                              : juce::String ("a reload"))));
            check (s != nullptr && s->epoch != epoch && a != nullptr
                       && std::abs (a->pmRatio - 1.0) < 1e-9
                       && std::abs (a->pmIndex - 1.0) < 1e-9
                       && std::abs (a->pmFeedback - 0.1) < 1e-9,
                   "U7e a preset pick reaches the arc with all of its numbers",
                   juce::String (epoch) + " -> "
                       + (s == nullptr ? juce::String ("none")
                                       : juce::String ((long long) s->epoch))
                       + ", the arc at "
                       + (a == nullptr ? juce::String ("none")
                             : (juce::String (a->pmRatio, 2) + "/"
                                + juce::String (a->pmIndex, 2) + "/"
                                + juce::String (a->pmFeedback, 2))));
        }
        {
            // The save prompt's own flag, cleared first so the row measures the
            // edit rather than whatever the load left behind.
            SelfTestAccess::document (*mc).markSaved();
            check (! SelfTestAccess::pieceDirty (*mc),
                   "U7e the piece starts clean before a PM edit",
                   SelfTestAccess::pieceDirty (*mc) ? juce::String ("dirty")
                                                    : juce::String ("clean"));
            SelfTestAccess::editPmRatio (*mc, 5.0);
            pub.take();
            check (SelfTestAccess::pieceDirty (*mc),
                   "U7e a PM edit leaves the piece asking to save",
                   SelfTestAccess::pieceDirty (*mc) ? juce::String ("dirty")
                                                    : juce::String ("clean"));
        }
        {
            const int depth = SelfTestAccess::undoDepth (*mc);
            SelfTestAccess::editPmRatio (*mc, 7.0);
            pub.take();
            check (SelfTestAccess::undoDepth (*mc) == depth + 1,
                   "U7e one PM edit is one step on the history",
                   juce::String (depth) + " -> "
                       + juce::String (SelfTestAccess::undoDepth (*mc)));
            SelfTestAccess::undoPiece (*mc);
            const auto& stored = HostTestAccess::page (*mc, (int) pageIdx);
            const double back = stored.arcs.empty() ? -1.0 : stored.arcs.front().pmRatio;
            check (std::abs (back - 5.0) < 1e-9,
                   "U7e taking the step back puts the ratio where it was",
                   juce::String (back, 2) + " (wanted 5.00)");
        }

        // U7f: the question the unit above raised and did not answer. Its
        // before-run found a history depth of seven in a pumped, playing rig
        // whose PM edits marked nothing (gate38's "7 -> 7"), against zero in the
        // same rig unpumped (gate36's "0 -> 0"), and five going to six once the
        // handlers marked (gate40). So either the transport marks the document
        // while a piece plays, or letting the message loop run lets something else
        // do it. Neither can be told from the rows above, and until it is named the
        // claim "one edit, one step" is only proven for a rig that is not running.
        // These four rows do not fix anything: they say which of the two it is.
        {
            check (SelfTestAccess::isPlaying (*mc),
                   "U7f the rig is playing when the pump is taken",
                   SelfTestAccess::isPlaying (*mc) ? juce::String ("playing")
                                                   : juce::String ("stopped"));

            auto pump = []
            {
                if (auto* mm = juce::MessageManager::getInstanceWithoutCreating ())
                    mm->runDispatchLoopUntil (20);
            };

            // Clean first: the row then measures what the pump alone does to the
            // flag the save prompt reads, not what the edits above did to it.
            SelfTestAccess::document (*mc).markSaved ();
            const int playing = SelfTestAccess::undoDepth (*mc);
            pump();
            const int pumped = SelfTestAccess::undoDepth (*mc);
            check (pumped == playing,
                   "U7f pumping the message loop while playing adds no step",
                   juce::String (playing) + " -> " + juce::String (pumped));
            check (! SelfTestAccess::pieceDirty (*mc),
                   "U7f pumping the message loop while playing asks for no save",
                   SelfTestAccess::pieceDirty (*mc) ? juce::String ("dirty")
                                                    : juce::String ("clean"));

            SelfTestAccess::stopPlayback (*mc);
            const int stopped = SelfTestAccess::undoDepth (*mc);
            check (stopped == pumped,
                   "U7f stopping the transport is not a step on the history",
                   juce::String (pumped) + " -> " + juce::String (stopped));

            pump();
            const int idle = SelfTestAccess::undoDepth (*mc);
            check (idle == stopped,
                   "U7f pumping the message loop when stopped adds no step",
                   juce::String (stopped) + " -> " + juce::String (idle));
        }
        {
            // Is the burst a one-time drain of what the rig's own construction
            // queued, or does playing keep producing it? Play again, render the
            // same ten blocks the first play did, and pump once more. If the
            // depth moves a second time the source is the transport running, not
            // a leftover message, and no fix that only flushes at start can close it.
            auto pump = []
            {
                if (auto* mm = juce::MessageManager::getInstanceWithoutCreating ())
                    mm->runDispatchLoopUntil (20);
            };
            const int before = SelfTestAccess::undoDepth (*mc);
            SelfTestAccess::clickPlay (*mc);
            for (int i = 0; i < 10; ++i) renderShape (*mc);
            pump();
            const int after = SelfTestAccess::undoDepth (*mc);
            SelfTestAccess::stopPlayback (*mc);
            check (after == before,
                   "U7f a second play and pump adds no step either",
                   juce::String (before) + " -> " + juce::String (after));
        }
        {
            // The steps themselves, by name. The history keeps a label per
            // step, so whatever is standing in this rig can be read rather
            // than argued about: the row undoes until the stack is empty and
            // prints the labels it took. The loop is capped at twelve because
            // a restore that edited on its own would otherwise never end, and
            // the cap reaching zero is the row's real claim.
            juce::String names;
            int drained = 0;
            bool capped = false;
            for (int i = 0; i < 12; ++i)
            {
                if (! SelfTestAccess::document (*mc).canUndo ())
                    break;
                const juce::String label = SelfTestAccess::document (*mc).undoLabel ();
                names << (names.isEmpty () ? juce::String() : juce::String (" | ")) << label;
                SelfTestAccess::undoPiece (*mc);
                ++drained;
                if (i == 11 && SelfTestAccess::document (*mc).canUndo ())
                    capped = true;
            }
            check (! capped && ! SelfTestAccess::document (*mc).canUndo (),
                   "U7f every step standing in a played rig is reachable by undo",
                   juce::String (drained) + " step(s) [" + names + "]");
        }

        // U7g: the tempo row U7f left open, taken on its own door. The page's tempo is
        // saved with the piece (PageCodec.h:61) and the exporter reads it
        // (MainComponentExport.cpp:310), but the audio path never does - Page.h's
        // beatsToSeconds has no caller and UpicEngine.h holds no copy - so the control
        // needs a mark and no publish. Before this it had neither: turning the knob
        // moved a document field that left no step on the history and asked for no save.
        // The rows count publishes as well as steps, because "no publish" is the half of
        // the decision that would otherwise only be an assertion in a comment.
        {
            SelfTestAccess::document (*mc).markSaved ();
            const auto pubs = mc->modelSnapshotPublishCount ();
            const int depth = SelfTestAccess::undoDepth (*mc);
            const double was = HostTestAccess::page (*mc).tempoBpm;
            // 40..240 at a 1 BPM interval: step away from whichever end the page sits near.
            const double want = was > 200.0 ? was - 12.0 : was + 12.0;

            SelfTestAccess::editTempo (*mc, want);
            check (std::abs (HostTestAccess::page (*mc).tempoBpm - want) < 1e-6
                       && std::abs (SelfTestAccess::tempoKnobValue (*mc) - want) < 1e-6,
                   "U7g turning the tempo moves the page and the knob",
                   juce::String (HostTestAccess::page (*mc).tempoBpm, 2) + " / knob "
                       + juce::String (SelfTestAccess::tempoKnobValue (*mc), 2)
                       + " (wanted " + juce::String (want, 2) + ")");
            check (SelfTestAccess::pieceDirty (*mc),
                   "U7g a tempo turn asks for a save",
                   SelfTestAccess::pieceDirty (*mc) ? juce::String ("dirty")
                                                    : juce::String ("clean"));
            check (SelfTestAccess::undoDepth (*mc) == depth + 1,
                   "U7g one tempo turn is one step on the history",
                   juce::String (depth) + " -> "
                       + juce::String (SelfTestAccess::undoDepth (*mc)));
            check (mc->modelSnapshotPublishCount () == pubs,
                   "U7g the tempo turn hands nothing to the engine",
                   juce::String (mc->modelSnapshotPublishCount () - pubs)
                       + " publish(es) for a tempo the audio path never reads");
        }
        {
            // The guard, which is U7f's other finding arriving at this door. A command
            // commits on the handler's word, not on a comparison of what it captured
            // (CommandDispatcher.h:87-91), so a value change that lands on the tempo the
            // page already holds would be a labelled step of nothing at all. The knob is
            // moved off silently first: Slider::setValue swallows a set to the value it
            // already holds (juce_Slider.cpp:218-238), so ticking straight to the held
            // tempo never reached the handler and the row proved nothing in either tree.
            SelfTestAccess::document (*mc).markSaved ();
            const int depth = SelfTestAccess::undoDepth (*mc);
            const double held = HostTestAccess::page (*mc).tempoBpm;
            SelfTestAccess::setTempoKnobSilently (*mc, held > 200.0 ? held - 12.0 : held + 12.0);
            SelfTestAccess::editTempo (*mc, held);
            check (SelfTestAccess::undoDepth (*mc) == depth
                       && ! SelfTestAccess::pieceDirty (*mc),
                   "U7g a tempo tick on the tempo the page holds is not an edit",
                   juce::String (depth) + " -> "
                       + juce::String (SelfTestAccess::undoDepth (*mc)) + ", "
                       + (SelfTestAccess::pieceDirty (*mc) ? juce::String ("dirty")
                                                           : juce::String ("clean")));
        }
        {
            // A drag is one edit with two edges and a row of value changes between them;
            // without the edges each tick closes a command of its own, which is the
            // history U7d and U7e spent this wave avoiding on every other knob. The undo
            // is read in the same scope because the claim is about the pair: the step that
            // the drag made is the step that takes the page back.
            const int depth = SelfTestAccess::undoDepth (*mc);
            const double held = HostTestAccess::page (*mc).tempoBpm;
            const double step = held > 200.0 ? -3.0 : 3.0;
            SelfTestAccess::beginTempoDrag (*mc);
            for (int i = 1; i <= 6; ++i)
                SelfTestAccess::editTempo (*mc, held + step * (double) i);
            SelfTestAccess::endTempoDrag (*mc);
            const double dragged = held + step * 6.0;
            check (SelfTestAccess::undoDepth (*mc) == depth + 1
                       && std::abs (HostTestAccess::page (*mc).tempoBpm - dragged) < 1e-6,
                   "U7g a tempo drag is one step, not one per tick",
                   juce::String (SelfTestAccess::undoDepth (*mc) - depth)
                       + " step(s) for six ticks, page at "
                       + juce::String (HostTestAccess::page (*mc).tempoBpm, 2) + " (wanted "
                       + juce::String (dragged, 2) + ")");

            // The knob has to follow the undo. The read-back in refreshBoxes
            // (MainComponentModel.cpp:263-269) is what does it; before this unit the tempo
            // knob was the only page field it left alone, so an undone tempo left the
            // control promising a number the page no longer held.
            const int withDrag = SelfTestAccess::undoDepth (*mc);
            SelfTestAccess::undoPiece (*mc);
            check (SelfTestAccess::undoDepth (*mc) == withDrag - 1
                       && std::abs (HostTestAccess::page (*mc).tempoBpm - held) < 1e-6,
                   "U7g undoing the tempo drag moves the page back",
                   juce::String (dragged, 2) + " -> "
                       + juce::String (HostTestAccess::page (*mc).tempoBpm, 2) + " (wanted "
                       + juce::String (held, 2) + ")");
            check (std::abs (SelfTestAccess::tempoKnobValue (*mc)
                                 - HostTestAccess::page (*mc).tempoBpm) < 1e-6,
                   "U7g the knob reads back the tempo the page holds",
                   juce::String (SelfTestAccess::tempoKnobValue (*mc), 2) + " vs "
                       + juce::String (HostTestAccess::page (*mc).tempoBpm, 2));
        }
        {
            // The overlay's knob drives the same handler through the main slider
            // (MainComponentControls.cpp:1645-1653), so it inherits the mark - but it has
            // its own gesture, and a drag there is a different pointer. The two edges are
            // wired separately for exactly that reason.
            SelfTestAccess::openPerfView (*mc);
            const int depth = SelfTestAccess::undoDepth (*mc);
            const double held = HostTestAccess::page (*mc).tempoBpm;
            const double step = held > 200.0 ? -4.0 : 4.0;
            SelfTestAccess::perfBeginTempoDrag (*mc);
            for (int i = 1; i <= 4; ++i)
                SelfTestAccess::perfSetTempo (*mc, held + step * (double) i);
            SelfTestAccess::perfEndTempoDrag (*mc);
            check (SelfTestAccess::undoDepth (*mc) == depth + 1
                       && std::abs (HostTestAccess::page (*mc).tempoBpm - (held + step * 4.0)) < 1e-6,
                   "U7g the performance view's tempo drag is one step too",
                   juce::String (SelfTestAccess::undoDepth (*mc) - depth)
                       + " step(s) for four ticks, page at "
                       + juce::String (HostTestAccess::page (*mc).tempoBpm, 2) + " (wanted "
                       + juce::String (held + step * 4.0, 2) + ")");
            SelfTestAccess::closePerfView (*mc);
        }
    }

    // U7h: the Ref knob, the last of the three sites U7f booked, and the only one of
    // the three that already handed something over. It wrote the slot's refFreq and the
    // refFreq of every arc that plays it - document state, saved by SampleCodec.h:68 and
    // ArcCodec.h:49 and read by the engine on every render (UpicEngine.cpp:1065-1066 for
    // the sample path, :1260 for the arc's own) - then published a reload and never
    // marked. So the edit was heard and unsigned: no save prompt, no undo step, and a
    // model reload on every tick of a drag. A fresh rig again, for the reason named at
    // U7d: the claim is about the handler, and these rows need one slot with an arc on
    // each of two pages playing it.
    {
        const juce::String refPiece =
            "{\"master\":1,\"pages\":["
            "{\"duration\":4,\"nextArcId\":2,\"arcs\":[{\"id\":1,\"mode\":1,\"sampleId\":1,"
            "\"intensity\":1,\"refFreq\":220,"
            "\"points\":[{\"t\":0,\"f\":220},{\"t\":4,\"f\":220}]}]},"
            "{\"duration\":4,\"nextArcId\":2,\"arcs\":[{\"id\":1,\"mode\":1,\"sampleId\":1,"
            "\"intensity\":1,\"refFreq\":330,"
            "\"points\":[{\"t\":0,\"f\":220},{\"t\":4,\"f\":220}]}]}]}";
        auto mc = std::make_unique<MainComponent> (true);
        mc->setSize (1280, 800);
        mc->loadFromVar (juce::JSON::parse (refPiece));
        // The material carries audio, because this rig was written before U7i, when the
        // format wrote a slot only while it was loaded (PieceCodec.h:563-564:
        // `if (s.loaded())`). An empty slot's Ref used to come back as kDefaultRefFreq,
        // 261.63 - a persistence fault in its own right, booked as U7i and landed in
        // f01eca7, where a tuned empty slot is written too. The audio stays in this rig
        // because the rows below measure the step, not the format, and a loaded slot is
        // what the fault was found on.
        juce::AudioBuffer<float> tone (1, 4410);
        for (int i = 0; i < tone.getNumSamples(); ++i)
            tone.setSample (0, i, 0.25f * (float) std::sin ((double) i * 0.05));
        const bool installed = SelfTestAccess::setSampleSlot (*mc, 0, tone, 44100.0);
        auto& pub = SelfTestAccess::snapshotPublisher (*mc);

        SelfTestAccess::sampleMaterialMode (*mc);   // the Sample tab is where the slot's Ref lives
        // The layer goes with it, because that is what the tab does: setMaterial sets
        // drawMatMode AND score.setLayer in the same call (MainComponentInput.cpp:322-323),
        // and the loader reads the mode back out of the layer (`drawMatMode =
        // score.getLayer()`, MainComponentPiece.cpp:241). A rig that sets only the flag sits
        // on a pairing the Sample tab cannot produce, and after an undo the mode comes back 0,
        // so syncRefToSlot bails and the knob keeps the default the loader wrote - which is a
        // real reachable fault on the arc-selection path (selecting a mode-1 arc sets the
        // mode without moving the layer, MainComponentModel.cpp:1899) and is booked as U7j,
        // not what this row is for.
        SelfTestAccess::setScoreLayer (*mc, 1);
        SelfTestAccess::selectSampleSlot (*mc, 0);
        const int sid = SelfTestAccess::slotId (*mc, 0);
        check (installed
                   && sid == 1
                   && SelfTestAccess::arcRefFreq (*mc, 0, 1) > 0.0
                   && SelfTestAccess::arcRefFreq (*mc, 1, 1) > 0.0,
               "U7h the Ref rig has a slot and an arc on each page that plays it",
               "slot " + juce::String (sid) + (installed ? ", material loaded"
                                                         : ", no material")
                   + ", arcs at "
                   + juce::String (SelfTestAccess::arcRefFreq (*mc, 0, 1), 2) + " / "
                   + juce::String (SelfTestAccess::arcRefFreq (*mc, 1, 1), 2));

        {
            // The four claims the row was booked for: the write reaches everything the
            // slot owns (it did before this unit too, which is why it is here - a mark
            // that lost the fan-out would be a new fault, not a fix), the save prompt,
            // the step, and the shape of the handover. The last is the one that
            // discriminates against the old handler: it published, but published a
            // reload, and `continuous` is the reader's instruction not to fade the
            // voices a drag is holding (MainComponentAudio.cpp:230-232).
            SelfTestAccess::document (*mc).markSaved ();
            const auto pubs = mc->modelSnapshotPublishCount ();
            const int depth = SelfTestAccess::undoDepth (*mc);
            const double was = SelfTestAccess::slotRefFreq (*mc, 0);
            const double want = was > 3000.0 ? was - 400.0 : was + 400.0;

            SelfTestAccess::editRef (*mc, want);
            const ModelSnapshot* s = pub.take ();
            check (std::abs (SelfTestAccess::slotRefFreq (*mc, 0) - want) < 1e-6
                       && std::abs (SelfTestAccess::arcRefFreq (*mc, 0, 1) - want) < 1e-6
                       && std::abs (SelfTestAccess::arcRefFreq (*mc, 1, 1) - want) < 1e-6,
                   "U7h a Ref turn moves the slot and every arc that plays it",
                   "slot " + juce::String (SelfTestAccess::slotRefFreq (*mc, 0), 2)
                       + ", arcs " + juce::String (SelfTestAccess::arcRefFreq (*mc, 0, 1), 2)
                       + " / " + juce::String (SelfTestAccess::arcRefFreq (*mc, 1, 1), 2)
                       + " (wanted " + juce::String (want, 2) + ")");
            check (SelfTestAccess::pieceDirty (*mc),
                   "U7h a Ref turn asks for a save",
                   SelfTestAccess::pieceDirty (*mc) ? juce::String ("dirty")
                                                    : juce::String ("clean"));
            check (SelfTestAccess::undoDepth (*mc) == depth + 1,
                   "U7h one Ref turn is one step on the history",
                   juce::String (depth) + " -> "
                       + juce::String (SelfTestAccess::undoDepth (*mc)));
            check (s != nullptr && s->continuous
                       && mc->modelSnapshotPublishCount () == pubs + 1,
                   "U7h a Ref turn hands the model over without a reload",
                   juce::String (mc->modelSnapshotPublishCount () - pubs)
                       + " publish(es), "
                       + (s == nullptr ? juce::String ("no snapshot")
                             : (s->continuous ? juce::String ("continuous")
                                              : juce::String ("a reload"))));
        }
        {
            // The guard U7g learned: a command closes on the handler's word, not on a
            // comparison (CommandDispatcher.h:83-101), and this handler's `changed` used
            // to mean "the branch ran" - so a tick landing on the Ref the slot already
            // held asked for a reload and, once the mark is in place, would book a
            // labelled step of nothing. The publish count is in the assertion because
            // that is what makes the row discriminate: the old handler published here
            // too. The knob is moved off first and ticked back, because Slider::setValue
            // swallows a set to the value it already holds (juce_Slider.cpp:218-238) - a
            // rig that ticks to the held value never reaches the handler, and the row
            // passes for the wrong reason in both trees.
            SelfTestAccess::document (*mc).markSaved ();
            const int depth = SelfTestAccess::undoDepth (*mc);
            const auto pubs = mc->modelSnapshotPublishCount ();
            const double held = SelfTestAccess::slotRefFreq (*mc, 0);
            SelfTestAccess::setRefKnobSilently (*mc, held + 400.0);
            SelfTestAccess::editRef (*mc, held);
            check (SelfTestAccess::undoDepth (*mc) == depth
                       && ! SelfTestAccess::pieceDirty (*mc)
                       && mc->modelSnapshotPublishCount () == pubs,
                   "U7h a Ref tick on the ref the slot holds is not an edit",
                   juce::String (SelfTestAccess::undoDepth (*mc) - depth)
                       + " step(s), "
                       + juce::String (mc->modelSnapshotPublishCount () - pubs)
                       + " publish(es), "
                       + (SelfTestAccess::pieceDirty (*mc) ? juce::String ("dirty")
                                                           : juce::String ("clean")));
        }
        {
            // One drag, one step - and the undo is read in the same scope because the
            // claim is the pair. The step the drag made is the step that takes the slot
            // and both pages' arcs back, which is the half the old handler could not
            // offer at all: it had no step to take back.
            const int depth = SelfTestAccess::undoDepth (*mc);
            const double was = SelfTestAccess::slotRefFreq (*mc, 0);
            const double step = was > 3000.0 ? -15.0 : 15.0;
            SelfTestAccess::beginRefDrag (*mc);
            for (int i = 1; i <= 6; ++i)
                SelfTestAccess::editRef (*mc, was + step * (double) i);
            SelfTestAccess::endRefDrag (*mc);
            const double dragged = was + step * 6.0;
            check (SelfTestAccess::undoDepth (*mc) == depth + 1
                       && std::abs (SelfTestAccess::slotRefFreq (*mc, 0) - dragged) < 1e-6,
                   "U7h a Ref drag is one step, not one per tick",
                   juce::String (SelfTestAccess::undoDepth (*mc) - depth)
                       + " step(s) for six ticks, slot at "
                       + juce::String (SelfTestAccess::slotRefFreq (*mc, 0), 2) + " (wanted "
                       + juce::String (dragged, 2) + ")");

            const int withDrag = SelfTestAccess::undoDepth (*mc);
            SelfTestAccess::undoPiece (*mc);
            check (SelfTestAccess::undoDepth (*mc) == withDrag - 1
                       && std::abs (SelfTestAccess::slotRefFreq (*mc, 0) - was) < 1e-6
                       && std::abs (SelfTestAccess::arcRefFreq (*mc, 1, 1) - was) < 1e-6,
                   "U7h undoing the Ref drag takes the slot and the far page back",
                   juce::String (dragged, 2) + " -> "
                       + juce::String (SelfTestAccess::slotRefFreq (*mc, 0), 2) + " (wanted "
                       + juce::String (was, 2) + "), other page at "
                       + juce::String (SelfTestAccess::arcRefFreq (*mc, 1, 1), 2));

            // The knob follows the undo. syncRefToSlot already rode refreshBoxes
            // (MainComponentModel.cpp:336), so this passes on the old tree as well - it is
            // a guard for the mark this unit added, not a discriminator: once the Ref signs
            // an edit, a knob left showing a ref the slot does not hold is one click away
            // from writing that stale number back.
            check (std::abs (SelfTestAccess::refKnobValue (*mc)
                                 - SelfTestAccess::slotRefFreq (*mc, 0)) < 1e-6,
                   "U7h the knob reads back the ref the slot holds",
                   juce::String (SelfTestAccess::refKnobValue (*mc), 2) + " vs "
                       + juce::String (SelfTestAccess::slotRefFreq (*mc, 0), 2));
        }
        {
            // The other door the same handler has. On the Live tab it writes only the
            // selected arcs on the page the pen is on, and the score filters its
            // selection by layer - curMode returns the layer (ScoreEditor.cpp:2520-2521)
            // and setSelectedArcs drops an id the layer does not show, which is what
            // gate35's empty selection taught the rows above to check first. setLayer
            // clears the selection, so the layer goes down before the arcs are named.
            SelfTestAccess::setDrawMatMode (*mc, 2);
            SelfTestAccess::setScoreLayer (*mc, 1);
            SelfTestAccess::selectArcs (*mc, { 1 });
            const int n = SelfTestAccess::selectedArcCount (*mc);
            SelfTestAccess::document (*mc).markSaved ();
            const int depth = SelfTestAccess::undoDepth (*mc);
            const double near = SelfTestAccess::arcRefFreq (*mc, 0, 1);
            const double far = SelfTestAccess::arcRefFreq (*mc, 1, 1);
            const double want = near > 3000.0 ? near - 300.0 : near + 300.0;
            SelfTestAccess::editRef (*mc, want);
            check (n == 1
                       && std::abs (SelfTestAccess::arcRefFreq (*mc, 0, 1) - want) < 1e-6
                       && std::abs (SelfTestAccess::arcRefFreq (*mc, 1, 1) - far) < 1e-6
                       && SelfTestAccess::undoDepth (*mc) == depth + 1
                       && SelfTestAccess::pieceDirty (*mc),
                   "U7h the live tab's Ref moves the selected arc and signs it",
                   juce::String (n) + " selected, this page at "
                       + juce::String (SelfTestAccess::arcRefFreq (*mc, 0, 1), 2)
                       + " (wanted " + juce::String (want, 2) + "), other page at "
                       + juce::String (SelfTestAccess::arcRefFreq (*mc, 1, 1), 2) + ", "
                       + juce::String (SelfTestAccess::undoDepth (*mc) - depth)
                       + " step(s)");
        }
    }

    // U7j: can the loader leave the Ref knob showing a number that is not the one its own
    // handler would write? The U7h rows above found the knob at 261.63 over a slot at
    // 661.63 (gate52: `U7h the knob reads back the ref the slot holds [261.63 vs 661.63]`)
    // and this file booked that as a fault of its own: the loader takes the mode out of
    // the score's layer (`drawMatMode = score.getLayer()`, MainComponentPiece.cpp:241),
    // then hard-sets the ref and the knob to the default (:243-244), and the read-back that
    // would put it right is guarded by the very flag it just lost (MainComponentModel.cpp:1953).
    // The booking's reason was that the mode and the layer "come apart through arc
    // selection", because syncControlsToArc sets the flag from the arc (:1899) without
    // moving the layer.
    //
    // These rows stand on the host's own doors - the tab buttons, the score's selection,
    // a real load and a real undo - and they pass, which closes U7j as an argument rather
    // than a fix. The selection is the reason: the score shows a layer's arcs and nothing
    // else (`arcInLayer` is `a.mode == layer`, ScoreEditor.cpp:2498-2499, and
    // setSelectedArcs drops an id the layer does not show, :379-386), so the mode an arc
    // can install is always the layer it was selectable under, which is what the loader
    // then reads back. Where the mode IS the Sample tab, the knob is re-read by the
    // refreshBoxes the loader calls itself (MainComponentPiece.cpp:253 -> :336). Where it
    // is not, a load has cleared the selection (ScoreEditor.cpp:211, through the bind at
    // MainComponentModel.cpp:359) so the handler's other branch has nothing to write, and
    // the number the knob holds belongs to the pen - which the format has nowhere to keep
    // (no drawRef or curRef in the model or in either codec), so 261.63 is the only value
    // the loader could have chosen.
    //
    // The first run of this block (gate60) did not go as written. Two rows asserted that the
    // slot a piece loads takes the Ref of the first arc that plays it, and they came back with
    // the slot on 261.63 - so the M5 promise at PieceCodec.h:265-270 does not reach that piece.
    // The reason is in the loop's own first line: it walks only the slots the reader built from
    // the file's "samples" entries, and a slot the file omits was default-built at :99-104
    // before the loop runs, so `if (s.refFreq > 0.0) continue;` at :274 skips it. A slot the
    // file names without a "ref" does inherit, because SampleCodec.h:144 reads the missing key
    // as 0.0. Named inherits, absent does not - that is a gap in its own right, booked as U7l,
    // and it is not the fault U7j described. The rig below names its slot, so the pairing these
    // rows test does not rest on the half that is missing.
    {
        // The bank entry is named on purpose and carries no Ref. M5's inheritance
        // (PieceCodec.h:272-286) reads a slot that came in with `ref <= 0`, and
        // SampleCodec.h:144 gives a missing key exactly that - but a slot the file does not
        // name at all is never seen by that loop, because :99-104 pre-builds the bank
        // default-built at kDefaultRefFreq. So "named, no Ref" inherits and "absent" does
        // not; the second half is booked as U7l and the rows below stand on the first.
        const juce::String refPiece =
            "{\"master\":1,\"samples\":[{\"id\":1,\"name\":\"U7j material\"}],"
            "\"pages\":[{\"duration\":4,\"nextArcId\":2,\"arcs\":[{\"id\":1,\"mode\":1,"
            "\"sampleId\":1,\"intensity\":1,\"refFreq\":661.63,"
            "\"points\":[{\"t\":0,\"f\":220},{\"t\":4,\"f\":220}]}]}]}";
        auto mc = std::make_unique<MainComponent> (true);
        mc->setSize (1280, 800);
        // Sequenced on purpose. check()'s three arguments have unspecified evaluation order and the
        // first one is what loads the piece, so a detail that re-reads the model can be built against
        // the pre-load state - gate61 printed PASS over [slot 261.63 ... arc 261.63] for a condition
        // that had just measured 661.63 in both places.
        const bool opened = mc->loadFromVar (juce::JSON::parse (refPiece));
        const double openedSlot = SelfTestAccess::slotRefFreq (*mc, 0);
        const double openedArc = SelfTestAccess::arcRefFreq (*mc, 0, 1);
        check (opened && std::abs (openedSlot - 661.63) < 1e-3
                   && std::abs (openedArc - 661.63) < 1e-3,
               "U7j the piece whose material carries a ref of its own opens",
               "slot " + juce::String (openedSlot, 2) + " (wanted 661.63, inherited from the arc), arc "
                   + juce::String (openedArc, 2));

        SelfTestAccess::clickSampleTab (*mc);
        check (SelfTestAccess::drawMatModeOf (*mc) == 1
                   && SelfTestAccess::scoreLayerOf (*mc) == 1
                   && std::abs (SelfTestAccess::refKnobValue (*mc)
                                    - SelfTestAccess::slotRefFreq (*mc, 0)) < 1e-6,
               "U7j the Sample tab is a pairing, and the knob comes up on the slot's ref",
               "mode " + juce::String (SelfTestAccess::drawMatModeOf (*mc)) + ", layer "
                   + juce::String (SelfTestAccess::scoreLayerOf (*mc)) + ", knob "
                   + juce::String (SelfTestAccess::refKnobValue (*mc), 2) + " vs slot "
                   + juce::String (SelfTestAccess::slotRefFreq (*mc, 0), 2));

        {
            // The undo is the round trip the booking named: the loader runs again at the
            // end of it (MainComponentJobs.cpp:344), so this is the same code path the row
            // above took - and the knob has to come back with the slot, not under it. The
            // expectation reads the slot the rig produced rather than a literal, so the row
            // tests the pairing and not the number U7l is about.
            const double restored = SelfTestAccess::slotRefFreq (*mc, 0);
            SelfTestAccess::editRef (*mc, 700.0);
            SelfTestAccess::undoPiece (*mc);
            check (std::abs (restored - 661.63) < 1e-3
                       && std::abs (SelfTestAccess::slotRefFreq (*mc, 0) - restored) < 1e-6
                       && std::abs (SelfTestAccess::refKnobValue (*mc) - restored) < 1e-6,
                   "U7j an undo re-reads the knob from the slot it restored",
                   "slot " + juce::String (SelfTestAccess::slotRefFreq (*mc, 0), 2) + " (wanted "
                       + juce::String (restored, 2) + "), knob "
                       + juce::String (SelfTestAccess::refKnobValue (*mc), 2));
        }

        {
            // The leg the booking rested on. An arc the current layer does not show cannot
            // be selected at all, so syncControlsToArc never sees a mode to move the flag
            // to: the pen stays on the tab the tab strip put it on.
            SelfTestAccess::clickOscTab (*mc);
            SelfTestAccess::selectArcsAndSync (*mc, { 1 });
            const int hidden = SelfTestAccess::selectedArcCount (*mc);
            check (hidden == 0
                       && SelfTestAccess::drawMatModeOf (*mc)
                              == SelfTestAccess::scoreLayerOf (*mc)
                       && SelfTestAccess::scoreLayerOf (*mc) == 0,
                   "U7j an arc the layer does not show cannot move the mode",
                   juce::String (hidden) + " selected, mode "
                       + juce::String (SelfTestAccess::drawMatModeOf (*mc)) + ", layer "
                       + juce::String (SelfTestAccess::scoreLayerOf (*mc)) + " (wanted 0, equal, 0)");

            SelfTestAccess::clickSampleTab (*mc);
            SelfTestAccess::selectArcsAndSync (*mc, { 1 });
            check (SelfTestAccess::selectedArcCount (*mc) == 1
                       && SelfTestAccess::drawMatModeOf (*mc)
                              == SelfTestAccess::scoreLayerOf (*mc),
                   "U7j a selectable arc moves the mode to the layer it is on",
                   juce::String (SelfTestAccess::selectedArcCount (*mc)) + " selected, mode "
                       + juce::String (SelfTestAccess::drawMatModeOf (*mc)) + ", layer "
                       + juce::String (SelfTestAccess::scoreLayerOf (*mc)));
        }

        {
            // A load drops the selection with the page it came from, so the handler's other
            // branch - the one that writes the selected arcs - has no target to write a
            // stale number into.
            SelfTestAccess::selectArcs (*mc, { 1 });
            const int before = SelfTestAccess::selectedArcCount (*mc);
            mc->loadFromVar (juce::JSON::parse (refPiece));
            check (before == 1 && SelfTestAccess::selectedArcCount (*mc) == 0,
                   "U7j a load leaves the knob no selection to retune",
                   juce::String (before) + " selected before, "
                       + juce::String (SelfTestAccess::selectedArcCount (*mc)) + " after");
        }

        {
            // The harm the booking predicted, tested directly: the knob is at the default
            // from the loader, the pen is off the Sample tab, and nothing is selected. One
            // tick has to move the pen and no piece of document state - no slot, no arc, no
            // step, no save prompt.
            SelfTestAccess::clickOscTab (*mc);
            SelfTestAccess::document (*mc).markSaved ();
            const int depth = SelfTestAccess::undoDepth (*mc);
            const double slot = SelfTestAccess::slotRefFreq (*mc, 0);
            const double arc = SelfTestAccess::arcRefFreq (*mc, 0, 1);
            SelfTestAccess::editRef (*mc, 1234.0);
            check (std::abs (SelfTestAccess::slotRefFreq (*mc, 0) - slot) < 1e-9
                       && std::abs (SelfTestAccess::arcRefFreq (*mc, 0, 1) - arc) < 1e-9
                       && SelfTestAccess::undoDepth (*mc) == depth
                       && ! SelfTestAccess::pieceDirty (*mc),
                   "U7j off the Sample tab a knob tick moves the pen and nothing else",
                   "slot " + juce::String (SelfTestAccess::slotRefFreq (*mc, 0), 2) + " was "
                       + juce::String (slot, 2) + ", arc "
                       + juce::String (SelfTestAccess::arcRefFreq (*mc, 0, 1), 2) + " was "
                       + juce::String (arc, 2) + ", "
                       + juce::String (SelfTestAccess::undoDepth (*mc) - depth) + " step(s), "
                       + (SelfTestAccess::pieceDirty (*mc) ? juce::String ("dirty")
                                                           : juce::String ("clean")));
        }
    }

    // U7k: does an apply that wrote nothing still sign the undo list? Two handlers count
    // their own outcomes and then mark without reading the count - setModOnSelection
    // (MainComponentControls.cpp:2355) and runGenerator (MainComponentModel.cpp:2118) - and
    // markModelChanged() IS document.reportChange() (MainComponent.h:244-247), the only
    // thing that sets the dispatcher's changed_ flag (CommandDispatcher.h:147-162).
    // endCommand() books the labelled step and moves the revision only when changed_ is set
    // (:83-101), so the unconditional mark is the whole fault: a fully refused apply leaves
    // "Modulating arc" on the history and asks the document to be saved, and the undo the
    // user presses next takes back a change that never happened.
    //
    // The booking's own mechanism was wrong in one place and it is measured here rather than
    // argued: it said the close books the step, so a guarded mark still signs and the guarded
    // sibling at MainComponentModel.cpp:2392-2397 leaves a step behind. endCommand() commits
    // only on changed_, and that sibling's added == 0 leg is unreachable except at the
    // 4000-arc page cap, because the sidebar returns before beginEdit when it holds no
    // preview (:2340-2348). Nothing needs changing there.
    {
        const juce::String modPiece =
            "{\"master\":1,\"pages\":[{\"duration\":4,\"nextArcId\":3,\"arcs\":["
            "{\"id\":1,\"mode\":0,\"intensity\":1,\"points\":[{\"t\":0,\"f\":220},"
            "{\"t\":2,\"f\":220}]},"
            "{\"id\":2,\"mode\":0,\"intensity\":1,\"points\":[{\"t\":2,\"f\":330},"
            "{\"t\":4,\"f\":330}]}]}]}";
        auto mc = std::make_unique<MainComponent> (true);
        mc->setSize (1280, 800);
        const bool opened = mc->loadFromVar (juce::JSON::parse (modPiece));
        SelfTestAccess::clickOscTab (*mc);
        SelfTestAccess::selectArcsAndSync (*mc, { 1 });
        const int arcs = SelfTestAccess::pageArcCount (*mc, 0);
        const int sel = SelfTestAccess::selectedArcCount (*mc);
        check (opened && arcs == 2 && sel == 1, "U7k the two-arc rig opens with one arc selected",
               juce::String (arcs) + " arc(s) on the page, " + juce::String (sel) + " selected");

        // The control row. The handler can sign, so the rows that say it did not are measuring
        // a guard and not a door that never fires. target 1 is the amplitude target and depth
        // 0.4 an in-range depth; ModulationControls.h:145-176 owns both domains.
        SelfTestAccess::document (*mc).markSaved();
        const int d0 = SelfTestAccess::undoDepth (*mc);
        const auto r0 = SelfTestAccess::documentRevision (*mc);
        const int p0 = SelfTestAccess::snapshotPublisher (*mc).publishCount();
        const juce::String b0 = juce::JSON::toString (mc->pieceToVar(), false);
        SelfTestAccess::modApply (*mc, 2, 1, 0.4);
        const int d1 = SelfTestAccess::undoDepth (*mc);
        const auto r1 = SelfTestAccess::documentRevision (*mc);
        const int p1 = SelfTestAccess::snapshotPublisher (*mc).publishCount();
        const juce::String b1 = juce::JSON::toString (mc->pieceToVar(), false);
        check (d1 == d0 + 1 && r1 != r0 && p1 > p0 && b1 != b0 && SelfTestAccess::pieceDirty (*mc),
               "U7k an apply that writes signs one step and publishes",
               juce::String (d1 - d0) + " step(s), " + juce::String (p1 - p0) + " publication(s), "
                   + (b1 == b0 ? "bytes equal" : "bytes moved") + ", "
                   + (SelfTestAccess::pieceDirty (*mc) ? "dirty" : "clean"));

        // The refused apply: the arc named as its own modulator is turned down at :2347, so
        // applied stays 0 and no arc is written. Nothing may move, and the line the user gets
        // has to stay - the booking asked for the message, not for silence.
        SelfTestAccess::document (*mc).markSaved();
        const int d2 = SelfTestAccess::undoDepth (*mc);
        const auto r2 = SelfTestAccess::documentRevision (*mc);
        const int p2 = SelfTestAccess::snapshotPublisher (*mc).publishCount();
        const juce::String b2 = juce::JSON::toString (mc->pieceToVar(), false);
        SelfTestAccess::modApply (*mc, 1, 1, 0.4);
        const int d3 = SelfTestAccess::undoDepth (*mc);
        const auto r3 = SelfTestAccess::documentRevision (*mc);
        const int p3 = SelfTestAccess::snapshotPublisher (*mc).publishCount();
        const juce::String b3 = juce::JSON::toString (mc->pieceToVar(), false);
        const juce::String refused = SelfTestAccess::flashMessage (*mc);
        check (d3 == d2 && r3 == r2 && p3 == p2 && b3 == b2 && refused.contains ("loop back"),
               "U7k an apply every selected arc refuses signs nothing and keeps its line",
               juce::String (d3 - d2) + " step(s), " + juce::String (p3 - p2) + " publication(s), "
                   + (b3 == b2 ? "bytes equal" : "bytes moved") + ", flash [" + refused + "]");

        // The half a counter does not reach: an apply that writes the numbers the arc already
        // carries changes nothing, yet counted as applied. The values have to be compared, the
        // way the three sites that already do it do (MainComponentControls.cpp:2190, :2819,
        // :2856). Same triple as the control row above, on the arc that now holds it.
        SelfTestAccess::document (*mc).markSaved();
        const int d4 = SelfTestAccess::undoDepth (*mc);
        const auto r4 = SelfTestAccess::documentRevision (*mc);
        const juce::String b4 = juce::JSON::toString (mc->pieceToVar(), false);
        SelfTestAccess::modApply (*mc, 2, 1, 0.4);
        const int d5 = SelfTestAccess::undoDepth (*mc);
        const auto r5 = SelfTestAccess::documentRevision (*mc);
        const juce::String b5 = juce::JSON::toString (mc->pieceToVar(), false);
        check (d5 == d4 && r5 == r4 && b5 == b4 && ! SelfTestAccess::pieceDirty (*mc),
               "U7k re-applying the modulator an arc already holds signs nothing",
               juce::String (d5 - d4) + " step(s), " + (r5 == r4 ? "revision held" : "revision moved")
                   + ", " + (b5 == b4 ? "bytes equal" : "bytes moved") + ", "
                   + (SelfTestAccess::pieceDirty (*mc) ? juce::String ("dirty") : juce::String ("clean")));

        // The generator's empty run, reached the way a user reaches it: runGenerator sets
        // gp.t1 to 0.92 * the page's duration (MainComponentModel.cpp:2071) and gen::usable
        // wants a span of 0.2 s (Generators.h:32), so a 5 ms page produces no arcs at all. The
        // handler composes "Generator produced no arcs" one line after marking (:2118, :2121).
        SelfTestAccess::editPageDuration (*mc, upic::kMinPageSeconds);
        SelfTestAccess::document (*mc).markSaved();
        const int a0 = SelfTestAccess::pageArcCount (*mc, 0);
        const int d6 = SelfTestAccess::undoDepth (*mc);
        const auto r6 = SelfTestAccess::documentRevision (*mc);
        const int p4 = SelfTestAccess::snapshotPublisher (*mc).publishCount();
        const juce::String b6 = juce::JSON::toString (mc->pieceToVar(), false);
        SelfTestAccess::runGenerator (*mc, 0);
        const int a1 = SelfTestAccess::pageArcCount (*mc, 0);
        const int d7 = SelfTestAccess::undoDepth (*mc);
        const auto r7 = SelfTestAccess::documentRevision (*mc);
        const int p5 = SelfTestAccess::snapshotPublisher (*mc).publishCount();
        const juce::String b7 = juce::JSON::toString (mc->pieceToVar(), false);
        check (a1 == a0 && d7 == d6 && r7 == r6 && p5 == p4 && b7 == b6,
               "U7k a generator that yields no arcs signs nothing",
               juce::String (a1) + " arc(s), was " + juce::String (a0) + ", " + juce::String (d7 - d6)
                   + " step(s), " + juce::String (p5 - p4) + " publication(s), "
                   + (b7 == b6 ? "bytes equal" : "bytes moved"));

        // And the other side of it: a page long enough to generate on still signs exactly one
        // step, so the row above cannot be passing because nothing is ever written.
        SelfTestAccess::editPageDuration (*mc, 6.0);
        SelfTestAccess::document (*mc).markSaved();
        const int a2 = SelfTestAccess::pageArcCount (*mc, 0);
        const int d8 = SelfTestAccess::undoDepth (*mc);
        const juce::String b8 = juce::JSON::toString (mc->pieceToVar(), false);
        SelfTestAccess::runGenerator (*mc, 0);
        const int a3 = SelfTestAccess::pageArcCount (*mc, 0);
        const int d9 = SelfTestAccess::undoDepth (*mc);
        const juce::String b9 = juce::JSON::toString (mc->pieceToVar(), false);
        check (a3 > a2 && d9 == d8 + 1 && b9 != b8, "U7k a generator that yields arcs signs one step",
               juce::String (a3 - a2) + " arc(s) added, " + juce::String (d9 - d8) + " step(s)");

        // U9i: the action's seed is a number the app owns rather than the clock. Two runs on
        // the same page, the first taken back, must give the same arcs - which is the whole
        // point of a generated page: it can be reproduced. It could not be before, and the
        // suite showed it without meaning to: gate7p's two shapes read 5 and 4 arcs for the
        // row above from the same code, because each press rolled a different number.
        {
            auto signature = [] (MainComponent& m)
            {
                juce::String s;
                for (const auto& a : HostTestAccess::page (m, 0).arcs)
                {
                    s << a.mode << ":";
                    for (const auto& pt : a.points) s << pt.t << "/" << pt.freq << ";";
                    s << "|";
                }
                return s;
            };
            const juce::String was = signature (*mc);
            SelfTestAccess::runGenerator (*mc, 0);
            const juce::String first = signature (*mc);
            const int firstCount = SelfTestAccess::pageArcCount (*mc, 0);
            SelfTestAccess::undoPiece (*mc);
            const juce::String rolledBack = signature (*mc);
            SelfTestAccess::runGenerator (*mc, 0);
            const juce::String again = signature (*mc);
            const int repeatCount = SelfTestAccess::pageArcCount (*mc, 0);
            check (first != was && rolledBack == was && first == again
                       && repeatCount == firstCount,
                   "U9i the generator's answer repeats when its seed does",
                   juce::String (firstCount) + " arc(s) on the page, "
                       + (rolledBack == was ? juce::String ("undo restored it") : juce::String ("undo left it changed"))
                       + ", " + (first == again ? juce::String ("the repeat matched") : juce::String ("the repeat differed")));
            SelfTestAccess::undoPiece (*mc);
        }

#if GUERRERO_INTEGRATION
        // The two paths are now one answer. Opened on its defaults the panel previews the shape
        // the toolbar action inserts on the same page, because both start from Generators.h's
        // seed rather than one from a field and one from the clock. Reset ends with a
        // notification, so the ghost is rebuilt from the defaults and not from the fields the
        // panel happened to hold before.
        {
            auto& sb = HostTestAccess::generatorSidebar (*mc);
            SelfTestAccess::showGeneratorSidebar (*mc, 0);
            sb.pressResetForTest();          // the defaults: seed, t0, t1 = 0.92 * the page, f0, f1
            const auto preview = SelfTestAccess::generatorPreviewArcs (*mc);
            SelfTestAccess::closeGeneratorSidebar (*mc);

            const int beforeN = SelfTestAccess::pageArcCount (*mc, 0);
            SelfTestAccess::runGenerator (*mc, 0);
            const auto& pageArcs = HostTestAccess::page (*mc, 0).arcs;
            auto near = [] (double x, double y)
            { const double d = x - y; return d > -1e-6 && d < 1e-6; };

            bool same = ! preview.empty () && (int) pageArcs.size () == beforeN + (int) preview.size ();
            juce::String why = same ? juce::String () : juce::String ("count differs");
            for (size_t i = 0; same && i < preview.size (); ++i)
            {
                const auto& p = preview[i];
                const auto& a = pageArcs[(size_t) beforeN + i];
                // The shape only. A preview arc is bare and an inserted arc carries the page's
                // voice stamp - material, wave, intensity - which is the insert's own work and
                // depends on which tab is lit, so it says nothing about the seed.
                if (a.points.size () != p.points.size ())
                { same = false; why = "arc " + juce::String ((int) i) + " is not the shape it previewed"; break; }
                for (size_t k = 0; k < p.points.size (); ++k)
                    if (! near (a.points[k].t, p.points[k].t) || ! near (a.points[k].freq, p.points[k].freq))
                    { same = false; why = "arc " + juce::String ((int) i) + " point " + juce::String ((int) k)
                                              + " moved between preview and insert"; break; }
            }
            check (same, "U9i the panel's opening seed previews the shape the action inserts",
                   why.isNotEmpty () ? why
                       : juce::String ((int) preview.size ()) + " previewed, "
                           + juce::String ((int) pageArcs.size () - beforeN) + " inserted");
            SelfTestAccess::undoPiece (*mc);
        }
#endif
    }
}
