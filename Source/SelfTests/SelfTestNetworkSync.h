#pragma once
#include "../NetworkSync.h"
#include "../OscScrubReceiver.h"
#include <limits>
#include "SelfTest.h"
#include <optional>

namespace upic
{
    inline void checkNetworkSync (SelfTest& suite)
    {
        using Sync = NetworkSync;
        using Event = Sync::Event;
        using Role = Sync::Role;
        using Tick = Sync::Tick;
        using Packet = Sync::Packet;
        Sync leader, follower;
        leader.arm (Role::leader, 47);
        follower.arm (Role::follower, 79);
        std::vector<Packet> sent, replies;
        const auto transmit = [&] (const Packet& p) { sent.push_back (p); };
        const auto reply = [&] (const Packet& p) { replies.push_back (p); };
        const auto discard = [] (const Packet&) {};
        constexpr Tick skew = 440;
        const auto align = [&] (Sync& receiver, Tick base)
        {
            for (Tick i = 0; i < 3; ++i)
            {
                const Tick now = base + 100 * i;
                receiver.tick (now, false, 0, reply);
                leader.receive (replies.back(), now + skew + (i == 1 ? 30u : 4u), false, 0, reply);
                receiver.receive (replies.back(), now + (i == 1 ? 32u : 8u), false, 0, discard);
            }
        };
        align (follower, 100);
        suite.check (follower.locked() && follower.clockOffset() == (int) skew,
                     "F10 median clock rejects asymmetric jitter");

        leader.play (1000 + skew, 2, transmit);
        leader.tick (1050 + skew, false, 2, transmit);
        // Drive the same message-loop entry points used by the standalone
        // receiver. Keep a separate clock so this test never opens a port.
        struct RouteProbe final : OscScrubReceiver::Listener
        {
            Sync target;
            int scrubCount = 0;
            double scrubPosition = 0;
            void oscScrubReceived (double value) override
            {
                ++scrubCount;
                scrubPosition = value;
            }
            void networkTransportReceived (const Packet& p) override
            {
                target.receive (p, 1054, false, 0, [] (const Packet&) {});
            }
        } probe;
        probe.target = follower;
        OscScrubReceiver input (probe);
        input.oscMessageReceived (Packet ("/upic/scrub", 0.25f));
        input.oscMessageReceived (Packet ("/upic/transport/play", 47, 100, 1590, 0, 1));
        input.oscMessageReceived (Packet ("/upic/transport/play", 47, 101, 1590, 0, 1, 2));
        input.oscMessageReceived (Packet ("/upic/transport/play", 47, 102, 1590, 0, 1,
                                          std::numeric_limits<float>::quiet_NaN()));
        input.oscMessageReceived (Packet ("/upic/transport/play", 48, 103, 1590, 0, 1, 9.0f));
        suite.check (! probe.target.pendingStart() && probe.scrubCount == 1
                     && std::abs (probe.scrubPosition - 0.25) < 0.001,
                     "F10 the receiver isolates scrub from malformed and foreign Play packets");

        juce::OSCBundle nested, batch;
        nested.addElement (sent.back());
        batch.addElement (Packet ("/upic/scrub/pos", 127));
        batch.addElement (nested);
        input.oscBundleReceived (batch);
        const auto routed = probe.target.tick (1150, false, 0, discard);
        suite.check (probe.scrubCount == 2 && std::abs (probe.scrubPosition - 1) < 0.001
                     && routed.event == Event::start && std::abs (routed.position - 2) < 0.001,
                     "F10 a nested bundle routes a valid Play after rejected higher sequences");

        // Drop the first announcement. The repeated deadline must not move.
        follower.receive (sent.back(), 1054, false, 0, discard);
        suite.check (follower.tick (1149, false, 0, discard).event == Event::idle
                     && leader.tick (1149 + skew, false, 2, transmit).event == Event::idle,
                     "F10 both clocks wait for the deadline");
        auto a = follower.tick (1150, false, 0, discard);
        auto b = leader.tick (1150 + skew, false, 2, transmit);
        suite.check (a.event == Event::start && b.event == Event::start
                     && std::abs (a.position - b.position) < 0.001 && std::abs (a.position - 2) < 0.001,
                     "F10 both clocks start together after a lost packet");

        Sync late;
        late.arm (Role::follower, 101);
        align (late, 1200);
        leader.tick (1500 + skew, true, 2.35, transmit);
        late.receive (sent.back(), 1510, false, 0, discard);
        auto joined = late.tick (1512, false, 0, discard);
        suite.check (joined.event == Event::start && std::abs (joined.position - 2.362) < 0.001,
                     "F10 a late join includes elapsed network time");
        follower.receive (sent.back(), 1510, true, 2.30, discard);
        suite.check (follower.tick (1512, true, 2.30, discard).event == Event::idle
                     && follower.rateFactor() > 1 && follower.rateFactor() <= 1.000025,
                     "F10 drift changes rate without a second Play");
        leader.seek (1600 + skew, 8, true, transmit);
        follower.receive (sent.back(), 1610, true, 2.46, discard);
        auto moved = follower.tick (1610, true, 2.46, discard);
        suite.check (moved.event == Event::seek && std::abs (moved.position - 8.01) < 0.001,
                     "F10 a seek changes position during playback");
        leader.stop (1700 + skew, 8.1, transmit);
        follower.receive (sent.back(), 1702, true, 8.1, discard);
        follower.receive (sent.front(), 1703, true, 8.1, discard);
        suite.check (follower.tick (1704, true, 8.1, discard).event == Event::stop,
                     "F10 an old Play cannot undo a Stop");
        suite.check (late.tick (3200, true, 4, discard).event == Event::lost && late.role() == Role::off,
                     "F10 a missing leader disarms the follower");

        leader.seek (1800 + skew, 9, false, transmit);
        follower.receive (sent.back(), 1805, false, 8.1, discard);
        leader.tick (2050 + skew, false, 9, transmit);
        follower.receive (sent.back(), 2055, false, 8.1, discard);
        auto paused = follower.tick (2060, false, 8.1, discard);
        suite.check (paused.event == Event::seek && std::abs (paused.position - 9) < 0.001
                     && follower.tick (2070, false, 9, discard).event == Event::idle,
                     "F10 a heartbeat preserves a queued paused seek exactly once");
        leader.seek (2100 + skew, 10, true, transmit);
        follower.receive (sent.back(), 2110, true, 9, discard);
        auto delayed = follower.tick (2150, true, 9, discard);
        suite.check (delayed.event == Event::seek && std::abs (delayed.position - 10.05) < 0.001,
                     "F10 a running seek includes time waiting for the UI tick");

        // Real UDP round trip. Keep timing assertions in the deterministic
        // checks above so OS scheduling does not set the tolerance.
        struct Inbox final : juce::OSCReceiver::Listener<juce::OSCReceiver::RealtimeCallback>
        {
            juce::DatagramSocket socket;
            juce::WaitableEvent arrived;
            juce::CriticalSection lock;
            std::optional<Packet> packet;
            juce::OSCReceiver receiver;
            bool open()
            {
                receiver.addListener (this);
                return socket.bindToPort (0, "127.0.0.1") && receiver.connectToSocket (socket);
            }
            void oscMessageReceived (const Packet& p) override
            {
                const juce::ScopedLock guard (lock);
                packet = p;
                arrived.signal();
            }
            bool deliver (Sync& target, Tick now, bool playing, const Sync::Send& send)
            {
                if (! arrived.wait (1500)) return false;
                const juce::ScopedLock guard (lock);
                target.receive (*packet, now, playing, 0, send);
                return true;
            }
        } fromLeader, fromFollower;
        juce::OSCSender leaderOut, followerOut;
        const auto forward = [&] (const Packet& p) { leaderOut.send (p); };
        const auto backward = [&] (const Packet& p) { followerOut.send (p); };
        bool connected = fromLeader.open() && fromFollower.open()
            && leaderOut.connect ("127.0.0.1", fromLeader.socket.getBoundPort())
            && followerOut.connect ("127.0.0.1", fromFollower.socket.getBoundPort());
        follower.arm (Role::follower, 79);
        leader.arm (Role::leader, 47);
        for (Tick now = 100; connected && now <= 300; now += 100)
        {
            follower.tick (now, false, 0, backward);
            connected = fromFollower.deliver (leader, now + 5, false, forward)
                        && fromLeader.deliver (follower, now + 10, false, discard);
        }
        if (connected)
        {
            leader.play (500, 7, forward);
            connected = fromLeader.deliver (follower, 505, false, discard)
                && follower.tick (650, false, 0, discard).event == Event::start
                && leader.tick (650, false, 0, discard).event == Event::start;
            leader.stop (900, 7.25, forward);
            connected = connected && fromLeader.deliver (follower, 905, true, discard)
                        && follower.tick (905, true, 7.25, discard).event == Event::stop;
        }
        suite.check (connected, "F10 two UDP endpoints exchange ping, echo, Play and Stop");
    }
}
