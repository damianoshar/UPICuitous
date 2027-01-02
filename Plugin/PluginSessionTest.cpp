#include "PluginSession.h"
#include "ApplicationAudio.h"
#include <iostream>

namespace upic
{
    struct PluginSessionTestAccess
    {
        static void play (PluginSession& session)
        {
            session.audio_->transportMachine.play ([] (TransportOutcome) {});
        }
    };
}

// No editor adapter, GUI initialiser, device or message dispatch loop.
// This target must link with the session, renderer and JUCE alone.
int main()
{
    upic::PluginSession session;
    const char piece[] = R"({"master":1,"pages":[{"duration":4,"nextArcId":2,"arcs":[{"id":1,"mode":0,"waveformId":1,"envelopeId":0,"intensity":0.8,"points":[{"t":0,"f":220},{"t":4,"f":440}]}]}]})";
    session.setStateInformation (piece, (int) sizeof (piece) - 1);
    juce::MemoryBlock stored;
    session.getStateInformation (stored);
    const auto pages = juce::JSON::parse (stored.toString()).getProperty ("pages", juce::var());
    if (! pages.isArray() || pages.size() != 1
        || (int) pages[0].getProperty ("duration", 0) != 4
        || pages[0].getProperty ("arcs", juce::var()).size() != 1
        || session.hasPresentation()) return 1;

    constexpr int frames = 256;
    juce::AudioBuffer<float> block (2, frames);
    const juce::MidiBuffer midi;
    const auto peak = [&]
    {
        block.clear();
        session.processBlock (block, block, block, midi, {});
        return block.getMagnitude (0, frames);
    };

    session.prepareToPlay (frames, 48000.0);
    upic::PluginSessionTestAccess::play (session);
    float maximum = 0;
    for (int i = 0; i < 32; ++i) maximum = juce::jmax (maximum, peak());
    if (! std::isfinite (maximum) || maximum < 0.001f) return 2;
    session.releaseResources();
    if (peak() > 0.0f) return 3;
    session.prepareToPlay (frames, 44100.0);
    if (peak() < 0.001f) return 4;
    session.releaseResources();
    if (session.hasPresentation()) return 5;
    std::cout << "PASS  standalone session linked and rendered without the desktop shell\n";
    return 0;
}
