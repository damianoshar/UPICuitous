#include <JuceHeader.h>
#include "../MainComponent.h"
#include "SelfTest.h"
#include "SelfTestAccess.h"
#include "../ModelSnapshot.h"
#include "../SnapshotPublisher.h"
#include "../ScoreEditor.h"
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
            const double freqBefore = mc->pageForTest().arcs.front().points.front().freq;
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
                       && snap->pages[pageIndex].arcs.front().points.front().freq != freqBefore,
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
            const double freqBefore = mc->pageForTest().arcs.front().points.front().freq;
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
                       && snap->pages[pageIndex].arcs.front().points.front().freq != freqBefore,
                   "L2 the release snapshot carries the moved arc and is continuous");

            const float releasedTail = renderPeak (*mc, 2048, true);
            check (releasedTail > 0.0005f,
                   "L2 the voice returns after the muted drag",
                   juce::String (releasedTail, 5) + " tail peak");
        }
    }
}
