#pragma once
#include "../ScoreOscSender.h"
#include "../UpicEngine.h"
#include "SelfTest.h"

namespace upic::scoreOsc
{
    inline void checkWire (SelfTest& suite)
    {
        struct Probe : juce::OSCReceiver::Listener<juce::OSCReceiver::RealtimeCallback>
        {
            juce::WaitableEvent on, off;
            void oscMessageReceived (const juce::OSCMessage&) override {}
            void oscBundleReceived (const juce::OSCBundle& bundle) override
            {
                if (bundle.size() != 2 || bundle.getTimeTag().isImmediately()
                    || ! bundle[0].isMessage() || ! bundle[1].isMessage()) return;
                const auto& clock = bundle[0].getMessage();
                const auto& note = bundle[1].getMessage();
                if (clock.getAddressPattern().toString() != transport || clock.size() != 5
                    || note.getAddressPattern().toString() != arc || note.size() != 4
                    || note[0].getInt32() != 47 || std::abs (note[1].getFloat32() - 440.f) > 0.1f) return;
                if (clock[1].getInt32() == 1 && clock[2].getInt32() == 3
                    && std::abs (clock[4].getFloat32() - 98.f) < 0.01f
                    && note[2].getInt32() == 1 && note[3].getFloat32() > 0.99f) on.signal();
                if (! clock[1].getInt32() && ! note[2].getInt32()) off.signal();
            }
        } probe;

        juce::DatagramSocket socket;
        juce::OSCReceiver receiver;
        receiver.addListener (&probe);
        auto sender = std::make_unique<Sender>();
        suite.check (! sender->begin (0, 0, 120, 1, 48000, 256), "M11 score OSC defaults off");
        const bool ok = socket.bindToPort (0, "127.0.0.1") && receiver.connectToSocket (socket)
                        && sender->open (socket.getBoundPort());
        suite.check (ok, "M11 local UDP endpoint opens");
        if (! ok) return;

        auto engine = std::make_unique<UpicEngine>();
        engine->prepare (48000, 1024);
        Page page;
        Arc voice;
        voice.id = 47;
        voice.points = { {0, 440}, {1, 440} };
        page.arcs.push_back (voice);
        voice.muted = true;
        voice.id = 48;
        page.arcs.push_back (voice);
        float l[1024] {}, r[1024] {};
        auto* frames = sender->begin (3, 0.5, 98, -1, 48000, 1024);
        engine->render (page, 0.5, {}, {}, {}, l, r, 1024, 1, -1, false,
                        nullptr, nullptr, nullptr, nullptr, nullptr, 0, frames);
        suite.check (frames && frames->size == 3 && frames->frames[1].count == 1
                     && std::abs (frames->frames[2].position - 0.48) < 1e-8,
                     "M11 reverse transport samples unmuted arcs at 100 Hz");
        sender->publish();
        suite.check (probe.on.wait (2000), "M11 UDP bundle carries target Hz, gate, envelope and transport");
        sender->stopped();
        suite.check (probe.off.wait (2000), "M11 stop releases the OSC gate");
        sender->close();
        receiver.disconnect();
    }
}
