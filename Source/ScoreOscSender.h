#pragma once
#include <JuceHeader.h>
#include <limits>
#include "ScoreControl.h"

namespace upic::scoreOsc
{
    class Sender final : private juce::Thread
    {
    public:
        Sender() : Thread ("UPIC score OSC") {}
        ~Sender() override { close(); }

        bool active() const { return generation.load() != 0; }

        bool open (int destination = port)
        {
            if (active()) return true;
            if (! socket.connect ("127.0.0.1", destination)) return false;
            if (! startThread()) { socket.disconnect(); return false; }
            generation.store (++serial);
            return true;
        }

        void close()
        {
            generation.store (0);
            stopThread (-1);
            socket.disconnect();
        }

        Block* begin (int page, double pos, double bpm, double rate, double sr, int samples)
        {
            const auto token = generation.load();
            if (! token) return nullptr;
            if (producerToken != token) { block.untilNext = 0; producerToken = token; }
            block.begin (page, pos, bpm, rate, sr, samples);
            playing = true;
            return block.size ? &block : nullptr;
        }

        void publish()
        {
            for (int i = 0; i < block.size; ++i)
                enqueue (block.frames[(size_t) i]);
        }

        void stopped()
        {
            if (! playing) return;
            block.untilNext = 0;
            if (! active() || enqueue (Frame {})) playing = false;
        }

    private:
        struct Entry { unsigned token; Frame frame; };
        std::unique_ptr<Entry[]> queue { new Entry[33] };
        juce::AbstractFifo fifo { 33 };
        Block block;
        std::atomic<unsigned> generation { 0 };
        unsigned serial = 0, producerToken = 0;
        bool playing = false;
        juce::OSCSender socket;
        Frame previous;
        int sequence = 0;
        juce::int64 nextTime = 0;

        bool enqueue (const Frame& f)
        {
            auto slot = fifo.write (1);
            if (! slot.blockSize1) return false;
            queue[(size_t) slot.startIndex1] = { producerToken, f };
            return true;
        }

        void sendFrame (const Frame& f)
        {
            const auto now = juce::Time::currentTimeMillis();
            nextTime = f.playing ? juce::jlimit (now + 5, now + 320, nextTime + periodMs) : now + 5;
            juce::OSCBundle packet { juce::OSCTimeTag (juce::Time (nextTime)) };
            sequence = sequence == std::numeric_limits<int>::max() ? 1 : sequence + 1;
            packet.addElement (juce::OSCMessage (transport, sequence, (int) f.playing,
                                                 f.page, (float) f.position, f.bpm));
            for (int i = 0; i < previous.count; ++i)
            {
                const auto& old = previous.voices[(size_t) i];
                if (previous.page == f.page && std::any_of (f.voices.begin(), f.voices.begin() + f.count,
                    [&old] (const Voice& v) { return old.id == v.id; })) continue;
                packet.addElement (juce::OSCMessage (arc, old.id, old.hz, 0, 0.0f));
            }
            for (int i = 0; i < f.count; ++i)
            {
                const auto& v = f.voices[(size_t) i];
                packet.addElement (juce::OSCMessage (arc, v.id, v.hz, 1, v.env));
            }
            socket.send (packet);
            previous = f;
        }

        void run() override
        {
            double last = 0;
            while (! threadShouldExit())
            {
                if (fifo.getNumReady() > 0)
                {
                    auto slot = fifo.read (1);
                    const auto& item = queue[(size_t) slot.startIndex1];
                    if (item.token == generation.load())
                    {
                        sendFrame (item.frame);
                        last = juce::Time::getMillisecondCounterHiRes();
                    }
                }
                else
                {
                    if (previous.playing && juce::Time::getMillisecondCounterHiRes() - last > timeoutMs)
                        sendFrame (Frame {});
                    wait (1);
                }
            }
            if (previous.playing) sendFrame (Frame {});
        }
    };
}
