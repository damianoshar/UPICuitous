#pragma once
#include <JuceHeader.h>
#include <array>
#include <algorithm>
#include <cmath>
#include <limits>

namespace upic
{
    // One leader per multicast group. Timestamps use wrapping milliseconds
    // since boot. Only elapsed intervals shorter than half the range are used.
    class NetworkSync
    {
    public:
        enum class Role { off, leader, follower };
        enum class Event { idle, start, seek, stop, lost };
        struct Action { Event event = Event::idle; double position = 0; };
        using Tick = std::uint32_t;
        using Packet = juce::OSCMessage;
        using Send = std::function<void (const Packet&)>;

        Role role() const { return mode; }
        bool pendingStart() const { return pending.event == Event::start; }
        bool locked() const { return samples >= 3; }
        double rateFactor() const { return correction; }
        int clockOffset() const { return offset; }

        void arm (Role next, int id)
        {
            *this = NetworkSync {};
            mode = next;
            local = id;
            if (next == Role::leader) session = id;
        }

        void play (Tick now, double position, const Send& send)
        {
            if (mode != Role::leader || pendingStart()) return;
            pending = { Event::start, position };
            deadline = now + lead;
            announce (now, true, position, send);
        }

        void stop (Tick now, double position, const Send& send)
        {
            pending = {};
            correction = 1;
            if (mode == Role::leader) announce (now, false, position, send);
        }

        void seek (Tick now, double position, bool playing, const Send& send)
        {
            if (mode != Role::leader) return;
            if (pendingStart()) pending.position = position;
            else seekNumber = seekNumber == std::numeric_limits<int>::max() ? 1 : seekNumber + 1;
            announce (now, playing, position, send);
        }

        Action tick (Tick now, bool playing, double position, const Send& send)
        {
            if (mode == Role::off) return {};
            if (mode == Role::leader)
            {
                if (! sent || now - sentAt >= (pendingStart() ? 40u : 250u))
                    announce (now, playing, position, send);
            }
            else
            {
                if (session && now - lastHeard > 1500)
                {
                    arm (Role::off, 0);
                    return { Event::lost };
                }
                if (! pingSent || now - pingAt >= (locked() ? 1000u : 60u))
                {
                    pingAt = now;
                    pingSent = waiting = true;
                    send (Packet (ping, local, (int) now));
                }
            }

            if (pending.event == Event::idle || delta (now, deadline) < 0) return {};
            auto result = pending;
            pending = {};
            if (result.event == Event::start && playing) return {};
            if (result.event == Event::start || (result.event == Event::seek && playing))
                result.position += delta (now, deadline) / 1000.0;
            return result;
        }

        void receive (const Packet& message, Tick now, bool playing, double position, const Send& send)
        {
            if (mode == Role::off) return;
            const auto address = message.getAddressPattern().toString();
            if (mode == Role::leader)
            {
                if (address == ping && integers (message, 2))
                    send (Packet (pong, session, message[0].getInt32(), message[1].getInt32(), (int) now));
                return;
            }
            if (address == pong)
            {
                if (! waiting || ! integers (message, 4) || message[1].getInt32() != local
                    || (Tick) message[2].getInt32() != pingAt || now - pingAt > 250
                    || ! accept (message[0].getInt32())) return;
                waiting = false;
                offsets[cursor++ % offsets.size()] = delta ((Tick) message[3].getInt32(), pingAt + (now - pingAt) / 2);
                samples = std::min (samples + 1, (int) offsets.size());
                auto sorted = offsets;
                std::sort (sorted.begin(), sorted.begin() + samples);
                offset = sorted[(size_t) samples / 2];
                if (! received) lastHeard = now;
                return;
            }
            if ((address != playPath && address != stopPath && address != seekPath)
                || ! locked() || message.size() != 6 || ! message[5].isFloat32()) return;
            for (int i = 0; i < 5; ++i) if (! message[i].isInt32()) return;
            const Tick seq = (Tick) message[1].getInt32();
            const auto when = (Tick) message[2].getInt32() - (Tick) offset;
            const auto age = delta (now, when);
            const auto at = message[5].getFloat32();
            const int running = message[4].getInt32();
            if (message[0].getInt32() != session || (received && delta (seq, lastSequence) <= 0)
                || age < -500 || age > 1000 || ! std::isfinite (at) || at < 0
                || (running != 0 && running != 1)
                || (address == playPath && ! running) || (address == stopPath && running)) return;
            const int seekId = message[3].getInt32();
            const bool jump = received && seekNumber != seekId;
            const bool first = ! received;
            received = true;
            lastSequence = seq;
            seekNumber = seekId;
            lastHeard = now;
            correction = 1;
            if (! running)
            {
                // Several packets can arrive between message-thread ticks.
                // Keep a queued seek through a repeated stopped heartbeat.
                const bool reposition = jump || first || pending.event == Event::seek;
                pending = { playing ? Event::stop : (reposition ? Event::seek : Event::idle), at };
                deadline = now;
            }
            else if (! playing)
            {
                pending = { Event::start, at };
                deadline = when;
            }
            else if (jump || first)
            {
                pending = { Event::seek, at + age / 1000.0 };
                deadline = now;
            }
            else
            {
                // Correct drift without stepping an already running clock.
                const double error = at + age / 1000.0 - position;
                correction += juce::jlimit (-0.000025, 0.000025, error * 0.002);
            }
        }

    private:
        static constexpr auto ping = "/upic/transport/ping";
        static constexpr auto pong = "/upic/transport/echo";
        static constexpr auto playPath = "/upic/transport/play";
        static constexpr auto stopPath = "/upic/transport/stop";
        static constexpr auto seekPath = "/upic/transport/seek";
        static constexpr Tick lead = 150;
        static int delta (Tick a, Tick b) { return (std::int32_t) (a - b); }
        static bool integers (const Packet& m, int count)
        {
            if (m.size() != count) return false;
            for (int i = 0; i < count; ++i) if (! m[i].isInt32()) return false;
            return true;
        }

        bool accept (int id)
        {
            if (id <= 0 || (session && session != id)) return false;
            session = id;
            return true;
        }

        void announce (Tick now, bool playing, double position, const Send& send)
        {
            const bool scheduled = pendingStart();
            const bool running = playing || scheduled;
            const auto path = seekNumber != sentSeek ? seekPath : running ? playPath : stopPath;
            sentSeek = seekNumber;
            sent = true;
            sentAt = now;
            send (Packet (path, session, (int) ++sequence, (int) (scheduled ? deadline : now),
                          seekNumber, (int) running, (float) (scheduled ? pending.position : position)));
        }

        Role mode = Role::off;
        Action pending;
        int local = 0, session = 0, seekNumber = 0, sentSeek = 0, samples = 0, offset = 0;
        Tick deadline = 0, pingAt = 0, sentAt = 0, lastHeard = 0, sequence = 0, lastSequence = 0;
        bool sent = false, received = false, waiting = false, pingSent = false;
        std::array<int, 7> offsets {};
        size_t cursor = 0;
        double correction = 1;
    };
}
